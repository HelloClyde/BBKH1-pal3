"""Compare every licensed SCN role against the deployed PAL3.PAK and actor catalog."""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
from pathlib import Path

from build_assets import actor_default_action, actor_runtime_id, decode_manifest_actor_entries
from pack_asset_bundle import BUNDLE_HEADER, BUNDLE_RECORD, bundle_path_hash
from pack_scene import NAV_LAYER, SCN_ROLE, SCN_WAYPOINT, encode_role_hold_metadata
from pal3_convert import locate_lzo
from pal3_formats import CPK_IS_FILE, CpkArchive, LzoDecoder, read_scn
from pal3_pack import SectionType, parse_pack
from pal3_storage import decode_storage_blob


def role_records(pack):
    strings = bytes(pack.section(SectionType.SCENE_STRINGS).data)
    roles = pack.section(SectionType.SCENE_ROLES)
    waypoints = pack.section(SectionType.SCENE_WAYPOINTS)
    assert roles.stride == SCN_ROLE.size
    result = []
    for index in range(roles.count):
        row = SCN_ROLE.unpack_from(roles.data, index * roles.stride)
        text = lambda offset: strings[offset:strings.index(b'\0', offset)].decode('utf-8')
        result.append(dict(zip(('index','flags','nav_layer','waypoint_count','x_q16','z_q16',
            'facing_q16','sce_proc_id','path_mode','move_speed','first_waypoint',
            'name_offset','action_offset','initial_visible','reserved'),row)))
        result[-1].update(name=text(row[11]),action=text(row[12]),waypoints=[
            SCN_WAYPOINT.unpack_from(waypoints.data,(row[10]+i)*waypoints.stride)
            for i in range(row[3])])
    return result


