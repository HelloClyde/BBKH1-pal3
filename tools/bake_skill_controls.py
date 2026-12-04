"""Capture ordinary skill Action/CBStageCam channels through the retail CPU.

Controllers, actors and camera share one isolated x86 stage and clock. Movie
and combo groups use their own presentation paths. Source/target variants use
the six original formation positions; no executable bytes enter the output.
"""
from pathlib import Path
import argparse,bisect,dataclasses,gc,hashlib,json,math,struct,sys,zlib
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/legacy_assets')]
from pal3_formats import CpkArchive,LzoDecoder
from pal3_convert import locate_lzo
from pal3_effect_retail import *
from pal3_original_schedule import OriginalGroupSchedule
from pal3_field_bake import OriginalFieldSampler
from pal3_combo_actor import OriginalActionSampler,ACTOR_IDS,formation_positions
from pal3_original_camera_cpu import OriginalCameraSampler,read_initial_positions,read_initial_camera
from pal3_pack import parse_pack,build_pack,SectionPayload
from pal3_storage import decode_storage_blob,encode_storage_blob
from build_story_textures import Resources
from build_assets import ManifestInput,upsert_manifest_entries
from build_music_addon import merge_sidecar
from pal3_combo_weapon import vertex_frame_times
from pack_asset_bundle import bundle_path_hash
import build_assets as b
from pack_combat import COMBAT_ACTOR
ACTOR=struct.Struct('<3i2hHBBIHHI')

class SkillResources(Resources):
    def __init__(self,root):
        super().__init__(root);self.vis=self.root/'PAL3VIS.PAK';self.vis_index={}
        if self.vis.exists():
            with self.vis.open('rb')as f:
                magic,version,count,index,data,size=struct.unpack('<4s5I',f.read(24))
                if (magic,version,index,size)!=(b'P3R1',1,24,self.vis.stat().st_size):raise ValueError('invalid VIS bank')
                self.vis_index={h:(o,n)for h,o,n in struct.iter_unpack('<3I',f.read(count*12))}
    def read(self,name):
        if (self.root/name).exists():return super().read(name)
        row=self.vis_index.get(bundle_path_hash(name))
        if row:
            with self.vis.open('rb')as f:f.seek(row[0]);return decode_storage_blob(f.read(row[1]))
        return super().read(name)

def source_durations(archive):
    durations={};times={}
    for name in archive.entries:
        parts=name.split('/')
        if len(parts)!=3 or parts[0]!='role' or not parts[1].isdigit():continue
        action=parts[2]
        if action.startswith('z') and action.endswith('.mv3') and action[1:-4].isdigit():
            key=int(parts[1]),int(action[1:-4]);data=archive.read(name)
            durations[key]=struct.unpack_from('<I',data,8)[0]
            if key[0] in ACTOR_IDS:times[key]=vertex_frame_times(data)
    # Enemy identity is selected at runtime. Preserve its unbounded native
    # elapsed clock here; the installed actor clip supplies the finite clamp.
    for action in (4,5,6):durations[0,action]=0x3fffffff
    return durations,times

def clip_requirements(combat,database,group):
    tracks=combo_tracks(database,0,root_group=group);pairs=set()
    actions={int(q.values[0])for t in tracks if CLASS_BY_CRC[t.effect.class_crc]=='action'for q in t.tasks if int(q.create_time_slot)==10}
    for t in tracks:
        if CLASS_BY_CRC[t.effect.class_crc]!='action':continue
        for q in t.tasks:
            role=int(q.create_time_slot)
            if role<5:pairs.add((str(ACTOR_IDS[role]),int(q.values[0])))
    strings=bytes(combat.section(0x70003).data)
    links={r[0]:r[1:3]for r in struct.iter_unpack('<I2H6B',combat.section(0x70008).data)}
    if actions:
        for actor in COMBAT_ACTOR.iter_unpack(combat.section(0x70002).data):
            effect_groups={g for skill in (actor[20],actor[21],*actor[23:27],actor[36])for g in links.get(skill,())}
            if group in effect_groups:
                model=strings[actor[2]:].split(b'\0',1)[0].decode().lower()
                pairs.update((model,action)for action in actions)
    return pairs

