"""Extract the owner's original sword-flight button into private build input."""
from pathlib import Path
import argparse
import hashlib
import json
import sys
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT / 'tools/legacy_assets')]
from pal3_formats import CpkArchive, LzoDecoder
from pal3_convert import locate_lzo
from extract_title_resources import RetailLibrary


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--install', type=Path, required=True)
    ap.add_argument('--lzo', type=Path)
    ap.add_argument('--output', type=Path, default=ROOT / 'private/generated/pal3_sword_flight_art.inc')
    ap.add_argument('--report', type=Path, default=ROOT / 'private/sword-flight.json')
    args = ap.parse_args()
    archive = CpkArchive(args.install / 'basedata/basedata.cpk', LzoDecoder(locate_lzo(args.lzo)))
    library = RetailLibrary(archive)
    lines = ['/* Original sword-flight button; private licensed artwork. */']
    sources = []
    for index in range(2):
        name = f'ui/gamemainui/sword/yjfx{index}.tga'
        original = library.read(name)
        # Native control 0x4ABB91: rect (506,28)-(619,100), padded TLI bitmap.
        image = original.crop((0, original.height - 72, 113, original.height))
        image = image.resize((68, 44), Image.Resampling.LANCZOS)
        rgba = list(image.getdata())
        for suffix, ctype, values in (
            ('pixels', 'u16', [((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3) for r, g, b, a in rgba]),
            ('alpha', 'u8', [a for r, g, b, a in rgba])):
            lines.append(f'static const {ctype} sword_flight_{index}_{suffix}[]={{')
            lines += [','.join(str(v) for v in values[i:i+24]) + ',' for i in range(0, len(values), 24)]
            lines.append('};')
        lines.append(f'static const pal3_image_info_disk_t sword_flight_{index}_info={{68,44,136,68,1,3}};')
        sources.append(dict(name=name, original_size=original.size))
    lines.append('static const pal3_image_asset_t sword_flight_art[2]={')
    for index in range(2):
        lines.append(f'{{.info=&sword_flight_{index}_info,.pixels=sword_flight_{index}_pixels,.alpha=sword_flight_{index}_alpha,.alpha_size=sizeof(sword_flight_{index}_alpha)}},')
    lines.append('};')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text('\n'.join(lines) + '\n', encoding='utf8')
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(dict(sources=sources, libraries=library.used,
        original_enable_function='0x4A4770', sce_opcode=138,
        output_sha256=hashlib.sha256(args.output.read_bytes()).hexdigest()), indent=2), encoding='utf8')
    print('Extracted original flight button (2 states, 17952 pixel bytes).')


if __name__ == '__main__':
    main()
