"""Extract the owner's retail PAL3 title artwork from the TLI texture library.

DDS libraries use bottom-origin TLI coordinates. TGA libraries do not. Keep
the 800x600 composition's proportions on the H1, extending its jade borders
to the native widescreen viewport. No retail executable is copied to output.
"""
from __future__ import annotations
import argparse
import hashlib
import io
import json
import re
import shutil
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/legacy_assets'))
import build_assets as b
from pal3_pack import build_pack, SectionPayload, SectionType as S
from pal3_storage import encode_storage_blob
from PIL import Image, ImageStat

SCALE = 272 / 600
OFFSET = (480 - 800 * SCALE) / 2
BUTTONS = (
    ('xindegushi', (152, 0, 236, 156)),
    ('jiudehuiyi', (416, 0, 236, 156)),
    ('qianchenyimeng', (59, 175, 128, 256)),
    ('zhizuoqun', (142, 446, 236, 156)),
    ('babitongyou', (585, 179, 128, 256)),
    ('likaiyouxi', (410, 446, 236, 156)),
)
ATLAS_XY = ((0, 0), (108, 0), (216, 0), (0, 72), (276, 0), (108, 72))


def native_rect(rect):
    x, y, w, h = rect
    left, top = round(OFFSET + x * SCALE), round(y * SCALE)
    return left, top, round(OFFSET + (x + w) * SCALE) - left, round((y + h) * SCALE) - top


class RetailLibrary:
    def __init__(self, archive):
        self.archive, self.atlases, self.used = archive, {}, {}
        self.tli = archive.read('ui/uilib/ui_opt.tli')
        self.entries = {}
        for block in self.tli.decode('gbk').split('#End'):
            fields = dict(re.findall(r'(t_\w+)\s+([^\r\n]+)', block))
            if 't_name' in fields:
                self.entries[fields['t_name'].strip().replace('\\', '/').lower()] = {
                    k: v.strip() for k, v in fields.items()}

    def read(self, name):
        name = name.lower()
        entry = self.entries.get(name)
        if entry is None:
            raw = self.archive.read(name)
            self.used[name] = dict(sha256=hashlib.sha256(raw).hexdigest(), direct=True)
            return Image.open(io.BytesIO(raw)).convert('RGBA')
        physical = 'ui/uilib/' + entry['t_lib'].lower()
        if physical not in self.archive.entries:
            physical = str(Path(physical).with_suffix('.dds')).replace('\\', '/')
        if physical not in self.atlases:
            raw = self.archive.read(physical)
            image = Image.open(io.BytesIO(raw)).convert('RGBA')
            if physical.endswith('.dds'):
                image = image.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
            self.atlases[physical] = image
            self.used[physical] = dict(sha256=hashlib.sha256(raw).hexdigest(), dds_y_flip=physical.endswith('.dds'))
        image = self.atlases[physical]
        if int(entry['t_m']) != 0:
            raise ValueError(f'Unsupported rotated title sprite: {name}')
        x, y, w, h = (int(entry[key]) for key in ('t_orix', 't_oriy', 't_w', 't_h'))
        if x < 0 or y < 0 or x + w > image.width or y + h > image.height:
            raise ValueError(f'TLI sprite outside atlas: {name}')
        self.used[name] = dict(library=physical, source_rect=[x, y, w, h])
        return image.crop((x, y, x + w, y + h))


def fit(image, size):
    return image.resize(size, Image.Resampling.LANCZOS)


def canvas(image, border):
    """Preserve circular artwork and extend only the outermost jade borders."""
    middle = fit(image, (round(800 * SCALE), 272))
    result = Image.new('RGBA', (480, 272))
    for y in range(0,272,border.height):
        for x in range(0,480,border.width):
            result.paste(border,(x,y))
    left = (480 - middle.width) // 2
    result.paste(middle, (left, 0))
    # Only jade texture extends beyond the original canvas. Mirroring the
    # complete edge would duplicate labels, back buttons and decorated columns.
    return result


