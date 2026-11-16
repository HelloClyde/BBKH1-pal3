"""Bake owned retail spell/skill draw submissions through the original CPU code."""
from pathlib import Path
import argparse,gc,hashlib,io,json,math,struct,sys,traceback,zlib
import lz4.block
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/legacy_assets')]
from PIL import Image
from pal3_formats import CpkArchive,LzoDecoder
from pal3_convert import locate_lzo
from pal3_effect_retail import decode_retail_member,read_retail_database,combo_tracks,CLASS_BY_CRC
from pal3_original_schedule import OriginalGroupSchedule
from pal3_field_bake import OriginalFieldSampler
from pal3_pack import parse_pack,build_pack,SectionPayload
from pal3_storage import encode_storage_blob
from build_retail_addon import image_pack
from build_story_textures import Resources
QUAD=struct.Struct('<HHI12i4h')

def bake_group(group,database,decoded,args,archive):
    tracks=combo_tracks(database,0,root_group=group)
    unexpected={CLASS_BY_CRC[t.effect.class_crc] for t in tracks}-set(OriginalFieldSampler.FUNCTIONS)-{'callback','camera','action','time','quake','model'}
    if unexpected:raise ValueError(f'unhandled visual classes {unexpected}')
    duration=max((t.offset_seconds+max((q.end_time for q in t.tasks),default=0) for t in tracks),default=0)
    manager=OriginalGroupSchedule(args.runtime,args.install/'gbengine.dll',decoded,instruction_limit=args.instruction_limit,
        visual_factory=lambda rt,dll,db,ar:OriginalFieldSampler(rt,dll,ar,db))
    sampler=manager.visual;lookup={(t.group_id,t.object_index,tuple(t.offset)):t for t in tracks}
    frames=bytearray();draw=bytearray();textures=[];indices={};peak=0;total=0
    def capture(m,row):
        nonlocal peak,total
        submitted=bytearray()
        for obj in m.slot_objects:
            r=m.by_object[obj];kind=r['class_name']
            if kind not in sampler.FUNCTIONS or kind=='audio':continue
            sampler.track=lookup[(r['group_id'],r['object_index'],tuple(r['origin']))]
            sampler.captured=[];sampler.cpu.call(m.functions[kind][6],obj)
            for q in sampler.captured:
                name=q.resource_name.replace('\\','/').lower()
                if name not in archive.entries:name=name.rsplit('.',1)[0]+'.dds'
                if name not in indices:indices[name]=len(textures);textures.append(name)
                xyz=[round(v*16) for v in q.vertices]
                du=math.floor(min(q.uv[0],q.uv[2]));dv=math.floor(min(q.uv[1],q.uv[3]))
                uv=[round((v-(du if i%2==0 else dv))*4096) for i,v in enumerate(q.uv)]
                if any(not -2147483648<=v<=2147483647 for v in xyz) or any(not -32768<=v<=32767 for v in uv):
                    raise ValueError('effect quantization overflow')
                flags=int(q.billboard)|(int(q.additive)<<1)|(int(q.ignore_z)<<2)|(8 if kind=='particle' else 0)
                submitted.extend(QUAD.pack(indices[name],flags,q.color,*xyz,*uv))
        count=len(submitted)//64;peak=max(peak,count);total+=count
        packed=lz4.block.compress(bytes(submitted),store_size=False,mode='high_compression',compression=9) if count else b''
        frames.extend(struct.pack('<4I',len(draw),len(packed),count,zlib.crc32(submitted)))
        draw.extend(packed)
    clock,records=manager.run_clock(0,duration,capture,root_group=group)
    metadata=bytearray();pixels=bytearray();alpha=bytearray();sources=[]
    for name in textures:
        raw=archive.read(name);im=Image.open(io.BytesIO(raw)).convert('RGBA');w,h=im.size
        metadata.extend(struct.pack('<6I',w,h,len(pixels)//2,len(alpha),0,0))
        for r,g,b,a in im.getdata():pixels.extend(struct.pack('<H',((r>>3)<<11)|((g>>2)<<5)|(b>>3)));alpha.append(a)
        sources.append(dict(path=name,sha256=hashlib.sha256(raw).hexdigest()))
    digest=hashlib.sha256(decoded+struct.pack('<I',group)).digest()
    stub=parse_pack(image_pack(Image.new('RGBA',(1,1)),digest))
    sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags) for s in stub.sections]
    sections += [SectionPayload(0x20015,struct.pack('<4I',6,group,0,len(clock)),1,16),
        SectionPayload(0x20020,bytes(frames),len(clock),16),SectionPayload(0x20021,bytes(draw),len(draw),1),
        SectionPayload(0x20018,bytes(metadata),len(textures),24),SectionPayload(0x20019,bytes(pixels),len(pixels)//2,2),
        SectionPayload(0x2001a,bytes(alpha),len(alpha),1)]
    checksum=0
    for data in (sections[-6].data,bytes(frames),bytes(metadata),bytes(pixels),bytes(alpha)):
        checksum=zlib.crc32(data,checksum)
    sections.append(SectionPayload(0x20022,struct.pack('<I',checksum),1,4))
    blob=build_pack(b'P3I\0',sections,digest)
    name=f'retail/effects/{group}.p3i';path=args.output/name;path.parent.mkdir(parents=True,exist_ok=True)
    stored=encode_storage_blob(blob);path.write_bytes(stored)
    return dict(group=group,path=name,frames=len(clock),peak_quads=peak,total_quads=total,
                decoded_bytes=len(blob),stored_bytes=len(stored),sources=sources,sha256=hashlib.sha256(stored).hexdigest())

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('install','runtime','base','output'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--group',type=int,nargs='*')
    p.add_argument('--instruction-limit',type=int,default=2_000_000)
    a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
    archive=CpkArchive(a.install/'basedata/basedata.cpk',LzoDecoder(locate_lzo(None)))
    decoded=decode_retail_member(archive.read('cbdata/flexeff.data'),archive.lzo);database=read_retail_database(decoded)
    pack=parse_pack(Resources(a.base).read('combat/PAL3.p3b'))
    rows=list(struct.iter_unpack('<I2H6B',pack.section(0x70008).data))
    groups=a.group or sorted({g for r in rows for g in r[1:3] if g not in (0,65535)})
    report=dict(complete=False,requested=groups,passed=[],failed=[])
    for group in groups:
        try:report['passed'].append(bake_group(group,database,decoded,a,archive))
        except Exception as e:report['failed'].append(dict(group=group,error=repr(e),traceback=traceback.format_exc()))
        gc.collect()
        (a.output.parent/'effect-report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf8')
        print(json.dumps(dict(group=group,passed=len(report['passed']),failed=len(report['failed']))),flush=True)
    report['complete']=True
    (a.output.parent/'effect-report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf8')
    print(json.dumps(dict(complete=True,passed=len(report['passed']),failed=len(report['failed']))),flush=True)
if __name__=='__main__':main()
