"""Original PAL3 combo Action tracks and licensed actor clip conversion.

Slot order is the original battle actor table, verified against the role INIs
and combo participants (not the order of party portraits or combat slots).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import struct
import configparser
from pathlib import Path

ACTOR_IDS = (101, 104, 106, 107, 102)
SECTION_COMBO_ACTOR = 0x7001A
SAMPLE = struct.Struct('<HHHHiiihhBBbb')


def role_positions(path: Path):
    parser = configparser.ConfigParser(inline_comment_prefixes=(';',))
    parser.read_string(path.read_text(encoding='utf-8-sig'))
    section = parser['RolePos']
    return [(float(section[f'Role{i}-x']), 0.0, float(section[f'Role{i}-z']))
            for i in range(5)]


def formation_positions(path: Path):
    """Original 0x511790/0x5118e8 Action-stage positions for lineup 1..6."""
    roles = role_positions(path)
    parser = configparser.ConfigParser(inline_comment_prefixes=(';',))
    parser.read_string(path.read_text(encoding='utf-8-sig'))
    center = parser['FiveLineup']
    return [roles[0], roles[1], roles[3], roles[2], roles[4],
            (float(center['x']), 0.0, float(center['z']))]


class OriginalActionSampler:
    """Execute original Action update math in isolated x86 memory.

    Only actor resource access is adapted: clip selection and opacity storage.
    Original manager activation and the complete 0x4c0740 controller drive the
    original 0x4c0c10 position/facing/opacity calculations.
    All 153 shipped combo tasks have modify_last false, so no model-frame
    completion emulation is necessary. Authored task times are sampled at 30 Hz.
    """
    def __init__(self, combo, initial_positions, runtime_image, gbengine_dll,*,
                 cpu=None,stage=None,actor_ids=ACTOR_IDS,native_durations=None):
        from pal3_original_effect_cpu import OriginalEffectCPU
        from unicorn.x86_const import UC_X86_REG_ECX
        self.cpu = cpu = cpu or OriginalEffectCPU(Path(runtime_image), Path(gbengine_dll))
        self.actor_ids=tuple(actor_ids)
        count=len(self.actor_ids)
        if len(initial_positions)!=count:raise ValueError('actor position count mismatch')
        self.combo = combo
        self.actors = [cpu.alloc(0x1a10) for _ in range(count)]
        self.actor_slots = {address: slot for slot, address in enumerate(self.actors)}
        self.opacity = [1.0] * count
        self.clip = [4] * count
        self.clip_start = [0.0] * count
        self.clip_loop = [False] * count
        self.blade_life = [0.1] * count
        self.time = 0.0
        self.stage = stage or cpu.alloc(0x80)
        for slot, (actor, position) in enumerate(zip(self.actors, initial_positions)):
            cpu.put_u32(self.stage + 0x18 + 4 * slot, actor)
            cpu.write(actor + 0x19b8, struct.pack('<3f', *position))
            # Original ally initializer 0x50987c -> 0x50990b: 45 degrees.
            cpu.put_f32(actor + 0x19e8, 45.0 if slot<5 else 225.0)
        cpu.write(0x1895561, b'\x01')
        alpha_cell = cpu.alloc(4)
        cpu.write(0x50aae0, b'\xd9\x05' + struct.pack('<I', alpha_cell) + b'\xc3')
        def get_alpha(c):
            slot = self.actor_slots[c.u.reg_read(UC_X86_REG_ECX)]
            c.put_f32(alpha_cell, self.opacity[slot])
        def set_alpha(c):
            slot = self.actor_slots[c.u.reg_read(UC_X86_REG_ECX)]
            self.opacity[slot] = struct.unpack('<f', struct.pack('<I', c.stack_arg(1)))[0]
            c.return_from_hook(cleanup=8)
        def set_clip(c):
            slot = self.actor_slots[c.u.reg_read(UC_X86_REG_ECX)]
            self.clip[slot] = c.stack_arg(0)
            self.clip_start[slot] = self.time
            self._model_clip(slot, self.clip[slot])
            self.clip_events.append((self.tick, slot, self.clip[slot]))
            c.return_from_hook(cleanup=8)
        cpu.intercept(0x50aae0, get_alpha)
        cpu.intercept(0x50ab10, set_alpha)
        cpu.intercept(0x50ac50, set_clip)
        # CEffAction's modify_last calls CBActor::SetDefaultAction (50acf0).
        # This changes the fallback clip; it is not an animation-end query.
        self.default_clip=[4]*count
        def set_default(c):
            slot=self.actor_slots[c.u.reg_read(UC_X86_REG_ECX)]
            self.default_clip[slot]=c.stack_arg(0)
            c.return_from_hook(cleanup=4)
        cpu.intercept(0x50acf0,set_default)
        def set_blade(c):
            slot = self.actor_slots[c.u.reg_read(UC_X86_REG_ECX)]
            self.blade_life[slot] = struct.unpack('<f',struct.pack('<I',c.stack_arg(0)))[0]
            c.return_from_hook(cleanup=4)
        cpu.intercept(0x50aa60, set_blade)
        # Original gbActor::Update performs native integer (4800 Hz) clip
        # advancement and end-4 clamp. Only scene events/model upload are inert.
        cpu.patch_return(0x10016730)
        cpu.patch_return(0x10016640,4)
        self.engine = cpu.alloc(0x210)
        cpu.put_u32(0x1012b99c,self.engine)
        animator, vtable, upload, events = (cpu.alloc(128)for _ in range(4))
        cpu.put_u32(animator,vtable)
        cpu.patch_return(upload,4)
        cpu.write(events,b'\x31\xc0\xc2\x10\x00')
        cpu.put_u32(vtable+0x34,upload)
        cpu.put_u32(vtable+0x40,events)
        self.models=[]; self.model_states=[]
        if native_durations is None:
            report=Path(runtime_image).parent.parent/'combo-actor-clips.json'
            clips=json.loads(report.read_text(encoding='utf8'))['clips']
            native_durations={(r['actor_id'],int(r['action'][1:])):r['duration_native']for r in clips}
        self.native_durations=native_durations
        for slot in range(count):
            model,state=cpu.alloc(128),cpu.alloc(36)
            cpu.put_u32(model+0x58,animator)
            cpu.put_u32(model+0x60,state)
            cpu.put_u32(model+0x64,1)
            cpu.put_u32(state,1)
            cpu.put_f32(state+8,1.)
            self.models.append(model);self.model_states.append(state)
            self._model_clip(slot,4,loop=True)
        self.tick = 0
        self.clip_events = []
        self.controls = []
        self.track_objects = {}
        self.pending = [track for track in combo['tracks'] if track['class_name']=='action']
        if any('manager_slot' not in track for track in self.pending):
            raise ValueError('original manager activation schedule is required')
        self.pending.sort(key=lambda track:track['manager_slot'])
        self.system = cpu.alloc(0x20)
        frame = cpu.alloc(0x20)
        cpu.put_u32(self.system + 4, frame)
        cpu.put_u32(frame + 0x14, self.stage)

    def _model_clip(self, slot, action, loop=False):
        self.clip_loop[slot]=loop
        state=self.model_states[slot]
        self.cpu.put_u32(state+0xc,0)
        self.cpu.put_u32(state+0x10,1 if loop else 0)
        self.cpu.put_u32(state+0x14,0 if loop else self.native_durations[self.actor_ids[slot],action])

    def _create(self, track):
        from pal3_flex_effect import _TASK_FLOATS
        cpu = self.cpu
        previous=track.get('reused_previous_track')
        if previous:
            obj=self.track_objects[previous[0],previous[1],tuple(previous[2])]
            if not cpu.read(obj+8,1)[0]:raise ValueError('manager reused active Action')
            if abs(cpu.f32(obj+0x10)-track['reused_clock'])>1e-5:
                raise ValueError('Action reuse clock differs from original manager')
            self.controls=[entry for entry in self.controls if entry[1]!=obj]
        else:
            obj = cpu.alloc(0x40)
            cpu.call(0x4c04c0, obj)
            cpu.put_u32(obj + 4, self.system)
            cpu.call(0x4c0650, obj, (0,))
        self.track_objects[track['group_id'],track['object_index'],tuple(track['offset'])]=obj
        cpu.call(0x4c0640, obj, (0, *map(float, track['offset'])))
        for task in track['tasks']:
            pointer = cpu.alloc(124)
            cpu.write(pointer, _TASK_FLOATS.pack(*task['values'],
                task['required_loops'], task['create_time_slot'], 1,
                task['create_new'], task['modify_last'],
                task['y_stretch_speed'], *task['reserved']))
            cpu.call(0x4c09e0, obj, (pointer,))
        self.controls.append((track['manager_slot'], obj, track['first_update_tick']))
        self.controls.sort()

    def advance(self, seconds, game_delta=None, real_delta=None, scale=1.):
        cpu = self.cpu
        if seconds < self.time:
            raise ValueError('original sampler must advance monotonically')
        if real_delta is None: real_delta=seconds-self.time
        self.time = seconds
        # Run the original controller's complete state machine. Waiting ->
        # running transitions consume their own update; a time threshold alone
        # would incorrectly begin callbacks one or two frames early.
        for track in self.pending:
            if track['created_tick'] == self.tick:
                self._create(track)
        for _, obj, first_update in self.controls:
            if self.tick >= first_update and not cpu.read(obj+8,1)[0]:
                cpu.call(0x4c0740, obj, (float(seconds),))
        # Frame 513060 dispatches effects before CBStage 4fc0a0/5099a0.
        # Action clips use 1.3 * current Frame scale; idle uses .65 * scale.
        # gbActor then accumulates the original integer 4800 Hz delta.
        cpu.write(self.engine+0x1f0,struct.pack('<2d',0.,real_delta))
        for slot,model in enumerate(self.models):
            rate=1.3 if cpu.read(self.actors[slot]+0x17c,1)[0] else .65
            cpu.put_f32(model+0x38,rate*scale)
            cpu.call(0x100032e0,model)
        result = [dict(position=list(struct.unpack('<3f', cpu.read(actor + 0x19b8, 12))),
                     heading=cpu.f32(actor + 0x19e8), alpha=self.opacity[slot],
                     # Original MV3 draw 1000b1af and export-node 1000ada0
                     # wrap at the last authored key (header duration-1).
                     action=self.clip[slot], clip_seconds=(cpu.u32(self.model_states[slot]+0xc) % (self.native_durations[self.actor_ids[slot],self.clip[slot]]-1) if self.clip_loop[slot] else cpu.u32(self.model_states[slot]+0xc))/4800.,
                     owned=bool(cpu.read(actor+0x17c,1)[0]),
                     blade_life=self.blade_life[slot],
                     animation_rate=(1.3 if cpu.read(actor+0x17c,1)[0] else .65)*scale,
                     # Original 509efc: owned Action values >=0 show a hand;
                     # negative values hide it. Otherwise normal idle shows
                     # right, plus left for Xuejian/Zixuan (509ecc/509edb).
                     left_weapon=int(cpu.f32(actor+0x180)>=0) if cpu.read(actor+0x17c,1)[0] else int(slot in (1,3)),
                     right_weapon=int(cpu.f32(actor+0x184)>=0) if cpu.read(actor+0x17c,1)[0] else 1)
                for slot, actor in enumerate(self.actors)]
        self.tick += 1
        return result


def sample_combo_frames(combo, initial_positions, runtime_image, gbengine_dll, clock_rows=None):
    if clock_rows is None or any('manager_slot' not in t for t in combo['tracks']):
        from pal3_original_clock import sample_combo_schedule
        sampled_clock, tracks = sample_combo_schedule(combo, runtime_image, gbengine_dll)
        combo = dict(combo, tracks=tracks)
        if clock_rows is None: clock_rows = sampled_clock
    sampler = OriginalActionSampler(combo, initial_positions, runtime_image, gbengine_dll)
    return [sampler.advance(row['game_seconds'],row['game_delta'],row['real_delta'],row['scale']) for row in clock_rows]


def sample_combo_positions(combo, elapsed_seconds, initial_positions,
                           runtime_image=Path('build/reports/original-effect-research/pal3-full-runtime.bin'),
                           gbengine_dll=Path('D:/Program Files (x86)/Steam/steamapps/common/PAL3/gbengine.dll')):
    """Convenience provider; repeated sampling should cache sample_combo_frames."""
    frames = sample_combo_frames(combo, initial_positions, runtime_image, gbengine_dll)
    tick = min(len(frames)-1, max(0, int(round(elapsed_seconds * 30))))
    return [pose['position'] for pose in frames[tick]]


def encode_frames(combos, frames):
    from pal3_pack import SectionPayload
    result = bytearray()
    for combo in combos:
        variants = frames[str(combo['combo_id'])]
        for tick in range(len(variants[0])):
            for slot in range(5):
                for formation in range(6):
                    pose = variants[formation][tick][slot]
                    angle = math.radians(pose['heading'])
                    x, y, z = pose['position']
                    result += SAMPLE.pack(combo['combo_id'], tick, ACTOR_IDS[slot],
                        pose['action'], round(x*65536), round(y*65536), round(z*65536),
                        round(math.sin(angle)*32767), round(math.cos(angle)*32767),
                        max(0,min(255,round(pose['alpha']*255))), formation+1,
                        round(pose['left_weapon']), round(pose['right_weapon']))
                    result += struct.pack('<I', round(pose['clip_seconds']*65536))
    return SectionPayload(SECTION_COMBO_ACTOR, bytes(result), count=len(result)//32, stride=32)


def action_tasks(combo):
    for track in combo['tracks']:
        if track['class_name'] == 'action':
            for task in track['tasks']:
                yield track, task


def action_name(number):
    return f'Z{int(number):02d}'


def convert_clips(combos, install: Path, output: Path, report: Path):
    import build_assets as b
    archive = b.CpkArchive(install / 'basedata/basedata.cpk',
                           b.LzoDecoder(b.locate_lzo(None)))
    pairs = sorted({(ACTOR_IDS[int(task['create_time_slot'])],
                     action_name(task['values'][0]))
                    for combo in combos for _, task in action_tasks(combo)})
    existing = {(actor, action.upper()): path for actor, action, path, *_ in
                b.decode_manifest_actor_entries((output / 'manifest.p3m').read_bytes())}
    added, replaced, records = [], [], []
    for actor, action in pairs:
        source = f'role/{actor}/{action.lower()}.mv3'
        if source not in archive.entries:
            raise ValueError(f'original combo clip does not exist: {source}')
        digest = hashlib.sha256()
        frames, triangles, textures, duration = b.build_role_from_path(
            archive, digest, source, b.ACTOR_TEXTURE_OVERRIDES.get(str(actor)))
        packed = b.encode_actor_pack(frames, triangles, textures, digest.digest(), duration)
        # Preserve the authoritative spelling of an existing manifest entry.
        path = existing.get((actor, action), f'role/{actor}_{action}.p3a')
        entry = b.ManifestInput(b.ENTRY_ACTOR, path, packed, actor_id=actor,
                                action=action, actor_vertex_count=len(frames[0]))
        b.write_atomic(output / path, b.encode_storage_blob(packed))
        if (actor, action) not in existing:
            added.append(entry)
        else:
            replaced.append(entry)
        records.append(dict(actor_id=actor, action=action, source=source,
                            source_sha256=digest.hexdigest(), frames=len(frames),
                            duration_ticks=duration, duration_native=struct.unpack_from('<I',archive.read(source),8)[0],
                            bytes=len(packed), path=path))
        print(f'Combo actor {actor}/{action}: {len(frames)} frames, {duration} ticks', flush=True)
    # Other resource builders may have added entries while clips were converted.
    latest = (output / 'manifest.p3m').read_bytes()
    if added:
        latest = b.upsert_manifest_entries(latest, added)
    for entry in replaced:
        latest = b.replace_manifest_entry_metadata(latest, entry.relative_path,
                                                   entry.data, expected_kind=b.ENTRY_ACTOR)
    b.write_atomic(output / 'manifest.p3m', latest)
    report.parent.mkdir(parents=True, exist_ok=True)
    report.write_text(json.dumps(dict(slot_actor_ids=ACTOR_IDS, clip_count=len(records),
                                     clips=records), indent=2), encoding='utf-8')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tracks', type=Path, default=Path('build/reports/original-effect-research/combo-original-tracks.json'))
    parser.add_argument('--install', type=Path, default=Path('D:/Program Files (x86)/Steam/steamapps/common/PAL3'))
    parser.add_argument('--output', type=Path, default=Path('build/resources/PAL3'))
    parser.add_argument('--report', type=Path, default=Path('build/reports/combo-actor-clips.json'))
    parser.add_argument('--bake', action='store_true', help='bake original Action math instead of converting clips')
    parser.add_argument('--runtime-image', type=Path, default=Path('build/reports/original-effect-research/pal3-full-runtime.bin'))
    args = parser.parse_args()
    combos = json.loads(args.tracks.read_text(encoding='utf-8'))
    if args.bake:
        positions = formation_positions(args.tracks.parent / 'combat.ini')
        from pal3_original_clock import sample_combo_clock
        clock_file = args.tracks.parent / 'combo-original-clocks.json'
        clocks = json.loads(clock_file.read_text(encoding='utf-8')) if clock_file.exists() else {}
        schedules = json.loads((args.tracks.parent/'combo-original-schedules.json').read_text(encoding='utf8'))
        frames = {}
        for original_combo in combos:
            combo = dict(original_combo, tracks=schedules[str(original_combo['combo_id'])])
            clock_rows = clocks.get(str(combo['combo_id'])) or sample_combo_clock(
                combo, args.runtime_image, args.install / 'gbengine.dll')
            frames[str(combo['combo_id'])] = [sample_combo_frames(
                combo, [position]*5, args.runtime_image, args.install / 'gbengine.dll', clock_rows)
                for position in positions]
            print(f"Baked original Action {combo['combo_id']}", flush=True)
        (args.tracks.parent/'combo-actor-formation-samples.json').write_text(
            json.dumps(frames, separators=(',',':')), encoding='utf-8')
        section = encode_frames(combos, frames)
        (args.tracks.parent/'combo-actor-section.bin').write_bytes(section.data)
    else:
        convert_clips(combos, args.install, args.output, args.report)


if __name__ == '__main__':
    main()
