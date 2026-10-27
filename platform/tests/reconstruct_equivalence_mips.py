"""Compare actual old/new MIPS reconstruction with independent pixel values.

Instruction counts diagnose overhead; they are not a physical cycle or FPS
measurement. No H1 service or target function is replaced in these calls.
"""
import argparse,hashlib,json,os,random,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tests'))
from mips_smoke import Machine
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_A1,UC_MIPS_REG_A2,UC_MIPS_REG_A3

def execute(bda,source,residual):
    m=Machine(bda,files={},path=None)
    meta=json.loads(bda.with_suffix('.build.json').read_text(encoding='utf-8'))
    m.write(0x81000000,struct.pack('<6I',0x81200000,2,2,0,0,0))
    m.write(0x81100000,source);m.write(0x81101000,struct.pack('<384i',*residual))
    m.write(0x81200000,bytes([165])*1536)
    for r,v in zip((UC_MIPS_REG_A0,UC_MIPS_REG_A1,UC_MIPS_REG_A2,UC_MIPS_REG_A3),
                   (0x81000000,3,0x81100000,0x81101000)):m.uc.reg_write(r,v)
    count=[0]
    def increment(*args):count[0]+=1
    m.uc.hook_add(UC_HOOK_CODE,increment,begin=0x83c00020,end=0x83ffffff)
    m.uc.emu_start(meta['symbols']['h264bsdWriteOutputBlocks'],0,timeout=10_000_000,count=1_000_000)
    assert m.finished
    return m.read(0x81200000,1536),count[0]

def reference(source,residual):
    out=bytearray([165]*1536)
    for block in range(24):
        local=block if block<16 else block&3
        x=(local&1)*4+((local>>2)&1)*8
        y=((local>>1)&1)*4+((local>>3)&1)*8
        pred,stride,target,ds=(0,16,528,32) if block<16 else (256,8,1160,16) if block<20 else (320,8,1416,16)
        for row in range(4):
            for col in range(4):
                v=source[pred+(y+row)*stride+x+col]
                if residual[block*16]!=0xffffff:v+=residual[block*16+row*4+col]
                out[target+(y+row)*ds+x+col]=max(0,min(255,v))
    return bytes(out)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--before',type=Path,default=ROOT/'build/b-drive-release/H1PAL3.bda')
    p.add_argument('--after',type=Path,default=ROOT/'build/mxu-h264-release/H1PAL3.bda')
    args=p.parse_args();rng=random.Random(0x50334d58);rows=[]
    for mode in ('empty','mixed','nonempty'):
        for trial in range(12):
            source=rng.randbytes(384);residual=[rng.randrange(-512,512) for _ in range(384)]
            for b in range(24):
                if mode=='empty' or (mode=='mixed' and b%3):residual[b*16]=0xffffff
            old,old_n=execute(args.before,source,residual);new,new_n=execute(args.after,source,residual)
            assert old==new==reference(source,residual),(mode,trial)
            rows.append(dict(mode=mode,trial=trial,before_instructions=old_n,after_instructions=new_n))
    report=dict(ok=True,kind='Actual MIPS instructions; modeled MXU; not physical timing',cases=rows,
        before_sha256=hashlib.sha256(args.before.read_bytes()).hexdigest(),
        after_sha256=hashlib.sha256(args.after.read_bytes()).hexdigest())
    (args.after.parent/'reconstruction-comparison.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(json.dumps(report,indent=2))

if __name__=='__main__':main()
