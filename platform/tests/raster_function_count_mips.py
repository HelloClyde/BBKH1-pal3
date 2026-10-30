"""Count the actual raster functions from complete production BDA images.

PC-only direct function calls with modeled RAM/ABI. No H1 interface is used.
This avoids constant propagation in toy probe translation units. Counts are
guest instructions, never hardware cycles or FPS.
"""
from pathlib import Path
import argparse,hashlib,json,os,struct,sys
os.environ['PAL3_MXU_MODEL']='native'
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tests'))
from mips_smoke import Machine
from pal3_mxu_native_model import InstructionCounter
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_A1,UC_MIPS_REG_A2,UC_MIPS_REG_A3,UC_MIPS_REG_SP,UC_MIPS_REG_RA,UC_MIPS_REG_PC

def run(bda,label,family='auto'):
    meta=json.loads(bda.with_suffix('.build.json').read_text());payload=bda.read_bytes()[30812:]
    assert hashlib.sha256(bda.read_bytes()).hexdigest()==meta['sha256']
    m=Machine(bda,files={},path=None);records=[]
    renderer,pixels,depth,tile,base,dx,dy=0x81100000,0x81101000,0x81102000,0x81110000,0x81109000,0x81109100,0x81109200
    m.write(renderer,struct.pack('<2I',pixels,depth)+bytes(512))
    m.write(tile,struct.pack('<16384H',*((i*65521)&65535 for i in range(16384))))
    m.write(base,struct.pack('<3I',100*65536+12345,13579,76543));m.write(dx,struct.pack('<3I',100,237891,(-537511)&0xffffffff));m.write(dy,bytes(12))
    sp=(meta['symbols']['__app_stack_top']-256)&~15;stop=0x83fffffc
    for size in (64,128):
        symbol=('pal3_plane_half_raw'+str(size) if family=='raw' else
            ('pal3_plane_half_tiled_uv'+str(size) if 'pal3_plane_half_tiled_uv64' in meta['symbols'] else
             ('pal3_plane_half_tiled_uv' if 'pal3_plane_half_tiled_uv' in meta['symbols'] else 'pal3_plane_half_tiled')))
        assert symbol in meta['symbols']
        canonical=[(i*65521)&65535 for i in range(size*size)]
        tiled=[0]*(size*size)
        for y in range(size):
            for x in range(size):tiled[(x&7)|((x&~7)<<3)|((y&7)<<3)|((y&~7)*size)]=canonical[y*size+x]
        m.write(tile,struct.pack('<'+str(size*size)+'H',*(canonical if family=='raw' else tiled)))
        for n in (16,32,64,128,256,480):
            for mask in range(16):
                initial=struct.pack('<480H',*((i*17)&65535 for i in range(480)))
                initial_z=struct.pack('<480H',*(65535 if mask&(1<<(i&3)) else 100 for i in range(480)))
                m.write(pixels,initial);m.write(depth,initial_z)
                m.write(sp,bytes(16)+struct.pack('<9I',n*65536,0,0,base,dx,dy,0,tile,size))
                for reg,value in [(UC_MIPS_REG_A0,renderer),(UC_MIPS_REG_A1,0),(UC_MIPS_REG_A2,1),(UC_MIPS_REG_A3,0),(UC_MIPS_REG_SP,sp),(UC_MIPS_REG_RA,stop)]:m.uc.reg_write(reg,value)
                counter=InstructionCounter(m,payload)
                m.uc.emu_start(meta['symbols'][symbol],stop,count=100000)
                count=counter.stop();assert m.uc.reg_read(UC_MIPS_REG_PC)==stop
                output=m.read(pixels,960)+m.read(depth,960)
                assert output[n*2:960]==initial[n*2:] and output[960+n*2:]==initial_z[n*2:]
                records.append(dict(size=size,n=n,mask=mask,instructions=count,color_depth_sha256=hashlib.sha256(output).hexdigest(),symbol=symbol))
    return dict(label=label,sha256=meta['sha256'],records=records)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--baseline',type=Path,required=True);p.add_argument('--candidate',type=Path,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    baseline,candidate=run(a.baseline,'baseline'),run(a.candidate,'candidate','raw' if 'pal3_plane_half_raw64' in json.loads(a.candidate.with_suffix('.build.json').read_text())['symbols'] else 'auto')
    assert len(baseline['records'])==len(candidate['records'])==192
    for b,c in zip(baseline['records'],candidate['records']):
        assert (b['size'],b['n'],b['mask'],b['color_depth_sha256'])==(c['size'],c['n'],c['mask'],c['color_depth_sha256']),(b,c)
    summary=[]
    for n in (16,32,64,128,256,480):
        row={'n':n}
        for mask in (0,5,15):
            b=sum(x['instructions'] for x in baseline['records'] if x['n']==n and x['mask']==mask)
            c=sum(x['instructions'] for x in candidate['records'] if x['n']==n and x['mask']==mask)
            row[str(mask)]=dict(baseline=b,candidate=c,ratio=round(c/b,4))
        summary.append(row)
    result=dict(ok=True,hardware_verified=False,kind='Actual full-BDA functions, guest instructions; no timing claim',baseline=baseline,candidate=candidate,summary=summary)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(summary,indent=2))
if __name__=='__main__':main()
