"""Embed the owner's original 18 title clouds and two foreground mountains."""
from pathlib import Path
import argparse
import hashlib
import json
import sys
from extract_title_resources import RetailLibrary, SCALE, fit, b

ROOT = Path(__file__).resolve().parents[1]
ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument('--install', type=Path, required=True)
ap.add_argument('--lzo', type=Path)
ap.add_argument('--output', type=Path, default=ROOT/'include/pal3_title_cloud_art.inc')
ap.add_argument('--report', type=Path, default=ROOT/'build/title-cloud-research/artwork.json')
args = ap.parse_args()
archive = b.CpkArchive(args.install/'basedata/basedata.cpk', b.LzoDecoder(b.locate_lzo(args.lzo)))
library = RetailLibrary(archive)
lines = ['/* Generated from original PAL3 UI; RGB565 with original alpha coverage. */']
records = []
names = [f'yun{i}' for i in range(18)] + ['mountaina', 'mountainb']
total = 0
for index, name in enumerate(names):
    original = library.read(f'ui/menu/{name}.tga')
    size = (150,105) if name == 'mountaina' else tuple(round(v*SCALE) for v in original.size)
    image = fit(original, size)
    width, height = image.size
    colors, alpha = [], []
    for red, green, blue, coverage in image.getdata():
        colors.append(((red>>3)<<11)|((green>>2)<<5)|(blue>>3))
        alpha.append(coverage)
    for kind, values, ctype in [('pixels', colors, 'u16'), ('alpha', alpha, 'u8')]:
        lines.append(f'static const {ctype} title_cloud_{index}_{kind}[] = {{')
        for start in range(0,len(values),24):
            lines.append('    '+','.join(str(v) for v in values[start:start+24])+',')
        lines.append('};')
    lines.append(f'static const pal3_image_info_disk_t title_cloud_{index}_info = '
                 f'{{{width},{height},{width*2},{width},1,3}};')
    total += width*height*3
    records.append(dict(name=name, original_size=original.size, size=image.size,
                        rgba_sha256=hashlib.sha256(original.tobytes()).hexdigest(),
                        alpha_range=image.getchannel('A').getextrema()))
lines.append('static const u16 title_cloud_original_width[18] = {'+
             ','.join(str(r['original_size'][0]) for r in records[:18])+'};')
lines.append('static const pal3_image_asset_t title_cloud_art[20] = {')
for index in range(20):
    lines.append(f'    {{.info=&title_cloud_{index}_info,.pixels=title_cloud_{index}_pixels,'
                 f'.alpha=title_cloud_{index}_alpha,.alpha_size=sizeof(title_cloud_{index}_alpha)}},')
lines.append('};\n')
args.output.parent.mkdir(parents=True,exist_ok=True)
args.output.write_text('\n'.join(lines), encoding='utf-8')
report = dict(ok=True, images=records, bytes=total, originals=library.used,
              output_sha256=hashlib.sha256(args.output.read_bytes()).hexdigest(),
              palette='RGB565 + original alpha8', resources_changed=False)
args.report.parent.mkdir(parents=True, exist_ok=True)
args.report.write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
print(json.dumps(dict(ok=True, images=len(records), bytes=total)))
