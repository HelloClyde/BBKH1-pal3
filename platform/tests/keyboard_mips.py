"""Exercise real pal3_input_poll/native H1 code with modeled physical input.

No game assets or hardware are used. The fixture changes only native key-query
and event/touch services; neither PAL3 input state nor actions are fabricated.
"""
from pathlib import Path
import argparse
import json
import struct
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT
sys.path.insert(0, str(WORK / 'tests'))
from mips_smoke import Machine
from unicorn.mips_const import UC_MIPS_REG_PC, UC_MIPS_REG_RA, UC_MIPS_REG_V0

# H1 physical key IDs from sdk/sdk/include/h1_input.h.
KEYS = {
    0: set(), 1: {37}, 2: {27}, 3: {40}, 4: {35},
    11: {2}, 12: {9}, 13: {8}, 14: {10},
    20: {2, 35}, 21: {37, 27, 40, 35, 2, 9, 8, 10}, 22: {37, 35},
    23: {37, 9},
    30: {25}, 31: {16}, 32: {23}, 40: {24}, 41: {17}, 50: {36},
    110: {24}, 111: {17}, 112: {24}, 118: {35},
    200: {16, 35, 2}, 201: {35, 2}, 202: {35}, 203: {35}, 204: {35},
}
TOUCH = {
    100: (58, 140), 101: (286, 192), 102: (224, 210),
    103: (300, 20), 104: (160, 120),
    105: (0, 0), 106: (479, 271), 107: (479, 0), 108: (0, 271),
    115: (145, 81), 116: (58, 100), 117: (421, 100), 118: (479, 271),
    110: (58, 140), 111: (160, 120), 114: (160, 120),
    202: (58, 140), 203: (400, 210), 204: (390, 210),
}


class KeyboardMachine(Machine):
    def __init__(self, bda, metadata):
        super().__init__(bda, files={}, path=None)
        self.meta = metadata
        self.last_step = None
        self.target_keys = set()
        self.touch_down = False
        self.touch_position = (240, 136)
        self.visited = set()
        self.transitions = 0
        self.word(0x800026c0, 0x80001b00)
        self.write(0x80001b00, struct.pack('<6I', 0x27bdffa8, 0xafbf0050,
                                          0, 0, 0x00a0b821, 0x0080b021))
        self.callbacks[0x80001b00] = self.touch

    def event(self, code, key, *args):
        step = struct.unpack('<I', self.read(self.meta['symbols']['h1pal3_keyboard_step'], 4))[0]
        if step != self.last_step:
            assert not self.events, ('unconsumed native events', self.events)
            assert step in KEYS or step in TOUCH, ('unknown fixture step', step)
            wanted = KEYS.get(step, set())
            self.events += [(10, value) for value in sorted(self.target_keys - wanted)]
            self.events += [(9, value) for value in sorted(wanted - self.target_keys)]
            self.target_keys = set(wanted)
            if step == 204:
                self.events.append((8, 0))  # A lift and fresh tap between two polls.
                self.touch_down = False
            if step in TOUCH:
                x, y = TOUCH[step]
                # Integer native position giving the requested logical pixel.
                self.touch_position = (x, y)
                self.events.append((12 if self.touch_down else 11, 0))
                self.touch_down = True
            elif self.touch_down:
                self.events.append((8, 0))
                self.touch_down = False
            self.last_step = step
            self.visited.add(step)
            self.transitions += 1
        event = self.events.pop(0) if self.events else (-1, -1)
        self.word(code, event[0]); self.word(key, event[1])
        return 0

    def touch(self, x, y, *args):
        self.write(x, struct.pack('<H', self.touch_position[0]))
        self.write(y, struct.pack('<H', self.touch_position[1]))
        self.uc.reg_write(UC_MIPS_REG_PC, self.uc.reg_read(UC_MIPS_REG_RA))
        return 0

    def clock(self, *args):
        self.ticks += 25
        return self.ticks

    def words(self, name, count=1):
        return list(struct.unpack('<' + 'I' * count,
                                  self.read(self.meta['symbols'][name], 4 * count)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, default=ROOT / 'build/keyboard-mips')
    args = parser.parse_args()
    out = args.output_dir.resolve()
    # All outputs stay inside this workspace, including custom output paths.
    if not out.is_relative_to(WORK.resolve()):
        parser.error('--output-dir must stay inside the workspace')
    subprocess.run([sys.executable, str(ROOT / 'tools/build.py'),
                    '--source', str(Path(__file__).with_name('keyboard_probe.c')),
                    '--source', str(ROOT / 'src/input.c'),
                    '--output-dir', str(out), '--no-dist'], check=True)
    bda = out / 'H1PAL3.bda'
    meta = json.loads(bda.with_suffix('.build.json').read_text(encoding='utf-8'))
    machine = KeyboardMachine(bda, meta)
    started = time.monotonic()
    error = None
    try:
        machine.uc.emu_start(0x83c00020, 0, timeout=60_000_000, count=100_000_000)
        assert machine.finished, f'input fixture did not return, PC={machine.uc.reg_read(UC_MIPS_REG_PC):08x}'
        assert machine.words('h1pal3_keyboard_result')[0] == 0x600d, 'input assertion failed'
        assert machine.uc.reg_read(UC_MIPS_REG_V0) == 0
        assert machine.visited == set(KEYS) | set(TOUCH), machine.visited
        assert not machine.physical_keys and not machine.touch_down
        assert not machine.allocations and not machine.handles
        assert not machine.gui_active and machine.gui_opens == machine.gui_closes == 1
        assert not machine.audio_active and not machine.audio_initialized and not machine.audio_queue
    except Exception as exception:
        error = str(exception)
    report = {
        'ok': error is None, 'error': error,
        'kind': 'actual pal3_input_poll and native H1 MIPS code with modeled firmware input services',
        'sha256': meta['sha256'], 'hardware_verified': False,
        'result': machine.words('h1pal3_keyboard_result')[0],
        'polls_checked': machine.words('h1pal3_keyboard_checks')[0],
        'last_step': machine.words('h1pal3_keyboard_step')[0],
        'actual_held_pressed_released_pointer_accepting': machine.words('h1pal3_keyboard_actual', 5),
        'expected_held_pressed_released': machine.words('h1pal3_keyboard_expected', 3),
        'scenarios_visited': sorted(machine.visited),
        'native_input_transitions': machine.transitions,
        'checks': ['arrows control camera without movement in both rotation settings',
                   'WASD controls movement without camera; independent combined axes',
                   'arrows and WASD both navigate title, menus, battles and minigames',
                   'opposed direction and camera keys cancel',
                   'Enter/Z/Space confirm and first-poll Escape/X cancel',
                   'Escape/X remain immediate with simultaneous touch; either release order has no sticky action',
                   'M edge once per press, including public held masking',
                   'old virtual Dpad/A/B/MENU zones only provide pointer input',
                   'all four native 480x272 corners retain exact touch coordinates',
                   'scaled UI first pixel maps to its menu coordinate; side margins do not trigger menu hits',
                   'native game menu preserves rightmost touch coordinates while arrows navigate',
                   'M/W/Enter/touch release guard blocks a held input across modal entry',
                   'modal return blocks the closing Z until release, while camera and WASD work next poll',
                   'closing touch cannot leak into the world; next lifted/repressed tap works immediately',
                   'automatic caption expiry does not suppress a fresh confirmation'],
        'cleanup_handles': len(machine.handles), 'cleanup_allocations': len(machine.allocations),
        'seconds': round(time.monotonic() - started, 2),
    }
    (out / 'verification.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(report, indent=2))
    if error:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
