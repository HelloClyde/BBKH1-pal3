"""Verify real screen clicks and physical keys through the MIPS engine."""
from pathlib import Path
import argparse
import json
import struct
import subprocess
import sys
import time
from gameplay_mips import Pal3Machine, ROOT
from clock_game_mips import ClockRegisterModel
from unicorn.mips_const import UC_MIPS_REG_PC, UC_MIPS_REG_V0


class TouchWalkMachine(ClockRegisterModel,Pal3Machine):
    def __init__(self,*args,**kwargs):
        self.last_stage=None;self.test_keys=set();self.test_touch=False;self.stages=set()
        super().__init__(*args,**kwargs)

    def event(self,code,key,*args):
        stage=struct.unpack('<I',self.read(self.meta['symbols']['pal3_touch_walk_stage'],4))[0]
        if stage!=self.last_stage:
            assert not self.events
            wanted={35} if stage==2 else {2} if stage==3 else set()
            self.events.extend((10,k) for k in sorted(self.test_keys-wanted))
            self.events.extend((9,k) for k in sorted(wanted-self.test_keys))
            self.test_keys=wanted
            if stage in (1,4):
                x,y=(48,224) if stage==4 else struct.unpack('<2i',self.read(self.meta['symbols']['pal3_touch_walk_evidence'],8))
                self.touch_pos=(x,y)
                self.events.append((11,0));self.test_touch=True
            elif self.test_touch:
                self.events.append((8,0));self.test_touch=False
            self.last_stage=stage;self.stages.add(stage)
        event=self.events.pop(0) if self.events else (-1,-1)
        self.word(code,event[0]);self.word(key,event[1]);return 0


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir',type=Path,default=ROOT/'build/touch-walk-mips')
    parser.add_argument('--resources',type=Path,default=ROOT/'build/resources-title/PAL3')
    args=parser.parse_args();out=args.output_dir.resolve();out.mkdir(parents=True,exist_ok=True)
    command=[sys.executable,str(ROOT/'tools/build.py'),'--output-dir',str(out),'--no-dist']
    for source in sorted((ROOT/'src').glob('*.c')):
        if source.name not in ('main.c','platform_bbk.c'):command.extend(['--source',str(source)])
    command.extend(['--source',str(Path(__file__).with_name('touch_walk_probe.c'))])
    subprocess.run(command,check=True)
    machine=TouchWalkMachine(out/'H1PAL3.bda',args.resources,out,'fixture',10)
    failure=None
    try:
        while not machine.finished and time.monotonic()-machine.started<180:
            machine.uc.emu_start(machine.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,
                                 0,timeout=20_000_000,count=100_000_000)
        result=struct.unpack('<I',machine.read(machine.meta['symbols']['pal3_touch_walk_result'],4))[0]
        assert machine.finished and result==0x600d,('probe failed',result)
        assert machine.uc.reg_read(UC_MIPS_REG_V0)==0
        assert machine.stages=={0,1,2,3,4}
        assert not machine.allocations and not machine.handles and not machine.gui_active
    except Exception as error:failure=str(error)
    fields=('screen_x','screen_y','target_nav_x','target_nav_z','arrival_world_x_q16',
            'arrival_world_z_q16','W_takes_control_of_click_path')
    evidence=struct.unpack('<7i',machine.read(machine.meta['symbols']['pal3_touch_walk_evidence'],28))
    report={'ok':failure is None,'error':failure,'sha256':machine.meta['sha256'],
            'kind':'native touch and key input through production picking/pathfinding/game_update on retail M01',
            'hardware_verified':False,'natural_playthrough':False,
            'checks':['screen click starts path and reaches selected navigation point',
                      'physical arrow turns camera without cancelling click path',
                      'physical W takes over click path without turning camera',
                      'destination persists through camera turns, clears on arrival or WASD',
                      'compass touch resets camera without creating a movement path',
                      'complete retail ski course can finish within 59 seconds with boost/jump',
                      'ski countdown expiry fails and clears unbanked treasures'],
            'evidence':dict(zip(fields,evidence)),'seconds':round(time.monotonic()-machine.started,2)}
    (out/'verification.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(report,indent=2))
    if failure:raise SystemExit(1)


if __name__=='__main__':main()
