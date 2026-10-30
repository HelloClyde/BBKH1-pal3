"""Offline retail-room regression. This isolated BDA is never a hardware app."""
from pathlib import Path
import argparse,json,os,struct,subprocess,sys,time
os.environ['PAL3_MXU_MODEL']='native'
from gameplay_mips import Pal3Machine,ROOT
from clock_game_mips import ClockRegisterModel
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_V0
class Interior(ClockRegisterModel,Pal3Machine):
    def __init__(self,*args):
        self.seen=set();super().__init__(*args)
    def event(self,code,key,*args):
        phase=struct.unpack('<I',self.read(self.meta['symbols']['pal3_indoor_phase'],4))[0]
        if phase and phase not in self.seen:
            self.seen.add(phase);self.capture('room-'+str(phase))
        self.word(code,-1);self.word(key,-1);return 0
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--resources',type=Path,required=True);p.add_argument('--output-dir',type=Path,required=True)
    p.add_argument('--no-build',action='store_true');a=p.parse_args();out=a.output_dir.resolve();out.mkdir(parents=True,exist_ok=True)
    if not a.no_build:
        cmd=[sys.executable,str(ROOT/'tools/build.py'),'--toolchain',str(ROOT.parent/'.tools/toolchain/bin'),'--output-dir',str(out),'--no-dist']
        for s in sorted((ROOT/'src').glob('*.c')):
            if s.name not in ('main.c','platform_bbk.c','renderer.c'):cmd+=['--source',str(s)]
        cmd+=['--source',str(ROOT/'platform/tests/indoor_scene_probe.c')];subprocess.run(cmd,check=True)
    m=Interior(out/'H1PAL3.bda',a.resources,out,'fixture',10);error=None
    try:
        while not m.finished and time.monotonic()-m.started<300:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10000000,count=100000000)
        result=struct.unpack('<I',m.read(m.meta['symbols']['pal3_indoor_result'],4))[0]
        assert m.finished and result==0x600d and m.uc.reg_read(UC_MIPS_REG_V0)==0,(m.finished,result)
        assert not m.allocations and not m.handles and not m.gui_active
        assert len(m.seen)==9,m.seen
    except Exception as e:error=str(e)
    v=struct.unpack('<27I',m.read(m.meta['symbols']['pal3_indoor_coverage'],108))
    rows=[dict(red_pixels=v[i*3],visible=v[i*3+1],corner_color=v[i*3+2]) for i in range(9)]
    if error is None and not all(r['red_pixels']>500 and r['visible']*100>=r['red_pixels']*99 and r['corner_color']==0 for r in rows):
        error='Indoor couplets are occluded or the empty background is not black'
    report=dict(ok=error is None,error=error,sha256=m.meta['sha256'],hardware_verified=False,coverage=rows,seconds=time.monotonic()-m.started)
    (out/'verification.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    (out/'game.log').write_text(m.log(),encoding='utf-8');print(json.dumps(report,indent=2),flush=True)
    if error:raise SystemExit(1)
if __name__=='__main__':main()
