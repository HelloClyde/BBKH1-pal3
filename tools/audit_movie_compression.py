"""Compare conservative AVC compression profiles against the owner's Bink sources.

Only creates offline candidates; never writes to installed or baseline resources.
"""
from pathlib import Path
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import hashlib
import json
import re
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
FFMPEG = Path(r'D:\Program Files\ffmpeg-5.1.2-essentials_build\bin\ffmpeg.exe')
BASE = 'aud=1:repeat-headers=1:keyint=30:scenecut=0:bframes=0:cabac=0:ref=1:weightp=0:no-deblock=1'
PROFILES = {
    'integer23': (23, BASE + ':me=umh:subme=0:partitions=none:8x8dct=0'),
    'integer25': (25, BASE + ':me=umh:subme=0:partitions=none:8x8dct=0'),
    'original25': (25, BASE),
    'gop24': (24, BASE.replace('keyint=30', 'keyint=60')),
    'aq23': (23, BASE.replace('keyint=30', 'keyint=60') + ':aq-mode=1:aq-strength=0.8:dct-decimate=1'),
    'aq22': (22, BASE.replace('keyint=30', 'keyint=60') + ':aq-mode=1:aq-strength=0.8:dct-decimate=1'),
    'look23': (23, BASE.replace('keyint=30', 'keyint=60') + ':aq-mode=1:aq-strength=0.8:dct-decimate=1:mbtree=1:rc-lookahead=40'),
    'look24': (24, BASE.replace('keyint=30', 'keyint=60') + ':aq-mode=1:aq-strength=0.8:dct-decimate=1:mbtree=1:rc-lookahead=40'),
}


def run(cmd):
    done = subprocess.run([str(x) for x in cmd], stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, timeout=900)
    if done.returncode:
        raise RuntimeError(done.stderr.decode('utf-8', errors='replace')[-5000:])
    return done.stderr.decode('utf-8', errors='replace')


def filter_string(crop):
    w, h, x, y = crop
    return (f'crop={w}:{h}:{x}:{y},fps=15,'
            'scale=480:272:force_original_aspect_ratio=decrease:'
            'force_divisible_by=2:flags=lanczos:out_range=tv:out_color_matrix=bt601,'
            'pad=480:272:(ow-iw)/2:(oh-ih)/2,setsar=1')


def measure(ffmpeg, source, encoded, filt, folder):
    # Avoid drive-colon escaping inside the filter expression.
    ssim = folder / 'ssim.log'
    psnr = folder / 'psnr.log'
    def escaped(p):
        return str(p.resolve()).replace('\\', '/').replace(':', r'\:')
    graph = (f'[0:v]{filt},settb=AVTB,setpts=N/(15*TB),split=2[r1][r2];'
             '[1:v]settb=AVTB,setpts=N/(15*TB),split=2[t1][t2];'
             f"[t1][r1]ssim=stats_file='{escaped(ssim)}'[ss];"
             f"[t2][r2]psnr=stats_file='{escaped(psnr)}'[ps]")
    log = run([ffmpeg, '-hide_banner', '-nostdin', '-threads', '2', '-i', source,
               '-threads', '2', '-i', encoded, '-filter_complex_threads', '1',
               '-filter_complex', graph, '-map', '[ss]', '-map', '[ps]', '-an', '-f', 'null', '-'])
    (folder / 'metrics.log').write_text(log, encoding='utf-8')
    all_ssim = float(re.findall(r'SSIM .*?All:([\d.]+)', log)[-1])
    all_psnr = float(re.findall(r'PSNR .*?average:([\d.]+)', log)[-1])
    per_frame = [float(x) for x in re.findall(r'All:([\d.]+)', ssim.read_text())]
    ordered = sorted(per_frame)
    return dict(ssim=all_ssim, psnr_db=all_psnr, compared_frames=len(per_frame),
                ssim_p05=ordered[int((len(ordered)-1)*.05)],
                worst_frame=per_frame.index(min(per_frame)), worst_ssim=min(per_frame))