def convert_clips(a,archive,manifest,pairs):
    existing={(actor,action.upper())for actor,action,*_ in b.decode_manifest_actor_entries(manifest)}
    entries=[];records=[]
    for model,action in sorted(pairs):
        actor=b.actor_runtime_id(model);name=f'Z{action:02d}';source=f'role/{model}/{name.lower()}.mv3'
        if source not in archive.entries:
            records.append(dict(source=source,original_missing=True));continue
        if (actor,name)in existing:continue
        digest=hashlib.sha256();frames,triangles,textures,duration=b.build_role_from_path(archive,digest,source,b.ACTOR_TEXTURE_OVERRIDES.get(model))
        packed=b.encode_actor_pack(frames,triangles,textures,digest.digest(),duration);path=f'role/{actor}_{name}.p3a'
        (a.output/path).parent.mkdir(parents=True,exist_ok=True);(a.output/path).write_bytes(encode_storage_blob(packed))
        entries.append(ManifestInput(b.ENTRY_ACTOR,path,packed,actor_id=actor,action=name,actor_vertex_count=len(frames[0])))
        records.append(dict(actor=actor,action=name,source=source,frames=len(frames),bytes=len(packed),sha256=hashlib.sha256(packed).hexdigest()))
    (a.work/'actor-clips.json').write_text(json.dumps(records,indent=2),encoding='utf8')
    return entries

