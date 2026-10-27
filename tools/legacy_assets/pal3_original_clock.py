"""Shared real/game clock and group activation from the retail manager."""
from __future__ import annotations
import json
from pathlib import Path
from pal3_original_schedule import OriginalGroupSchedule


def sample_combo_schedule(combo,runtime_image,gbengine_dll):
    runtime_image=Path(runtime_image)
    database=(runtime_image.parent.parent/'flexeff.unwrapped.bin').read_bytes()
    sampler=OriginalGroupSchedule(runtime_image,Path(gbengine_dll),database)
    rows,records=sampler.run_clock(combo['combo_id'],combo['duration_seconds'])
    indexed={(r['group_id'],r['object_index'],tuple(r['origin'])):r for r in records}
    tracks=[]
    for source in combo['tracks']:
        track=dict(source)
        key=(track['group_id'],track['object_index'],tuple(track['offset']))
        record=indexed.pop(key)
        if record['type_crc']!=track['effect']['type_crc']:
            raise ValueError('original manager type mismatch')
        track['created_tick']=record['created_tick']
        track['created_game_seconds']=record['created_game_seconds']
        track['first_update_tick']=record['first_update_tick']
        track['manager_slot']=record['manager_slot']
        track['ended_tick']=record['ended_tick']
        if 'reused_previous_record'in record:
            previous=records[record['reused_previous_record']]
            track['reused_previous_track']=[previous['group_id'],previous['object_index'],list(previous['origin'])]
            track['reused_clock']=record['reused_clock']
        # Original 4cdb70 passes absolute game time to every object, including
        # a newly instantiated child; never subtract static callback offsets.
        track['update_time_mode']='absolute_game_seconds'
        tracks.append(track)
    if indexed:raise ValueError('original manager created unexpanded group objects')
    return rows,sorted(tracks,key=lambda t:t['manager_slot'])


def sample_combo_clock(combo,runtime_image,gbengine_dll):
    return sample_combo_schedule(combo,runtime_image,gbengine_dll)[0]


if __name__=='__main__':
    import argparse
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--research',type=Path,required=True)
    p.add_argument('--engine',type=Path,required=True)
    args=p.parse_args();r=args.research
    combos=json.loads((r/'combo-original-tracks.json').read_text(encoding='utf-8-sig'))
    clocks={};scheduled={}
    for combo in combos:
        key=str(combo['combo_id'])
        clocks[key],scheduled[key]=sample_combo_schedule(combo,r/'pal3-full-runtime.bin',args.engine)
        print(f"Original manager {key}: {len(clocks[key])} frames",flush=True)
    (r/'combo-original-clocks.json').write_text(json.dumps(clocks,separators=(',',':')),encoding='utf8')
    (r/'combo-original-schedules.json').write_text(json.dumps(scheduled,ensure_ascii=False,indent=2),encoding='utf8')
    print(json.dumps({k:dict(frames=len(v),real=v[-1]['real_seconds'],game=v[-1]['game_seconds'])for k,v in clocks.items()},indent=2))
