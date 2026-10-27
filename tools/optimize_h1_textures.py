"""Build an H1 texture profile; repair verified old UV origins before resizing."""
from pathlib import Path
import argparse,hashlib,json,shutil,struct,sys,time
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools/legacy_assets')]
import build_assets as b
from pal3_pack import parse_pack,build_pack,SectionPayload,SectionType as S
from pal3_storage import decode_storage_blob,encode_storage_blob
from PIL import Image
import numpy as np
from actor_uv import canonicalize


def resize_atlas(data,count,old,new):
    tiles=[]
    source=np.frombuffer(data,dtype='<u2').reshape((count,old,old))
    for tile in source:
        rgba=np.empty((old,old,4),dtype=np.uint8)
        rgba[:,:,0]=((tile>>11)<<3)|((tile>>11)>>2)
        rgba[:,:,1]=(((tile>>5)&63)<<2)|(((tile>>5)&63)>>4)
        rgba[:,:,2]=((tile&31)<<3)|((tile&31)>>2)
        rgba[:,:,3]=np.where(tile==0xf81f,0,255)
        resized=np.array(Image.fromarray(rgba).resize((new,new),Image.Resampling.LANCZOS))
        c=resized.astype(np.uint16)
        rgb=((c[:,:,0]>>3)<<11)|((c[:,:,1]>>2)<<5)|(c[:,:,2]>>3)
        rgb=np.where(rgb==0xf81f,0xf81e,rgb)
        rgb=np.where(c[:,:,3]<128,0xf81f,rgb).astype('<u2')
        tiles.append(rgb.tobytes())
    return b''.join(tiles)


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--source',type=Path,default=ROOT/'build/resources-menu/PAL3')
    ap.add_argument('--output',type=Path,required=True)
    ap.add_argument('--actor-size',type=int,choices=(64,128,256),default=128)
    ap.add_argument('--scene-size',type=int,choices=(64,128),default=128)
    ap.add_argument('--report',type=Path,required=True)
    ap.add_argument('--no-bundle',action='store_true')
    args=ap.parse_args();src=args.source.resolve();out=args.output.resolve();start=time.monotonic()
    if src==out or src in out.parents or not out.is_relative_to(ROOT):raise ValueError('Use a separate workspace output')
    for path in src.rglob('*'):
        if path.is_file() and path.name not in ('PAL3.PAK','PAL3.PAK.LST'):
            target=out/path.relative_to(src);target.parent.mkdir(parents=True,exist_ok=True)
            if not target.exists():shutil.copy2(path,target)
    manifest=(src/'manifest.p3m').read_bytes();records=[];raw_before=raw_after=0
    for path,(kind,*_) in b.decode_manifest_file_entries(manifest).items():
        if kind not in (1,2):continue
        input_raw=raw=decode_storage_blob((src/path).read_bytes())
        if kind==2:raw=canonicalize(raw)
        pack=parse_pack(raw)
        info_type,tex_type,tri_type=(S.ACTOR_INFO,S.ACTOR_TEXTURE,S.ACTOR_TRIANGLES) if kind==2 else (S.SCENE_INFO,S.SCENE_TEXTURES,S.SCENE_TRIANGLES)
        info_section=pack.section(info_type);info=list(struct.unpack('<6I' if kind==2 else '<6I2i',info_section.data))
        old=info[3] if kind==2 else info[4];new=min(old,args.actor_size if kind==2 else args.scene_size)
        if new==old and raw==input_raw:continue
        textures=pack.section(tex_type);triangles=pack.section(tri_type)
        texture=bytes(textures.data) if new==old else resize_atlas(textures.data,textures.count,old,new)
        tri=bytearray(triangles.data)
        for index in range(triangles.count):
            for corner in range(3):
                offset=index*triangles.stride+corner*(10 if kind==2 else 14)+(2 if kind==2 else 6)
                for uv in (offset,offset+4):
                    value=struct.unpack_from('<i',tri,uv)[0]
                    struct.pack_into('<i',tri,uv,value*new//old)
        if kind==2:info[3:5]=[new,new]
        else:info[4:6]=[new,new]
        changes={info_type:SectionPayload(info_type,struct.pack('<6I' if kind==2 else '<6I2i',*info),info_section.count,info_section.stride),
                 tex_type:SectionPayload(tex_type,texture,textures.count,new*new*2),
                 tri_type:SectionPayload(tri_type,bytes(tri),triangles.count,triangles.stride,triangles.flags)}
        data=build_pack(pack.magic,[changes.get(s.type,SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags)) for s in pack.sections],hashlib.sha256(raw+f'H1-texture-{new}'.encode()).digest(),flags=pack.flags)
        b.write_atomic(out/path,encode_storage_blob(data));manifest=b.replace_manifest_entry_metadata(manifest,path,data,expected_kind=kind)
        raw_before+=len(textures.data);raw_after+=len(texture)
        records.append(dict(path=path,old=old,new=new,texture_count=textures.count,sha256=hashlib.sha256(data).hexdigest(),base_sha256=hashlib.sha256(input_raw).hexdigest(),uv_repaired=raw!=input_raw))
        if len(records)%200==0:print(json.dumps(dict(changed=len(records),seconds=round(time.monotonic()-start,1))),flush=True)
    b.write_atomic(out/'manifest.p3m',manifest)
    if not args.no_bundle:
        import pack_asset_bundle as bundler
        policy=(ROOT/'build/reference-resources-20261023/PAL3.PAK').read_bytes()
        bundle,members=bundler.build_asset_bundle(out,storage_policy=policy)
        (out/'PAL3.PAK').write_bytes(bundle)
        (out/'PAL3.PAK.LST').write_text(''.join(f'{m.relative_path}\t{m.size}\t{m.sha256}\n' for m in sorted(members,key=lambda m:m.relative_path)),encoding='utf-8')
    result=dict(ok=True,source=str(src),output=str(out),actor_size=args.actor_size,scene_size=args.scene_size,
                base_manifest_sha256=hashlib.sha256((src/'manifest.p3m').read_bytes()).hexdigest(),manifest_sha256=hashlib.sha256(manifest).hexdigest(),
                changed=len(records),texture_bytes_before=raw_before,texture_bytes_after=raw_after,records=records,seconds=round(time.monotonic()-start,2))
    args.report.parent.mkdir(parents=True,exist_ok=True);args.report.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:v for k,v in result.items() if k!='records'}),flush=True)


if __name__=='__main__':main()
