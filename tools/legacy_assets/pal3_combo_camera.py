"""Convert retail camera/quake math into bounded H1 pose samples."""
from __future__ import annotations
import argparse
import hashlib
import json
import struct
from pathlib import Path

from pal3_original_camera_cpu import (OriginalCameraSampler, read_initial_camera,
                                       read_initial_positions)
from pal3_original_clock import sample_combo_clock

SECTION_COMBO_CAMERA=0x70019


def bake(combos, research, engine):
    actors=json.loads((research/'combo-actor-formation-samples.json').read_text(encoding='utf-8'))
    clocks=json.loads((research/'combo-original-clocks.json').read_text(encoding='utf-8'))
    schedules=json.loads((research/'combo-original-schedules.json').read_text(encoding='utf-8'))
    initial=read_initial_positions((research/'combat.ini').read_bytes())
    camera=read_initial_camera((research/'cbcam.ini').read_bytes())
    database=(research.parent/'flexeff.unwrapped.bin').read_bytes()
    rows=[];frames=bytearray(); report=[]
    for combo in combos:
        key=str(combo['combo_id']);timeline=clocks.get(key) or sample_combo_clock(
            combo,research/'pal3-full-runtime.bin',engine)
        combo={**combo,'tracks':schedules[key]}
        tracks=[(t['offset_seconds']+q['values'][18],int(q['values'][0]))
                for t in combo['tracks'] if t['class_name']=='camera' for q in t['tasks']]
        if not tracks:raise ValueError('combo without original camera')
        # Only 504/510 use a friendly actor anchor, both actor0 in center(6).
        # Other friendly positions do not enter any of these camera commands.
        sampler=OriginalCameraSampler(research/'pal3-full-runtime.bin',engine,
            (research/'flexcam.dat').read_bytes(),initial,camera)
        for target in range(6):
            sampler.reset(target);sampler.configure_effects(combo,database)
            first=len(frames)//32;poses=[]
            for tick,row in enumerate(timeline):
                positions=list(initial)
                for slot in range(5):
                    positions[slot]=actors[key][5][tick][slot]['position']
                sampler.set_positions(positions)
                sampler.set_clock(row['game_seconds'],row['real_seconds'])
                eye,basis,angles=sampler.step(row['game_seconds'],positions,row['real_seconds'])
                qeye=[round(v*65536) for v in eye]
                qbasis=[max(-32768,min(32767,round(v*32767))) for v in basis]
                if any(not -2147483648<=v<=2147483647 for v in qeye):
                    raise ValueError('camera position outside H1 Q16 range')
                frames.extend(struct.pack('<3i9hH',*qeye,*qbasis,1))
                if tick%30==0:poses.append(dict(tick=tick,eye=eye,basis=basis,angles=angles))
            rows.append((combo['combo_id'],target,first,len(timeline)))
            report.append(dict(combo=combo['combo_id'],target=target,frames=len(timeline),poses=poses))
        print(f"Baked original camera {key}: {len(timeline)} frames x 6 targets",flush=True)
    header=struct.pack('<4s4I',b'P3CM',1,len(rows),len(frames)//32,30)
    data=header+b''.join(struct.pack('<4I',*r) for r in rows)+frames
    (research/'combo-camera-section.bin').write_bytes(data)
    (research/'combo-camera-samples.json').write_text(json.dumps(report,separators=(',',':')),encoding='utf-8')
    return dict(section=SECTION_COMBO_CAMERA,bytes=len(data),frames=len(frames)//32,
                sha256=hashlib.sha256(data).hexdigest(),source='retail CPU 505770/5054F0/41C710/4D35E0')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--research',type=Path,default=Path('build/reports/original-effect-research'))
    p.add_argument('--engine',type=Path,default=Path('D:/Program Files (x86)/Steam/steamapps/common/PAL3/gbengine.dll'))
    args=p.parse_args();r=args.research
    combos=json.loads((r/'combo-original-tracks.json').read_text(encoding='utf-8'))
    result=bake(combos,r,args.engine)
    (r/'combo-camera-verification.json').write_text(json.dumps(result,indent=2),encoding='utf-8')
    print(json.dumps(result,indent=2))