def capture(a,raw,database,archive,group,source_side,formation,target,durations,times):
    tracks=combo_tracks(database,0,root_group=group)
    roles=sorted({int(q.create_time_slot)for t in tracks if CLASS_BY_CRC[t.effect.class_crc]=='action'for q in t.tasks})
    if any(r not in (*range(5),10)for r in roles):raise ValueError('unknown action role anchor')
    has_camera=any(CLASS_BY_CRC[t.effect.class_crc] in ('camera','quake')for t in tracks)
    authored_camera=any(CLASS_BY_CRC[t.effect.class_crc]=='camera'for t in tracks)
    initial=list(read_initial_positions(archive.read('datascript/combat.ini')))
    ally_positions=formation_positions(a.work/'combat.ini')
    for role in roles:
        if role<5:initial[role]=ally_positions[formation]
    if source_side:initial[10]=initial[5+formation]
    else:initial[10]=(0.,0.,0.)
    m=OriginalGroupSchedule(a.runtime,a.install/'gbengine.dll',raw,
        visual_factory=lambda rt,dll,db,ar:OriginalFieldSampler(rt,dll,ar,db))
    actors=OriginalActionSampler({'tracks':[]},initial,a.runtime,a.install/'gbengine.dll',
        cpu=m.cpu,stage=m.stage,actor_ids=(*ACTOR_IDS,0,0,0,0,0,0),native_durations=durations)
    camera=OriginalCameraSampler(a.runtime,a.install/'gbengine.dll',archive.read('cbdata/flexcam.dat'),
        initial,read_initial_camera(archive.read('datascript/cbcam.ini')),cpu=m.cpu,stage=m.stage,clock=m.frame,actors=actors.actors)
    target_position=ally_positions[target] if source_side else initial[5+target]
    m.cpu.write(camera.target+0x384,struct.pack('<3f',*target_position));camera.started=True
    m.cpu.call(0x41c710,camera.camera,[0])
    base_eye=struct.unpack('<3f',m.cpu.read(camera.camera+0x1ec,12))
    base_basis=(struct.unpack('<3f',m.cpu.read(camera.camera+0x210,12))+
        struct.unpack('<3f',m.cpu.read(camera.camera+0x204,12))+struct.unpack('<3f',m.cpu.read(camera.camera+0x1f8,12)))
    actor_rows=[];camera_rows=[];lookup={(t.group_id,t.object_index,tuple(t.offset)):t for t in tracks}
    def before(manager):actors.time=manager.seconds
    def after(manager,row):
        poses=actors.advance(row['game_seconds'],row['game_delta'],row['real_delta'],row['scale'])
        output=bytearray()
        for role in roles:
            pose=poses[role];angle=math.radians(pose['heading'])
            flags=int(pose['owned'])|(int(pose['left_weapon']>0)<<1)|(int(pose['right_weapon']>0)<<2)
            xyz=pose['position']
            if role==10:xyz=[v-base for v,base in zip(xyz,initial[10])]
            frame=next_frame=fraction=0
            if role<5:
                keys=times[ACTOR_IDS[role],pose['action']];tick=round(pose['clip_seconds']*4800)
                frame=min(len(keys)-1,max(0,bisect.bisect_right(keys,tick)-1));next_frame=min(len(keys)-1,frame+1)
                if next_frame!=frame:fraction=min(65536,round((tick-keys[frame])*65536/(keys[next_frame]-keys[frame])))
            output.extend(ACTOR.pack(*(round(v*65536)for v in xyz),round(math.sin(angle)*32767),round(math.cos(angle)*32767),
                pose['action'],max(0,min(255,round(pose['alpha']*255))),flags,round(pose['clip_seconds']*65536),frame,next_frame,fraction))
        actor_rows.append(bytes(output))
        eye,basis,_=camera.step(row['game_seconds'],None,row['real_seconds'])
        active=int(bool(m.cpu.read(camera.manager+0x68fbc,1)[0]))
        if not authored_camera:
            active=2 if any(r['class_name']=='quake' and not m.cpu.read(obj+8,1)[0]
                for obj,r in m.by_object.items()) else 0
            delta=[v-base for v,base in zip(eye,base_eye)]
            eye=tuple(sum(base_basis[i*3+k]*delta[k]for k in range(3))for i in range(3))
            basis=tuple(sum(basis[i*3+k]*base_basis[j*3+k]for k in range(3))for i in range(3)for j in range(3))
        camera_rows.append(struct.pack('<3i9hH',*(round(v*65536)for v in eye),
            *(max(-32768,min(32767,round(v*32767)))for v in basis),active))
        m.visual.capture_enabled=False
        for obj in m.slot_objects:
            record=m.by_object[obj];kind=record['class_name']
            if kind not in m.visual.FUNCTIONS:continue
            m.visual.track=lookup[record['group_id'],record['object_index'],tuple(record['origin'])]
            m.cpu.call(m.functions[kind][6],obj)
    duration=max((t.offset_seconds+max((q.end_time for q in t.tasks),default=0)for t in tracks),default=0)
    clock,records=m.run_clock(0,duration,after,root_group=group,before_frame=before)
    return actor_rows,camera_rows,roles,clock,records

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('install','runtime','base','output','work'):p.add_argument('--'+n,type=Path,required=True)
    p.add_argument('--groups',type=int,nargs='*');a=p.parse_args()
    a.output.mkdir(parents=True,exist_ok=True);a.work.mkdir(parents=True,exist_ok=True)
    archive=CpkArchive(a.install/'basedata/basedata.cpk',LzoDecoder(locate_lzo(None)))
    raw=decode_retail_member(archive.read('cbdata/flexeff.data'),archive.lzo);database=read_retail_database(raw)
    # The existing helper reads a UTF-8 INI; original ini comments are GBK.
    (a.work/'combat.ini').write_text(archive.read('datascript/combat.ini').decode('gbk'),encoding='utf8')
    resources=SkillResources(a.base);combat=parse_pack(resources.read('combat/PAL3.p3b'))
    groups=a.groups or sorted({g for r in struct.iter_unpack('<I2H6B',combat.section(0x70008).data)for g in r[1:3]if g not in (0,65535)})
    groups=[g for g in groups if g not in COMBO_ROOTS.values() and any(CLASS_BY_CRC[t.effect.class_crc]in ('action','camera','quake')for t in combo_tracks(database,0,root_group=g))]
    durations,times=source_durations(archive);files={};entries=[];reports=[];all_clips=set()
    inputs=hashlib.sha256(raw+a.runtime.read_bytes()+b''.join(p.read_bytes()for p in
        (Path(__file__),ROOT/'tools/legacy_assets/pal3_combo_actor.py',ROOT/'tools/legacy_assets/pal3_original_camera_cpu.py',
         ROOT/'tools/legacy_assets/pal3_original_schedule.py'))).hexdigest()
    for group in groups:
        pairs=clip_requirements(combat,database,group);all_clips.update(pairs)
        cache=a.work/f'{group}.p3i';receipt=a.work/f'{group}.json'
        if cache.exists() and receipt.exists():
            saved=json.loads(receipt.read_text(encoding='utf8'))
            if saved.get('inputs')==inputs and hashlib.sha256(cache.read_bytes()).hexdigest()==saved['sha256']:
                path=f'retail/effects/{group}.p3i';blob=cache.read_bytes();files[path]=blob;entries.append(ManifestInput(6,path,blob));reports.append(saved)
                print(f'CURRENT {group}',flush=True);continue
        actors={};cameras={};roles=None;frame_count=None
        group_tracks=combo_tracks(database,0,root_group=group)
        only_quake=not any(CLASS_BY_CRC[t.effect.class_crc]in ('action','camera')for t in group_tracks)
        authored_camera=any(CLASS_BY_CRC[t.effect.class_crc]=='camera'for t in group_tracks)
        needs_camera=any(CLASS_BY_CRC[t.effect.class_crc]in ('camera','quake')for t in group_tracks)
        for formation in range(6):
            if only_quake and formation:continue
            sides=range(2) if authored_camera else range(1)
            for side in sides:
                if only_quake and side:continue
                for target in range(6 if len(sides)==2 else 1):
                    if only_quake and target:continue
                    ar,cam,roles,clock,records=capture(a,raw,database,archive,group,side,formation,target,durations,times)
                    if frame_count is None:frame_count=len(clock)
                    if len(clock)!=frame_count:raise ValueError('variant changed original group lifecycle')
                    if side==0 and target==0:actors[formation]=ar
                    if needs_camera:cameras[side*36+formation*6+target]=cam
                    gc.collect()
        if only_quake:actors={f:actors[0]for f in range(6)}
        if needs_camera and not authored_camera:cameras={v:cameras[0]for v in range(72)}
        adata=b''.join(actors[f][tick]for tick in range(frame_count)for f in range(6))
        cdata=b''.join(cameras[v][tick]for tick in range(frame_count)for v in range(72))if cameras else b''
        mask=sum(1<<r for r in roles);info=struct.pack('<8I',1,group,frame_count,mask,len(cameras),0,0,0)
        native=bytearray()
        for model,action in sorted(pairs,key=lambda p:(b.actor_runtime_id(p[0]),p[1])):
            source=f'role/{model}/z{action:02d}.mv3'
            if source not in archive.entries:continue
            for frame,tick in enumerate(vertex_frame_times(archive.read(source))):
                native.extend(struct.pack('<4H',b.actor_runtime_id(model),action,frame,tick))
        try:source=resources.read(f'retail/effects/{group}.p3i')
        except KeyError:
            from bake_skill_effects import bake_group
            from types import SimpleNamespace
            row=bake_group(group,database,raw,SimpleNamespace(runtime=a.runtime,install=a.install,
                instruction_limit=2_000_000,output=a.work/'raw'),archive)
            source=(a.work/'raw'/row['path']).read_bytes()
        pack=parse_pack(decode_storage_blob(source))
        sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags)for s in pack.sections if not 0x20040<=s.type<=0x20043]
        sections.extend((SectionPayload(0x20040,info,1,32),SectionPayload(0x20041,adata,len(adata)//32,32),
            SectionPayload(0x20042,cdata,len(cdata)//32,32),SectionPayload(0x20044,bytes(native),len(native)//8,8),
            SectionPayload(0x20043,struct.pack('<I',zlib.crc32(info+adata+cdata+native)),1,4)))
        blob=build_pack(pack.magic,sections,pack.source_sha256);cache.write_bytes(blob)
        path=f'retail/effects/{group}.p3i';files[path]=blob;entries.append(ManifestInput(6,path,blob))
        report=dict(group=group,frames=frame_count,roles=roles,camera_variants=len(cameras),bytes=len(blob),sha256=hashlib.sha256(blob).hexdigest(),records=records,inputs=inputs)
        receipt.write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf8');reports.append(report)
        print(json.dumps({k:v for k,v in report.items()if k!='records'}),flush=True)
    manifest=(a.base/'manifest.p3m').read_bytes();entries.extend(convert_clips(a,archive,manifest,all_clips))
    merge_sidecar(a.base,manifest,files,a.output,raw_members=files)
    (a.output/'manifest.p3m').write_bytes(upsert_manifest_entries(manifest,entries))
    (a.work/'verification.json').write_text(json.dumps(dict(ok=True,groups=reports),ensure_ascii=False,indent=2),encoding='utf8')
if __name__=='__main__':main()
