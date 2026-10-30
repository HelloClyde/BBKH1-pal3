"""Bake field submissions from the owner's verified original runtime."""
from pathlib import Path
import hashlib,io,math,struct,sys
from PIL import Image
sys.path.insert(0,str(Path(__file__).resolve().parent/'legacy_assets'))
from pal3_field_bake import OriginalFieldSampler
from pal3_pack import SectionPayload,build_pack,parse_pack

QUAD=struct.Struct('<HHI12i4h')

def bake_common(install,runtime,archive):
    clips=bytearray();frames=bytearray();quads=bytearray();names=[];indices={};report=[]
    def add_frame(items,one_one=False):
        first=len(quads)//QUAD.size
        for q in items:
            name=q.resource_name.replace('\\','/').lower()
            if name not in archive.entries:name=name.rsplit('.',1)[0]+'.dds'
            if name not in archive.entries:raise FileNotFoundError(name)
            if name not in indices:indices[name]=len(names);names.append(name)
            flags=int(q.billboard)|(int(q.additive)<<1)|(int(q.ignore_z)<<2)|(8 if one_one else 0)
            xyz=[round(v*16) for v in q.vertices]
            # Original scrolling UVs use WRAP. Remove a common whole-tile
            # offset without altering their span, atlas phase or geometry.
            du=math.floor(min(q.uv[0],q.uv[2]));dv=math.floor(min(q.uv[1],q.uv[3]))
            uv=[round((v-(du if i%2==0 else dv))*4096) for i,v in enumerate(q.uv)]
            if any(not -2147483648<=v<=2147483647 for v in xyz) or any(not -32768<=v<=32767 for v in uv):
                raise ValueError(f'field submission cannot be quantized: {name} xyz={xyz} uv={uv}')
            quads.extend(QUAD.pack(indices[name],flags,q.color,*xyz,*uv))
        frames.extend(struct.pack('<2I',first,len(items)))
    specifications=[('fog',0,0,240),('portal',1,0,1688),('save',2,0,189)]
    specifications += [('fire',3,i,48) for i in range(5)]
    for name,kind,variant,count in specifications:
        sampler=OriginalFieldSampler(runtime,install/'gbengine.dll',archive)
        obj=sampler.create_fire(variant) if name=='fire' else sampler.create_scene_effect(name)
        first=len(frames)//8;peak=0
        for tick in range(count):
            items=sampler.fire_frame(obj) if name=='fire' else sampler.scene_effect_frame(obj,name)
            peak=max(peak,len(items));add_frame(items,name=='fog')
        clips.extend(struct.pack('<4I',kind,variant,first,count))
        report.append(dict(kind=kind,variant=variant,frames=count,maximum_quads=peak))
        print(f'field {name}/{variant}: {count} frames, {peak} peak quads',flush=True)
    from pal3_original_schedule import OriginalGroupSchedule
    from pal3_effect_retail import decode_retail_member,read_retail_database,combo_tracks,CLASS_BY_CRC
    decoded=decode_retail_member(archive.read('cbdata/flexeff.data'),archive.lzo)
    database=read_retail_database(decoded)
    for group in (465,459,272,463,461,275,257,268):
        tracks=combo_tracks(database,0,root_group=group)
        known={(t.group_id,t.object_index):t for t in tracks}
        manager=OriginalGroupSchedule(runtime,install/'gbengine.dll',decoded,
            visual_factory=lambda rt,dll,db,ar:OriginalFieldSampler(rt,dll,ar,db))
        sampler=manager.visual;first=len(frames)//8;peak=0;count=0
        start_root,end_root=(3,5) if group==275 else (2,3)
        observed_roots=[]
        cycle_complete=False
        def capture(manager,row):
            nonlocal peak,count,cycle_complete
            roots=[r['created_tick'] for r in manager.groups if r['group_id']==group and r['origin']==(0.,0.,0.)]
            if len(roots)>=end_root:cycle_complete=True;return True
            wanted=len(roots)>=start_root
            sampler.capture_enabled=wanted
            observed_roots[:]=roots;items=[]
            for obj in manager.slot_objects:
                record=manager.by_object[obj];kind=record['class_name']
                if kind not in sampler.FUNCTIONS or kind=='audio':continue
                sampler.track=known[(record['group_id'],record['object_index'])];sampler.captured=[]
                sampler.cpu.call(manager.functions[kind][6],obj)
                items.extend(sampler.captured)
            if wanted:peak=max(peak,len(items));add_frame(items);count+=1
        manager.run_scene_clock(group,60.,capture)
        if not count or not cycle_complete:raise ValueError(f'incomplete original scene group clock {group}')
        clips.extend(struct.pack('<4I',4,group,first,count))
        report.append(dict(kind=4,variant=group,frames=count,maximum_quads=peak,
            original_scene_clock=True,root_starts=observed_roots))
        print(f'field group/{group}: {count} frames, {peak} peak quads',flush=True)
    metadata=bytearray();pixels=bytearray();alpha=bytearray();sources=[]
    for name in names:
        raw=archive.read(name);image=Image.open(io.BytesIO(raw)).convert('RGBA');w,h=image.size
        metadata.extend(struct.pack('<6I',w,h,len(pixels)//2,len(alpha),0,0))
        for r,g,b,a in image.getdata():pixels.extend(struct.pack('<H',((r>>3)<<11)|((g>>2)<<5)|(b>>3)));alpha.append(a)
        sources.append(dict(path=name,sha256=hashlib.sha256(raw).hexdigest(),width=w,height=h))
    digest=hashlib.sha256(runtime.read_bytes()+b''.join(bytes.fromhex(s['sha256']) for s in sources)).digest()
    # P3I is the presentation container; the one-pixel image supplies a valid
    # image binding while the extended sections own the field draw stream.
    sections=[SectionPayload(0x60001,struct.pack('<6I',1,1,2,1,1,3),1,24),
        SectionPayload(0x60002,b'\0\0',1,2),SectionPayload(0x60003,b'\0',1,1),
        SectionPayload(0x20015,bytes(clips),len(clips)//16,16),
        SectionPayload(0x20016,bytes(frames),len(frames)//8,8),
        SectionPayload(0x20017,bytes(quads),len(quads)//64,64),
        SectionPayload(0x20018,bytes(metadata),len(names),24),
        SectionPayload(0x20019,bytes(pixels),len(pixels)//2,2),
        SectionPayload(0x2001a,bytes(alpha),len(alpha),1)]
    blob=build_pack(b'P3I\0',sections,digest)
    return blob,dict(clips=report,sources=sources,logical_bytes=len(blob),fps=30,
        world_precision='1/16 world unit',uv_precision='1/4096',hardware_verified=False)

def split_clips(blob):
    """Keep loading and RAM proportional to the effects used in this scene."""
    pack=parse_pack(blob);frames=pack.section(0x20016).data;quads=pack.section(0x20017).data
    textures=pack.section(0x20018).data;pixels=pack.section(0x20019).data;alpha=pack.section(0x2001a).data
    result={}
    for kind,variant,first,count in struct.iter_unpack('<4I',pack.section(0x20015).data):
        selected=frames[first*8:(first+count)*8]
        start=struct.unpack_from('<I',selected)[0];last,n=struct.unpack_from('<2I',selected,len(selected)-8)
        draw=bytearray(quads[start*64:(last+n)*64]);used=sorted({struct.unpack_from('<H',draw,i)[0] for i in range(0,len(draw),64)})
        remap={old:new for new,old in enumerate(used)};metadata=bytearray();rgb=bytearray();coverage=bytearray()
        for i in range(0,len(draw),64):struct.pack_into('<H',draw,i,remap[struct.unpack_from('<H',draw,i)[0]])
        for old in used:
            w,h,p,a,flags,reserved=struct.unpack_from('<6I',textures,old*24)
            metadata.extend(struct.pack('<6I',w,h,len(rgb)//2,len(coverage),flags,reserved))
            rgb.extend(pixels[p*2:(p+w*h)*2]);coverage.extend(alpha[a:a+w*h])
        rebased=b''.join(struct.pack('<2I',offset-start,n) for offset,n in struct.iter_unpack('<2I',selected))
        sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags) for s in pack.sections if s.type in (0x60001,0x60002,0x60003)]
        sections += [SectionPayload(0x20015,struct.pack('<4I',kind,variant,0,count),1,16),
            SectionPayload(0x20016,rebased,count,8),SectionPayload(0x20017,bytes(draw),len(draw)//64,64),
            SectionPayload(0x20018,bytes(metadata),len(used),24),SectionPayload(0x20019,bytes(rgb),len(rgb)//2,2),
            SectionPayload(0x2001a,bytes(coverage),len(coverage),1)]
        result[(kind,variant)]=build_pack(b'P3I\0',sections,hashlib.sha256(blob[:64]+struct.pack('<2I',kind,variant)).digest())
    return result
