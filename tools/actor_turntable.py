"""Render unmodified standing poses through the production actor renderer.

This is a host geometry/appearance diagnostic, not physical H1 performance.
"""
import argparse,json,os,struct,subprocess,sys
from pathlib import Path
from PIL import Image,ImageDraw
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'));sys.path.insert(0,str(ROOT/'tools'))
from pal3_storage import decode_storage_blob
from actor_uv import canonicalize

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--resources',type=Path,default=ROOT/'build/resources-title/PAL3')
    ap.add_argument('--output',type=Path,default=ROOT/'build/actor-shape-audit')
    args=ap.parse_args();out=args.output;out.mkdir(parents=True,exist_ok=True)
    env=os.environ.copy();env['PATH']='C:/msys64/ucrt64/bin;'+env['PATH']
    exe=out/'turntable.exe'
    subprocess.run(['C:/msys64/ucrt64/bin/gcc.exe','-O2','-flto','-ffunction-sections','-fdata-sections',
        '-Wno-pointer-to-int-cast','-DH1PAL3_NATIVE=1','-DPAL3_NORMALIZED_ACTOR_FACING=1',
        '-I'+str(ROOT/'platform'),'-I'+str(ROOT/'include'),str(ROOT/'tests/actor_turntable.c'),
        '-Wl,--gc-sections','-o',str(exe)],env=env,check=True,capture_output=True)
    sheet=Image.new('RGB',(8*170,2*220),(32,32,32));draw=ImageDraw.Draw(sheet);rows=[]
    for row,action in enumerate(('J01','C01')):
        name='101_'+action;path=out/(name+'.p3a')
        path.write_bytes(canonicalize(decode_storage_blob((args.resources/'role'/(name+'.p3a')).read_bytes())))
        run=subprocess.run([str(exe),str(path),str(out/name)],env=env,check=True,capture_output=True,text=True)
        for line in run.stdout.splitlines():
            view,l,t,r,b=map(int,line.split());raw=(out/(name+'-'+str(view)+'.rgb565')).read_bytes()
            rgb=bytearray()
            for (v,) in struct.iter_unpack('<H',raw):rgb.extend((((v>>11)&31)*255//31,((v>>5)&63)*255//63,(v&31)*255//31))
            im=Image.frombytes('RGB',(480,272),bytes(rgb));im.save(out/(name+'-'+str(view)+'.png'))
            sheet.paste(im.crop((155,35,325,225)),(view*170,row*220+25))
            draw.text((view*170+5,row*220+5),name+' '+str(view*45)+' deg',fill='white')
            rows.append(dict(action=action,yaw_degrees=view*45,bounds=[l,t,r,b],width=r-l+1,height=b-t+1))
    sheet.save(out/'standing-turntable.png')
    (out/'standing-turntable.json').write_text(json.dumps(dict(scope='host production rasterizer, square-pixel camera',views=rows),indent=2)+'\n')
    print(json.dumps(rows))
if __name__=='__main__':main()
