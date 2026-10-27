"""Run real MIPS city loading, NPC preservation, render and cache lifecycle checks."""
from pathlib import Path
import argparse
import hashlib
import json
import struct
import subprocess
import sys
import time
from gameplay_mips import Pal3Machine,ROOT,PREFIX
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_V0
SCENES=('Q13/q13','Q09/c','Q03/q03','Q06/q06','Q16/q16','Q01/b','Q11/n03',
        'Q13/q13a','Q01/1n01d','Q13/q13-repeat','M17/9','M17/7')
CAPTURES=SCENES+('M01-before-eye','M01-with-eye')
FIELDS=('packed_roles','runtime_npcs','visible_npcs','initial_cache_clips',
        'all_role_cache_clips','initial_memory','all_role_memory','peak_memory',
        'fixed_height_roles','frozen_hold_roles','rendered_role_after_slot_eight',
        'role_toggle_changed_center_pixels','runtime_npcs_after_dynamic_creation')
class NpcMachine(Pal3Machine):
    def __init__(self,*args,**kwargs):
        self.captured=set();super().__init__(*args,**kwargs)
    def event(self,code,key,*args):
        step=struct.unpack('<I',self.read(self.meta['symbols']['pal3_npc_probe_step'],4))[0]
        if step and step not in self.captured:
            self.captured.add(step);self.capture(CAPTURES[step-1].replace('/','-'))
        self.word(code,-1);self.word(key,-1);return 0

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--resources',type=Path,default=ROOT/'build/resources-title/PAL3')
    parser.add_argument('--output-dir',type=Path,default=ROOT/'build/npc-scene-mips')
    parser.add_argument('--no-build',action='store_true')
    parser.add_argument('--build-only',action='store_true')
    parser.add_argument('--define',action='append',default=[])
    args=parser.parse_args();out=args.output_dir.resolve();out.mkdir(parents=True,exist_ok=True)
    if not args.no_build:
        command=[sys.executable,str(ROOT/'tools/build.py'),'--output-dir',str(out),'--no-dist']
        for define in args.define:command.extend(['--define',define])
        for source in sorted((ROOT/'src').glob('*.c')):
            if source.name not in ('main.c','platform_bbk.c'):command.extend(['--source',str(source)])
        command.extend(['--source',str(ROOT/'platform/tests/npc_scene_probe.c')])
        subprocess.run(command,check=True)
    if args.build_only:return
    machine=NpcMachine(out/'H1PAL3.bda',args.resources,out,'fixture',10)
    failure=None;last_report=0
    try:
        while not machine.finished and time.monotonic()-machine.started<600:
            machine.uc.emu_start(machine.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,
                                 0,timeout=10_000_000,count=100_000_000)
            elapsed=time.monotonic()-machine.started
            if elapsed-last_report>20:
                last_report=elapsed
                print(json.dumps({'seconds':round(elapsed,1),'scenes':len(machine.captured),
                    'memory':sum(machine.allocated_sizes.values())}),flush=True)
        assert machine.finished,'probe timed out'
        assert machine.uc.reg_read(UC_MIPS_REG_V0)==0,hex(machine.uc.reg_read(UC_MIPS_REG_V0))
        assert struct.unpack('<I',machine.read(machine.meta['symbols']['pal3_npc_probe_result'],4))[0]==0x600d
        assert machine.captured==set(range(1,15)),machine.captured
        assert not machine.allocations and not machine.handles and not machine.gui_active
        # Resource discovery probes B: before falling back to this read-only
        # A: fixture. Every missing game asset remains a test failure.
        unexpected_missing=[name for name in machine.missing
            if name.lower()!=('B'+PREFIX[1:]+'manifest.p3m').lower()]
        assert not unexpected_missing,unexpected_missing
    except Exception as error:failure=str(error)
    values=struct.unpack('<156I',machine.read(machine.meta['symbols']['pal3_npc_probe'],624))
    rows={scene:dict(zip(FIELDS,values[i*13:(i+1)*13])) for i,scene in enumerate(SCENES)}
    field_values=struct.unpack('<5I',machine.read(machine.meta['symbols']['pal3_field_item_probe'],20))
    with (args.resources/'PAL3.PAK').open('rb') as stream:bundle_hash=hashlib.file_digest(stream,'sha256').hexdigest()
    report={'ok':failure is None,'error':failure,'sha256':machine.meta['sha256'],
        'bundle_sha256':bundle_hash,'kind':'production MIPS loader, NPC initialization and renderer; injected licensed scenes',
        'natural_playthrough':False,'hardware_verified':False,'scenes':rows,'stats':machine.stats(),
        'field_items':dict(zip(('mask_after_five_items','shared_ms','lure_ms','eye_changes_scene_pixels','all_expire_together'),field_values)),
        'snapshots':machine.snapshots,'seconds':round(time.monotonic()-machine.started,2)}
    (out/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    (out/'probe.log').write_text(machine.log(),encoding='utf-8')
    print(json.dumps(report,ensure_ascii=False))
    if failure:raise SystemExit(1)
if __name__=='__main__':main()
