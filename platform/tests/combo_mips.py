"""Validate all retail combos with production MIPS logic, streaming and renderer."""
from pathlib import Path
import argparse
import hashlib
import json
import struct
import subprocess
import sys
import time
from gameplay_mips import Pal3Machine,ROOT
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_V0

FIELDS=('duration_ticks','decoded_frames','peak_quads','damage_waits_for_performance',
        'camera_restored','memory_after','memory_peak','selected_enemy_slot','audio_samples')

class ComboMachine(Pal3Machine):
    def __init__(self,*args,**kwargs):
        self.captured=set();super().__init__(*args,**kwargs)
    def event(self,code,key,*args):
        step=struct.unpack('<I',self.read(self.meta['symbols']['pal3_combo_probe_step'],4))[0]
        if step and step not in self.captured:
            self.captured.add(step)
            self.capture(f"combo-{501+(step-1)//3}-"+('start','middle','resolved')[(step-1)%3])
        self.word(code,-1);self.word(key,-1);return 0


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--resources',type=Path,default=ROOT/'build/resources-title/PAL3')
    p.add_argument('--output-dir',type=Path,default=ROOT/'build/combo-mips')
    p.add_argument('--no-build',action='store_true')
    p.add_argument('--build-only',action='store_true')
    args=p.parse_args();out=args.output_dir.resolve();out.mkdir(parents=True,exist_ok=True)
    if not args.no_build:
        command=[sys.executable,str(ROOT/'tools/build.py'),'--output-dir',str(out),'--no-dist']
        for source in sorted((ROOT/'src').glob('*.c')):
            if source.name not in ('main.c','platform_bbk.c'):command.extend(['--source',str(source)])
        command.extend(['--source',str(ROOT/'platform/tests/combo_probe.c')])
        subprocess.run(command,check=True)
    if args.build_only:return
    machine=ComboMachine(out/'H1PAL3.bda',args.resources,out,'fixture',10)
    failure=None;last_report=0
    try:
        while not machine.finished and time.monotonic()-machine.started<1800:
            machine.uc.emu_start(machine.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,
                                 0,timeout=10_000_000,count=100_000_000)
            elapsed=time.monotonic()-machine.started
            if elapsed-last_report>25:
                last_report=elapsed
                print(json.dumps(dict(seconds=round(elapsed,1),captures=len(machine.captured),
                    memory=sum(machine.allocated_sizes.values()))),flush=True)
        result=struct.unpack('<I',machine.read(machine.meta['symbols']['pal3_combo_probe_result'],4))[0]
        assert machine.finished,('probe timed out',result)
        assert result==0x600d,('fixture check failed',result)
        assert machine.uc.reg_read(UC_MIPS_REG_V0)==0,hex(machine.uc.reg_read(UC_MIPS_REG_V0))
        assert machine.captured==set(range(1,31)),machine.captured
        assert not machine.allocations and not machine.handles and not machine.gui_active
        assert not machine.missing,machine.missing
    except Exception as error:failure=str(error)
    values=struct.unpack('<90I',machine.read(machine.meta['symbols']['pal3_combo_probe'],360))
    with (args.resources/'PAL3.PAK').open('rb') as stream:bundle_hash=hashlib.file_digest(stream,'sha256').hexdigest()
    report=dict(ok=failure is None,error=failure,sha256=machine.meta['sha256'],bundle_sha256=bundle_hash,
        kind='production MIPS combo logic, real resources, per-frame streaming and rendering',
        natural_playthrough=False,hardware_verified=False,
        combos={str(i+501):dict(zip(FIELDS,values[i*9:i*9+9])) for i in range(10)},
        stats=machine.stats(),snapshots=machine.snapshots,seconds=round(time.monotonic()-machine.started,2))
    (out/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    (out/'probe.log').write_text(machine.log(),encoding='utf-8')
    print(json.dumps(report,ensure_ascii=False))
    if failure:raise SystemExit(1)

if __name__=='__main__':main()
