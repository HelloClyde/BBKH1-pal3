"""Execute the actual MXU leaves with an independent instruction model."""
from pathlib import Path
import argparse, json, os, struct, sys, time

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tests'))
from mips_smoke import Machine
from unicorn.mips_const import UC_MIPS_REG_PC

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--bda',type=Path,default=ROOT/'build/mxu-idct-probe/H1PAL3.bda')
    p.add_argument('--timeout',type=float,default=120)
    args=p.parse_args();bda=args.bda.resolve()
    meta=json.loads(bda.with_suffix('.build.json').read_text(encoding='utf-8'))
    m=Machine(bda,files={},path=None);started=time.monotonic()
    while not m.finished and time.monotonic()-started<args.timeout:
        m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=5_000_000,count=0)
    result=struct.unpack('<I',m.read(meta['symbols']['pal3_accel_probe_result'],4))[0]
    checks=struct.unpack('<I',m.read(meta['symbols']['pal3_accel_probe_checks'],4))[0]
    model=os.environ.get('PAL3_MXU_MODEL','python')
    isa=os.environ.get('PAL3_MXU_ISA','mxu1')
    report=dict(ok=m.finished and result==0x600d,result=result,checks=checks,model=model,isa=isa,target_compatible=isa=='mxu1',
        seconds=time.monotonic()-started,mxu_operations=m.mxu['operations'] if m.mxu else 0,
        mxu_calls=m.mxu['calls'] if m.mxu else 0,sha256=meta['sha256'],hardware_verified=False,
        kind='Actual MIPS instructions; independent MXU lane model; no timing claim')
    (bda.parent/('verification-'+model+'.json')).write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(report,indent=2))
    if not report['ok']:raise SystemExit(1)

if __name__=='__main__':main()
