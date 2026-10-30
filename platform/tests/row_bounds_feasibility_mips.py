"""Read-only full-game estimate for maintained horizontal depth bounds.

This observes the unchanged sampler. It does not skip draws, write game RAM,
estimate cycles, or provide physical FPS evidence.
"""
from collections import Counter
from pathlib import Path
import argparse, hashlib, json, struct, time
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0, UC_MIPS_REG_A1, UC_MIPS_REG_A2, UC_MIPS_REG_A3, UC_MIPS_REG_SP, UC_MIPS_REG_PC, UC_MIPS_REG_V0
from lcd565_game_mips import Lcd565Scene
from lossless_scene_mips import s

def signed(value):
    return (value & 0x7fffffff) - (value & 0x80000000)

class BoundsProfile(Lcd565Scene):
    thresholds = (0, 16, 32, 64, 96, 128)
    def __init__(self, *args):
        self.counts = {frame: Counter() for frame in (25, 45)}
        self.variants = {minimum: {frame: Counter() for frame in self.counts} for minimum in self.thresholds}
        self.bounds = {}
        super().__init__(*args)
        assert 'PAL3_MAP_RAW_RATIO=0' in self.meta['defines']
        assert 'pal3_raw_runtime_mode' not in self.meta['symbols']
        for size in (64, 128):
            address = self.meta['symbols']['pal3_plane_half_raw'+str(size)]
            self.uc.hook_add(UC_HOOK_CODE, self.half, begin=address, end=address)

    def half(self, uc, address, length, user_data):
        frame = self.stats()[2] + 1
        if frame not in self.counts:
            return
        width = struct.unpack('<I', self.read(self.meta['symbols']['pal3_view_width'], 4))[0]
        height = struct.unpack('<I', self.read(self.meta['symbols']['pal3_view_height'], 4))[0]
        assert (width, height) == (480, 272)
        c = self.counts[frame]
        c['half_calls'] += 1
        args = struct.unpack('<9I', self.read(uc.reg_read(UC_MIPS_REG_SP)+16, 36))
        right, ls, rs, baseptr, dxptr, dyptr, origin, texture, unused = args
        base = struct.unpack('<I', self.read(baseptr, 4))[0]
        dx = struct.unpack('<I', self.read(dxptr, 4))[0]
        dy = struct.unpack('<I', self.read(dyptr, 4))[0]
        depth = struct.unpack('<I', self.read(uc.reg_read(UC_MIPS_REG_A0)+4, 4))[0]
        tables = {}
        for minimum in self.thresholds:
            key = (frame, depth, minimum)
            if key not in self.bounds:
                self.bounds[key] = [65535]*(60*272)
            tables[minimum] = self.bounds[key]
        start = signed(uc.reg_read(UC_MIPS_REG_A1))
        end = signed(uc.reg_read(UC_MIPS_REG_A2))
        left = uc.reg_read(UC_MIPS_REG_A3) & 0xffffffff
        if start < 0:
            left = (left-ls*start) & 0xffffffff
            right = (right-rs*start) & 0xffffffff
            start = 0
        rowz = (base+dy*(start-signed(origin))) & 0xffffffff
        for y in range(start, min(end, height)):
            lo, hi = max(0, signed(left)>>16), min(width, signed(right)>>16)
            n = max(0, hi-lo)
            if n:
                c['spans'] += 1
                c['fragments'] += n
                eligible = {minimum: self.variants[minimum][frame] for minimum in self.thresholds if n >= minimum}
                for vc in eligible.values():
                    vc['eligible_spans'] += 1
                    vc['eligible_fragments'] += n
                initial = struct.unpack('<'+str(n)+'H', self.read(depth+2*(480*y+lo), 2*n))
                for j in range((-lo)&7, n-7, 8):
                    c['full_block_fragments'] += 8
                    z = (rowz+dx*(lo+j)) & 0xffffffff
                    dz = signed(dx)
                    last = signed(z)+7*dz
                    safe = abs(dz) <= 0x7fffffff//7 and signed(z) >= 0 and 0 <= last <= 0x7fffffff
                    index = 60*y+((lo+j)>>3)
                    actual_far = max(initial[j:j+8])
                    near = min(signed(z), last)>>16
                    far = max(signed(z), last)>>16
                    for minimum, vc in eligible.items():
                        vc['full_block_fragments'] += 8
                        if not safe:
                            vc['unsafe_endpoint_fragments'] += 8
                            continue
                        table = tables[minimum]
                        upper = table[index]
                        # Every stored bound must overestimate actual depth.
                        assert upper >= actual_far, (frame, minimum, y, lo+j, upper, initial[j:j+8])
                        vc['bound_proofs'] += 1
                        if near >= upper:
                            assert all(((signed((z+dx*k)&0xffffffff)>>16)&0xffffffff) >= initial[j+k] for k in range(8))
                            vc['rejectable_fragments'] += 8
                        elif far < upper:
                            table[index] = far
                            vc['bound_updates'] += 1
            rowz = (rowz+dy) & 0xffffffff
            left = (left+ls) & 0xffffffff
            right = (right+rs) & 0xffffffff

