"""Check every formation slot against real animated model bounds and native projection."""
from pathlib import Path
import argparse
import hashlib
import json
import struct
import subprocess
import sys
import time
from gameplay_mips import Pal3Machine, ROOT, PREFIX
from clock_game_mips import ClockRegisterModel
from unicorn.mips_const import UC_MIPS_REG_PC, UC_MIPS_REG_V0

CASES=('five-allies-three-enemies','five-allies-six-enemies','mixed-six-enemies',
       'largest-horizontal-boss','tallest-boss','boss-before-transformation',
       'boss-after-transformation','six-largest-models','solo-party','solo-default-slot')


class CameraMachine(ClockRegisterModel,Pal3Machine):
    def __init__(self,*args,**kwargs):
        self.captured=set();super().__init__(*args,**kwargs)

    def event(self,code,key,*args):
        step=struct.unpack('<I',self.read(self.meta['symbols']['pal3_camera_probe_step'],4))[0]
        if step and step not in self.captured:
            self.captured.add(step)
            self.capture(CASES[(step-1)//3]+'-'+('command','target','idle')[(step-1)%3])
        self.word(code,-1);self.word(key,-1);return 0


def sha(path):
    with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--resources',type=Path,default=ROOT/'build/resources-combat-ui/PAL3')
    p.add_argument('--output-dir',type=Path,default=ROOT/'build/combat-camera-mips')
    p.add_argument('--define',action='append',default=[])
    args=p.parse_args();out=args.output_dir.resolve();out.mkdir(parents=True,exist_ok=True)
    command=[sys.executable,str(ROOT/'tools/build.py'),'--output-dir',str(out),'--no-dist']
    for define in args.define:command.extend(['--define',define])
    for source in sorted((ROOT/'src').glob('*.c')):
        if source.name not in ('main.c','platform_bbk.c'):command.extend(['--source',str(source)])
    command.extend(['--source',str(ROOT/'platform/tests/combat_camera_probe.c')])
    subprocess.run(command,check=True)
    m=CameraMachine(out/'H1PAL3.bda',args.resources.resolve(),out,'fixture',100)
    failure=None;last=0
    try:
        while not m.finished and time.monotonic()-m.started<900:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10_000_000,count=100_000_000)
            elapsed=time.monotonic()-m.started
            if elapsed-last>25:last=elapsed;print(json.dumps(dict(seconds=round(elapsed,1),captures=len(m.captured))),flush=True)
        result=struct.unpack('<I',m.read(m.meta['symbols']['pal3_camera_probe_result'],4))[0]
        assert m.finished and result==0x600d,('fixture check',result,hex(m.uc.reg_read(UC_MIPS_REG_PC)))
        assert m.uc.reg_read(UC_MIPS_REG_V0)==0 and len(m.captured)==30
        # The legacy font filename is probed before ui/game/font.p3f.
        optional={('B'+PREFIX[1:]+'manifest.p3m').lower(),(PREFIX+'ui\\PAL3.p3f').lower()}
        unexpected_missing=[name for name in m.missing if name.lower() not in optional]
        assert not m.allocations and not m.handles and not m.gui_active and not unexpected_missing,unexpected_missing
    except Exception as e:failure=repr(e)
    values=struct.unpack('<120i',m.read(m.meta['symbols']['pal3_camera_probe_cases'],480))
    report=dict(ok=failure is None,error=failure,sha256=m.meta['sha256'],
        bundle_sha256=sha(args.resources/'PAL3.PAK'),manifest_sha256=sha(args.resources/'manifest.p3m'),
        checks=struct.unpack('<I',m.read(m.meta['symbols']['pal3_camera_probe_checks'],4))[0],
        cases=[dict(case=name,allies=values[i*12],enemies=values[i*12+1],focal=values[i*12+2],
                    projection_center=list(values[i*12+3:i*12+5]),mesh_bounds=list(values[i*12+5:i*12+9]),
                    peak_ram=values[i*12+9],solo_body_height_pixels=values[i*12+10]) for i,name in enumerate(CASES)],
        snapshots=m.snapshots,leaked_allocations=len(m.allocations),leaked_handles=len(m.handles),
        hardware_verified=False,missing_paths=m.missing)
    (out/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
    (out/'probe.log').write_text(m.log(),encoding='utf8')
    print(json.dumps(dict(ok=report['ok'],error=failure,checks=report['checks'],captures=len(m.captured))),flush=True)
    if failure:raise SystemExit(1)


if __name__=='__main__':main()
