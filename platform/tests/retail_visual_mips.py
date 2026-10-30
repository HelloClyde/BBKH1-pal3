"""Run production retail presentation code against a read-only owner pack.

This CPU/controller model is an offline regression, never H1 FPS evidence.
The isolated fixture must never be deployed to the physical device.
"""
from pathlib import Path
import argparse,json,os,struct,subprocess,sys,time
os.environ['PAL3_MXU_MODEL']='native'
from gameplay_mips import Pal3Machine,ROOT
from clock_game_mips import ClockRegisterModel
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_V0
class Retail(ClockRegisterModel,Pal3Machine):
    def __init__(self,*args):self.seen=set();super().__init__(*args)
    def event(self,code,key,*args):
        phase=struct.unpack('<I',self.read(self.meta['symbols']['pal3_retail_phase'],4))[0]
        if phase and phase not in self.seen:self.seen.add(phase);self.capture('retail-'+str(phase))
        self.word(code,-1);self.word(key,-1);return 0
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--resources',type=Path,required=True);p.add_argument('--output-dir',type=Path,required=True)
    p.add_argument('--no-build',action='store_true');a=p.parse_args();out=a.output_dir.resolve();out.mkdir(parents=True,exist_ok=True)
    if not a.no_build:
        cmd=[sys.executable,str(ROOT/'tools/build.py'),'--toolchain',str(ROOT.parent/'.tools/toolchain/bin'),'--output-dir',str(out),'--no-dist']
        for source in sorted((ROOT/'src').glob('*.c')):
            if source.name not in ('main.c','platform_bbk.c','renderer.c','sce_vm.c'):cmd+=['--source',str(source)]
        cmd+=['--source',str(ROOT/'platform/tests/retail_visual_probe.c')];subprocess.run(cmd,check=True)
    m=Retail(out/'H1PAL3.bda',a.resources,out,'fixture',20);error=None
    try:
        while not m.finished and time.monotonic()-m.started<480:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10000000,count=100000000)
        result=struct.unpack('<I',m.read(m.meta['symbols']['pal3_retail_result'],4))[0]
        assert m.finished and result==0x600d and m.uc.reg_read(UC_MIPS_REG_V0)==0,(m.finished,result)
        assert not m.allocations and not m.handles and not m.gui_active
        assert set([1,2,3,4,5,11,12,13,14,15,16,21,22,23,24,51,52,53,54,55,56,57,70,71,72,73,74,75,76,77,91,92,93,94]).issubset(m.seen),m.seen
    except Exception as e:error=str(e)
    checks=struct.unpack('<12I',m.read(m.meta['symbols']['pal3_retail_checks'],48))
    report=dict(ok=error is None,error=error,sha256=m.meta['sha256'],hardware_verified=False,
        checks=checks,phases=sorted(m.seen),seconds=time.monotonic()-m.started)
    (out/'verification.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf8')
    (out/'game.log').write_text(m.log(),encoding='utf8');print(json.dumps(report,indent=2),flush=True)
    if error:raise SystemExit(1)
if __name__=='__main__':main()