def job(args, name, profile):
    start = time.monotonic()
    old = json.loads((args.original_work / name / 'verification.json').read_text(encoding='utf-8'))
    source = args.original_work / 'sources' / f'{name}.bik'
    folder = args.output / name / profile
    folder.mkdir(parents=True, exist_ok=True)
    report = folder / 'result.json'
    crf, params = (23, BASE) if profile == 'current23' else PROFILES[profile]
    if report.exists():
        cached = json.loads(report.read_text(encoding='utf-8'))
        encoded_cache = Path(cached['encoded'])
        if (cached['source_sha256'] == old['source_sha256']
                and cached['crf'] == crf and cached['x264_parameters'] == params
                and encoded_cache.exists()
                and hashlib.sha256(encoded_cache.read_bytes()).hexdigest() == cached['encoded_sha256']):
            return cached
    filt = filter_string(old['source_crop'])
    if profile == 'current23':
        encoded = args.original_work / name / 'video.h264'
        crf, params = 23, BASE
    else:
        crf, params = PROFILES[profile]
        encoded = folder / 'video.h264'
        if not encoded.exists():
            log = run([args.ffmpeg, '-hide_banner', '-nostdin', '-threads', '2',
                '-filter_threads', '1', '-i', source, '-an', '-vf', filt,
                '-c:v', 'libx264', '-threads', '2', '-preset', 'ultrafast',
                '-tune', 'fastdecode', '-crf', crf, '-profile:v', 'baseline',
                '-level:v', '2.1', '-pix_fmt', 'yuv420p', '-color_range', 'tv',
                '-x264-params', params, '-f', 'h264', '-y', encoded])
            (folder / 'encode.log').write_text(log, encoding='utf-8')
    metrics = measure(args.ffmpeg, source, encoded, filt, folder)
    assert metrics['compared_frames'] == old['frames'], (name, profile, metrics)
    data = encoded.read_bytes()
    aus = list(re.finditer(b'\x00\x00\x00\x01\x09', data))
    assert len(aus) == old['frames'] and aus[0].start() == 0
    sizes = [b-a for a,b in zip([x.start() for x in aus], [x.start() for x in aus[1:]]+[len(data)])]
    result = dict(name=name, profile=profile, crf=crf, x264_parameters=params,
                  source_crop=old['source_crop'], source_sha256=old['source_sha256'],
                  encoded=str(encoded), encoded_sha256=hashlib.sha256(data).hexdigest(),
                  p3v_bytes=len(data)+64+4*len(aus), original_bytes=old['video_bytes'],
                  max_access_unit_bytes=max(sizes), **metrics,
                  seconds=round(time.monotonic()-start, 2), hardware_verified=False)
    report.write_text(json.dumps(result, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(result), flush=True)
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--original-work', type=Path, default=ROOT.parent/'h1-pal3/build/movie480-transcode')
    p.add_argument('--output', type=Path, default=ROOT/'build/movie-compression-audit')
    p.add_argument('--names', nargs='+', default=['pal3op', 'end1', '10a'])
    p.add_argument('--profiles', nargs='+', choices=['current23', *PROFILES], default=['current23', *PROFILES])
    p.add_argument('--ffmpeg', type=Path, default=FFMPEG)
    args = p.parse_args()
    args.output = args.output.resolve()
    assert args.output.is_relative_to(ROOT/'build')
    args.output.mkdir(parents=True, exist_ok=True)
    results = []
    with ThreadPoolExecutor(max_workers=2) as pool:
        tasks = [pool.submit(job, args, n, v) for n in args.names for v in args.profiles]
        for task in as_completed(tasks):
            results.append(task.result())
    totals = {}
    for profile in args.profiles:
        group = [x for x in results if x['profile'] == profile]
        frames = sum(x['compared_frames'] for x in group)
        totals[profile] = dict(bytes=sum(x['p3v_bytes'] for x in group),
            ssim_weighted=sum(x['ssim']*x['compared_frames'] for x in group)/frames,
            frames=frames)
    report = dict(results=results, totals=totals, hardware_verified=False)
    (args.output/'report.json').write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(totals), flush=True)


if __name__ == '__main__':
    main()
