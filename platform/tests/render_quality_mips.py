"""Real native renders and instruction overhead; no physical FPS claims."""
from pathlib import Path
import argparse,hashlib,json,os,struct,subprocess,sys,time
os.environ['PAL3_MXU_MODEL']='native'
from gameplay_mips import Pal3Machine,ROOT,PREFIX
from pal3_mxu_native_model import InstructionCounter
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_V0,UC_MIPS_REG_A0

NAMES=('legacy-uv','fixed-uv','light-aa','bilinear-aa','light-aa-repeat','m01-off','m01-light','m01-bilinear','system-aa-on','system-aa-off')
class QualityMachine(Pal3Machine):
    def __init__(self,bda,*args):
        super().__init__(bda,*args);self.payload=bda.with_suffix('.bin').read_bytes();self.counts={};self.hashes={};self.seen=set()
        # Install before execution: adding hooks after a warm render can leave
        # Unicorn's translated blocks uninstrumented and undercount the work.
        self.counter=InstructionCounter(self,self.payload)
        self.uc.hook_add(UC_HOOK_CODE,self.begin,begin=self.meta['symbols']['pal3_quality_begin'],end=self.meta['symbols']['pal3_quality_begin'])
        self.uc.hook_add(UC_HOOK_CODE,self.end,begin=self.meta['symbols']['pal3_quality_finish'],end=self.meta['symbols']['pal3_quality_finish'])
    def begin(self,uc,*args):
        self.phase=uc.reg_read(UC_MIPS_REG_A0)
        self.count_before=self.counter.data.cpu+self.mxu['operations']
    def end(self,*args):
        self.counts[NAMES[self.phase-1]]=self.counter.data.cpu+self.mxu['operations']-self.count_before
    def event(self,code,key,*args):
        phase=struct.unpack('<I',self.read(self.meta['symbols']['pal3_quality_done'],4))[0]
        if phase and phase not in self.seen:
            self.seen.add(phase);name=NAMES[phase-1];self.capture(name)
            self.hashes[name]=hashlib.sha256(self.read(0x82000000,480*272*4)).hexdigest()
        self.word(code,-1);self.word(key,-1);return 0

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--resources',type=Path,default=ROOT/'build/resources-movie480/PAL3')
    p.add_argument('--output-dir',type=Path,default=ROOT/'build/texture-aa-mips');p.add_argument('--define',action='append',default=[]);args=p.parse_args();out=args.output_dir.resolve();out.mkdir(parents=True,exist_ok=True)
    cmd=[sys.executable,str(ROOT/'tools/build.py'),'--output-dir',str(out),'--no-dist']
    for define in args.define:cmd+=['--define',define]
    for source in sorted((ROOT/'src').glob('*.c')):
        if source.name not in ('main.c','platform_bbk.c','renderer.c'):cmd+=['--source',str(source)]
    cmd+=['--source',str(ROOT/'platform/tests/render_quality_probe.c')];subprocess.run(cmd,check=True)
    m=QualityMachine(out/'H1PAL3.bda',args.resources,out,'fixture',100);failure=None
    try:
        while not m.finished and time.monotonic()-m.started<180:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=5_000_000,count=0)
        result=struct.unpack('<I',m.read(m.meta['symbols']['pal3_quality_result'],4))[0]
        assert m.finished and result==0x600d,('probe',result)
        assert m.hashes['legacy-uv']!=m.hashes['fixed-uv']
        assert m.hashes['light-aa']==m.hashes['light-aa-repeat'],'static scene changes with frame phase'
        assert len(m.seen)==10 and not m.handles and not m.allocations and not m.gui_active
        assert m.hashes['system-aa-on']!=m.hashes['system-aa-off']
        allowed={('B'+PREFIX[1:]+'manifest.p3m').lower(),*[f'a:\\pal3p{i:03d}.dat' for i in range(3)]}
        assert all(name.lower() in allowed for name in m.missing),m.missing
    except Exception as e:failure=repr(e)
    report=dict(ok=failure is None,error=failure,sha256=m.meta['sha256'],
        native_resolution=[480,272],pixel_hashes=m.hashes,render_instructions=m.counts,
        instruction_count_is_not_physical_timing=True,hardware_verified=False,
        leaked_handles=len(m.handles),leaked_allocations=len(m.allocations),seconds=time.monotonic()-m.started)
    if len(m.counts)>=8:
        report['m01_light_instruction_overhead_percent']=(m.counts['m01-light']/m.counts['m01-off']-1)*100
        report['m01_bilinear_instruction_overhead_percent']=(m.counts['m01-bilinear']/m.counts['m01-off']-1)*100
    (out/'verification.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8');print(json.dumps(report,indent=2),flush=True)
    if failure:raise SystemExit(1)
if __name__=='__main__':main()
