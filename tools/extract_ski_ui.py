"""Extract the original skiing clock and Chinese numeral artwork for H1.

The retail 800x600 layout uses clock RECT(681,0,800,92), and numeral
RECTs(729,16,761,40)/(729,40,761,64), at PAL3 v1.04 0x531f50.
Only private generated art is written; installed resource packs stay intact.
"""
from pathlib import Path
import argparse,hashlib,io,json,sys
from PIL import Image
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pal3_formats import CpkArchive,LzoDecoder
from pal3_convert import locate_lzo

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--install',type=Path,required=True);p.add_argument('--lzo',type=Path)
    p.add_argument('--output',type=Path,default=ROOT/'private/generated/pal3_ski_ui_art.inc')
    p.add_argument('--report',type=Path,default=ROOT/'private/ski-ui.json');a=p.parse_args()
    archive=CpkArchive(a.install/'basedata/basedata.cpk',LzoDecoder(locate_lzo(a.lzo)))
    records=[];lines=['/* Original PAL3 skiing clock and numeral sprites; private artwork. */']
    for index in range(11):
        name='subgame/skee/skeetimebk.tga' if index==0 else f'subgame/appraise/number/{index-1}.tga'
        raw=archive.read(name);original=Image.open(io.BytesIO(raw)).convert('RGBA')
        size=(72,55) if index==0 else (19,14)
        im=original.resize(size,Image.Resampling.LANCZOS);rgba=list(im.getdata());w,h=size
        for suffix,ctype,values in (
            ('pixels','u16',[((r>>3)<<11)|((g>>2)<<5)|(b>>3) for r,g,b,alpha in rgba]),
            ('alpha','u8',[alpha for r,g,b,alpha in rgba])):
            lines.append(f'static const {ctype} ski_ui_{index}_{suffix}[]={{')
            lines += [','.join(str(v) for v in values[n:n+24])+',' for n in range(0,len(values),24)]
            lines.append('};')
        lines.append(f'static const pal3_image_info_disk_t ski_ui_{index}_info={{{w},{h},{w*2},{w},1,3}};')
        records.append(dict(path=name,source_sha256=hashlib.sha256(raw).hexdigest(),original_size=list(original.size),size=list(size)))
    lines.append('static const pal3_image_asset_t ski_ui_art[11]={')
    for index in range(11):
        lines.append(f'{{.info=&ski_ui_{index}_info,.pixels=ski_ui_{index}_pixels,.alpha=ski_ui_{index}_alpha,.alpha_size=sizeof(ski_ui_{index}_alpha)}},')
    lines.append('};')
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text('\n'.join(lines)+'\n',encoding='utf-8')
    report=dict(images=records,clock_original_rect=[681,0,800,92],
                digits_original_rects=[[729,16,761,40],[729,40,761,64]],
                reference_function='PAL3 v1.04 0x531f50',countdown_seconds=59,
                bytes=3*(72*55+10*19*14),output_sha256=hashlib.sha256(a.output.read_bytes()).hexdigest())
    a.report.parent.mkdir(parents=True,exist_ok=True);a.report.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(dict(ok=True,images=11,bytes=report['bytes'])),flush=True)
if __name__=='__main__':main()
