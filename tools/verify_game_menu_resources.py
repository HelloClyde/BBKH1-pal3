"""Verify the in-game menu append without changing the title/native baselines."""
from pathlib import Path
import argparse
import hashlib
import json
import mmap
import struct
import sys

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
import build_assets as b
from pal3_pack import parse_pack,SectionType as S
from pal3_storage import decode_storage_blob
from pack_asset_bundle import parse_asset_bundle,bundle_path_hash


def sha(path):
    with path.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()


def verify(report_path,resources,title_path):
    report=json.loads(report_path.read_text(encoding='utf-8'))
    title=json.loads(title_path.read_text(encoding='utf-8'))
    source=Path(report['source'])
    base=(source/'manifest.p3m').read_bytes();current=(resources/'manifest.p3m').read_bytes()
    assert report['ok'] and title['ok'] and title['preserved_base_resources']
    assert sha(source/'manifest.p3m')==report['base_manifest_sha256']==title['manifest_sha256']
    assert sha(source/'PAL3.PAK')==title['bundle_sha256']
    assert sha(resources/'manifest.p3m')==report['manifest_sha256']
    assert sha(ROOT/'include/pal3_game_ui_assets.inc')==report['layout_sha256']
    old_entries=b.decode_manifest_file_entries(base);new_entries=b.decode_manifest_file_entries(current)
    old_pack,new_pack=(parse_pack(data) for data in (base,current))
    old_records=bytes(old_pack.section(S.MANIFEST_ENTRIES).data)
    assert bytes(new_pack.section(S.MANIFEST_ENTRIES).data[:len(old_records)])==old_records
    assert all(new_entries.get(path)==entry for path,entry in old_entries.items())
    added={entry['path']:entry for entry in report['images']}
    assert len(added)==len(report['images'])
    assert set(new_entries)-set(old_entries)==set(added)
    preserved=0
    with (source/'PAL3.PAK').open('rb') as original_file,(resources/'PAL3.PAK').open('rb') as current_file:
        with mmap.mmap(original_file.fileno(),0,access=mmap.ACCESS_READ) as original,mmap.mmap(current_file.fileno(),0,access=mmap.ACCESS_READ) as updated:
            old_members=parse_asset_bundle(original)
            new_members={key:(offset,size) for key,offset,size in parse_asset_bundle(updated)}
            for key,offset,size in old_members:
                new_offset,new_size=new_members[key]
                assert new_size==size and original[offset:offset+size]==updated[new_offset:new_offset+size],f'Base member changed: {key:08x}'
                preserved+=1
            assert len(new_members)==preserved+len(added)
            for path,record in added.items():
                offset,size=new_members[bundle_path_hash(path)]
                data=decode_storage_blob(bytes(updated[offset:offset+size]));digest=hashlib.sha256(data).digest()
                assert digest.hex()==record['sha256'],path
                kind=record.get('kind',6)
                assert new_entries[path]==(kind,len(data),digest),path
                if kind==6:
                    image=parse_pack(data);info=struct.unpack('<6I',image.section(S.IMAGE_INFO).data)
                    assert list(info[:2])==record['dimensions'] and info[5]==3,path
                else:
                    assert kind==4 and path=='ui/game/font.p3f'
                    from pack_font import decode_font_pack
                    width,height,glyphs,_=decode_font_pack(data)
                    assert (width,height)==(12,12) and len(glyphs)==record['glyphs']
    streams=0
    for path,(kind,size,digest) in old_entries.items():
        if kind not in (5,8):continue
        target=resources/path
        assert target.stat().st_size==size and sha(target)==digest.hex(),path
        streams+=1
    integrity=json.loads((ROOT/'build/reports/resources-menu/bundle-integrity.json').read_text(encoding='utf-8'))
    assert integrity['status']=='clean' and integrity['manifest_sha256']==report['manifest_sha256']
    assert integrity['bundle_sha256']==sha(resources/'PAL3.PAK')
    return dict(ok=True,preserved_base_resources=True,base_manifest_sha256=report['base_manifest_sha256'],
        base_bundle_sha256=title['bundle_sha256'],manifest_sha256=report['manifest_sha256'],
        bundle_sha256=integrity['bundle_sha256'],preserved_manifest_entries=len(old_entries),
        preserved_bundle_members=preserved,preserved_audio_movies=streams,added_files=len(added),
        generic_category_icons=report['generic_category_icons'],
        unavailable_monster_previews=report['unavailable_monster_previews'],
        extraction_report_sha256=sha(report_path),layout_sha256=report['layout_sha256'],
        title_verification_sha256=sha(title_path),hardware_verified=False)


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--report',type=Path,default=ROOT/'build/reports/game-menu-extraction.json')
    ap.add_argument('--resources',type=Path,default=ROOT/'build/resources-menu/PAL3')
    ap.add_argument('--title-verification',type=Path,default=ROOT/'build/reports/title-resource-verification.json')
    ap.add_argument('--output',type=Path,default=ROOT/'build/reports/game-menu-resource-verification.json')
    args=ap.parse_args();result=verify(args.report,args.resources,args.title_verification)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(result,ensure_ascii=False),flush=True)


if __name__=='__main__':main()