def movie_thumbnail(path):
    from pack_movie import MOVIE_HEADER, _decode_indexed_delta
    with path.open('rb') as source:
        header = MOVIE_HEADER.unpack(source.read(MOVIE_HEADER.size))
        width, height, frames, version = header[3], header[4], header[7], header[1]
        previous = bytes(width * height)
        chosen = None
        chosen_index, best_variance = 0, -1
        for index in range(min(frames, 90)):
            length, = struct.unpack('<I', source.read(4))
            previous = _decode_indexed_delta(source.read(length), previous, version)
            if index % 15 != 0:
                continue
            indexed = Image.frombytes('P', (width, height), previous)
            palette = []
            for value in range(256):
                r, g, blue = value >> 5, (value >> 2) & 7, value & 3
                palette.extend((r*255//7, g*255//7, blue*255//3))
            indexed.putpalette(palette)
            candidate = indexed.convert('RGBA')
            stat = ImageStat.Stat(candidate.convert('RGB'))
            variance = sum(stat.stddev)
            if variance>best_variance:
                chosen, chosen_index, best_variance = candidate, index, variance
            if index>=45 and variance>60 and 75<sum(stat.mean)<680:
                chosen, chosen_index = candidate, index
                break
        if chosen is None:
            raise ValueError(f'Empty movie: {path}')
        return fit(chosen, (39, 29)), chosen_index


def pack_image(image, source_digest):
    rgba = image.convert('RGBA')
    pixels, alpha = bytearray(), bytearray()
    for r, g, blue, a in zip(*[iter(rgba.tobytes())]*4):
        pixels.extend(struct.pack('<H', ((r >> 3) << 11) | ((g >> 2) << 5) | (blue >> 3)))
        alpha.append(a)
    width, height = rgba.size
    return build_pack(b'P3I\0', [
        SectionPayload(S.IMAGE_INFO, struct.pack('<6I', width, height, width*2, width, 1, 3), 1, 24),
        SectionPayload(S.IMAGE_PIXELS, bytes(pixels), width*height, 2),
        SectionPayload(S.IMAGE_ALPHA, bytes(alpha), width*height, 1),
    ], source_digest)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--install', type=Path, required=True)
    ap.add_argument('--source', type=Path, default=ROOT/'build/resources-h1-native/PAL3')
    ap.add_argument('--output', type=Path, default=ROOT/'build/resources-title/PAL3')
    ap.add_argument('--report', type=Path, default=ROOT/'build/reports/title-resources.json')
    ap.add_argument('--preview', type=Path, default=ROOT/'build/title-artwork')
    args = ap.parse_args()
    install, source, output = (p.resolve() for p in (args.install, args.source, args.output))
    if output == source or source in output.parents or output == install or install in output.parents:
        raise ValueError('Title output must be separate from source and Steam')
    output.mkdir(parents=True, exist_ok=True)
    for path in source.rglob('*'):
        if path.is_file() and path.name not in ('PAL3.PAK', 'PAL3.PAK.LST'):
            target = output/path.relative_to(source)
            target.parent.mkdir(parents=True, exist_ok=True)
            if not target.exists():
                shutil.copy2(path, target)
    archive = b.CpkArchive(install/'basedata/basedata.cpk', b.LzoDecoder(b.locate_lzo(None)))
    lib = RetailLibrary(archive)
    images = {}
    background = Image.new('RGBA', (480, 272), (0, 20, 23, 255))
    x, y, w, h = native_rect((179, 78, 442, 444))
    background.alpha_composite(fit(lib.read('ui/menu/beijing.tga'), (w, h)), (x, y))
    images['landscape'] = background
    original_frame=lib.read('ui/menu/ditu.tga')
    border=fit(original_frame.crop((76,250,140,314)),(29,29))
    if border.getchannel('A').getextrema()!=(255,255):
        raise ValueError('Widescreen jade border must be outside the transparent circle')
    images['frame'] = canvas(original_frame,border)
    x, y, w, h = native_rect((200, 223, 381, 143))
    images['logo'] = fit(lib.read('ui/menu/log0.tga'), (w, h))
    logo_rect = (x, y, w, h)
    taiji = Image.new('RGBA', (480, 272))
    for name, rect in (('taijia', (170, 83, 332, 436)), ('taijib', (278, 86, 332, 436))):
        x, y, w, h = native_rect(rect)
        taiji.alpha_composite(fit(lib.read('ui/menu/'+name+'.tga'), (w, h)), (x, y))
    images['taiji'] = taiji
    buttons = Image.new('RGBA', (336, 432))
    button_rects = []
    for index, ((name, rect), (sx, sy)) in enumerate(zip(BUTTONS, ATLAS_XY)):
        x, y, w, h = native_rect(rect)
        button_rects.append((x, y, w, h, sx, sy))
        for state in range(3):
            sprite = fit(lib.read(f'ui/menu/btn_{name}{state}.tga'), (w, h))
            buttons.alpha_composite(sprite, (sx, sy+state*144))
    images['buttons'] = buttons
    clouds = Image.new('RGBA', (320, 304))
    cloud_rects = []
    for index, number in enumerate((0, 2, 7, 16)):
        sprite = lib.read(f'ui/menu/yun{number}.tga')
        size = tuple(round(value*SCALE) for value in sprite.size)
        sprite = fit(sprite, size)
        sx, sy = 0, (0, 56, 176, 240)[index]
        clouds.alpha_composite(sprite, (sx, sy))
        cloud_rects.append((sx, sy, *size))
    images['clouds'] = clouds
    images['credits'] = fit(lib.read('ui/uilib/zzq.tga'), (232, 464))
    images['gallery'] = canvas(lib.read('ui/menu/qcym/background.tga'),border)
    images['minigames'] = canvas(lib.read('ui/menu/bbty/background.tga'),border)
    mini = Image.new('RGBA', (250, 151))
    # The chooser uses the original preview cards and their calligraphic titles.
    for index, name in enumerate(('jd', 'hx')):
        mini.alpha_composite(fit(lib.read(f'ui/menu/bbty/xyx_{name}.tga'), (114, 147)), (index*125, 0))
    images['mini_cards'] = mini
    back = Image.new('RGBA', (78, 29))
    for state in range(3):
        back.alpha_composite(fit(lib.read(f'ui/menu/sub_exit{state}.tga'), (26, 29)), (state*26, 0))
    images['back'] = back
    movie_paths = sorted((source/'movie').glob('*.p3v'), key=lambda p: (p.stem != 'pal3op', p.stem))
    if len(movie_paths) != 52:
        raise ValueError('Expected all 52 converted original movies')
    thumbs = Image.new('RGBA', (312, 203))
    movies = []
    for index, path in enumerate(movie_paths):
        thumbnail, frame = movie_thumbnail(path)
        thumbs.alpha_composite(thumbnail, ((index%8)*39, (index//8)*29))
        movies.append(dict(name=path.stem, thumbnail_frame=frame, sha256=hashlib.sha256(path.read_bytes()).hexdigest()))
    images['thumbnails'] = thumbs
    source_digest = hashlib.sha256(lib.tli + json.dumps(lib.used, sort_keys=True).encode()).digest()
    args.preview.mkdir(parents=True, exist_ok=True)
    entries, records = [], []
    for name, image in images.items():
        path = f'ui/title/{name}.p3i'
        data = pack_image(image, source_digest)
        b.write_atomic(output/path, encode_storage_blob(data))
        image.save(args.preview/(name+'.png'))
        entries.append(b.ManifestInput(6, path, data))
        records.append(dict(path=path, dimensions=list(image.size), sha256=hashlib.sha256(data).hexdigest()))
    manifest = b.upsert_manifest_entries((source/'manifest.p3m').read_bytes(), entries)
    b.write_atomic(output/'manifest.p3m', manifest)
    # The same generated rectangles drive blitting and native touch hit tests.
    lines = ['/* Generated by tools/extract_title_resources.py from retail UI coordinates. */',
        'static const pal3_front_rect_t pal3_front_buttons[6] = {']
    lines += ['    {'+', '.join(map(str, rect))+'},' for rect in button_rects]
    lines += ['};', 'static const pal3_front_rect_t pal3_front_logo = {'+', '.join(map(str, (*logo_rect, 0, 0)))+'};',
        'static const pal3_front_rect_t pal3_front_clouds[4] = {']
    lines += ['    {0, 0, '+', '.join(map(str, (w, h, x, y)))+'},' for x, y, w, h in cloud_rects]
    lines += ['};', 'static const char *const pal3_front_movies[52] = {']
    lines += ['    "'+movie['name']+'",' for movie in movies]
    lines += ['};', '']
    (ROOT/'include/pal3_title_layout.inc').write_text('\n'.join(lines), encoding='utf-8')
    preview = images['landscape'].copy()
    preview.alpha_composite(images['frame'])
    preview.alpha_composite(images['logo'], logo_rect[:2])
    for index, (x, y, w, h, sx, sy) in enumerate(button_rects):
        sy += 144 if index == 0 else 0
        preview.alpha_composite(buttons.crop((sx, sy, sx+w, sy+h)), (x, y))
    preview.save(args.preview/'home-preview.png')
    report = dict(ok=True, resolution=[480, 272], original_canvas=[800, 600],
        layout_source='PAL3 retail main-menu constructor 0x44c2e0..0x44c6d4; six controls 0xa1..0xa6',
        install=str(install), source=str(source), output=str(output),
        base_manifest_sha256=hashlib.sha256((source/'manifest.p3m').read_bytes()).hexdigest(),
        manifest_sha256=hashlib.sha256(manifest).hexdigest(),
        texture_library_sha256=hashlib.sha256(lib.tli).hexdigest(),
        originals=lib.used, images=records, movies=movies,
        button_rects=button_rects, alpha_format='RGB565 plus 8-bit original coverage',
        gallery_note='Thumbnails sampled from the corresponding original video; all videos available locally',
        animation_note='H1 cloud drift and short taiji reveal; original artwork, adapted animation timing')
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(dict(ok=True, images=len(records), movies=len(movies), manifest_sha256=report['manifest_sha256'])), flush=True)


if __name__ == '__main__':
    main()