def main():
    p = argparse.ArgumentParser(description=__doc__)
    for key in ('bda', 'resources', 'fixture', 'reference', 'output-dir'):
        p.add_argument('--'+key, type=Path, required=True)
    p.add_argument('--min-span', type=int, action='append', choices=(0, 16, 32, 64, 96, 128))
    a = p.parse_args()
    a.output_dir.mkdir(parents=True, exist_ok=True)
    reference = json.loads(a.reference.read_text())
    comparison = json.loads((a.reference.parent.parent/'verification.json').read_text())
    assert reference['ok'] and comparison['ok']
    assert reference['sha256'] == hashlib.sha256(a.bda.read_bytes()).hexdigest()
    assert comparison['fixture_sha256'] == hashlib.sha256(a.fixture.read_bytes()).hexdigest()
    BoundsProfile.quiet_frames = comparison['quiet_frames']
    if a.min_span:
        BoundsProfile.thresholds = tuple(dict.fromkeys(a.min_span))
    s.CASES['row-bounds'] = {}
    s.encode = lambda cfg: a.fixture.read_bytes()
    m = BoundsProfile(a.bda, a.resources, a.output_dir, 'row-bounds', len(reference['frames']))
    error = None
    try:
        while not m.finished and time.monotonic()-m.started < 480:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020, 0, timeout=10_000_000, count=100_000_000)
        assert m.finished and m.uc.reg_read(UC_MIPS_REG_V0) == 0
        assert m.hashes == reference['frames']
        assert not m.allocations and not m.handles and not m.audio_active and not m.gui_active
        m.verify_display_restored()
        # A replayed indoor frame can legitimately have no map draws. Require
        # actual observations, not a new draw in every chosen sample frame.
        assert any(c['half_calls'] > 0 for c in m.counts.values())
        assert any(c['bound_proofs'] > 0 for cases in m.variants.values() for c in cases.values())
    except Exception as e:
        error = repr(e)
    report = dict(ok=error is None, error=error, hardware_verified=False,
                  scope='Read-only maintained row bounds, no rendering changes or timing proof',
                  sha256=reference['sha256'], identical_frames=len(m.hashes) if m.hashes == reference['frames'] else 0,
                  inactive_samples=[frame for frame, c in m.counts.items() if not c['half_calls']],
                  samples={frame: dict(c) for frame, c in m.counts.items()},
                  thresholds={minimum: {frame: dict(c) for frame, c in cases.items()} for minimum, cases in m.variants.items()})
    (a.output_dir/'verification.json').write_text(json.dumps(report, indent=2)+'\n')
    print(json.dumps(report), flush=True)
    if error:
        raise SystemExit(1)

if __name__ == '__main__':
    main()
