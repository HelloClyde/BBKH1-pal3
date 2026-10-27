"""Verify an offline video storage candidate and compare it to original Bink frames."""
from pathlib import Path
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import hashlib
import json
import math
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools/legacy_assets'))
from build_assets import ENTRY_MOVIE, decode_manifest_file_entries
from pack_movie import MOVIE_HEADER, validate_avc_movie
from audit_movie_compression import FFMPEG, filter_string, measure


def sha(p):
    with p.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def elementary_sha(data):
    """Bind metrics on Annex B files to the actual access units in each P3V."""
    digest = hashlib.sha256()
    pos = 64
    while pos < len(data):
        size = struct.unpack_from('<I', data, pos)[0]
        pos += 4
        assert size and pos+size <= len(data)
        digest.update(data[pos:pos+size])
        pos += size
    assert pos == len(data)
    return digest.hexdigest()


def quality(args, record):
    name = record['name']
    old = json.loads((args.original_work/name/'verification.json').read_text(encoding='utf-8'))
    assert record['source_sha256'] == old['source_sha256']
    assert record['source_crop'] == old['source_crop']
    source = args.original_work/'sources'/f'{name}.bik'
    assert sha(source) == old['source_sha256']
    measurements = {}
    for profile, encoded in [('current', args.original_work/name/'video.h264'),
                             ('compact', args.encode_work/name/'video.h264')]:
        folder = args.output.parent/'quality'/name/profile
        folder.mkdir(parents=True, exist_ok=True)
        cache = folder/'result.json'
        identity = dict(source_sha256=old['source_sha256'],
                        encoded_sha256=sha(encoded), crop=old['source_crop'], ffmpeg_sha256=args.ffmpeg_sha256)
        if cache.exists() and json.loads(cache.read_text())['identity'] == identity:
            result = json.loads(cache.read_text())['metrics']
        else:
            result = measure(args.ffmpeg, source, encoded, filter_string(old['source_crop']), folder)
            cache.write_text(json.dumps(dict(identity=identity, metrics=result), indent=2)+'\n')
        assert result['compared_frames'] == record['frames']
        measurements[profile] = result
    row = dict(name=name, frames=record['frames'], old_bytes=old['video_bytes'],
               new_bytes=record['video_bytes'], **measurements)
    row['ssim_change'] = row['compact']['ssim']-row['current']['ssim']
    print(json.dumps(dict(name=name, ssim_change=row['ssim_change'],
                         saved_bytes=row['old_bytes']-row['new_bytes'])), flush=True)
    return row


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--extraction', type=Path, default=ROOT/'build/device-video-compact/extraction.json')
    p.add_argument('--original-work', type=Path, default=ROOT.parent/'h1-pal3/build/movie480-transcode')
    p.add_argument('--encode-work', type=Path, default=ROOT/'build/movie-compact-encode')
    p.add_argument('--output', type=Path, default=ROOT/'build/device-video-compact/verification.json')
    p.add_argument('--ffmpeg', type=Path, default=FFMPEG)
    args = p.parse_args()
    args.output = args.output.resolve()
    assert args.output.is_relative_to(ROOT/'build')
    extraction = json.loads(args.extraction.read_text(encoding='utf-8'))
    assert extraction['ok'] and extraction['all_frames_match_ffmpeg']
    base, new = Path(extraction['base']), Path(extraction['output'])
    assert base != new
    assert sha(base/'manifest.p3m') == extraction['base_manifest_sha256']
    assert sha(base/'PAL3.PAK') == sha(new/'PAL3.PAK') == extraction['base_bundle_sha256']
    assert sha(new/'manifest.p3m') == extraction['manifest_sha256']
    old_entries = decode_manifest_file_entries((base/'manifest.p3m').read_bytes())
    new_entries = decode_manifest_file_entries((new/'manifest.p3m').read_bytes())
    assert old_entries.keys() == new_entries.keys()
    records = {x['name']: x for x in extraction['results']}
    frames = changed = preserved = 0
    for path, entry in old_entries.items():
        kind, size, digest = entry
        if kind != ENTRY_MOVIE:
            assert new_entries[path] == entry, path
            continue
        data = (new/path).read_bytes()
        validate_avc_movie(data)
        name = Path(path).stem
        assert elementary_sha(data) == sha(args.encode_work/name/'video.h264'), path
        assert elementary_sha((base/path).read_bytes()) == sha(args.original_work/name/'video.h264'), path
        for feature in (b'cabac=0 ', b' ref=1 ', b' deblock=0:', b' analyse=0:0 ',
                        b' subme=0 ', b' bframes=0 ', b' weightp=0 ', b' 8x8dct=0 '):
            assert feature in data[:3000], (path, feature)
        header = MOVIE_HEADER.unpack_from(data)
        with (base/path).open('rb') as f:
            original = MOVIE_HEADER.unpack(f.read(64))
        record = records[Path(path).stem]
        assert header[:8] == original[:8], path
        assert header[-1] == original[-1] == bytes.fromhex(record['source_sha256']), path
        assert header[7] == record['frames']
        assert new_entries[path] == (kind, len(data), hashlib.sha256(data).digest()), path
        assert sha(new/path) == record['video_sha256']
        changed += new_entries[path] != entry
        frames += header[7]
    old_files = {x.relative_to(base) for x in base.rglob('*') if x.is_file()}
    new_files = {x.relative_to(new) for x in new.rglob('*') if x.is_file()}
    assert old_files == new_files
    for path in sorted(old_files):
        if path.parts[0] == 'movie' or str(path) == 'manifest.p3m':
            continue
        assert sha(base/path) == sha(new/path), str(path)
        preserved += 1
    assert len(records) == 52 and frames == 32430
    args.ffmpeg_sha256 = sha(args.ffmpeg)
    rows = []
    with ThreadPoolExecutor(max_workers=2) as pool:
        tasks = [pool.submit(quality, args, x) for x in extraction['results']]
        for task in as_completed(tasks):
            rows.append(task.result())
    totals = {}
    for profile in ('current', 'compact'):
        totals[profile] = dict(
            ssim=sum(x['frames']*x[profile]['ssim'] for x in rows)/frames,
            psnr_db=-10*math.log10(sum(x['frames']*10**(-x[profile]['psnr_db']/10) for x in rows)/frames))
    old_bytes = sum((base/x).stat().st_size for x in old_files)
    new_bytes = sum((new/x).stat().st_size for x in new_files)
    result = dict(ok=True, movie_count=52, frames=frames, changed_movies=changed,
                  preserved_other_files=preserved, all_non_movie_manifest_entries_unchanged=True,
                  all_quality_inputs_bound_to_p3v=True, decoder_feature_set_preserved=True,
                  all_frames_match_ffmpeg=True, hardware_verified=False, installed_on_device=False,
                  base_bundle_sha256=sha(base/'PAL3.PAK'), manifest_sha256=sha(new/'manifest.p3m'),
                  old_resource_bytes=old_bytes, new_resource_bytes=new_bytes,
                  saved_bytes=old_bytes-new_bytes, old_movie_bytes=extraction['old_movie_bytes'],
                  new_movie_bytes=extraction['movie_bytes'], quality=totals,
                  max_clip_ssim_loss=max(-x['ssim_change'] for x in rows),
                  rows=sorted(rows, key=lambda x: x['name']))
    args.output.write_text(json.dumps(result, indent=2)+'\n', encoding='utf-8')
    print(json.dumps({k:v for k,v in result.items() if k!='rows'}), flush=True)


if __name__ == '__main__':
    main()
