"""Exercise menus, pickups and H1 movement/camera in an isolated MIPS entry."""
from pathlib import Path
import argparse
import json
import struct
import subprocess
import sys
import time
from gameplay_mips import Pal3Machine, ROOT
from unicorn.mips_const import UC_MIPS_REG_PC, UC_MIPS_REG_V0


class SwordMachine(Pal3Machine):
    def __init__(self, *args, **kwargs):
        self.captured = set()
        super().__init__(*args, **kwargs)

    def event(self, code, key, *args):
        step = struct.unpack('<I', self.read(self.meta['symbols']['pal3_ui_probe_step'], 4))[0]
        if step and step not in self.captured:
            self.captured.add(step)
            self.capture({1:'regions', 2:'materials', 3:'review', 4:'purified',
                          5:'chest-opener', 6:'chest-failed', 7:'chest-opened',
                          8:'treasure-hint',9:'monster-lure'}[step])
        self.word(code, -1); self.word(key, -1)
        return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, default=ROOT/'build/sword-ui-mips')
    parser.add_argument('--resources', type=Path, default=ROOT/'build/resources-title/PAL3')
    args = parser.parse_args(); out = args.output_dir.resolve(); out.mkdir(parents=True, exist_ok=True)
    command = [sys.executable, str(ROOT/'tools/build.py'), '--output-dir', str(out), '--no-dist']
    for source in sorted((ROOT/'src').glob('*.c')):
        if source.name not in ('main.c', 'platform_bbk.c'):
            command.extend(['--source', str(source)])
    command.extend(['--source', str(ROOT/'platform/tests/sword_ui_probe.c')])
    subprocess.run(command, check=True)
    machine = SwordMachine(out/'H1PAL3.bda', args.resources, out, 'fixture', 10)
    failure = None
    try:
        while not machine.finished and time.monotonic()-machine.started < 180:
            machine.uc.emu_start(machine.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,
                                 0, timeout=20_000_000, count=100_000_000)
        assert machine.finished, 'fixture did not return'
        assert machine.uc.reg_read(UC_MIPS_REG_V0) == 0, machine.uc.reg_read(UC_MIPS_REG_V0)
        assert struct.unpack('<I', machine.read(machine.meta['symbols']['pal3_ui_probe_result'], 4))[0] == 0x600d
        assert machine.captured == set(range(1,10)), machine.captured
        assert struct.unpack('<I', machine.read(machine.meta['symbols']['pal3_keyboard_probe_passed'], 4))[0] == 7
        assert not machine.allocations and not machine.handles and not machine.gui_active
    except Exception as error:
        failure = str(error)
    keyboard_values = struct.unpack('<27i', machine.read(machine.meta['symbols']['pal3_keyboard_probe'], 108))
    keyboard_fields = ('held_actions', 'delta_x_q16', 'delta_z_q16', 'camera_right_x_before_q15',
                       'camera_right_z_before_q15', 'camera_right_x_after_q15',
                       'camera_right_z_after_q15', 'player_moving', 'logic_ticks')
    keyboard_checks = {name:dict(zip(keyboard_fields,keyboard_values[index*9:(index+1)*9]))
                       for index,name in enumerate(('arrow_moves_without_camera_rotation',
                           'camera_rotates_without_player_movement','arrow_and_camera_work_together'))}
    report = {'ok':failure is None, 'error':failure, 'sha256':machine.meta['sha256'],
              'kind':'isolated sword/chest UI, retail pickups, M01 movement/camera and Q01 civilian Patrol using production MIPS engine and resources',
              'patrol_fixture':'actual Q01/1 visible civilian with authored PathMode2/waypoints; waits >4000ms and moves by tick128',
              'natural_playthrough':False, 'hardware_verified':False,
              'keyboard_action_checks':keyboard_checks,
              'keyboard_input_scope':'production game_update action handling; physical key mapping tested separately',
              'stats':machine.stats(), 'snapshots':machine.snapshots,
              'seconds':round(time.monotonic()-machine.started, 2)}
    (out/'verification.json').write_text(json.dumps(report, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(report, ensure_ascii=False))
    if failure: raise SystemExit(1)


if __name__ == '__main__': main()
