"""Exercise the real native battle renderer and input with licensed resources."""
from pathlib import Path
import argparse
import hashlib
import json
import struct
import subprocess
import sys
import time
from gameplay_mips import Pal3Machine, ROOT
from unicorn.mips_const import UC_MIPS_REG_PC, UC_MIPS_REG_V0

LABELS={1:'hud-original',2:'command-wheel',3:'magic-wind',4:'magic-thunder',5:'magic-water',
        6:'magic-fire',7:'magic-earth',8:'magic-double',9:'magic-second-page',10:'description-scroll',
        11:'technique-original',12:'sword-command',13:'items-recovery',14:'items-attack',15:'items-treasure',
        16:'spell-enemy-target',17:'item-ally-target',18:'formation-original',19:'formation-swapped',
        20:'ai-original',21:'protect-original',22:'victory-overview',23:'victory-next',24:'victory-loot',
        30:'defeat-original',31:'flee-failed',32:'flee-succeeded',33:'magic-disabled',34:'attack-item-target',
        35:'dead-target-rejected',36:'revive-item-used',37:'group-targets',38:'order-progress',161:'spell-queued'}


class BattleMachine(Pal3Machine):
    def __init__(self,*args,**kwargs):
        self.captured=set();self.ui_states={};super().__init__(*args,**kwargs)

    def event(self,code,key,*args):
        step=struct.unpack('<I',self.read(self.meta['symbols']['pal3_battle_probe_step'],4))[0]
        if step and step not in self.captured:
            self.captured.add(step)
            self.ui_states[str(step)]=list(struct.unpack('<16I',self.read(self.meta['symbols']['pal3_battle_probe_state'],64)))
            self.capture(LABELS.get(step,f'result-page-{step}'))
        self.word(code,-1);self.word(key,-1);return 0


def sha(path):
    with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--resources',type=Path,default=ROOT/'build/resources-combat-ui/PAL3')
    p.add_argument('--output-dir',type=Path,default=ROOT/'build/combat-ui-mips')
    p.add_argument('--no-build',action='store_true')
    args=p.parse_args();out=args.output_dir.resolve();out.mkdir(parents=True,exist_ok=True)
    if not args.no_build:
        command=[sys.executable,str(ROOT/'tools/build.py'),'--output-dir',str(out),'--no-dist']
        for source in sorted((ROOT/'src').glob('*.c')):
            if source.name not in ('main.c','platform_bbk.c'):command.extend(['--source',str(source)])
        command.extend(['--source',str(ROOT/'platform/tests/combat_ui_probe.c')])
        subprocess.run(command,check=True)
    machine=BattleMachine(out/'H1PAL3.bda',args.resources.resolve(),out,'fixture',100)
    failure=None;last=0
    try:
        while not machine.finished and time.monotonic()-machine.started<900:
            machine.uc.emu_start(machine.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10_000_000,count=100_000_000)
            elapsed=time.monotonic()-machine.started
            if elapsed-last>25:
                last=elapsed;print(json.dumps(dict(seconds=round(elapsed,1),captures=len(machine.captured))),flush=True)
        result=struct.unpack('<I',machine.read(machine.meta['symbols']['pal3_battle_probe_result'],4))[0]
        assert machine.finished and result==0x600d,('fixture check',result,hex(machine.uc.reg_read(UC_MIPS_REG_PC)))
        assert machine.uc.reg_read(UC_MIPS_REG_V0)==0
        assert set(range(1,23)).issubset(machine.captured) and set(range(30,39)).issubset(machine.captured),machine.captured
        assert not machine.allocations and not machine.handles and not machine.gui_active
        assert not machine.missing,machine.missing
        assert 'BATTLE_UI=RETAIL' in machine.log() and 'BATTLE_UI=ART_LOAD_FAILED' not in machine.log()
    except Exception as error:failure=str(error)
    report=dict(ok=failure is None,error=failure,sha256=machine.meta['sha256'],
                bundle_sha256=sha(args.resources/'PAL3.PAK'),manifest_sha256=sha(args.resources/'manifest.p3m'),
                checks=struct.unpack('<I',machine.read(machine.meta['symbols']['pal3_battle_probe_checks'],4))[0],
                states=machine.ui_states,snapshots=machine.snapshots,stats=machine.stats(),
                leaked_allocations=len(machine.allocations),leaked_handles=len(machine.handles),
                hardware_verified=False,natural_playthrough=False)
    (out/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    (out/'probe.log').write_text(machine.log(),encoding='utf-8')
    print(json.dumps(dict(ok=report['ok'],error=failure,checks=report['checks'],captures=len(machine.captured))),flush=True)
    if failure:raise SystemExit(1)


if __name__=='__main__':main()
