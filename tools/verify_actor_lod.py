"""Audit optional actor LOD packs against the original v2 manifest and timings."""
import argparse,hashlib,json,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools/legacy_assets'),str(ROOT/'tools')]
from pal3_pack import parse_pack,SectionType as S
from pal3_storage import decode_storage_blob
from pack_asset_bundle import parse_asset_bundle,bundle_path_hash
from build_actor_lod import LOD_META,LOD_SECTION,TRI
import build_assets as assets

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--source',type=Path,default=ROOT/'build/resources-movie480/PAL3')
    ap.add_argument('--lod',type=Path,default=ROOT/'build/resources-actor-lod/PAL3')
    args=ap.parse_args();src=args.source;lod=args.lod
    entries=assets.decode_manifest_file_entries((src/'manifest.p3m').read_bytes())
    bundle=(lod/'PAL3LOD.PAK').read_bytes();index={h:(off,n) for h,off,n in parse_asset_bundle(bundle)}
    reports=[];timings=0
    for level in (1,2):
        vertices=[0,0];triangles=[0,0];raw_bytes=[0,0];textures=[0,0];count=0
        for path,(kind,size,digest) in entries.items():
            if kind!=2:continue
            relative=f'lod{level}/{path}';raw=decode_storage_blob((src/path).read_bytes())
            assert len(raw)==size and hashlib.sha256(raw).digest()==digest,path
            base=parse_pack(raw);candidate=parse_pack(decode_storage_blob((lod/relative).read_bytes()))
            info=struct.unpack('<6I',base.section(S.ACTOR_INFO).data)
            reduced=struct.unpack('<6I',candidate.section(S.ACTOR_INFO).data)
            meta=LOD_META.unpack(candidate.section(LOD_SECTION).data)
            assert meta[:9]==(1,level,size,info[1],info[0],info[2],*info[3:]),relative
            assert meta[-1]==digest and candidate.source_sha256==base.source_sha256,relative
            assert reduced[0]==info[0] and 0<reduced[1]<=info[1] and 0<reduced[2]<=info[2],relative
            assert reduced[3]==reduced[4]==min(info[3],64 if level==1 else 32) and reduced[5]==info[5],relative
            for tri in TRI.iter_unpack(candidate.section(S.ACTOR_TRIANGLES).data):
                assert max(tri[0],tri[3],tri[6])<reduced[1] and tri[9]<reduced[5],relative
            frames=list(struct.iter_unpack('<3h',base.section(S.ACTOR_FRAMES).data))
            bounds=tuple(min(v[k] for v in frames) for k in range(3))+tuple(max(v[k] for v in frames) for k in range(3))
            assert meta[10:16]==bounds,relative
            for typ in (S.ACTOR_TIMING,):
                a=[bytes(s.data) for s in base.sections if s.type==typ]
                b=[bytes(s.data) for s in candidate.sections if s.type==typ]
                assert a==b,relative
                timings+=bool(a)
            off,n=index[bundle_path_hash(relative)]
            assert bundle[off:off+n]==(lod/relative).read_bytes(),relative
            for j,pack in enumerate((base,candidate)):
                data=info if j==0 else reduced
                vertices[j]+=data[1];triangles[j]+=data[2];raw_bytes[j]+=sum(len(s.data) for s in pack.sections)
                textures[j]+=len(pack.section(S.ACTOR_TEXTURE).data)
            count+=1
        reports.append(dict(level=level,clips=count,vertices=vertices,triangles=triangles,section_bytes=raw_bytes,texture_bytes=textures))
    report=dict(ok=True,bundle_sha256=hashlib.sha256(bundle).hexdigest(),bundle_bytes=len(bundle),
        original_manifest_sha256=hashlib.sha256((src/'manifest.p3m').read_bytes()).hexdigest(),timing_sections_equal=timings,levels=reports)
    (lod.parent/'verification.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))

if __name__=='__main__':main()
