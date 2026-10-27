"""Find exact production PAK members touched by hardware test scenarios."""
import bisect
import hashlib
import json
import struct
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "platform/tests"), str(ROOT / "tools/legacy_assets")]
from gameplay_mips import Pal3Machine, PREFIX
from scenarios_mips import encode
from pack_asset_bundle import parse_asset_bundle, bundle_path_hash
from unicorn.mips_const import UC_MIPS_REG_PC, UC_MIPS_REG_V0

RES = ROOT / "build/resources-movie480/PAL3"
OUT = ROOT / "build/hardware-20261025"
OUT.mkdir(exist_ok=True)
BDA = ROOT / "build/movie480-ship-release/H1PAL3.bda"
source = (RES / "PAL3.PAK").read_bytes()
records = parse_asset_bundle(source)
starts = [r[1] for r in records]
names = {bundle_path_hash(line.split("\t")[0]): line.split("\t")[0]
         for line in (RES / "PAL3.PAK.LST").read_text().splitlines()}
all_touched = set()
all_opened = set()


class Trace(Pal3Machine):
    def __init__(self, label, config):
        self.touched = set()
        self.label = label
        super().__init__(BDA, RES, OUT, "fixture", 14)
        if config:
            self.files[(PREFIX + "AUTOTEST.P3T").lower()] = encode(config)

    def fopen(self, path, mode, *args):
        name = self.string(path).lower()
        if name.endswith((".p3s", ".p3a", ".p3b", ".p3c", ".p3f", ".p3i")):
            return 0  # Production installs use only PAL3.PAK, never loose packs.
        return super().fopen(path, mode, *args)

    def fread(self, ptr, size, count, handle, *args):
        key, mode, stream = self.handles[handle]
        if key.endswith("pal3.pak"):
            off = stream.tell()
            end = off + size * count
            idx = max(0, bisect.bisect_right(starts, off) - 1)
            while idx < len(records) and records[idx][1] < end:
                keyhash, start, length = records[idx]
                if start + length > off and start < end:
                    self.touched.add(keyhash)
                idx += 1
        return super().fread(ptr, size, count, handle, *args)

    def event(self, code, key, *args):
        frame = self.stats()[2]
        if self.label == "opening":
            log = self.log()
            if "TITLE=OPEN" in log and "TITLE=CHOICE=" not in log and frame > 40 and not self.events:
                self.events.append((9, 25))
            if "MOVIE_VIDEO=OPEN" in log and frame > 60 and not self.stop_injected:
                self.stop_injected = True
                self.events.append((9, 41))
        elif frame >= self.limit and not self.stop_injected:
            self.stop_injected = True
            self.events.append((9, 41))
        event = self.events.pop(0) if self.events else (-1, -1)
        self.word(code, event[0])
        self.word(key, event[1])
        return 0


reports = []
for label, config in [
    ("ordinary-m01", {"scene": "M01", "subscene": "2", "procedure_id": 0}),
    ("city-q01", {"scene": "Q01", "subscene": "b", "procedure_id": 0}),
    ("city-q09", {"scene": "Q09", "subscene": "c", "procedure_id": 0}),
    ("opening", None),
]:
    machine = Trace(label, config)
    while not machine.finished and time.monotonic() - machine.started < 110:
        machine.uc.emu_start(machine.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,
                             0, timeout=15_000_000, count=0)
    assert machine.finished, (label, hex(machine.uc.reg_read(UC_MIPS_REG_PC)))
    assert machine.uc.reg_read(UC_MIPS_REG_V0) == 0
    assert not machine.allocations and not machine.handles
    (OUT / (label + "-trace.log")).write_text(machine.log(), encoding="utf-8")
    all_touched |= machine.touched
    all_opened |= set(machine.opened_paths)
    report = {"label": label, "members": [names[h] for h in sorted(machine.touched)],
              "opened": sorted(set(machine.opened_paths)), "missing": machine.missing,
              "frames": machine.stats()[2], "seconds": time.monotonic() - machine.started}
    reports.append(report)
    print(json.dumps({k: v for k, v in report.items() if k not in ("members", "opened")}), flush=True)

# Movement and NPC roaming may select other clips for an already loaded actor.
actor_ids = {names[h].split("/")[1].split("_")[0] for h in all_touched
             if names[h].startswith("role/")}
for keyhash, name in names.items():
    if name.startswith("role/") and name.split("/")[1].split("_")[0] in actor_ids:
        all_touched.add(keyhash)

# Keep each selected member's stored bytes unchanged, including expansion policy.
selected = [r for r in records if r[0] in all_touched]
payload = bytearray(24 + len(selected) * 12)
payload[:24] = struct.pack("<4s5I", b"P3R1", 1, len(selected), 24, len(payload), 0)
member_proof = []
for i, (keyhash, off, length) in enumerate(selected):
    while len(payload) % 4:
        payload.append(0)
    target_off = len(payload)
    blob = source[off:off + length]
    payload.extend(blob)
    struct.pack_into("<3I", payload, 24 + i * 12, keyhash, target_off, length)
    member_proof.append({"name": names[keyhash], "size": length,
                         "sha256": hashlib.sha256(blob).hexdigest(),
                         "production_offset": off, "test_offset": target_off})
struct.pack_into("<I", payload, 20, len(payload))
parse_asset_bundle(bytes(payload))
(OUT / "PAL3.PAK").write_bytes(payload)
report = {"bda_sha256": hashlib.sha256(BDA.read_bytes()).hexdigest(),
          "production_pak_sha256": hashlib.sha256(source).hexdigest(),
          "test_pak_sha256": hashlib.sha256(payload).hexdigest(),
          "test_pak_size": len(payload), "members": member_proof,
          "opened": sorted(all_opened), "scenarios": reports,
          "scope": "Scene test fixture; selected members are byte-identical. Not a complete game install."}
(OUT / "assets-provenance.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
print(json.dumps({"members": len(selected), "bytes": len(payload), "sha256": report["test_pak_sha256"]}))
