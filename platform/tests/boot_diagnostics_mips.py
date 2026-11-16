"""Check startup journal persistence and compile-time disabled overclock.

Runs the complete ordinary BDA against modeled H1 services. Simulated resets
interrupt real guest calls; no cleanup or final log flush is run for them.
This cannot establish physical H1 stability or storage persistence.
"""
from pathlib import Path
import argparse
import hashlib
import json
import time

from resource_drive_mips import DriveMachine
from lcd565_game_mips import Lcd565Model
from clock_settings_mips import config_file, config_path
from unicorn.mips_const import UC_MIPS_REG_PC, UC_MIPS_REG_V0


class SimulatedReset(Exception):
    pass


class BootMachine(Lcd565Model, DriveMachine):
    def __init__(self, bda, resources, out, case):
        self.case = case
        self.persisted_checks = []
        drive = 'A' if case == 'title-a' else 'B'
        super().__init__(bda, resources, out, drive, 'title')
        # A saved high-clock preference must not bypass compile-time disable.
        self.original_config = config_file(2)
        self.config_key = config_path(drive)
        self.files[self.config_key] = self.original_config
        if case == 'crc':
            manifest = bytearray((resources / 'manifest.p3m').read_bytes())
            manifest[-1] ^= 1
            self.files['b:\\应用\\数据\\游戏\\pal3\\manifest.p3m'] = bytes(manifest)

    def persisted(self):
        return self.files.get('a:\\pal3perf.log', b'').decode('gbk', errors='replace')

    def check_persisted(self, stage):
        data = self.persisted()
        assert 'STARTUP=ENTRY\r\n' in data
        assert stage + '\r\n' in data, (stage, data)
        assert not any(key == 'a:\\pal3perf.log' for key, _, _ in self.handles.values())
        self.persisted_checks.append(stage)

    def gui_open(self, *args):
        self.check_persisted('STARTUP=VIDEO_BEGIN')
        if self.case == 'reset-video':
            raise SimulatedReset('video-open')
        return super().gui_open(*args)

    def fopen(self, path, mode, *args):
        name = self.string(path)
        if name.lower().endswith('\\pal3\\manifest.p3m'):
            self.check_persisted('STARTUP=ASSETS_BEGIN')
            if self.case == 'reset-manifest':
                raise SimulatedReset('manifest-open')
            if self.case == 'missing':
                return 0
        return super().fopen(path, mode, *args)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bda', type=Path, required=True)
    parser.add_argument('--resources', type=Path, required=True)
    parser.add_argument('--output-dir', type=Path, required=True)
    args = parser.parse_args()
    args.output_dir.mkdir(parents=True, exist_ok=True)
    meta = json.loads(args.bda.with_suffix('.build.json').read_text(encoding='utf8'))
    assert 'PAL3_BOOT_TRACE=1' in meta['defines']
    assert 'PAL3_CPU_MHZ=336' in meta['defines']
    assert not {'h1_clock_open', 'h1_clock_close', 'h1pal3_clock_start'} & meta['symbols'].keys()
    results = []
    for case in ('title-b', 'title-a', 'crc', 'missing', 'reset-video', 'reset-manifest'):
        out = args.output_dir / case
        out.mkdir(exist_ok=True)
        machine = BootMachine(args.bda, args.resources, out, case)
        reset = None
        try:
            while not machine.finished and time.monotonic() - machine.started < 75:
                machine.uc.emu_start(machine.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,
                                     0, timeout=15_000_000, count=0)
        except SimulatedReset as error:
            reset = str(error)
        persisted = machine.persisted()
        assert machine.files[machine.config_key] == machine.original_config
        assert not any(address in (0x10000000, 0x10000010, 0x10000064,
                                   0x10000068, 0x1000006c)
                       for address, _, _ in machine.clock_writes)
        assert ('STARTUP=CLOCK_BEGIN' not in persisted)
        if case.startswith('reset-'):
            assert reset and not machine.finished
            assert 'SHUTDOWN_MEM_CURRENT=' not in persisted
            assert 'STARTUP=TITLE_READY' not in persisted
        else:
            assert machine.finished and reset is None
            assert not machine.handles and not machine.allocations
            assert not machine.gui_active and not machine.audio_active
            assert 'STARTUP=CLOCK_DISABLED' in persisted
            assert 'SHUTDOWN_MEM_CURRENT=0' in persisted
            result = machine.uc.reg_read(UC_MIPS_REG_V0)
            if case.startswith('title-'):
                assert result == 0 and 'STARTUP=TITLE_READY' in persisted
            else:
                assert result != 0 and 'STARTUP=ASSETS_FAILED' in persisted
            if case == 'crc':
                assert all(label in persisted for label in
                           ('CRC FAILED', 'ASSET_EXPECTED_CRC=', 'ASSET_ACTUAL_CRC=',
                            'STARTUP=ASSET_CRC_FAILED'))
            if case == 'missing':
                assert 'OPEN FAILED' in persisted
        (out / 'persisted.log').write_text(persisted, encoding='utf8')
        report = dict(case=case, ok=True, simulated_reset=reset,
                      persisted_stages=machine.persisted_checks,
                      cpu_overclock_writes=0, config_unchanged=True,
                      hardware_verified=False)
        (out / 'verification.json').write_text(json.dumps(report, indent=2), encoding='utf8')
        results.append(report)
        for _, _, stream in machine.handles.values():
            stream.close()
        print(json.dumps(report), flush=True)
    report = dict(ok=True, bda_sha256=hashlib.sha256(args.bda.read_bytes()).hexdigest(),
                  cases=results, clock_backend_linked=False, hardware_verified=False)
    (args.output_dir / 'verification.json').write_text(json.dumps(report, indent=2), encoding='utf8')


if __name__ == '__main__':
    main()
