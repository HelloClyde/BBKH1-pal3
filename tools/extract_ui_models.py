"""Extract retail POL/idle meshes and the original CVD book clips for live UI rendering."""
from pathlib import Path
import argparse,hashlib,io,json,math,shutil,struct,sys
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/legacy_assets')]
from extract_title_resources import b,pack_image
from extract_title_resources import RetailLibrary,fit
from pal3_formats import read_pol,read_cvd
from pal3_gdb import read_combat_database
from pal3_pack import parse_pack,build_pack,SectionPayload,SectionType as S
from pal3_storage import decode_storage_blob,encode_storage_blob
import pal3_convert as conv
from PIL import Image
import numpy as np
from actor_uv import canonicalize


def rgba565(raw,size,count):
    rgb=np.frombuffer(raw,dtype='<u2').reshape((count*size,size))
    p=np.empty((count*size,size,4),dtype=np.uint8)
    p[:,:,0]=((rgb>>11)<<3)|((rgb>>11)>>2)
    p[:,:,1]=(((rgb>>5)&63)<<2)|(((rgb>>5)&63)>>4)
    p[:,:,2]=((rgb&31)<<3)|((rgb&31)>>2)
    p[:,:,3]=np.where(rgb==0xf81f,0,255)
    return Image.fromarray(p)


def encode_model(frames,triangles,textures,duration,digest,book=False):
    points=np.array(frames,dtype=np.float64)
    if book:
        # One camera and origin for all three original book clips.
        points-=[-55.24,-0.06,0]
        points*=2048/218.6
    else:
        center=(points.max(axis=(0,1))+points.min(axis=(0,1)))/2
        points-=center
        radius=float(np.linalg.norm(points,axis=2).max())
        points*=1000/max(radius,.001)
    vertices=np.clip(np.rint(points),-32767,32767).astype('<i2')
    size=textures[0].width;atlas=Image.new('RGBA',(size,size*len(textures)),(255,0,255,0))
    for index,texture in enumerate(textures):
        p=np.array(texture.resize((size,size),Image.Resampling.LANCZOS).convert('RGBA'))
        # Preserve the renderer's RGB565 alpha-test convention.
        p[p[:,:,3]<128]=(255,0,255,0)
        opaque=(p[:,:,3]>=128)&(p[:,:,0]>=248)&(p[:,:,1]<4)&(p[:,:,2]>=248)
        p[opaque,2]=240
        atlas.paste(Image.fromarray(p),(0,index*size))
    packed=parse_pack(pack_image(atlas,digest))
    sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags) for s in packed.sections]
    sections += [SectionPayload(S.ACTOR_INFO,struct.pack('<6I',len(frames),len(frames[0]),len(triangles),size,size,len(textures)),1,24),
                 SectionPayload(S.ACTOR_FRAMES,vertices.tobytes(),vertices.shape[0]*vertices.shape[1],6),
                 SectionPayload(S.ACTOR_TRIANGLES,b''.join(struct.pack('<HiiHiiHiiH',*tri) for tri in triangles),len(triangles),32),
                 SectionPayload(S.ACTOR_TIMING,struct.pack('<2I',duration,1 if book else 0),1,8)]
    return build_pack(b'P3I\0',sections,digest,flags=1)


def pol_model(archive,item):
    model=item.model_id.lower();icon=item.icon_id.lower()
    path=next(p for p in (f'item/{model}/{model}.pol',f'weapon/{model}/{model}.pol') if p in archive.entries)
    meshes=read_pol(archive.read(path));vertices=[];triangles=[];textures=[];used=[path];known={}
    for mesh in meshes:
        base=len(vertices);vertices.extend(v[:3] for v in mesh.vertices)
        for material in mesh.materials:
            if not material.triangles:continue
            name=material.texture_names[-1].replace('\\','/').split('/')[-1].lower()
            variant=f'{path.rsplit("/",1)[0]}/{model}{icon}.dds'
            texture=variant if variant in archive.entries else path.rsplit('/',1)[0]+'/'+name
            if texture not in archive.entries:texture=str(Path(texture).with_suffix('.dds')).replace('\\','/')
            if texture not in known:
                known[texture]=len(textures);textures.append(Image.open(io.BytesIO(archive.read(texture))).convert('RGBA').resize((128,128),Image.Resampling.LANCZOS));used.append(texture)
            for face in material.triangles:
                tri=[]
                for i in face:tri.extend((base+i,round(mesh.vertices[i][3]*128*32),round(mesh.vertices[i][4]*128*32)))
                triangles.append((*tri,known[texture]))
    return [vertices],triangles,textures,used


