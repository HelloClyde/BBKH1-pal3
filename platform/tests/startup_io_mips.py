"""Measure resource reads up to the first title frame in the complete BDA.

Read counts are modeled filesystem traffic, not physical H1 load times.
"""
from pathlib import Path
import argparse,json,time
from gameplay_mips import Pal3Machine,ROOT
from clock_game_mips import ClockRegisterModel
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A1,UC_MIPS_REG_PC

class StartupMachine(ClockRegisterModel,Pal3Machine):
    def __init__(self,*args,**kwargs):
        self.read_bytes=0;self.pack_paths=[];self.home=False
        super().__init__(*args,**kwargs)
        addr=self.meta['symbols']['pal3_pack_load']
        self.uc.hook_add(UC_HOOK_CODE,self.pack,begin=addr,end=addr)
    def pack(self,uc,*args):self.pack_paths.append(self.string(uc.reg_read(UC_MIPS_REG_A1)))
    def fread(self,ptr,size,count,handle,*args):
        n=super().fread(ptr,size,count,handle,*args);self.read_bytes+=n;return n
    def event(self,code,key,*args):
        self.event_polls+=1
        if self.stats()[2]>=1:
            self.home=True;self.uc.emu_stop()
        self.word(code,-1);self.word(key,-1);return 0

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--bda',type=Path,required=True);p.add_argument('--resources',type=Path,required=True)
    p.add_argument('--output-dir',type=Path,required=True);p.add_argument('--deferred',action='store_true')
    a=p.parse_args();a.output_dir.mkdir(parents=True,exist_ok=True)
    m=StartupMachine(a.bda,a.resources,a.output_dir,'fixture',2)
    while not m.home and time.monotonic()-m.started<180:
        m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10_000_000,count=100_000_000)
    assert m.home and 'FRONTEND=HOME' in m.log(),m.log()[-1000:]
    if a.deferred:
        assert len(m.pack_paths)==7,m.pack_paths
        assert not any(x in name.lower() for name in m.pack_paths for x in ('\\scene\\','\\combat\\','\\role\\','\\script\\'))
    report=dict(ok=True,sha256=m.meta['sha256'],first_title_read_bytes=m.read_bytes,
                pack_paths=m.pack_paths,packs=len(m.pack_paths),hardware_verified=False)
    (a.output_dir/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(report,ensure_ascii=False),flush=True)
    for _,_,stream in m.handles.values():stream.close()
if __name__=='__main__':main()
