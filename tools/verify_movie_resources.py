"""Bind the native AVC replacement to the unchanged, delivered battle UI resources."""
from pathlib import Path
import argparse,hashlib,json,struct,sys
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
import build_assets as b
from pal3_pack import parse_pack,SectionType as S
from pal3_storage import decode_storage_blob
from pack_movie import MOVIE_HEADER,validate_avc_movie
from pack_asset_bundle import parse_asset_bundle

def sha(path):
    with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--resources',type=Path,default=ROOT/'build/resources-movie480/PAL3')
    p.add_argument('--extraction',type=Path,default=ROOT/'build/reports/movies480-extraction.json')
    p.add_argument('--parent-proof',type=Path,default=ROOT/'build/reports/combat-ui-resource-verification.json')
    p.add_argument('--output',type=Path,default=ROOT/'build/reports/movies480-resource-verification.json')
    args=p.parse_args();extraction=json.loads(args.extraction.read_text());parent=json.loads(args.parent_proof.read_text())
    base=Path(extraction['base']);new=args.resources
    assert extraction['ok'] and extraction['all_frames_match_ffmpeg'] and parent['ok']
    assert sha(base/'manifest.p3m')==parent['manifest_sha256']==extraction['base_manifest_sha256']
    assert sha(base/'PAL3.PAK')==sha(new/'PAL3.PAK')==parent['bundle_sha256']==extraction['bundle_sha256']
    assert sha(base/'PAL3.PAK.LST')==sha(new/'PAL3.PAK.LST')
    assert sha(new/'manifest.p3m')==extraction['manifest_sha256']
    old_manifest=(base/'manifest.p3m').read_bytes();new_manifest=(new/'manifest.p3m').read_bytes()
    old_entries=b.decode_manifest_file_entries(old_manifest);new_entries=b.decode_manifest_file_entries(new_manifest)
    assert old_entries.keys()==new_entries.keys()
    old_pack=parse_pack(decode_storage_blob(old_manifest));new_pack=parse_pack(decode_storage_blob(new_manifest))
    assert bytes(old_pack.section(S.STRINGS).data)==bytes(new_pack.section(S.STRINGS).data)
    old_records=old_pack.section(S.MANIFEST_ENTRIES);new_records=new_pack.section(S.MANIFEST_ENTRIES)
    assert old_records.count==new_records.count
    preserved_records=changed_records=0
    for i in range(old_records.count):
        offset=i*old_records.stride;old=bytes(old_records.data[offset:offset+old_records.stride]);current=bytes(new_records.data[offset:offset+new_records.stride])
        if struct.unpack_from('<I',old)[0]!=b.ENTRY_MOVIE:assert old==current;preserved_records+=1
        else:assert old!=current;changed_records+=1
    by_name={r['name']:r for r in extraction['results']};frames=streams=0
    for path,(kind,size,digest) in old_entries.items():
        if kind!=b.ENTRY_MOVIE:
            assert new_entries[path]==(kind,size,digest),path
            if kind==b.ENTRY_AUDIO:
                assert (new/path).stat().st_size==size and sha(new/path)==digest.hex();streams+=1
            continue
        data=(new/path).read_bytes();validate_avc_movie(data)
        current=MOVIE_HEADER.unpack_from(data)
        with (base/path).open('rb') as f:old=MOVIE_HEADER.unpack(f.read(64))
        record=by_name[Path(path).stem]
        assert current[7]==old[7]==record['frames'],path
        assert current[-1]==old[-1]==bytes.fromhex(record['source_sha256']),path
        assert hashlib.sha256(data).hexdigest()==record['video_sha256']
        assert new_entries[path]==(kind,len(data),hashlib.sha256(data).digest()),path
        frames+=current[7]
    assert changed_records==52 and streams==193 and frames==32430
    # PAK identity preserves every compiled scene, actor, script, UI and font.
    import mmap
    with (new/'PAL3.PAK').open('rb') as f:
        with mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as data:members=len(parse_asset_bundle(data))
    result=dict(ok=True,preserved_base_game_data=True,base_manifest_sha256=extraction['base_manifest_sha256'],
        base_bundle_sha256=extraction['base_bundle_sha256'],manifest_sha256=extraction['manifest_sha256'],
        bundle_sha256=extraction['bundle_sha256'],preserved_bundle_members=members,preserved_manifest_records=preserved_records,
        replaced_movie_records=changed_records,preserved_audio_streams=streams,verified_frames=frames,
        all_frames_match_ffmpeg=True,old_movie_bytes=extraction['old_movie_bytes'],movie_bytes=extraction['movie_bytes'],
        extraction_report_sha256=sha(args.extraction),parent_proof_sha256=sha(args.parent_proof),hardware_verified=False)
    args.output.parent.mkdir(parents=True,exist_ok=True);args.output.write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result),flush=True)

if __name__=='__main__':main()
