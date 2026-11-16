"""Extract the owner's retail presentation data into a small sidecar bundle.

Existing main/LOD/movie/audio packs remain byte-identical. Generated pixels
and original text stay in the ignored output directory, never source Git.
"""
from pathlib import Path
import argparse,hashlib,io,json,os,re,struct,sys
from PIL import Image
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/legacy_assets')]
from pal3_formats import CpkArchive,LzoDecoder,read_pol,read_scn
from pal3_convert import locate_lzo
from pal3_pack import build_pack,SectionPayload,SectionType as S
from pal3_storage import encode_storage_blob
from pack_asset_bundle import build_asset_bundle
from build_assets import ManifestInput,upsert_manifest_entries

def image_pack(image,digest):
    image=image.convert('RGBA');w,h=image.size
    rgba=image.tobytes();pixels=bytearray(w*h*2);alpha=bytearray(w*h)
    for i in range(w*h):
        r,g,b,a=rgba[i*4:i*4+4]
        color=((r>>3)<<11)|((g>>2)<<5)|(b>>3)
        # Actor/POL preview renderer reserves this texel as alpha-test key.
        if a==0:color=0xf81f
        elif color==0xf81f:color=0xf81e
        struct.pack_into('<H',pixels,i*2,color);alpha[i]=a
    return build_pack(b'P3I\0',[
        SectionPayload(S.IMAGE_INFO,struct.pack('<6I',w,h,w*2,w,1,3),1,24),
        SectionPayload(S.IMAGE_PIXELS,bytes(pixels),w*h,2),
        SectionPayload(S.IMAGE_ALPHA,bytes(alpha),len(alpha),1)],digest)

