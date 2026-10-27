"""Independently verify the battle UI append against the delivered UI3D pack."""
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
    with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--resources',type=Path,default=ROOT/'build/resources-combat-ui/PAL3')
    ap.add_argument('--extraction',type=Path,default=ROOT/'build/reports/combat-ui-extraction.json')
    ap.add_argument('--parent-proof',type=Path,default=ROOT/'build/reports/ui3d-resource-verification.json')
    ap.add_argument('--output',type=Path,default=ROOT/'build/reports/combat-ui-resource-verification.json')
    args=ap.parse_args();report=json.loads(args.extraction.read_text(encoding='utf-8'))
    parent=json.loads(args.parent_proof.read_text(encoding='utf-8'));source=Path(report['source']);current=args.resources
    assert report['ok'] and parent['ok'] and parent['preserved_base_game_data']
    assert sha(source/'manifest.p3m')==report['base_manifest_sha256']==parent['manifest_sha256']
    assert sha(source/'PAL3.PAK')==report['base_bundle_sha256']==parent['bundle_sha256']
    assert sha(current/'manifest.p3m')==report['manifest_sha256']
    assert sha(current/'PAL3.PAK')==report['bundle_sha256']
    assert sha(ROOT/'include/pal3_combat_ui_assets.inc')==report['layout_sha256']
    assert sha(ROOT/'build/battle-ui-research/retail-layout.json')==report['retail_layout_sha256']
    old_raw=(source/'manifest.p3m').read_bytes();new_raw=(current/'manifest.p3m').read_bytes()
    old_pack,new_pack=map(parse_pack,(old_raw,new_raw))
    old_records=bytes(old_pack.section(S.MANIFEST_ENTRIES).data)
    assert bytes(new_pack.section(S.MANIFEST_ENTRIES).data[:len(old_records)])==old_records
    old_files=b.decode_manifest_file_entries(old_raw);new_files=b.decode_manifest_file_entries(new_raw)
    assert all(new_files.get(path)==entry for path,entry in old_files.items())
    added={record['path']:record for record in report['images']}
    assert len(added)==7 and set(new_files)-set(old_files)==set(added)
    count=0
    with (source/'PAL3.PAK').open('rb') as old_file,(current/'PAL3.PAK').open('rb') as new_file:
        with mmap.mmap(old_file.fileno(),0,access=mmap.ACCESS_READ) as old,mmap.mmap(new_file.fileno(),0,access=mmap.ACCESS_READ) as new:
            old_entries=parse_asset_bundle(old);entries={key:(offset,size) for key,offset,size in parse_asset_bundle(new)}
            for key,offset,size in old_entries:
                pos,length=entries[key];assert length==size and old[offset:offset+size]==new[pos:pos+length],hex(key);count+=1
            assert len(entries)==count+7
            for path,record in added.items():
                pos,length=entries[bundle_path_hash(path)];raw=decode_storage_blob(bytes(new[pos:pos+length]));digest=hashlib.sha256(raw).digest()
                assert digest.hex()==record['sha256'] and new_files[path]==(record['kind'],len(raw),digest)
                if record['kind']==6:
                    info=struct.unpack('<6I',parse_pack(raw).section(S.IMAGE_INFO).data)
                    assert list(info[:2])==record['dimensions'] and info[5]==3
    streams=0
    for path,(kind,size,digest) in old_files.items():
        if kind in (5,8):
            assert (current/path).stat().st_size==size and sha(current/path)==digest.hex();streams+=1
    originals=[row for row in report['sprites'] if row['path'].startswith('ui/combat/')]
    assert len(originals)==352 and len({row['id'] for row in report['sprites']})==len(report['sprites'])
    for row in report['sprites']:
        atlas=report['images'][row['sheet']]['dimensions'];x,y,w,h=row['rect']
        assert w>0 and h>0 and x>=0 and y>=0 and x+w<=atlas[0] and y+h<=atlas[1]
    layout=json.loads((ROOT/'build/battle-ui-research/retail-layout.json').read_text())
    controls={obj['id']:obj['rect'] for obj in layout['layouts']['command']}
    expected=[(259,[53,156,99,202]),(261,[2,153,48,199]),(260,[57,97,103,143]),(262,[56,208,102,254]),
              (265,[111,153,157,199]),(267,[90,192,136,238]),(264,[19,192,65,238]),(268,[90,121,136,167]),(266,[19,121,65,167])]
    assert all(controls[key]==rect for key,rect in expected)
    header=(ROOT/'include/pal3_combat_ui_assets.inc').read_text(encoding='utf-8')
    assert all(f'{{{ident}u,BUI_ATTACKSEQUEN_{ident}}}' in header for ident in (101,104,106,107,102))
    result=dict(ok=True,preserved_base_game_data=True,base_manifest_sha256=report['base_manifest_sha256'],
                base_bundle_sha256=report['base_bundle_sha256'],manifest_sha256=report['manifest_sha256'],
                bundle_sha256=report['bundle_sha256'],preserved_bundle_members=count,preserved_audio_movies=streams,
                preserved_manifest_records=old_pack.section(S.MANIFEST_ENTRIES).count,added_files=7,
                original_battle_images=352,derived_number_and_resized_panels=len(report['sprites'])-352,
                extraction_report_sha256=sha(args.extraction),layout_sha256=report['layout_sha256'],
                retail_layout_sha256=report['retail_layout_sha256'],parent_proof_sha256=sha(args.parent_proof),hardware_verified=False)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(result,ensure_ascii=False),flush=True)


if __name__=='__main__':main()
