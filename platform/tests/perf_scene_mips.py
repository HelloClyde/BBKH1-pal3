"""Replay an exact hardware AUTOTEST fixture in the full native game image.

Uses modeled H1 services; this is a correctness check, not an FPS benchmark.
"""
import argparse
from pathlib import Path
import json,re,struct,sys
import scenarios_mips as scenarios

parser=argparse.ArgumentParser(add_help=False)
parser.add_argument('--fixture',required=True,type=Path)
parser.add_argument('--moving',action='store_true')
parser.add_argument('--warmup-frames',type=int,default=3)
args,remaining=parser.parse_known_args()
warmup_frames=args.warmup_frames
fixture=args.fixture.read_bytes()
assert len(fixture)==180 and fixture[:4]==b'P3T1'
scenarios.CASES['performance-fixture']={}
scenarios.encode=lambda config:fixture
class PerformanceMachine(scenarios.ScenarioMachine):
    instance=None
    def __init__(self,*args,**kwargs):
        PerformanceMachine.instance=self
        super().__init__(*args,**kwargs)
scenarios.ScenarioMachine=PerformanceMachine
if args.moving:
    Base=scenarios.ScenarioMachine
    class MovingMachine(Base):
        instance=None
        def __init__(self,*args,**kwargs):
            MovingMachine.instance=self
            self.move_started=self.move_stopped=False
            super().__init__(*args,**kwargs)
        def event(self,code,key,*args):
            frame=self.stats()[2]
            if frame>=warmup_frames and not self.move_started and 'STARTUP_INPUT_RELEASED=1' in self.log():
                self.events.extend([(9,2),(9,35)]);self.move_started=True
            if frame>=self.limit-2 and self.move_started and not self.move_stopped:
                self.events.extend([(10,2),(10,35)]);self.move_stopped=True
            return super().event(code,key,*args)
    scenarios.ScenarioMachine=MovingMachine
sys.argv=[sys.argv[0],'--case','performance-fixture',*remaining]
scenarios.main()
def finish_report(machine,moving):
    report_path=machine.out/'verification.json'
    report=json.loads(report_path.read_text(encoding='utf-8'))
    try:
        if moving:
            log=machine.log()
            before=re.findall(r'(?m)^INPUT_PLAYER_X=(\d+)',log)
            after=re.findall(r'(?m)^INPUT_RELEASE_PLAYER_X=(\d+)',log)
            assert machine.move_started and machine.move_stopped,'keyboard route did not execute'
            assert before and after and before[0]!=after[-1],('W did not change world X',before,after)
            assert not ({2,35}&machine.physical_keys),'movement keys were not released'
            report['native_keyboard_movement']={'keys':['W','RIGHT'],'player_x_before':before[0],
                'player_x_after':after[-1],'keys_released':True}
            print(json.dumps(report['native_keyboard_movement']),flush=True)
        if 'pal3_map_replay_hits' in machine.meta['symbols']:
            report['map_replay']={name:struct.unpack('<I',machine.read(machine.meta['symbols']['pal3_map_replay_'+name],4))[0]
                for name in ('hits','misses')}
            print(json.dumps(report['map_replay']),flush=True)
    except Exception as error:
        report.update(ok=False,error='post-run verification: '+repr(error))
        report_path.write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
        raise
    report_path.write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
finish_report(PerformanceMachine.instance,args.moving)