class Builder:
    def __init__(self,install,out):
        self.install=install;self.out=out;self.members=out.parent/'addon-members'
        self.members.mkdir(parents=True,exist_ok=True)
        self.archive=CpkArchive(install/'basedata/basedata.cpk',LzoDecoder(locate_lzo(None)))
        self.entries=[];self.records=[]
    def read_image(self,path):
        raw=self.archive.read(path)
        return Image.open(io.BytesIO(raw)).convert('RGBA'),hashlib.sha256(raw).digest()
    def write(self,path,data,sources):
        file=self.members/path;file.parent.mkdir(parents=True,exist_ok=True)
        file.write_bytes(encode_storage_blob(data));self.entries.append(ManifestInput(6,path,data))
        self.records.append(dict(path=path,bytes=len(data),sha256=hashlib.sha256(data).hexdigest(),sources=sources))
    def sky(self):
        for ident in range(1,6):
            for face in ('rt','lf','up','dn','fr','bk'):
                source=f'effectscn/skybox/{ident:02d}/{ident:02d}_{face}.dds'
                im,digest=self.read_image(source)
                assert im.size==(256,256),(source,im.size)
                self.write(f'retail/sky/{ident}_{face}.p3i',image_pack(im,digest),[source])
    def fire(self):
        for ident,fmt in enumerate(('fire1/torch%02d','fire2/%02d','candle/%03d','fire4/%02d')):
            atlas=Image.new('RGBA',(256,256));sources=[];digest=hashlib.sha256()
            for i in range(16):
                name='effectscn/'+(fmt%(i+1))+'.dds';im,d=self.read_image(name)
                assert im.size==(64,64);atlas.paste(im,((i%4)*64,(i//4)*64));sources.append(name);digest.update(d)
            self.write(f'retail/field/fire{ident}.p3i',image_pack(atlas,digest.digest()),sources)
    def appraise(self):
        from extract_ui_models import encode_model
        from extract_title_resources import RetailLibrary
        lib=RetailLibrary(self.archive)
        def sprite(path,w,h):
            im=lib.read(path)
            # Retail bitmap controls use the lower-left occupied rectangle of
            # their power-of-two texture, rather than scaling its padding.
            return im.crop((0,max(0,im.height-h),w,im.height))
        def page(name,parts):
            image=Image.new('RGBA',(800,600),(0,0,0,255));used=[]
            for path,x,y,w,h in parts:
                im=sprite(path,w,h);image.alpha_composite(im,(x,y));used.append(path)
            image=image.resize((320,240),Image.Resampling.LANCZOS)
            digest=hashlib.sha256(b''.join(self.archive.read(p) for p in used if p in self.archive.entries)).digest()
            self.write('retail/mini/'+name+'.p3i',image_pack(image,digest),used)
        exhibit='subgame/appraise/exhibit/';doing='subgame/appraise/do/'
        common=[(exhibit+'exhibitremark.tga',165,34,468,104),(exhibit+'word_type.tga',32,10,128,128)]
        page('exhibit',common+[(exhibit+'exhibitbk.tga',86,138,626,468),(exhibit+'do0.tga',338,556,116,26)])
        page('appraise',common+[(doing+'doingbk.tga',90,136,624,462),(doing+'timebarbk.tga',16,0,772,92)])
        page('appraise_zoom',common+[(doing+'exhibitzoom.tga',90,136,626,467)])
        buttons=Image.new('RGBA',(64,64));parts=[(doing+'result0.tga',0,0,94,20),(doing+'result1.tga',0,8,94,20),
            (doing+'queue0.tga',0,16,40,46),(doing+'queue1.tga',16,16,40,46),
            (doing+'magnifier0.tga',32,16,45,50),(doing+'unmagnifier.tga',32,36,45,38),
            ('ui/gamemainui/muidialog/normal/yes0.tga',0,36,90,25)]
        for path,x,y,w,h in parts:
            buttons.alpha_composite(sprite(path,w,h).resize((round(w*.4),round(h*.4)),Image.Resampling.LANCZOS),(x,y))
        self.write('retail/mini/appraise_buttons.p3i',image_pack(buttons,hashlib.sha256(buttons.tobytes()).digest()),[p[0] for p in parts])
        ids=['d25','d21','d23','d10','d01','j01','j02','j03','j04','j05']
        for ident,model in enumerate(ids):
            path=f'{exhibit}data/{model}.pol';meshes=read_pol(self.archive.read(path))
            vertices=[];triangles=[];textures=[];known={};used=[path]
            for mesh in meshes:
                base=len(vertices);vertices.extend(v[:3] for v in mesh.vertices)
                for material in mesh.materials:
                    if not material.triangles:continue
                    name=material.texture_names[-1].replace('\\','/').split('/')[-1].lower()
                    texture=exhibit+'data/'+name
                    if texture not in known:
                        im,_=self.read_image(texture);known[texture]=len(textures)
                        textures.append(im.resize((128,128),Image.Resampling.LANCZOS));used.append(texture)
                    for face in material.triangles:
                        tri=[]
                        for i in face:tri.extend((base+i,round(mesh.vertices[i][3]*128*32),round(mesh.vertices[i][4]*128*32)))
                        triangles.append((*tri,known[texture]))
            digest=hashlib.sha256(b''.join(self.archive.read(p) for p in used)).digest()
            self.write(f'retail/mini/antique{ident}.p3i',encode_model([vertices],triangles,textures,0,digest),used)
        path=exhibit+'appraise.dft';raw=self.archive.read(path)
        text=raw.decode('gbk');names=re.findall(r';([^\r\n]+)',text);descriptions=re.findall(r'Diffent\d+\s+\$(.*?)&',text,re.S)
        assert len(names)==len(descriptions)==5
        strings=b''.join(s.encode('utf8')+b'\0' for s in names+descriptions)
        data=image_pack(Image.new('RGBA',(1,1)),hashlib.sha256(raw).digest())
        from pal3_pack import parse_pack
        p=parse_pack(data);sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags) for s in p.sections]
        sections.append(SectionPayload(S.STRINGS,strings,len(strings),1))
        self.write('retail/mini/appraise_text.p3i',build_pack(b'P3I\0',sections,hashlib.sha256(raw).digest()),[path])
    def scene_visuals(self):
        from dataclasses import replace
        from pal3_convert import build_world_map
        from build_assets import scene_map_directory
        from pack_scene import MAP_TRIANGLE,SCENE_SECTOR,OBJECT_ANIMATION,OBJECT_ANIMATION_VERTEX
        archives={};count=0
        def archive(name):
            key=name.lower()
            if key not in archives:archives[key]=CpkArchive(self.install/'scene'/f'{name.upper()}.cpk',self.archive.lzo)
            return archives[key]
        for file in sorted((self.install/'scene').glob('*.cpk')):
            a=archive(file.stem)
            for path in sorted(a.entries):
                if not path.endswith('.scn'):continue
                raw=a.read(path);scn=read_scn(raw)
                fields=[n for n in scn.nodes if n.name.startswith('+')]
                missing=[n for n in scn.nodes if n.node_type in (17,37) and n.name.lower().endswith('.cvd')]
                # Retail pickup names are item IDs, not filenames. E.g. the
                # dropped wooden sword names jt11; its real POL is nested in
                # item/jt11/. Keep the authored node ID and visibility state.
                items=[replace(n,name=f'{n.name.lower()}/{n.name.lower()}.pol')
                    for n in scn.nodes if n.node_type==16 and re.fullmatch(r'[A-Za-z0-9_]+',n.name)
                    and f'item/{n.name.lower()}/{n.name.lower()}.pol' in self.archive.entries]
                props=[replace(n,name='candle/candle.pol' if n.effect_model_type==2 else 'lamp/lamp.pol')
                    for n in fields if n.name=='+3' and n.effect_model_type in (2,4)]
                if not fields and not missing and not items:continue
                digest=hashlib.sha256(raw);triangles=[];textures=[];names=[];sectors=[];animations=[]
                map_a=archive(scn.cpk_name);base=scn.scene_base_name.lower()
                directory=scene_map_directory(map_a,base)
                for nodes,objdir in ((missing,'object'),(props,'effectscn'),(items,'item')):
                    if not nodes:continue
                    result=build_world_map(map_a,digest,nodes,self.archive,subscene=path[:-4],map_directory=directory,
                        map_name=base,animated_object_ids=[n.index for n in missing],include_base=False,
                        visible_cvd_types=(17,37),base_object_directory=objdir,strict_textures=True)
                    ts,tx,tn,ss,_,_,an=result;first=len(triangles);texture_base=len(names)
                    triangles.extend((v,t+texture_base,flags) for v,t,flags in ts);textures.extend(tx);names.extend(tn)
                    sectors.extend((lo,hi,start+first,n,obj,flags) for lo,hi,start,n,obj,flags in ss)
                    animations.extend(dict(x,first_triangle=x['first_triangle']+first) for x in an)
                if len(names)>255:raise ValueError('overlay texture index overflow')
                p=image_pack(Image.new('RGBA',(1,1)),digest.digest())
                from pal3_pack import parse_pack
                sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags) for s in parse_pack(p).sections]
                meta=b''.join(struct.pack('<HHI',n.index,int(n.name[1:],16),n.effect_model_type) for n in fields)
                sections.append(SectionPayload(0x20014,meta,len(fields),8))
                if triangles:
                    sections += [SectionPayload(S.SCENE_INFO,struct.pack('<6I2i',480,272,len(triangles),len(names),128,128,851,148),1,32),
                        SectionPayload(S.SCENE_TRIANGLES,b''.join(MAP_TRIANGLE.pack(*(c for v in vs for c in v),t,flags) for vs,t,flags in triangles),len(triangles),44),
                        SectionPayload(S.SCENE_TEXTURES,struct.pack('<'+'H'*len(textures),*textures),len(names),32768),
                        SectionPayload(S.SCENE_SECTORS,b''.join(SCENE_SECTOR.pack(*lo,*hi,start,n,obj,flags) for lo,hi,start,n,obj,flags in sectors),len(sectors),24)]
                    ani=bytearray();vertices=bytearray()
                    for item in animations:
                        frames=item['frames'];start=len(vertices)//6
                        ani.extend(OBJECT_ANIMATION.pack(item['object_id'],len(frames),item['duration_ticks'],0,item['first_triangle'],item['triangle_count'],start,len(frames)*item['triangle_count']*3))
                        for frame in frames:
                            for xyz in frame:vertices.extend(OBJECT_ANIMATION_VERTEX.pack(*xyz))
                    sections += [SectionPayload(S.SCENE_OBJECT_ANIMATIONS,bytes(ani),len(animations),24),
                        SectionPayload(S.SCENE_OBJECT_ANIMATION_VERTICES,bytes(vertices),len(vertices)//6,6)]
                name=f'retail/field/{file.stem.lower()}/{path[:-4].lower()}.p3i'
                self.write(name,build_pack(b'P3I\0',sections,digest.digest(),flags=1),[f'{file.name}:{path}'])
                count+=1
        print(json.dumps(dict(scene_visuals=count)),flush=True)
    def other_minis(self):
        from extract_title_resources import RetailLibrary
        lib=RetailLibrary(self.archive)
        def write(name,image,sources):
            self.write('retail/mini/'+name+'.p3i',image_pack(image,hashlib.sha256(image.tobytes()).digest()),sources)
        atlas=Image.new('RGBA',(104,65));sources=[]
        for name,xy,size in [('kill',(0,0),(52,52)),('kill_pa',(52,0),(52,52)),
            ('flyer_nor',(0,52),(13,13)),('flyer_gold',(13,52),(13,13)),('flyerdie',(26,52),(13,13))]:
            path='subgame/killflyer/'+name+'.tga';image,_=self.read_image(path)
            atlas.alpha_composite(image.resize(size,Image.Resampling.LANCZOS),xy);sources.append(path)
        write('killfly',atlas,sources)
        image=Image.new('RGBA',(220,125));sources=[]
        for index,part in enumerate((0,7,3,4,8,6,1,5,2)):
            path='ui/flex/note'+str(part)+'.tga';tile=lib.read(path);sources.append(path)
            x=(0,13,207)[index%3];y=(0,13,112)[index//3]
            w=(13,194,13)[index%3];h=(13,99,13)[index//3]
            image.alpha_composite(tile.resize((w,h),Image.Resampling.LANCZOS),(x,y))
        write('note',image,sources)
        path='subgame/encampment/';atlas=Image.new('RGBA',(256,320));sources=[]
        def paste(name,xy,original_size,size):
            file=path+name+'.tga';image=lib.read(file);w,h=original_size
            image=image.crop((0,max(0,image.height-h),w,image.height)).resize(size,Image.Resampling.LANCZOS)
            atlas.alpha_composite(image,xy);sources.append(file)
        paste('turntable',(0,0),(418,418),(167,167))
        paste('pointer',(170,0),(48,192),(19,77))
        for i in range(5):paste('head'+str(i),(i*31,170),(78,78),(31,31))
        paste('remark',(0,205),(550,256),(220,102))
        data=image_pack(atlas,hashlib.sha256(atlas.tobytes()).digest())
        from pal3_pack import parse_pack
        remark=self.archive.read(path+'encamp.rmk').decode('gbk')
        text=re.search(r'EncampRemark\s*\$(.*?)&',remark,re.S).group(1).encode('utf8')+b'\0'
        sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags) for s in parse_pack(data).sections]
        sections.append(SectionPayload(S.STRINGS,text,len(text),1))
        self.write('retail/mini/encamp_ui.p3i',build_pack(b'P3I\0',sections,hashlib.sha256(atlas.tobytes()+text).digest()),sources+[path+'encamp.rmk'])
        image,_=self.read_image(path+'encamp_scene/0.jpg')
        write('encamp_background',image.resize((320,240),Image.Resampling.LANCZOS),[path+'encamp_scene/0.jpg'])
    def field_effects(self,runtime):
        from build_field_effects import bake_common,split_clips
        blob,report=bake_common(self.install,runtime,self.archive)
        for (kind,variant),data in split_clips(blob).items():
            self.write(f'retail/field/effect_{kind}_{variant}.p3i',data,[s['path'] for s in report['sources']])
        (self.out.parent/'field-effects.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
    def encamp_scene(self):
        import math
        from types import SimpleNamespace
        import pal3_convert as conv
        from pal3_pack import parse_pack
        from pack_scene import MAP_TRIANGLE,SCENE_SECTOR,OBJECT_ANIMATION,OBJECT_ANIMATION_VERTEX
        digest=hashlib.sha256();directory='subgame/encampment/encamp_scene'
        triangles,pixels,names,sectors,_,_,animations=conv.build_world_map(self.archive,digest,
            map_directory=directory,map_name='encamp_scene',strict_textures=True)
        sources=[directory+'/encamp_scene.pol']
        def merge(result):
            ts,tx,tn,ss,_,_,an=result;first=len(triangles);base=len(names)
            triangles.extend((v,t+base,fl) for v,t,fl in ts);pixels.extend(tx);names.extend(tn)
            sectors.extend((lo,hi,start+first,n,obj,flags) for lo,hi,start,n,obj,flags in ss)
            animations.extend(dict(x,first_triangle=x['first_triangle']+first) for x in an)
        for i in range(4):
            name='wz'+str(i+7).zfill(2);directory='subgame/encampment/encampflag/'+name
            node=SimpleNamespace(index=10+i,name=name+'.pol',position=(0,0,0),rotation_degrees=0,node_type=16)
            merge(conv.build_world_map(self.archive,digest,[node],self.archive,map_directory=directory,
                map_name=name,include_base=False,base_object_directory=directory,strict_textures=True))
            sources.append(directory+'/'+name+'.pol')
        # Exact retail role/action/placement from EncampMgr.Init (0x52b3b0).
        roles=[('101',(106,0,-204),256),('104',(4,0,-167),170),('105',(-89,0,-196),116),
            ('107',(-86,0,-276),80),('102',(89,0,-270),288)]
        previous_size=conv.ROLE_TEXTURE_SIZE
        try:
            conv.ROLE_TEXTURE_SIZE=128
            for obj,(role,position,yaw) in enumerate(roles):
                path=f'role/{role}/c09.mv3';frames,tris,tx,duration=conv.build_role_from_path(self.archive,digest,path)
                sources.append(path);first=len(triangles);base=len(names);pixels.extend(v for t in tx for v in t)
                names.extend(f'encamp_{role}_{i}' for i in range(len(tx)))
                sine,cosine=math.sin(math.radians(yaw)),math.cos(math.radians(yaw))
                transformed=[]
                for frame in frames:
                    world=[(round(x*cosine+z*sine+position[0]),y+position[1],round(-x*sine+z*cosine+position[2])) for x,y,z in frame]
                    transformed.append(tuple(world[v[0]] for tri in tris for v in tri))
                for tri in tris:
                    vertices=[(*transformed[0][(len(triangles)-first)*3+i],v[1],v[2]) for i,v in enumerate(tri)]
                    triangles.append((vertices,base+tri[0][3],1))
                all_points=[v for frame in transformed for v in frame]
                lo=tuple(min(v[i] for v in all_points) for i in range(3));hi=tuple(max(v[i] for v in all_points) for i in range(3))
                sectors.append((lo,hi,first,len(tris),obj,0))
                animations.append(dict(object_id=obj,duration_ticks=duration,first_triangle=first,triangle_count=len(tris),frames=transformed))
        finally:conv.ROLE_TEXTURE_SIZE=previous_size
        data=image_pack(Image.new('RGBA',(1,1)),digest.digest())
        sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags) for s in parse_pack(data).sections]
        # CGameCamera.Create (0x47c640) sets a 50-degree vertical FOV. This
        # camera is distinct from the main scene camera's narrower lens.
        sections += [SectionPayload(S.SCENE_INFO,struct.pack('<6I2i',480,272,len(triangles),len(names),128,128,292,136),1,32),
            SectionPayload(S.SCENE_TRIANGLES,b''.join(MAP_TRIANGLE.pack(*(c for v in vs for c in v),t,flags) for vs,t,flags in triangles),len(triangles),44),
            SectionPayload(S.SCENE_TEXTURES,struct.pack('<'+'H'*len(pixels),*pixels),len(names),32768),
            SectionPayload(S.SCENE_SECTORS,b''.join(SCENE_SECTOR.pack(*lo,*hi,start,n,obj,flags) for lo,hi,start,n,obj,flags in sectors),len(sectors),24)]
        ani=bytearray();vertices=bytearray()
        for item in animations:
            frames=item['frames'];start=len(vertices)//6
            ani.extend(OBJECT_ANIMATION.pack(item['object_id'],len(frames),item['duration_ticks'],0,item['first_triangle'],item['triangle_count'],start,len(frames)*item['triangle_count']*3))
            for frame in frames:
                for xyz in frame:vertices.extend(OBJECT_ANIMATION_VERTEX.pack(*xyz))
        sections += [SectionPayload(S.SCENE_OBJECT_ANIMATIONS,bytes(ani),len(animations),24),
            SectionPayload(S.SCENE_OBJECT_ANIMATION_VERTICES,bytes(vertices),len(vertices)//6,6)]
        self.write('retail/mini/encamp_scene.p3i',build_pack(b'P3I\0',sections,digest.digest(),flags=1),sources)
    def finish(self,base):
        self.out.mkdir(parents=True,exist_ok=True)
        expected={e.relative_path.lower() for e in self.entries}
        member_root=self.members.resolve()
        for file in self.members.rglob('*'):
            if file.is_file() and file.relative_to(self.members).as_posix().lower() not in expected:
                resolved=file.resolve()
                if not resolved.is_relative_to(member_root):raise ValueError('stale member escapes output')
                resolved.unlink()
        for p in base.rglob('*'):
            if not p.is_file() or p.name=='manifest.p3m':continue
            q=self.out/p.relative_to(base);q.parent.mkdir(parents=True,exist_ok=True)
            if not q.exists():os.link(p,q)
        manifest=upsert_manifest_entries((base/'manifest.p3m').read_bytes(),self.entries)
        (self.out/'manifest.p3m').write_bytes(manifest)
        bundle,members=build_asset_bundle(self.members)
        (self.out/'PAL3VIS.PAK').write_bytes(bundle)
        report=dict(records=self.records,members=len(members),bytes=len(bundle),
                    bundle_sha256=hashlib.sha256(bundle).hexdigest(),manifest_sha256=hashlib.sha256(manifest).hexdigest())
        (self.out.parent/'addon.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
        print(json.dumps({k:v for k,v in report.items() if k!='records'},ensure_ascii=False),flush=True)

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--install',type=Path,required=True)
    p.add_argument('--base',type=Path,required=True);p.add_argument('--output',type=Path,required=True)
    p.add_argument('--runtime',type=Path,required=True);a=p.parse_args()
    assert a.output.resolve()!=a.base.resolve()
    b=Builder(a.install,a.output);b.sky();b.appraise();b.other_minis();b.encamp_scene();b.scene_visuals();b.field_effects(a.runtime);b.finish(a.base)
if __name__=='__main__':main()
