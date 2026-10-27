"""Extract the owner's original compass into a small private H1 bitmap."""
from pathlib import Path
import argparse, hashlib, io, json, sys
from PIL import Image
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pal3_formats import CpkArchive,LzoDecoder
from pal3_convert import locate_lzo

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--install',type=Path,required=True)
    ap.add_argument('--lzo',type=Path)
    ap.add_argument('--output',type=Path,default=ROOT/'private/generated/pal3_field_art.inc')
    ap.add_argument('--report',type=Path,default=ROOT/'private/field-art.json')
    args=ap.parse_args()
    archive=CpkArchive(args.install/'basedata/basedata.cpk',LzoDecoder(locate_lzo(args.lzo)))
    source=archive.read('ui/scene/map/compass.tga')
    im=Image.open(io.BytesIO(source)).convert('RGBA')
    if im.size!=(64,64):raise ValueError('Unexpected retail compass dimensions')
    rgba=list(im.getdata())
    lines=['/* Original PAL3 compass at its native 64x64 size; private retail artwork. */']
    for name,ctype,values in (
        ('pixels','u16',[((r>>3)<<11)|((g>>2)<<5)|(b>>3) for r,g,b,a in rgba]),
        ('alpha','u8',[a for r,g,b,a in rgba])):
        lines += [f'static const {ctype} field_compass_{name}[4096]={{']
        lines += [','.join(str(x) for x in values[i:i+24])+',' for i in range(0,len(values),24)]
        lines += ['};']
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text('\n'.join(lines)+'\n',encoding='utf-8')
    report=dict(source='ui/scene/map/compass.tga',source_sha256=hashlib.sha256(source).hexdigest(),
                original_size=[64,64],size=[64,64],bytes=12288,
                output_sha256=hashlib.sha256(args.output.read_bytes()).hexdigest())
    args.report.parent.mkdir(parents=True,exist_ok=True)
    args.report.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(report))
if __name__=='__main__':main()
