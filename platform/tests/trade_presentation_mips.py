"""Offline regression of the production trade/emote/mouse presentation.

This modeled controller fixture is never deployed and never proves H1 FPS.
"""
from pathlib import Path
import argparse,json,os,struct,subprocess,sys,time
os.environ['PAL3_MXU_MODEL']='native'
from gameplay_mips import Pal3Machine,ROOT
import gameplay_mips
from clock_game_mips import ClockRegisterModel
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_V0
class Trade(ClockRegisterModel,Pal3Machine):
    def __init__(self,*args):self.seen=set();super().__init__(*args)
    def event(self,code,key,*args):
        phase=struct.unpack('<I',self.read(self.meta['symbols']['pal3_trade_phase'],4))[0]
        if phase and phase not in self.seen:self.seen.add(phase);self.capture('trade-'+str(phase))
        self.word(code,-1);self.word(key,-1);return 0
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--resources',type=Path,required=True);p.add_argument('--output-dir',type=Path,required=True)
    p.add_argument('--drive',choices=['A','B'],default='A')
    p.add_argument('--no-build',action='store_true');a=p.parse_args();out=a.output_dir.resolve();out.mkdir(parents=True,exist_ok=True)
    if not a.no_build:
        cmd=[sys.executable,str(ROOT/'tools/build.py'),'--toolchain',str(ROOT.parent/'.tools/toolchain/bin'),'--output-dir',str(out),'--no-dist']
        for source in sorted((ROOT/'src').glob('*.c')):
            if source.name not in ('main.c','platform_bbk.c','renderer.c','sce_vm.c'):cmd+=['--source',str(source)]
        cmd+=['--source',str(ROOT/'platform/tests/trade_presentation_probe.c')];subprocess.run(cmd,check=True)
    gameplay_mips.PREFIX=a.drive+gameplay_mips.PREFIX[1:]
    m=Trade(out/'H1PAL3.bda',a.resources,out,'fixture',20);error=None;result=0
    try:
        while not m.finished and time.monotonic()-m.started<360:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10000000,count=100000000)
        result=struct.unpack('<I',m.read(m.meta['symbols']['pal3_trade_result'],4))[0]
        assert m.finished and result==0x600d and m.uc.reg_read(UC_MIPS_REG_V0)==0,(m.finished,result)
        assert not m.allocations and not m.handles and not m.gui_active
        assert m.read(m.meta['symbols']['g_resource_drive'],1)==a.drive.encode('ascii')
        assert set(range(1,10))|set(range(11,22))<=m.seen,m.seen
    except Exception as e:error=str(e)
    report=dict(ok=error is None,error=error,result=result,sha256=m.meta['sha256'],hardware_verified=False,resource_drive=a.drive,
        checks=struct.unpack('<16I',m.read(m.meta['symbols']['pal3_trade_checks'],64)),phases=sorted(m.seen),seconds=time.monotonic()-m.started)
    (out/'verification.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf8')
    (out/'game.log').write_text(m.log(),encoding='utf8');print(json.dumps(report,indent=2),flush=True)
    if error:raise SystemExit(1)
if __name__=='__main__':main()
