"""Exercise real modal completion and the next world input in the complete BDA.

An explicit fixture runs the original Q01 caption instruction in a camera-enabled
map. Firmware keyboard/touch events drive everything after that starting state.
Hooks only observe calls; they never modify game or input memory. No hardware is
used, and the model's timing is not a physical H1 latency/FPS measurement.
"""
from pathlib import Path
import argparse
import json
import os
import struct
import sys
import time

os.environ['PAL3_MXU_MODEL'] = 'native'
from gameplay_mips import Pal3Machine, ROOT, PREFIX
from clock_game_mips import ClockRegisterModel
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0, UC_MIPS_REG_A1, UC_MIPS_REG_A2, UC_MIPS_REG_PC, UC_MIPS_REG_V0

sys.path.insert(0, str(ROOT / 'tools/legacy_assets'))
from pack_autotest import encode_autotest


def caption_fixture():
    return encode_autotest(dict(scene='Q01', subscene='b', procedure_id=1002,
                               source_pc=330, source_once=1, global_id=-32768, global_value=10000))


class ModalReturn(ClockRegisterModel, Pal3Machine):
    def __init__(self, bda, resources, output, case):
        super().__init__(bda, resources, output, 'fixture', 120)
        self.files[(PREFIX + 'AUTOTEST.P3T').lower()] = caption_fixture()
        self.case = case
        self.phase = 'wait-caption'
        self.action_frame = None
        self.closed_frame = None
        self.world_steps = 0
        self.responded_step = None
        self.observations = []
        self.trigger_enabled = False
        self.addresses = {}
        for name, callback in (('pal3_game_update', self.game_update),
                               ('pal3_game_set_triggers_enabled', self.trigger_update),
                               ('pal3_sce_vm_update', self.vm_update),
                               ('pal3_input_poll', self.input_poll)):
            address = self.meta['symbols'][name]
            self.uc.hook_add(UC_HOOK_CODE, callback, begin=address, end=address)

    def vm_update(self, uc, *args):
        self.addresses['vm'] = uc.reg_read(UC_MIPS_REG_A0)

    def input_poll(self, uc, *args):
        if 'game' in self.addresses and self.phase != 'exit':
            self.addresses['input'] = uc.reg_read(UC_MIPS_REG_A0)

    def trigger_update(self, uc, *args):
        self.trigger_enabled = bool(uc.reg_read(UC_MIPS_REG_A1))

    def game_update(self, uc, *args):
        self.addresses['game'] = uc.reg_read(UC_MIPS_REG_A0)
        if self.phase != 'world-action':
            return
        pointer = uc.reg_read(UC_MIPS_REG_A2)
        held, _, pressed, released, x, y, down = struct.unpack('<4I2HB', self.read(pointer, 21))
        self.world_steps += 1
        accepted = self.trigger_enabled and (bool(held & 256) if self.case == 'camera' else bool(down))
        self.observations.append(dict(step=self.world_steps, held=held, pressed=pressed,
                                      released=released, pointer=[x, y, down], triggers=self.trigger_enabled))
        if accepted and self.responded_step is None:
            self.responded_step = self.world_steps
        if self.case == 'camera' and self.trigger_enabled:
            assert not held & 16 and not pressed & 16, 'closing held Z leaked into exploration'

    def event(self, code, key, *args):
        self.event_polls += 1
        frame = self.stats()[2]
        log = self.log()
        if self.phase == 'wait-caption' and frame >= 10 and 'STARTUP_INPUT_RELEASED=1' in log:
            assert 'AUTOTEST_SOURCE_PC_RESULT=0' in log
            assert 'CAPTION=COMPLETE' not in log
            self.capture('caption')
            if self.case == 'camera':
                self.events.append((9, 16))  # Z closes the original caption.
            else:
                self.touch_pos = (240, 136)
                self.events.append((11, 0))
            self.phase = 'closing'
        elif self.phase == 'closing' and 'CAPTION=SKIPPED' in log:
            self.closed_frame = frame
            if self.case == 'camera':
                self.events.append((9, 35))  # Keep Z down; add camera Right.
                self.action_frame = frame
                self.phase = 'world-action'
            else:
                self.phase = 'hold-closing-touch'
        elif self.phase == 'hold-closing-touch' and frame >= self.closed_frame + 3:
            self.events.extend([(8, 0), (11, 0)])  # Lift and fresh tap in one poll.
            self.touch_pos = (340, 230)
            self.action_frame = frame
            self.phase = 'world-action'
        elif self.phase == 'world-action' and self.world_steps >= 8:
            self.capture('after-action')
            self.events += [(10, 16), (10, 35), (8, 0), (9, 41)]
            self.phase = 'exit'
        event = self.events.pop(0) if self.events else (-1, -1)
        self.word(code, event[0])
        self.word(key, event[1])
        return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bda', type=Path, required=True)
    parser.add_argument('--resources', type=Path, required=True)
    parser.add_argument('--output-dir', type=Path, required=True)
    parser.add_argument('--case', choices=('camera', 'touch'), required=True)
    parser.add_argument('--expect-blocked', action='store_true', help='Reproduce the old regression')
    args = parser.parse_args()
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    machine = ModalReturn(args.bda, args.resources, output, args.case)
    error = None
    try:
        while not machine.finished and time.monotonic() - machine.started < 300:
            machine.uc.emu_start(machine.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020, 0,
                                 timeout=10_000_000, count=100_000_000)
        assert machine.finished and machine.phase == 'exit'
        assert machine.uc.reg_read(UC_MIPS_REG_V0) == 0
        assert not machine.allocations and not machine.handles and not machine.gui_active and not machine.audio_active
        assert 'SCE_VM=ERROR' not in machine.log()
        if args.expect_blocked:
            assert machine.responded_step is None, 'baseline unexpectedly accepted the input'
        else:
            assert machine.responded_step is not None and machine.responded_step <= 2, machine.observations
    except Exception as exception:
        error = repr(exception)
    report = dict(ok=error is None, error=error, case=args.case, hardware_verified=False,
                  sha256=machine.meta['sha256'], expected_blocked=args.expect_blocked,
                  action_frame=machine.action_frame, closed_frame=machine.closed_frame,
                  first_accepted_logic_step=machine.responded_step, observations=machine.observations,
                  addresses=machine.addresses,
                  seconds=time.monotonic() - machine.started)
    (output / 'verification.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    (output / 'game.log').write_text(machine.log(), encoding='utf-8')
    print(json.dumps(report, indent=2), flush=True)
    if error:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