def book_model(archive,name):
    path=f'ui/gamemainui/justicebook/cvd/{name}.cvd';cvd=read_cvd(archive.read(path))
    nodes=[]
    def visit(n,chain):
        if n.mesh:nodes.append((n,chain+[n]))
        for c in n.children:visit(c,chain+[n])
    for n in cvd.models:visit(n,[])
    times=[i*cvd.duration/50 for i in range(51)];frames=[];triangles=[];textures=[];known={};used=[path]
    for t in times:
        vertices=[]
        for n,chain in nodes:
            base=len(vertices)
            for i in range(len(n.mesh.frames[0])):
                v=conv._sample_cvd_mesh_vertex(n.mesh,i,t);position=v[:3]
                for node in reversed(chain):position=conv._apply_cvd_node_transform_at(position,node,t)
                vertices.append(position)
            if t==0:
                for m in n.mesh.materials:
                    if not m.triangles:continue
                    texture='ui/gamemainui/justicebook/cvd/'+m.texture_name.lower()
                    if texture not in known:
                        known[texture]=len(textures);textures.append(Image.open(io.BytesIO(archive.read(texture))).convert('RGBA').resize((256,256),Image.Resampling.LANCZOS));used.append(texture)
                    for face in m.triangles:
                        tri=[]
                        for i in face:
                            v=n.mesh.frames[0][i];tri.extend((base+i,round(v[3]*256*32),round(-v[4]*256*32)))
                        triangles.append((*tri,known[texture]))
        frames.append(vertices)
    return frames,triangles,textures,round(cvd.duration*1000),used


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--install',type=Path,required=True)
    ap.add_argument('--source',type=Path,default=ROOT/'build/resources-texture128/PAL3')
    ap.add_argument('--output',type=Path,default=ROOT/'build/resources-ui3d/PAL3')
    ap.add_argument('--report',type=Path,default=ROOT/'build/reports/ui3d-extraction.json')
    args=ap.parse_args();src=args.source.resolve();out=args.output.resolve()
    if src==out or src in out.parents or not out.is_relative_to(ROOT):raise ValueError('Use a separate workspace output')
    for p in src.rglob('*'):
        if p.is_file() and p.name not in ('PAL3.PAK','PAL3.PAK.LST'):
            dest=out/p.relative_to(src);dest.parent.mkdir(parents=True,exist_ok=True)
            if not dest.exists():shutil.copy2(p,dest)
    archive=b.CpkArchive(args.install/'basedata/basedata.cpk',b.LzoDecoder(b.locate_lzo(None)))
    database=read_combat_database(archive.read('cbdata/pal3_softstar.gdb'));records=[];entries=[]
    def write(path,data,used,**extra):
        b.write_atomic(out/path,encode_storage_blob(data));entries.append(b.ManifestInput(6,path,data))
        records.append(dict(path=path,sha256=hashlib.sha256(data).hexdigest(),sources=used,**extra))
    for i,item in enumerate(sorted(database.items.values(),key=lambda v:v.item_id)):
        frames,triangles,textures,used=pol_model(archive,item)
        digest=hashlib.sha256(b''.join(archive.read(p) for p in used)).digest()
        write(f'ui/models/i_{item.item_id}.p3i',encode_model(frames,triangles,textures,0,digest),used,vertices=len(frames[0]),triangles=len(triangles),frames=1,texture_size=128)
        if i%100==0:print(json.dumps(dict(items=i+1)),flush=True)
    paths={}
    for ident,action,path,*_ in b.decode_manifest_actor_entries((src/'manifest.p3m').read_bytes()):paths.setdefault(ident,[]).append((action,path))
    for actor in sorted(database.actors.values(),key=lambda a:a.actor_id):
        try:ident=actor.actor_id if actor.actor_type==0 else b.actor_runtime_id(actor.model_id)
        except ValueError:continue
        choices=paths.get(ident,[])
        if not choices:continue
        choices.sort(key=lambda p:(p[0] not in ('J01','Z1','Z01'),p[0]));_,path=choices[0]
        raw=canonicalize(decode_storage_blob((src/path).read_bytes()));pack=parse_pack(raw);info=struct.unpack('<6I',pack.section(S.ACTOR_INFO).data)
        frames=np.frombuffer(pack.section(S.ACTOR_FRAMES).data,dtype='<i2').reshape((info[0],info[1],3)).tolist()
        triangles=[]
        for i in range(info[2]):
            tri=list(struct.unpack_from('<HiiHiiHiiH',pack.section(S.ACTOR_TRIANGLES).data,i*32))
            for j in (1,2,4,5,7,8):tri[j]=tri[j]*128//info[3]
            triangles.append(tri)
        atlas=rgba565(pack.section(S.ACTOR_TEXTURE).data,info[3],info[5]);textures=[atlas.crop((0,i*info[3],info[3],(i+1)*info[3])).resize((128,128),Image.Resampling.LANCZOS) for i in range(info[5])]
        extra_inputs={}
        if not atlas.getchannel('A').getbbox():
            # Some original MV3 materials carry RGB data with an all-zero
            # alpha plane. The UI mesh viewer draws those RGB materials.
            role=actor.model_id.lower();original=f'role/{role}/{role}.tga'
            if original in archive.entries:
                texture=Image.open(io.BytesIO(archive.read(original))).convert('RGB').convert('RGBA')
                textures=[texture.resize((128,128),Image.Resampling.LANCZOS)]
                extra_inputs[original]=hashlib.sha256(archive.read(original)).hexdigest()
        timing=next((s for s in pack.sections if s.type==S.ACTOR_TIMING),None)
        duration=struct.unpack_from('<I',timing.data)[0]*33 if timing else info[0]*66
        data=encode_model(frames,triangles,textures,duration,hashlib.sha256(raw).digest())
        write(f'ui/models/m_{actor.actor_id}.p3i',data,[path,*extra_inputs],frames=info[0],vertices=info[1],triangles=info[2],duration_ms=duration,texture_size=128,additional_original_inputs=extra_inputs)
    for name in ('pgup','pgdw','close'):
        frames,triangles,textures,duration,used=book_model(archive,name)
        digest=hashlib.sha256(b''.join(archive.read(p) for p in used)).digest()
        write(f'ui/models/book_{name}.p3i',encode_model(frames,triangles,textures,duration,digest,True),used,frames=len(frames),vertices=len(frames[0]),triangles=len(triangles),duration_ms=duration,texture_size=256)
    lib=RetailLibrary(archive);controls=Image.new('RGBA',(144,24))
    for i,name in enumerate(('pgup0','pgup1','pgup2','pgdw0','pgdw1','pgdw2')):
        controls.paste(fit(lib.read('ui/gamemainui/justicebook/'+name+'.tga'),(24,24)),(i*24,0))
    write('ui/models/book_controls.p3i',pack_image(controls,hashlib.sha256(lib.tli).digest()),list(lib.used))
    descriptions=['/* Original GDB descriptions, including every bestiary actor. */','static const pal3_ui_skill_t ui_monster_texts[] = {']
    descriptions += ['    {'+str(a.actor_id)+'u, '+json.dumps(a.description.replace('$','\n'),ensure_ascii=False)+'},' for a in sorted(database.actors.values(),key=lambda a:a.actor_id)]
    descriptions += ['};','']
    (ROOT/'include/pal3_ui_monsters.inc').write_text('\n'.join(descriptions),encoding='utf-8')
    # The live book replaces the old flat, precomposed book background.
    raw=decode_storage_blob((src/'ui/game/page_justicebook.p3i').read_bytes());p=parse_pack(raw)
    pixels=np.frombuffer(p.section(S.IMAGE_PIXELS).data,dtype='<u2').reshape((272,480))
    image=Image.new('RGBA',(480,272))
    # Reuse the exact source bottom bar; the rest is transparent.
    for y in range(246,272):
        for x in range(480):
            rgb=int(pixels[y,x]);alpha=p.section(S.IMAGE_ALPHA).data[y*480+x]
            image.putpixel((x,y),(((rgb>>11)*255//31),((rgb>>5&63)*255//63),((rgb&31)*255//31),alpha))
    write('ui/game/page_justicebook.p3i',pack_image(image,hashlib.sha256(raw).digest()),['ui/game/page_justicebook.p3i'],replacement=True)
    manifest=b.upsert_manifest_entries((src/'manifest.p3m').read_bytes(),entries);b.write_atomic(out/'manifest.p3m',manifest)
    report=dict(ok=True,source=str(src),output=str(out),base_manifest_sha256=hashlib.sha256((src/'manifest.p3m').read_bytes()).hexdigest(),manifest_sha256=hashlib.sha256(manifest).hexdigest(),book_uv_origin='TGA V reversed from source CVD coordinates',records=records)
    args.report.parent.mkdir(parents=True,exist_ok=True);args.report.write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(dict(ok=True,models=len(records)-1,manifest_sha256=report['manifest_sha256'])),flush=True)


if __name__=='__main__':main()
