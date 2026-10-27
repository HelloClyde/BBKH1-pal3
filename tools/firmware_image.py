"""Prepare an isolated H1 firmware image for this port; never touch a device."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import shutil
import sys

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT.parent
sys.path.insert(0, str(WORK / 'tools'))
import build_h1_test_image as image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--resources', type=Path, default=ROOT / 'build/resources-title/PAL3')
    parser.add_argument('--bda', type=Path, default=ROOT / 'build/release/H1PAL3.bda')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--all-movies', action='store_true', help='include all movies instead of opening-scene fixtures')
    args = parser.parse_args()
    out = args.output.resolve()
    volume = out.parent
    while not volume.exists():
        volume = volume.parent
    required = image.UNITS * image.PAGES * image.STRIDE + 1024 * 1024 * 1024
    if shutil.disk_usage(volume).free < required:
        parser.error(f'need at least {required / 1024**3:.1f} GiB free on {volume}; choose another --output volume')
    out.mkdir(parents=True, exist_ok=False)
    shutil.copyfile(args.bda, out / 'H1PAL3.bda')
    shutil.copyfile(args.bda.with_suffix('.build.json'), out / 'H1PAL3.build.json')
    stage = out / 'files'
    base = WORK / 'build/h1-emulator-test'
    shutil.copytree(base / 'files/系统', stage / '系统')
    shutil.copytree(base / 'files/应用/程序', stage / '应用/程序')
    shutil.copyfile(base / 'project.bin', out / 'project.bin')
    shutil.copyfile(args.bda, stage / '应用/程序/黑白子.bda')
    destination = stage / '应用/数据/游戏/PAL3'
    destination.mkdir(parents=True)
    for name in ('manifest.p3m', 'PAL3.PAK'):
        shutil.copyfile(args.resources / name, destination / name)
    shutil.copytree(args.resources / 'audio', destination / 'audio')
    (destination / 'movie').mkdir()
    for movie in (args.resources / 'movie').glob('*.p3v'):
        if args.all_movies or movie.stem.lower() in ('pal3op', '1c', '3h', '3f', '3l'):
            shutil.copyfile(movie, destination / 'movie' / movie.name)
    image.fat16.RESERVED_SECTORS = 480
    fat = image.fat16.build_image(image.fat16.build_tree(list(stage.iterdir())), 'H1PAL3', 0, 32, 4096, 32, 0x1e89e0)
    os.environ['PATH'] = 'C:/msys64/ucrt64/bin' + os.pathsep + os.environ.get('PATH', '')
    encode = image.encoder(out)
    nand = out / 'h1-system.raw'
    with nand.open('xb') as stream:
        erased = b'\xff' * (16 * 1024 * 1024)
        remaining = image.UNITS * image.PAGES * image.STRIDE
        while remaining:
            count = min(remaining, len(erased)); stream.write(erased[:count]); remaining -= count
        image.write_unit(stream, 64, 0x38746262, b'\xff' * 4096, encode, last=1)
        physical = 65
        for logical, offset in enumerate(range(0, len(fat), image.UNIT)):
            data = fat[offset:offset + image.UNIT].ljust(image.UNIT, b'\0')
            if not any(data): continue
            image.write_unit(stream, physical, logical, data, encode)
            physical += 1
    report = {'bda_sha256': hashlib.sha256(args.bda.read_bytes()).hexdigest(),
              'manifest_sha256': hashlib.sha256((destination / 'manifest.p3m').read_bytes()).hexdigest(),
              'all_movies': args.all_movies, 'nand': str(nand), 'device_modified': False}
    (out / 'image-build.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