def nav_status(pack, role):
    layers = pack.section(SectionType.SCENE_NAV_LAYERS)
    if role['nav_layer'] >= layers.count:
        return 'BAD_LAYER'
    ox,oz,sx,sz,width,height,first,_ = NAV_LAYER.unpack_from(
        layers.data,role['nav_layer']*layers.stride)
    if sx <= 0 or sz <= 0:
        return 'BAD_LAYER'
    rx,rz=role['x_q16']-ox,role['z_q16']-oz
    if rx < 0 or rz < 0 or rx//sx >= width or rz//sz >= height:
        return 'OUTSIDE'
    cells=pack.section(SectionType.SCENE_NAV_CELLS)
    _,distance=struct.unpack_from('<hH',cells.data,(first+(rz//sz)*width+rx//sx)*cells.stride)
    return 'OK' if distance else 'BLOCKED'


def report(install, resources):
    decoder=LzoDecoder(locate_lzo(None))
    actors=decode_manifest_actor_entries((resources/'manifest.p3m').read_bytes())
    catalog={(actor,action.upper()) for actor,action,*_ in actors}
    always={(actor,action.upper()) for actor,action,_path,flags,_vertices in actors if flags&1}
    always.discard((101,'J01'))
    rows=[]
    with (resources/'PAL3.PAK').open('rb') as stream:
        magic,version,count,index_offset,_data,size=BUNDLE_HEADER.unpack(stream.read(BUNDLE_HEADER.size))
        assert magic==b'P3R1' and version==1 and size==(resources/'PAL3.PAK').stat().st_size
        stream.seek(index_offset)
        members={key:(offset,length) for key,offset,length in
            BUNDLE_RECORD.iter_unpack(stream.read(count*BUNDLE_RECORD.size))}
        for archive_path in sorted((install/'scene').glob('*.cpk')):
            archive=CpkArchive(archive_path,decoder)
            for name,entry in sorted(archive.entries.items()):
                if not name.endswith('.scn') or not entry.flags&CPK_IS_FILE:
                    continue
                raw=archive.read(name);source=read_scn(raw)
                path=f'scene/{archive_path.stem.upper()}_{Path(name).stem}.p3s'
                member=members.get(bundle_path_hash(path))
                row={'scene':archive_path.stem.upper()+'/'+Path(name).stem,
                    'source_sha256':hashlib.sha256(raw).hexdigest(),
                    'source_roles':len(source.roles),
                    'source_visible':sum(bool(role.flag_0x54) for role in source.roles),
                    'packed_roles':0,'packed_visible':0,'roles':[],
                    'missing_source_ids':[],'extra_packed_ids':[],'field_differences':[]}
                if not member:
                    row['unpacked_template']=not source.roles
                    row['missing_source_ids']=[role.index for role in source.roles]
                    rows.append(row);continue
                stream.seek(member[0]);data=stream.read(member[1])
                pack=parse_pack(decode_storage_blob(data));packed=role_records(pack)
                source_by_id={role.index:role for role in source.roles}
                packed_by_id={role['index']:role for role in packed}
                assert len(packed_by_id)==len(packed),f'duplicate role index in {path}'
                row['packed_roles']=len(packed)
                row['packed_visible']=sum(bool(role['initial_visible']) for role in packed)
                row['missing_source_ids']=sorted(source_by_id.keys()-packed_by_id.keys())
                row['extra_packed_ids']=sorted(packed_by_id.keys()-source_by_id.keys())
                pinned=set(always);moving=set();all_role_clips=set(always);missing=[]
                for role in packed:
                    original=source_by_id.get(role['index'])
                    if original:
                        expected={'flags':original.flags,'name':original.name,'nav_layer':original.nav_layer,
                            'initial_visible':original.flag_0x54,'action':original.action_name,
                            'x_q16':round(original.position_x*65536),'z_q16':round(original.position_z*65536),
                            'facing_q16':round(original.facing_degrees*65536),'sce_proc_id':original.sce_proc_id,
                            'path_mode':original.path_mode,'move_speed':original.move_speed,
                            'reserved':encode_role_hold_metadata(original),
                            'waypoints':[tuple(round(value*65536) for value in point) for point in original.patrol_path]}
                        for key,value in expected.items():
                            if role[key]!=value:row['field_differences'].append(
                                {'role':role['index'],'field':key,'source':value,'packed':role[key]})
                    try:
                        actor_id=actor_runtime_id(role['name']);default=actor_default_action(role['name'])
                    except ValueError:
                        actor_id=0;default=''
                    role.update(actor_id=actor_id,nav=nav_status(pack,role))
                    role['waypoint_nav']=[nav_status(pack,dict(role,x_q16=point[0],z_q16=point[2]))
                        for point in role['waypoints']]
                    required={(actor_id,default)}
                    if role['action']:required.add((actor_id,role['action'].upper()))
                    movement='C02' if 101<=actor_id<=110 else 'Z3'
                    all_role_clips.update((required|{(actor_id,movement)})&catalog)
                    if role['initial_visible']:
                        pinned.update(required&catalog)
                        missing.extend({'role':role['index'],'actor':key[0],'action':key[1]}
                            for key in sorted(required-catalog))
                        if role['waypoint_count']>=2:
                            action=('C03' if role['path_mode']==1 else 'C02') if 101<=actor_id<=110 else 'Z3'
                            moving.add((actor_id,action))
                    row['roles'].append(role)
                pinned.discard((101,'J01'))
                row['scene_and_global_pinned_clips']=len(pinned)
                row['with_movement_clips']=len(pinned|(moving&catalog))
                row['all_role_default_authored_movement_clips']=len(all_role_clips-{(101,'J01')})
                row['missing_visible_clips']=missing
                row['nav_dropped_ids']=[role['index'] for role in packed if role['nav'] in ('BAD_LAYER','OUTSIDE')]
                row['nav_dropped_visible_ids']=[role['index'] for role in packed if role['nav'] in ('BAD_LAYER','OUTSIDE') and role['initial_visible']]
                rows.append(row)
    summary={'source_scenes':len(rows),'source_roles':sum(r['source_roles'] for r in rows),
        'packed_roles':sum(r['packed_roles'] for r in rows),'source_max_roles':max(r['source_roles'] for r in rows),
        'missing_source_roles':sum(len(r['missing_source_ids']) for r in rows),
        'extra_packed_roles':sum(len(r['extra_packed_ids']) for r in rows),
        'field_differences':sum(len(r['field_differences']) for r in rows),
        'nav_dropped_roles':sum(len(r.get('nav_dropped_ids',[])) for r in rows),
        'nav_dropped_visible_roles':sum(len(r.get('nav_dropped_visible_ids',[])) for r in rows),
        'maximum_pinned_clips':max(r.get('scene_and_global_pinned_clips',0) for r in rows),
        'maximum_with_movement':max(r.get('with_movement_clips',0) for r in rows),
        'maximum_all_role_clips':max(r.get('all_role_default_authored_movement_clips',0) for r in rows),
        'visible_missing_clip_references':sum(len(r.get('missing_visible_clips',[])) for r in rows)}
    return {'kind':'licensed SCN versus deployed PAK; counts include deliberately hidden roles',
        'nav_dropped_note':'These outside-NAV records were dropped by legacy initialization. H1 now preserves them.',
        'summary':summary,'scenes':rows}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--install',type=Path,required=True)
    parser.add_argument('--resources',type=Path,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args();result=report(args.install,args.resources)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(result['summary'],ensure_ascii=False))


if __name__=='__main__':main()
