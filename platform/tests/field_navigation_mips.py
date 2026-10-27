"""Run the complete BDA through X, M, exit-to-home and a second game entry.

AUTOTEST supplies an idle M01 scene only. All subsequent actions use normal
keyboard/touch events; user files remain in memory. This is not hardware FPS.
"""
from pathlib import Path
import argparse,json,struct,time
from gameplay_mips import Pal3Machine,ROOT,PREFIX
from clock_game_mips import ClockRegisterModel
from scenarios_mips import encode
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_V0

class NavigationMachine(ClockRegisterModel,Pal3Machine):
    def __init__(self,*args,**kwargs):
        super().__init__(*args,**kwargs)
        self.files[(PREFIX+'AUTOTEST.P3T').lower()]=encode(dict(scene='Q01',subscene='b',procedure_id=0,auto_confirm=1,global_id=-32768,global_value=10000))
        self.step=0;self.next_at=35;self.release_at=0;self.key_down=None;self.touch_down=False
        self.completed=[]
        self.plan=[('capture','field-before-X'),('key',24),('no_menu',None),('capture','field-after-X'),
                   ('tap',(340,230)),('capture','click-destination'),
                   ('key',36),('menu',None),('capture','M-menu'),
                   ('tap',(427,258)),('tap',(35,195)),('capture','exit-confirm'),
                   ('tap',(180,159)),('home',None),('capture','returned-home'),
                   ('tap',(180,30)),('new_game',None),('capture','new-game-after-city'),('key',41)]
    def event(self,code,key,*args):
        self.event_polls+=1;frame=self.stats()[2]
        if self.release_at and frame>=self.release_at:
            if self.key_down is not None:self.events.append((10,self.key_down))
            if self.touch_down:self.events.append((8,0))
            self.key_down=None;self.touch_down=False;self.release_at=0
        if frame>=self.next_at and not self.release_at and self.step<len(self.plan):
            action,value=self.plan[self.step]
            if action=='key':self.events.append((9,value));self.key_down=value;self.release_at=frame+2
            elif action=='tap':
                if 'MENU=CUTSCENE_OPEN' in self.log():
                    if value==(427,258):value=(240,140)
                    elif value==(35,195):value=(240,140)
                self.touch_pos=value;self.events.append((11,0));self.touch_down=True;self.release_at=frame+2
            elif action=='capture':self.capture(value)
            elif action=='no_menu':assert 'GAME_UI=OPEN' not in self.log(),self.log()[-2000:]
            elif action=='menu':assert 'GAME_UI=OPEN' in self.log(),self.log()[-2000:]
            elif action=='home':
                assert 'MENU_EXIT_INPUT_RELEASED=1' in self.log() and 'FRONTEND=HOME' in self.log(),self.log()[-2000:]
            elif action=='new_game':assert 'NEW_GAME_OPENING_RESULT=1' in self.log() and 'MOVIE_VIDEO=OPEN' in self.log(),self.log()[-2000:]
            self.completed.append((action,value));self.step+=1;self.next_at=frame+7
        e=self.events.pop(0) if self.events else (-1,-1)
        self.word(code,e[0]);self.word(key,e[1]);return 0

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--bda',type=Path,required=True);p.add_argument('--resources',type=Path,required=True)
    p.add_argument('--output-dir',type=Path,required=True);a=p.parse_args();a.output_dir.mkdir(parents=True,exist_ok=True)
    m=NavigationMachine(a.bda,a.resources,a.output_dir,'fixture',300)
    error=None
    try:
        while not m.finished and time.monotonic()-m.started<600:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10_000_000,count=100_000_000)
        assert m.finished and m.step==len(m.plan),(m.step,len(m.plan),m.log()[-2000:])
        assert m.uc.reg_read(UC_MIPS_REG_V0)==0
        assert not m.allocations and not m.handles and not m.audio_active and not m.gui_active
        values=struct.unpack('<52I',m.read(m.meta['symbols']['h1_clock_stats'],208))
        assert values[8:19]==values[41:52]
    except Exception as e:error=str(e)
    (a.output_dir/'game.log').write_text(m.log(),encoding='utf-8')
    report=dict(ok=error is None,error=error,sha256=m.meta['sha256'],actions=m.completed,
                hardware_verified=False,seconds=round(time.monotonic()-m.started,2),stats=m.stats(),snapshots=m.snapshots)
    (a.output_dir/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:report[k] for k in ('ok','error','seconds','stats')},ensure_ascii=False),flush=True)
    for _,_,f in m.handles.values():f.close()
    if error:raise SystemExit(1)
if __name__=='__main__':main()
