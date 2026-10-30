"""Read-only estimate for color-as-surface-ID deferred opaque shading.

Track conservative row bounds of earlier alpha-capable map halves. No draws,
guest data, registers, physical H1 state, or original frame output is changed.
"""
from collections import Counter
from pathlib import Path
import argparse, hashlib, json, struct, time
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0, UC_MIPS_REG_A1, UC_MIPS_REG_A2, UC_MIPS_REG_A3, UC_MIPS_REG_SP, UC_MIPS_REG_PC, UC_MIPS_REG_V0
from lcd565_game_mips import Lcd565Scene
from lossless_scene_mips import s

def signed(value):return (value&0x7fffffff)-(value&0x80000000)

class AlphaOverlap(Lcd565Scene):
    def __init__(self,*args):
        self.samples={frame:Counter() for frame in (25,45)}
        self.bounds={}
        self.alpha_called=set();self.alpha_covered=set()
        super().__init__(*args)
        assert 'PAL3_MAP_RAW_RATIO=0' in self.meta['defines']
        for name in ('pal3_plane_half_raw64','pal3_plane_half_raw128','pal3_plane_half'):
            address=self.meta['symbols'][name]
            self.uc.hook_add(UC_HOOK_CODE,self.half,user_data=name,begin=address,end=address)
    def half(self,uc,address,length,name):
        frame=self.stats()[2]+1
        if frame not in self.samples:return
        args=struct.unpack('<9I',self.read(uc.reg_read(UC_MIPS_REG_SP)+16,36))
        right,ls,rs,base,dx,dy,origin,texture,size=args
        owner=uc.reg_read(UC_MIPS_REG_A0)
        key=(frame,owner)
        if key not in self.bounds:self.bounds[key]=[[480,0] for _ in range(272)]
        bounds=self.bounds[key];counts=self.samples[frame]
        opaque=name.startswith('pal3_plane_half_raw')
        counts['opaque_halves' if opaque else 'alpha_capable_halves']+=1
        if not opaque:
            counts['alpha_texture_size_'+str(size)]+=1
            self.alpha_called.add(key)
        start=signed(uc.reg_read(UC_MIPS_REG_A1));end=signed(uc.reg_read(UC_MIPS_REG_A2))
        left=uc.reg_read(UC_MIPS_REG_A3)&0xffffffff
        if start<0:
            left=(left-ls*start)&0xffffffff;right=(right-rs*start)&0xffffffff;start=0
        for y in range(start,min(end,272)):
            lo=max(0,signed(left)>>16);hi=min(480,signed(right)>>16);n=max(0,hi-lo)
            if n:
                previous_left,previous_right=bounds[y]
                if opaque:
                    counts['opaque_rows']+=1;counts['opaque_fragments']+=n
                    if key not in self.alpha_called:counts['opaque_fragments_before_first_alpha_call']+=n
                    if key not in self.alpha_covered:counts['opaque_fragments_before_first_covered_alpha']+=n
                    if lo>=previous_right or hi<=previous_left:
                        counts['opaque_rows_outside_prior_alpha']+=1
                        counts['opaque_fragments_outside_prior_alpha']+=n
                    else:
                        counts['opaque_rows_overlapping_prior_alpha']+=1
                        counts['opaque_fragments_in_overlapping_rows']+=n
                        counts['opaque_fragments_in_prior_alpha_bounds']+=max(0,min(hi,previous_right)-max(lo,previous_left))
                else:
                    self.alpha_covered.add(key)
                    counts['alpha_capable_rows']+=1;counts['alpha_capable_fragments']+=n
                    bounds[y][0]=min(previous_left,lo);bounds[y][1]=max(previous_right,hi)
            left=(left+ls)&0xffffffff;right=(right+rs)&0xffffffff

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for key in ('bda','resources','fixture','reference','output-dir'):p.add_argument('--'+key,type=Path,required=True)
    a=p.parse_args();a.output_dir.mkdir(parents=True,exist_ok=True)
    reference=json.loads(a.reference.read_text());comparison=json.loads((a.reference.parent.parent/'verification.json').read_text())
    assert reference['ok'] and comparison['ok'] and reference['sha256']==hashlib.sha256(a.bda.read_bytes()).hexdigest()
    assert comparison['fixture_sha256']==hashlib.sha256(a.fixture.read_bytes()).hexdigest()
    AlphaOverlap.quiet_frames=comparison['quiet_frames'];AlphaOverlap.verify_lcd=True
    s.CASES['alpha-overlap']={};s.encode=lambda cfg:a.fixture.read_bytes()
    m=AlphaOverlap(a.bda,a.resources,a.output_dir,'alpha-overlap',len(reference['frames']));m.rgb_reference=m.lcd_lookup;error=None
    try:
        while not m.finished and time.monotonic()-m.started<480:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10_000_000,count=100_000_000)
        assert m.finished and m.uc.reg_read(UC_MIPS_REG_V0)==0
        assert m.hashes==reference['frames'] and m.verified_lcd_frames==len(m.hashes)
        assert not m.allocations and not m.handles and not m.audio_active and not m.gui_active
        assert all(c['opaque_fragments']>0 for c in m.samples.values())
        m.verify_display_restored()
    except Exception as e:error=repr(e)
    report=dict(ok=error is None,error=error,hardware_verified=False,sha256=reference['sha256'],
        scope='Read-only earlier alpha-capable row overlap; attempted fragments, not cycles/FPS or actual alpha coverage',
        identical_frames=len(m.hashes) if m.hashes==reference['frames'] else 0,
        samples={frame:dict(c) for frame,c in m.samples.items()},display=m.display_report())
    (a.output_dir/'verification.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report),flush=True)
    if error:raise SystemExit(1)
if __name__=='__main__':main()
