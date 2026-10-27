"""Verify the title-only resource addition against the native480 release."""
from pathlib import Path
import argparse
import hashlib
import json
import mmap
import sys
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
import build_assets as b
from pal3_pack import parse_pack,SectionType as S
from pal3_storage import decode_storage_blob
from pack_asset_bundle import parse_asset_bundle,bundle_path_hash


def sha(path):
    with path.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()


def verify(report_path,resources):
    report=json.loads(report_path.read_text(encoding='utf-8'))
    source=Path(report['source'])
    base=(source/'manifest.p3m').read_bytes()
    current=(resources/'manifest.p3m').read_bytes()
    assert hashlib.sha256(base).hexdigest()==report['base_manifest_sha256']
    assert hashlib.sha256(current).hexdigest()==report['manifest_sha256']
    old_entries=b.decode_manifest_file_entries(base)
    new_entries=b.decode_manifest_file_entries(current)
    # Preserve actor preload/action metadata too, beyond file size and SHA.
    old_pack,new_pack=(parse_pack(data) for data in (base,current))
    old_records=bytes(old_pack.section(S.MANIFEST_ENTRIES).data)
    assert bytes(new_pack.section(S.MANIFEST_ENTRIES).data[:len(old_records)])==old_records
    assert all(new_entries.get(path)==entry for path,entry in old_entries.items())
    added={entry['path']:entry for entry in report['images']}
    assert set(new_entries)-set(old_entries)==set(added)
    title_records={}
    preserved=0
    with (source/'PAL3.PAK').open('rb') as original_file, (resources/'PAL3.PAK').open('rb') as current_file:
        with mmap.mmap(original_file.fileno(),0,access=mmap.ACCESS_READ) as original, mmap.mmap(current_file.fileno(),0,access=mmap.ACCESS_READ) as updated:
            old_members=parse_asset_bundle(original)
            new_members={key:(offset,size) for key,offset,size in parse_asset_bundle(updated)}
            for key,offset,size in old_members:
                new_offset,new_size=new_members[key]
                assert new_size==size,f'Base member size changed: {key:08x}'
                assert original[offset:offset+size]==updated[new_offset:new_offset+size],f'Base member changed: {key:08x}'
                preserved+=1
            assert len(new_members)==preserved+len(added)
            for path,record in added.items():
                offset,size=new_members[bundle_path_hash(path)]
                data=decode_storage_blob(bytes(updated[offset:offset+size]))
                assert hashlib.sha256(data).hexdigest()==record['sha256'],path
                assert new_entries[path]==(6,len(data),hashlib.sha256(data).digest())
                image=parse_pack(data)
                info=__import__('struct').unpack('<6I',image.section(S.IMAGE_INFO).data)
                assert list(info[:2])==record['dimensions'] and info[5]==3,path
                title_records[path]=record['sha256']
    streams=0
    for path,(kind,size,digest) in old_entries.items():
        if kind not in (5,8):continue
        target=resources/path
        assert target.stat().st_size==size and sha(target)==digest.hex(),path
        streams+=1
    native=json.loads((ROOT/'build/reports/h1-native-resources.json').read_text(encoding='utf-8'))
    assert native['ok'] and native['manifest_sha256']==report['base_manifest_sha256']
    baseline=json.loads((ROOT/'build/reports/resources-native480/bundle-integrity.json').read_text(encoding='utf-8'))
    base_bundle_sha256=sha(source/'PAL3.PAK')
    assert baseline['status']=='clean' and baseline['bundle_sha256']==base_bundle_sha256
    assert baseline['manifest_sha256']==report['base_manifest_sha256']
    return dict(ok=True,preserved_base_resources=True,base_manifest_sha256=report['base_manifest_sha256'],
        manifest_sha256=report['manifest_sha256'],base_bundle_sha256=base_bundle_sha256,
        bundle_sha256=sha(resources/'PAL3.PAK'),preserved_manifest_entries=len(old_entries),
        preserved_bundle_members=preserved,preserved_audio_movies=streams,title_images=title_records,
        extraction_report_sha256=sha(report_path),layout_sha256=sha(ROOT/'include/pal3_title_layout.inc'))


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--report',type=Path,default=ROOT/'build/reports/title-resources.json')
    ap.add_argument('--resources',type=Path,default=ROOT/'build/resources-title/PAL3')
    ap.add_argument('--output',type=Path,default=ROOT/'build/reports/title-resource-verification.json')
    args=ap.parse_args()
    result=verify(args.report,args.resources)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:v for k,v in result.items() if k!='title_images'}),flush=True)


if __name__=='__main__':main()
