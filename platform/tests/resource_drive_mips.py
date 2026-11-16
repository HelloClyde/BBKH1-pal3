"""Run the production BDA with isolated A/B resource installations."""
import argparse
import hashlib
import io
import json
import struct
import time
from pathlib import Path
from gameplay_mips import Pal3Machine, ROOT, PREFIX
from scenarios_mips import encode
from clock_game_mips import ClockRegisterModel
from unicorn.mips_const import UC_MIPS_REG_PC, UC_MIPS_REG_V0


class DriveMachine(ClockRegisterModel,Pal3Machine):
    def __init__(self, bda, resources, out, drives, mode, scene=None, partial=False):
        self.drives = drives
        self.drive_mode = mode
        self.partial = partial
        self.attempts = []
        self.served = []
        self.movie_first = None
        super().__init__(bda, resources, out, "fixture", 25)
        if scene:
            self.files[(drives[0] + PREFIX[1:] + "AUTOTEST.P3T").lower()] = encode(
                {"scene": scene[0], "subscene": scene[1], "procedure_id": 0})

    def fopen(self, path, mode, *args):
        name = self.string(path)
        key = name.lower()
        mode_pointer = mode
        mode = self.string(mode)
        if len(name) > 2 and name[1:].lower().startswith(PREFIX[1:].lower()):
            relative = name[len(PREFIX):].replace("\\", "/")
            self.attempts.append(name)
            if name[0] not in self.drives:
                return 0
            if self.partial and name[0] == "B" and relative.lower() != "manifest.p3m":
                return 0
            # Configuration is writable user data in the selected resource
            # tree. Keep source assets read-only; writes remain in memory.
            if relative.lower() == "pal3cfg.dat" and any(c in mode for c in "wa+"):
                return super().fopen(path, mode_pointer, *args)
            if key in self.files:
                stream = io.BytesIO(self.files[key])
            else:
                # Match the delivered installation, which has PAK, no loose packs.
                if relative.lower().endswith((".p3a", ".p3s", ".p3c", ".p3b", ".p3i", ".p3f")):
                    return 0
                target = (self.resources / relative).resolve()
                assert target.is_relative_to(self.resources)
                if not target.is_file():
                    return 0
                assert not any(c in mode for c in "wa+")
                stream = target.open("rb")
            handle = self.next_handle
            self.next_handle += 1
            self.handles[handle] = (key, mode, stream)
            self.served.append(name)
            self.opened_paths.append(name)
            return handle
        return super().fopen(path, mode_pointer, *args)

    def event(self, code, key, *args):
        self.event_polls += 1
        frame = self.stats()[2]
        if frame != self.last_frame:
            self.last_frame = frame
            log = self.log()
            if self.drive_mode == "newgame":
                if "TITLE=OPEN" in log and self.enter_start is None and frame >= 100 and self.ticks >= 350:
                    self.enter_start = frame
                    self.events.append((9, 25))
                if self.enter_start is not None and frame == self.enter_start + 3:
                    self.events.append((10, 25))
                if "MOVIE_VIDEO=OPEN" in log and self.movie_first is None:
                    self.movie_first = frame
                done = self.movie_first is not None and frame >= self.movie_first + 25
            else:
                done = frame >= (4 if self.partial else 25)
            if done and not self.stop_injected:
                self.capture("screen")
                self.stop_injected = True
                self.events.append((9, 41))
        event = self.events.pop(0) if self.events else (-1, -1)
        self.word(code, event[0])
        self.word(key, event[1])
        return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bda", type=Path, default=ROOT / "build/b-drive-release/H1PAL3.bda")
    parser.add_argument("--resources", type=Path, default=ROOT / "build/resources-movie480/PAL3")
    parser.add_argument("--output-dir", type=Path, default=ROOT / "build/b-drive-verification")
    parser.add_argument("--case", action="append", help="Run only the named case; may be repeated")
    parser.add_argument("--seconds", type=int, default=180)
    args = parser.parse_args()
    args.output_dir.mkdir(parents=True, exist_ok=True)
    bda_sha = hashlib.sha256(args.bda.read_bytes()).hexdigest()
    results = []
    for label, drives, mode, scene, partial in [
        ("a-only", "A", "newgame", None, False),
        ("b-only", "B", "newgame", None, False),
        ("both-prefer-b", "BA", "title", None, False),
        ("b-ordinary-m01", "B", "scene", ("M01", "2"), False),
        ("b-city-q01", "B", "scene", ("Q01", "b"), False),
        ("b-city-q09", "B", "scene", ("Q09", "c"), False),
        ("partial-b-no-mixing", "BA", "error", None, True),
    ]:
        if args.case and label not in args.case:
            continue
        out = args.output_dir / label
        out.mkdir(exist_ok=True)
        machine = DriveMachine(args.bda, args.resources, out, drives, mode, scene, partial)
        while not machine.finished and time.monotonic() - machine.started < args.seconds:
            machine.uc.emu_start(machine.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,
                                 0, timeout=15_000_000, count=0)
        log = machine.log()
        (out / "game.log").write_text(log, encoding="utf-8")
        assert machine.finished, (label, hex(machine.uc.reg_read(UC_MIPS_REG_PC)))
        assert not machine.handles and not machine.allocations, label
        assert not machine.gui_active and not machine.audio_active, label
        assert not machine.dialogs, (label, machine.dialogs)
        expected = "B" if "B" in drives else "A"
        assert machine.served and all(p[0] == expected for p in machine.served), (label, machine.served)
        if partial:
            assert machine.uc.reg_read(UC_MIPS_REG_V0) == 1, label  # PAL3_ASSET_ERR_OPEN
            assert "ASSET_LOAD=FAILED" in log and "TITLE=OPEN" not in log
            assert not any(p[0] == "A" for p in machine.attempts)
        else:
            assert machine.uc.reg_read(UC_MIPS_REG_V0) == 0, label
            assert "ASSET_LOAD=OK" in log and "ASSET_DRIVE=" + expected in log, label
            assert "SCE_VM=ERROR" not in log and "MOVIE_DECODE_ERROR=" not in log
            assert any(p.endswith("PAL3.PAK") for p in machine.served)
            if mode == "newgame":
                assert machine.movie_first is not None, label
                assert any(p.endswith("pal3op.p3v") for p in machine.served), label
                assert any(p.endswith("pal3op.p3w") for p in machine.served), label
                assert any(p.endswith("pi01.p3w") for p in machine.served), label
                assert machine.audio_submissions, label
            if scene:
                assert "AUTOTEST_SCENE_REQUEST_RESULT=0" in log, label
        record = {"label": label, "ok": True, "selected_drive": expected,
                  "frames": machine.stats()[2], "seconds": time.monotonic() - machine.started,
                  "resources_opened": machine.served, "attempts": machine.attempts,
                  "leaked_handles": len(machine.handles), "leaked_allocations": len(machine.allocations)}
        if 'h1_clock_stats' in machine.meta['symbols']:
            clock=struct.unpack('<52I',machine.read(machine.meta['symbols']['h1_clock_stats'],208))
            assert clock[3]==0 and clock[2] in (0,2), (label,clock)
            if clock[2]==2:assert clock[8:19]==clock[41:52],(label,clock)
            record['clock_state']=clock[2]
        if 'pal3_accel_stats' in machine.meta['symbols']:
            names=('transform_calls','transform_vertices','scalar_vertices','rgb_pixels','clear_pixels','idct_blocks','reconstruction_blocks')
            record['acceleration']=dict(zip(names,struct.unpack('<7I',machine.read(machine.meta['symbols']['pal3_accel_stats'],28))))
        results.append(record)
        print(json.dumps({k: v for k, v in record.items() if k not in ("resources_opened", "attempts")}), flush=True)
    assert hashlib.sha256(args.bda.read_bytes()).hexdigest() == bda_sha
    result = {"ok": True, "bda_sha256": bda_sha,
              "kind": "Production MIPS BDA with modeled A/B filesystems; not physical H1 performance",
              "manifest_sha256": hashlib.sha256((args.resources / "manifest.p3m").read_bytes()).hexdigest(),
              "bundle_sha256": hashlib.sha256((args.resources / "PAL3.PAK").read_bytes()).hexdigest(),
              "cases": results, "hardware_verified": False}
    (args.output_dir / "verification.json").write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
