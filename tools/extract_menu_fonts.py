"""Extract H1 menu glyphs from the owner's original PAL3 TFT font, without a system-font substitute."""
from pathlib import Path
import argparse
import hashlib
import json
import mmap
import struct
import sys
import io

from PIL import Image,ImageChops

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/legacy_assets'))
import build_assets as b
from pack_asset_bundle import parse_asset_bundle, bundle_path_hash
from pack_font import decode_font_pack
from pal3_storage import decode_storage_blob


def decode_tft(raw):
    magic, version, size, bits, count = struct.unpack_from('<4s4I', raw)
    if magic != b'TNFT' or version != 1 or bits != 1 or size not in (12, 16, 20, 24) or count != 65536:
        raise ValueError('Unsupported original TFT header')
    stride = size * size // 8
    if len(raw) != 20 + count * stride:
        raise ValueError('Truncated original TFT glyphs')
    return size, stride


def glyph(raw, codepoint, output_size, ascii_atlas=None, number_atlas=None):
    size, stride = decode_tft(raw)
    data = raw[20 + codepoint * stride:20 + (codepoint + 1) * stride]
    image = Image.new('L', (size, size))
    # The engine's TFT stores a continuous LSB-first bit stream, including
    # 12-point rows which do not start on a byte boundary.
    image.putdata([255 if data[i // 8] & (1 << (i % 8)) else 0 for i in range(size * size)])
    if codepoint < 128 and ascii_atlas is not None:
        if codepoint==32:
            image=Image.new('L',((output_size+1)//2,output_size))
        else:
            # gbengine's texture font starts at '!': sixteen 16x24 cells
            # per row. Its numeric font has four columns and three rows.
            index=codepoint-33
            cell=ascii_atlas.crop((index%16*16,index//16*24,index%16*16+16,index//16*24+24))
            if 48<=codepoint<=57 and number_atlas is not None:
                index=codepoint-48
                cell=number_atlas.crop((index%4*32,round(index//4*128/3),
                                        index%4*32+32,round((index//4+1)*128/3)))
            image=ImageChops.multiply(cell.convert('L'),cell.getchannel('A'))
            image=image.resize(((output_size+1)//2,output_size),Image.Resampling.BOX)
        padded=Image.new('L',(output_size,output_size));padded.paste(image,(0,0));image=padded
    elif codepoint < 128:
        # TFT contains a full square for ASCII too. The H1's numeric columns
        # use half cells, so reduce the entire glyph into that cell before
        # padding; advancing a half cell over a full-width bitmap overlaps.
        image = image.resize(((output_size + 1) // 2, output_size), Image.Resampling.BOX)
        padded = Image.new('L', (output_size, output_size))
        padded.paste(image, (0, 0))
        image = padded
    else:
        image = image.resize((output_size, output_size), Image.Resampling.BOX)
    result = bytearray()
    for y in range(output_size):
        for x in range(0, output_size, 2):
            a = (image.getpixel((x, y)) * 15 + 127) // 255
            b = (image.getpixel((x + 1, y)) * 15 + 127) // 255 if x + 1 < output_size else 0
            result.append((a << 4) | b)
    return bytes(result)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--install', type=Path, required=True)
    ap.add_argument('--resources', type=Path, default=ROOT / 'build/resources-movie480/PAL3')
    ap.add_argument('--codepoints', type=Path, default=ROOT/'reference/menu-codepoints.json')
    ap.add_argument('--lzo', type=Path)
    ap.add_argument('--output', type=Path, default=ROOT / 'include/pal3_menu_font.inc')
    ap.add_argument('--report', type=Path, default=ROOT / 'build/menu-text-research/font-extraction.json')
    args = ap.parse_args()
    archive = b.CpkArchive(args.install / 'basedata/basedata.cpk', b.LzoDecoder(b.locate_lzo(args.lzo)))
    source_name = 'gbdata/unicode20.tft'
    raw = archive.read(source_name)
    decode_tft(raw)
    ascii_raw=archive.read('gbdata/texfont.tga');number_raw=archive.read('gbdata/number.tga')
    ascii_atlas=Image.open(io.BytesIO(ascii_raw)).convert('RGBA')
    number_atlas=Image.open(io.BytesIO(number_raw)).convert('RGBA')
    if ascii_atlas.size!=(256,256) or number_atlas.size!=(128,128):
        raise ValueError('Unexpected original ASCII/numeric font atlas')
    font=b''
    if args.codepoints.is_file():
        old=json.loads(args.codepoints.read_text(encoding='utf-8'))
    else:
        with (args.resources / 'PAL3.PAK').open('rb') as stream:
            with mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
                index = {key: (offset, length) for key, offset, length in parse_asset_bundle(data)}
                offset, length = index[bundle_path_hash('ui/game/font.p3f')]
                font = decode_storage_blob(data[offset:offset + length])
                _, _, old, _ = decode_font_pack(font)
    codepoints = sorted(set(old) | set(range(32, 127)))
    if codepoints[-1] >= 65536:
        raise ValueError('Menu needs a character outside the original TFT')
    lines = ['/* Generated by tools/extract_menu_fonts.py from the owner\'s original PAL3 TFT. */']
    reports = []
    for size in (9, 10):
        pixels = b''.join(glyph(raw, cp, size,ascii_atlas,number_atlas) for cp in codepoints)
        stride = ((size + 1) // 2) * size
        lines += [f'static const pal3_font_info_disk_t menu_font_{size}_info = '
                  f'{{{len(codepoints)}u,{size}u,{size}u,{(size + 1) // 2}u,{stride}u,PAL3_FONT_ALPHA4}};',
                  f'static const pal3_font_glyph_disk_t menu_font_{size}_glyphs[] = {{']
        lines += [f'    {{{cp}u,{i * stride}u}},' for i, cp in enumerate(codepoints)]
        lines += ['};', f'static const u8 menu_font_{size}_pixels[] = {{']
        lines += ['    ' + ','.join(f'0x{v:02x}' for v in pixels[i:i + 24]) + ',' for i in range(0, len(pixels), 24)]
        lines += ['};', f'static const pal3_font_asset_t menu_font_{size} = {{',
                  f'    .info=&menu_font_{size}_info, .glyphs=menu_font_{size}_glyphs,',
                  f'    .bitmaps=menu_font_{size}_pixels, .glyph_count={len(codepoints)}u, .bitmap_size={len(pixels)}u',
                  '};']
        reports.append(dict(size=size, glyphs=len(codepoints), bitmap_bytes=len(pixels),
                            bitmap_sha256=hashlib.sha256(pixels).hexdigest()))
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    report = dict(ok=True, original_path=source_name, original_size=20,
                  original_sha256=hashlib.sha256(raw).hexdigest(),
                  original_ascii_path='gbdata/texfont.tga',original_ascii_sha256=hashlib.sha256(ascii_raw).hexdigest(),
                  original_number_path='gbdata/number.tga',original_number_sha256=hashlib.sha256(number_raw).hexdigest(),
                  coverage='4-bit area coverage; retail TFT Chinese, texture-font ASCII and original numeric glyphs',
                  previous_font_sha256=hashlib.sha256(font).hexdigest(), sizes=reports,
                  output_sha256=hashlib.sha256(args.output.read_bytes()).hexdigest(),
                  resources_changed=False)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(report, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    main()
