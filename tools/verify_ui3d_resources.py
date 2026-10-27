"""Bind reduced textures and live retail UI models to the previously verified menu release."""
from pathlib import Path
import argparse,hashlib,json,mmap,struct,sys
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools/legacy_assets')]
import build_assets as b
from pal3_pack import parse_pack,SectionType as S
from pal3_storage import decode_storage_blob
from pack_asset_bundle import parse_asset_bundle,bundle_path_hash


def sha(path):
    with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--resources',type=Path,default=ROOT/'build/resources-ui3d/PAL3')
    ap.add_argument('--profile',type=Path,default=ROOT/'build/reports/texture-profile128.json')
    ap.add_argument('--extraction',type=Path,default=ROOT/'build/reports/ui3d-extraction.json')
    ap.add_argument('--output',type=Path,default=ROOT/'build/reports/ui3d-resource-verification.json')
    args=ap.parse_args();profile=json.loads(args.profile.read_text(encoding='utf-8'))
    extraction=json.loads(args.extraction.read_text(encoding='utf-8'))
    previous_path=ROOT/'build/reports/game-menu-resource-verification.json'
    previous=json.loads(previous_path.read_text(encoding='utf-8'))
    base=Path(profile['source']);reduced=Path(profile['output']);out=args.resources
    assert profile['ok'] and extraction['ok'] and previous['ok']
    assert sha(base/'manifest.p3m')==profile['base_manifest_sha256']==previous['manifest_sha256']
    assert sha(base/'PAL3.PAK')==previous['bundle_sha256']
    assert sha(reduced/'manifest.p3m')==profile['manifest_sha256']==extraction['base_manifest_sha256']
    assert sha(out/'manifest.p3m')==extraction['manifest_sha256']
    base_manifest=(base/'manifest.p3m').read_bytes();reduced_manifest=(reduced/'manifest.p3m').read_bytes()
    old=b.decode_manifest_file_entries(base_manifest);middle=b.decode_manifest_file_entries(reduced_manifest)
    current=b.decode_manifest_file_entries((out/'manifest.p3m').read_bytes())
    assert b.decode_manifest_actor_entries(reduced_manifest)==b.decode_manifest_actor_entries((out/'manifest.p3m').read_bytes())
    assert old.keys()==middle.keys()
    assert b.decode_manifest_actor_entries(base_manifest)==b.decode_manifest_actor_entries(reduced_manifest)
    changed={r['path']:r for r in profile['records']}
    assert len(changed)==profile['changed']==1549
    for path,record in changed.items():
        before=decode_storage_blob((base/path).read_bytes());after=decode_storage_blob((reduced/path).read_bytes())
        assert hashlib.sha256(before).hexdigest()==record['base_sha256']
        assert hashlib.sha256(after).hexdigest()==record['sha256']
        p,q=parse_pack(before),parse_pack(after)
        for section in p.sections:
            if section.type not in (S.ACTOR_INFO,S.ACTOR_TEXTURE,S.ACTOR_TRIANGLES):
                assert bytes(section.data)==bytes(q.section(section.type).data),path
        first=list(struct.unpack('<6I',p.section(S.ACTOR_INFO).data));second=list(struct.unpack('<6I',q.section(S.ACTOR_INFO).data))
        size=second[3];assert first[3:5]==[256,256] and second[3:5]==[128,128]
        assert first[:3]+first[5:]==second[:3]+second[5:]
        assert q.section(S.ACTOR_TEXTURE).size==first[5]*size*size*2
        for t in range(first[2]):
            a=struct.unpack_from('<HiiHiiHiiH',p.section(S.ACTOR_TRIANGLES).data,t*32)
            c=struct.unpack_from('<HiiHiiHiiH',q.section(S.ACTOR_TRIANGLES).data,t*32)
            assert [a[i] for i in (0,3,6,9)]==[c[i] for i in (0,3,6,9)]
            assert all(c[i]==a[i]*128//256 for i in (1,2,4,5,7,8)),path
        assert middle[path]==(2,len(after),hashlib.sha256(after).digest())
    for path,entry in old.items():
        if path not in changed:assert middle[path]==entry,path
    records={r['path']:r for r in extraction['records']}
    replacements={p for p,r in records.items() if r.get('replacement')}
    assert replacements=={'ui/game/page_justicebook.p3i'}
    assert set(current)-set(middle)==set(records)-replacements
    assert all(current[p]==v for p,v in middle.items() if p not in replacements)
    preserved=0
    with (reduced/'PAL3.PAK').open('rb') as bf,(out/'PAL3.PAK').open('rb') as of:
        with mmap.mmap(bf.fileno(),0,access=mmap.ACCESS_READ) as bm,mmap.mmap(of.fileno(),0,access=mmap.ACCESS_READ) as om:
            target={key:(offset,length) for key,offset,length in parse_asset_bundle(om)}
            for key,offset,length in parse_asset_bundle(bm):
                if key in {bundle_path_hash(p) for p in replacements}:continue
                off,size=target[key];assert size==length and bm[offset:offset+length]==om[off:off+size]
                preserved+=1
            models=0
            for path,record in records.items():
                off,size=target[bundle_path_hash(path)];data=decode_storage_blob(bytes(om[off:off+size]));digest=hashlib.sha256(data).digest()
                assert digest.hex()==record['sha256'] and current[path]==(6,len(data),digest),path
                p=parse_pack(data);info=struct.unpack('<6I',p.section(S.IMAGE_INFO).data)
                assert info[5]==3
                if '/models/' in path and not path.endswith('book_controls.p3i'):
                    n,v,t,w,h,c=struct.unpack('<6I',p.section(S.ACTOR_INFO).data)
                    assert n and v and t and w==h and w in (128,256) and info[:2]==(w,h*c),path
                    assert p.section(S.ACTOR_FRAMES).size==n*v*6 and p.section(S.ACTOR_TRIANGLES).size==t*32
                    assert p.section(S.ACTOR_TIMING).size==8
                    assert any(p.section(S.IMAGE_ALPHA).data),path
                    for i in range(t):
                        triangle=struct.unpack_from('<HiiHiiHiiH',p.section(S.ACTOR_TRIANGLES).data,i*32)
                        assert all(triangle[j]<v for j in (0,3,6)) and triangle[9]<c,path
                    if '/book_' in path:assert n==51 and struct.unpack_from('<I',p.section(S.ACTOR_TIMING).data)[0]==3333
                    models+=1
            assert len(target)==preserved+len(records)
    streams=0
    for path,(kind,size,digest) in old.items():
        if kind not in (5,8):continue
        assert (out/path).stat().st_size==size and sha(out/path)==digest.hex(),path
        streams+=1
    integrity=json.loads((ROOT/'build/reports/resources-ui3d/bundle-integrity.json').read_text(encoding='utf-8'))
    assert integrity['status']=='clean' and integrity['manifest_sha256']==extraction['manifest_sha256']
    assert integrity['bundle_sha256']==sha(out/'PAL3.PAK')
    result=dict(ok=True,preserved_base_game_data=True,base_manifest_sha256=previous['manifest_sha256'],
        base_bundle_sha256=previous['bundle_sha256'],profile_manifest_sha256=profile['manifest_sha256'],
        manifest_sha256=extraction['manifest_sha256'],bundle_sha256=integrity['bundle_sha256'],
        preserved_audio_movies=streams,preserved_reduced_bundle_members=preserved,live_models=models,
        new_image_files=len(records)-1,replaced_book_background=True,actor_texture_size=128,scene_texture_size=128,
        normalized_uvs_preserved=True,texture_profile_sha256=sha(args.profile),extraction_report_sha256=sha(args.extraction),
        previous_menu_verification_sha256=sha(previous_path),hardware_verified=False)
    args.output.parent.mkdir(parents=True,exist_ok=True);args.output.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(result),flush=True)


if __name__=='__main__':main()
