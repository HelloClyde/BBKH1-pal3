#!/usr/bin/env python3
"""Audit P152's natural M06/3 switch 9 -> procedure 501 -> bridge 10 evidence."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import struct
import zlib
from collections import deque
from pathlib import Path

from pal3_formats import CpkArchive, LzoDecoder, read_nav, read_sce, read_scn
from pal3_sce import decode_sce


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
INPUT_FIELDS = (
    "INPUT_PRESSED_ACTIONS", "INPUT_RAW_KEYS", "INPUT_TOUCH_DOWN",
    "INPUT_RAW_X", "INPUT_RAW_Y", "INPUT_POINTER_X", "INPUT_POINTER_Y",
    "INPUT_PLAYER_X", "INPUT_PLAYER_Z_ABS", "INPUT_PLAYER_NAV_LAYER",
)
CASES: dict[str, dict[str, object]] = {
    "physical-cw": {"rotation": "CW", "input": "physical", "save": False},
    "touch-ccw": {"rotation": "CCW", "input": "touch", "save": False},
    "save-load-cw": {"rotation": "CW", "input": "physical", "save": True},
}
START = (80, 366)
SWITCH_POSITION = (-243.528564453125, 233.6287841796875)
SCENE_KEY = 0xBC61D624
INTERACTION_RANGE = 300.0
M06_CPK_SHA256 = "4C2FEAC3FA2C664B91C117AA373258D6CFC6F881A3487B6A1296FBEB72674A8D"
SCN_SHA256 = "A783953054BE95394DCDD2A060D428F6F743CCC79ABF86AE17DE2D084DF98EF5"
NAV_SHA256 = "849DDA2A2BCF4952867973FAB4EE968D61E63BF20091B9E940D4281384A213E2"
BASE_SCREENSHOTS = ("source.png", "approach.png", "raised.png", "exhausted.png", "firmware.png")
SAVE_SCREENSHOTS = ("saved.png", "loaded.png", "post-load-repeat.png")
EXPECTED_CHAIN = {
    "SCE_SWITCH_OBJECT": 9, "SCE_SWITCH_STATE": 1,
    "SCE_SWITCH_REMAINING": 0, "SCE_SWITCH_ANIMATION_TICKS": 160,
    "TRIGGER_COUNT": 1, "TRIGGER_KIND": 2, "TRIGGER_INDEX": 9,
    "TRIGGER_PROC": 501, "SCE_START_RESULT": 0,
    "SCE_OBJECT_ACTIVE": 10, "SCE_OBJECT_ACTIVE_STATE": 1,
    "SCE_OBJECT_TRIGGER": 10, "SCE_OBJECT_TRIGGER_STATE": 1,
    "SCE_OBJECT_TRIGGER_MOVE_TICKS": 75,
    "SCE_OBJECT_MOVE_COMPLETE": 10, "SCE_OBJECT_MOVE_TRIGGERED": 1,
    "SCE_OBJECT_MOVE_OFFSET_Y_Q16": 37 * 65536,
}


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def _file_meta(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    return {"path": str(path), "size": len(data), "sha256": _sha256(data)}


def _signed(value: int) -> int:
    return value - 0x100000000 if value >= 0x80000000 else value


def _world_position(record: dict[str, int]) -> tuple[int, int]:
    return _signed(record["INPUT_PLAYER_X"]), -_signed(record["INPUT_PLAYER_Z_ABS"])


def _input_records(lines: list[str]) -> list[dict[str, int]]:
    records: list[dict[str, int]] = []
    current: dict[str, int] = {}
    start = -1
    for index, line in enumerate(lines):
        match = NUMBER_LINE.fullmatch(line)
        if match is None or match.group(1) not in INPUT_FIELDS:
            continue
        key, value = match.groups()
        if key == INPUT_FIELDS[0]:
            current = {}
            start = index
        current[key] = int(value)
        if all(field in current for field in INPUT_FIELDS):
            current["line_index"] = start
            records.append(current)
            current = {}
    return records


def read_log(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    lines = data.rstrip(b"\0").decode("utf-8").splitlines()
    values: dict[str, list[int]] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match:
            values.setdefault(match.group(1), []).append(int(match.group(2)))
    return {
        "path": str(path), "size": len(data), "sha256": _sha256(data),
        "lines": lines, "values": values, "inputs": _input_records(lines),
    }


def _nav_world(layer: object, x: int, z: int) -> tuple[float, float]:
    step_x = (layer.max_coord[0] - layer.min_coord[0]) / (layer.width + 1)
    step_z = (layer.max_coord[2] - layer.min_coord[2]) / (layer.height + 1)
    return layer.min_coord[0] + x * step_x, layer.min_coord[2] + z * step_z


def _nav_distance(layer: object, start: tuple[int, int], goal: tuple[int, int]) -> int | None:
    def valid(cell: tuple[int, int]) -> bool:
        x, z = cell
        return 0 <= x < layer.width and 0 <= z < layer.height and layer.cells[z * layer.width + x].distance_to_border != 0
    queue = deque([start])
    distances = {start: 0}
    while queue:
        x, z = queue.popleft()
        if (x, z) == goal:
            return distances[(x, z)]
        for neighbor in ((x - 1, z), (x + 1, z), (x, z - 1), (x, z + 1)):
            if valid(neighbor) and neighbor not in distances:
                distances[neighbor] = distances[(x, z)] + 1
                queue.append(neighbor)
    return None


def source_audit(install: Path, lzo_path: Path) -> dict[str, object]:
    archive_path = install / "scene" / "M06.cpk"
    archive_meta = _file_meta(archive_path)
    archive = CpkArchive(archive_path, LzoDecoder(lzo_path))
    scn_data = archive.read("3.scn")
    nav_data = archive.read("3/3.nav")
    scene = read_scn(scn_data)
    layer = read_nav(nav_data).layers[0]
    program = decode_sce(read_sce(archive.read("m06.sce")))
    procedure = next((item for item in program.procedures if item.source.proc_id == 501), None)
    switch = next((item for item in scene.nodes if item.index == 9), None)
    bridge = next((item for item in scene.nodes if item.index == 10), None)
    issues: list[str] = []
    if archive_meta["sha256"] != M06_CPK_SHA256:
        issues.append("licensed M06.cpk hash changed")
    if _sha256(scn_data) != SCN_SHA256 or _sha256(nav_data) != NAV_SHA256:
        issues.append("licensed M06/3 SCN or NAV hash changed")
    if switch is None or not (
        switch.init_active == 1 and switch.times == 1 and switch.switch_state == 0
        and switch.name == "_e.cvd" and switch.node_type == 23
        and switch.nav_layer == 0 and switch.trigger_type == 2
        and switch.is_non_blocking == 0 and switch.parameters == (0, 0, 0, 0, 0, 0)
        and switch.sce_proc_id == 501 and switch.linked_object_id == 65535
        and math.dist((switch.position[0], switch.position[2]), SWITCH_POSITION) < 0.001
    ):
        issues.append("licensed switch 9 definition changed")
    if bridge is None or not (
        bridge.init_active == 0 and bridge.times == 255 and bridge.switch_state == 0
        and bridge.name == "_f.pol" and bridge.node_type == 22
        and bridge.nav_layer == 0 and bridge.trigger_type == 0
        and bridge.is_non_blocking == 1 and bridge.parameters == (0, 0, 0, 0, 0, 0)
        and bridge.sce_proc_id == 0 and bridge.linked_object_id == 65535
        and math.dist((bridge.position[0], bridge.position[2]), (404.471435546875, 530.6287841796875)) < 0.001
        and abs(bridge.position[1] + 37.0) < 0.001
    ):
        issues.append("licensed bridge 10 definition changed")
    actual_instructions = [] if procedure is None else [
        (item.name, tuple(item.operands)) for item in procedure.instructions
    ]
    if procedure is None or procedure.source.name != "区块3机关控制浮桥" or actual_instructions != [
        ("ObjectActive", (10, 1)), ("Trigger", (10,)),
    ]:
        issues.append("licensed procedure 501 changed")
    start_nav = (127, 151)
    goal_nav = (100, 140)
    start_cell = layer.cells[start_nav[1] * layer.width + start_nav[0]]
    goal_cell = layer.cells[goal_nav[1] * layer.width + goal_nav[0]]
    start_world = _nav_world(layer, *start_nav)
    goal_world = _nav_world(layer, *goal_nav)
    route = _nav_distance(layer, start_nav, goal_nav)
    distance = math.dist(start_world, SWITCH_POSITION)
    if start_cell.distance_to_border == 0 or goal_cell.distance_to_border == 0 or route is None or distance <= INTERACTION_RANGE:
        issues.append("authored range-outside NAV route is not legal and connected")
    return {
        "status": "pass" if not issues else "fail", "issues": issues,
        "archive": archive_meta,
        "scn": {"size": len(scn_data), "sha256": _sha256(scn_data)},
        "nav": {"size": len(nav_data), "sha256": _sha256(nav_data), "width": layer.width, "height": layer.height},
        "switch": None if switch is None else {"index": 9, "position": [switch.position[0], switch.position[2]], "times": switch.times, "procedure": switch.sce_proc_id},
        "bridge": None if bridge is None else {"index": 10, "position": list(bridge.position), "active": bridge.init_active, "type": bridge.node_type},
        "procedure": actual_instructions,
        "route": {"start_nav": list(start_nav), "start_world": list(start_world), "goal_nav": list(goal_nav), "goal_world": list(goal_world), "steps": route, "distance": distance, "distance_to_border": start_cell.distance_to_border},
    }


def read_save(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    slots = []
    for index in range(2):
        offset = index * 1092
        if len(data) < offset + 1092:
            break
        slot = data[offset:offset + 1092]
        magic, version, header_size, sequence, payload_size, crc, _ = struct.unpack_from("<IHHIIII", slot)
        payload = slot[24:1092]
        valid = magic == 0x00563350 and version == 3 and header_size == 24 and payload_size == 1068 and (zlib.crc32(payload) & 0xFFFFFFFF) == crc
        scene = payload[:8].split(b"\0", 1)[0].decode("ascii", errors="replace")
        subscene = payload[8:16].split(b"\0", 1)[0].decode("ascii", errors="replace")
        global_count, switch_count = struct.unpack_from("<II", payload, 36)
        switches = [
            {"scene_key": key, "object": object_id, "value": value}
            for key, object_id, value in (
                struct.unpack_from("<IBB", payload, 812 + item * 6)
                for item in range(min(switch_count, 32))
            )
        ] if valid else []
        slots.append({"index": index, "valid": valid, "sequence": sequence, "scene": scene, "subscene": subscene, "global_count": global_count, "switch_count": switch_count, "payload_crc32": f"{crc:08X}", "switches": switches})
    latest = max((slot for slot in slots if slot["valid"]), key=lambda slot: int(slot["sequence"]), default=None)
    expected = [
        {"scene_key": SCENE_KEY, "object": 9, "value": 1},
        {"scene_key": SCENE_KEY, "object": 10, "value": 1},
    ]
    issues = []
    if latest is None:
        issues.append("no valid PAL3 v3 save slot with a matching CRC")
    elif latest["scene"] != "M06" or latest["subscene"] != "3" or latest["switches"] != expected:
        issues.append("latest save slot does not contain exact M06/3 switch/bridge state")
    return {"status": "pass" if not issues else "fail", "issues": issues, "file": _file_meta(path), "slots": slots, "latest": latest}


def _line_index(lines: list[str], text: str) -> int | None:
    return next((index for index, line in enumerate(lines) if line == text), None)


def audit_case(name: str, parsed: dict[str, object], save_path: Path | None = None) -> dict[str, object]:
    plan = CASES[name]
    lines = parsed["lines"]
    values = parsed["values"]
    inputs = parsed["inputs"]
    assert isinstance(lines, list) and isinstance(values, dict) and isinstance(inputs, list)
    issues: list[str] = []
    if parsed["size"] != 65536 or "PAL3 FOR 9588 P3" not in lines:
        issues.append("device log is not a complete 64 KiB PAL3 log")
    required = {
        "FRAMEBUFFER_ROTATE_180": 1, "AUTOTEST_GLOBAL_ID_ABS": 32768,
        "AUTOTEST_GLOBAL_VALUE": 21500, "AUTOTEST_GLOBAL_RESULT": 0,
        "AUTOTEST_PROC": 0, "AUTOTEST_FOLLOWUP_PROC": 0,
        "AUTOTEST_AUTO_CONFIRM": 0, "AUTOTEST_PLAYER_RESULT": 0,
        "AUTOTEST_PLAYER_X": 80, "AUTOTEST_PLAYER_Z": 366,
        "SCE_SCENE_TRIANGLES": 3715, "SCE_SCENE_NPCS": 18,
        "SCE_SCENE_INITIALIZER": 1501, "FINAL_TRIGGER_COUNT": 1,
        "FINAL_TRIGGER_PROC": 501, "AUDIO_WRITE_ERRORS": 0,
        "SHUTDOWN_MEM_CURRENT": 0, "MEM_FAILED_ALLOCS": 0,
        "MEM_INVALID_FREES": 0,
    }
    for key, expected in required.items():
        if values.get(key, [])[-1:] != [expected]:
            issues.append(f"{key} did not end at {expected}")
    for key, expected in EXPECTED_CHAIN.items():
        if values.get(key, []) != [expected]:
            issues.append(f"{key} is not the unique expected bridge-chain value {expected}")
    if values.get("SCE_PROC_START", []).count(501) != 1 or values.get("SCE_PROC_COMPLETE", []).count(501) != 1:
        issues.append("procedure 501 did not start and complete exactly once")
    if f"AUTOTEST_ROTATION={plan['rotation']}" not in lines or f"FINAL_ROTATION={plan['rotation']}" not in lines:
        issues.append("rotation did not match the case")
    if "SCE_LOAD_SCENE=" not in lines or "M06" not in lines or "SCE_LOAD_SUBSCENE=" not in lines or "3" not in lines:
        issues.append("licensed M06/3 scene identity is missing")
    if "STARTUP_INPUT_RELEASED=1" not in lines or "MENU=EXIT" not in lines or values.get("MENU_EXIT_INPUT_RELEASED", [])[-1:] != [1]:
        issues.append("startup release or clean production exit is missing")
    if any(line.startswith("SCE_ERROR") for line in lines):
        issues.append("SCE error was recorded")
    switch_line = _line_index(lines, "SCE_SWITCH_OBJECT=9")
    move_line = _line_index(lines, "SCE_OBJECT_MOVE_COMPLETE=10")
    release_line = _line_index(lines, "STARTUP_INPUT_RELEASED=1")
    direction = [record for record in inputs if record["INPUT_PRESSED_ACTIONS"] & 15 and release_line is not None and record["line_index"] > release_line and (switch_line is None or record["line_index"] < switch_line)]
    distances = [math.dist(_world_position(record), SWITCH_POSITION) for record in direction]
    start_distance = math.dist(START, SWITCH_POSITION)
    if not distances or min(distances) >= INTERACTION_RANGE or min(distances) >= start_distance:
        issues.append("live movement did not approach switch 9 from outside its range")
    if plan["input"] == "physical":
        if not any(record["INPUT_RAW_KEYS"] != 0 and record["INPUT_TOUCH_DOWN"] == 0 for record in direction):
            issues.append("physical D-pad approach is missing")
    elif not any(record["INPUT_RAW_KEYS"] == 0 and record["INPUT_TOUCH_DOWN"] == 1 for record in direction):
        issues.append("pure-touch CCW D-pad approach is missing")
    confirms = [record for record in inputs if record["INPUT_PRESSED_ACTIONS"] & 16 and release_line is not None and record["line_index"] > release_line]
    activation = [record for record in confirms if switch_line is not None and record["line_index"] < switch_line]
    repeats = [record for record in confirms if move_line is not None and record["line_index"] > move_line]
    if not activation or not repeats:
        issues.append("activation confirm or exhausted-switch repeat confirm is missing")
    elif plan["input"] == "physical" and not (activation[-1]["INPUT_RAW_KEYS"] != 0 and activation[-1]["INPUT_TOUCH_DOWN"] == 0):
        issues.append("switch activation was not a physical confirm")
    elif plan["input"] == "touch" and not (
        activation[-1]["INPUT_RAW_KEYS"] == 0 and activation[-1]["INPUT_TOUCH_DOWN"] == 1
        and 35 <= activation[-1]["INPUT_RAW_X"] <= 42 and 284 <= activation[-1]["INPUT_RAW_Y"] <= 291
        and activation[-1]["INPUT_POINTER_X"] >= 280 and activation[-1]["INPUT_POINTER_Y"] >= 190
    ):
        issues.append("switch activation was not the CCW raw-touch confirm mapping")
    persistence = None
    if bool(plan["save"]):
        for key, expected in {
            "SAVE_SWITCHES": 2, "LOAD_SWITCHES": 2,
            "MENU_SAVE_RESULT": 0, "MENU_LOAD_RESULT": 0,
            "LOAD_SCENE_INIT_RESULT": 0, "SCE_OBJECT_RESTORE": 10,
            "SCE_OBJECT_RESTORE_ACTIVE": 1, "SCE_OBJECT_RESTORE_STATE": 1,
            "SCE_OBJECT_RESTORE_OFFSET_Y_Q16": 37 * 65536,
        }.items():
            if values.get(key, [])[-1:] != [expected]:
                issues.append(f"{key} did not prove bridge persistence")
        load_line = _line_index(lines, "LOAD_SCENE_INIT_RESULT=0")
        if load_line is None or not any(record["line_index"] > load_line for record in repeats):
            issues.append("no post-load exhausted-switch confirm was recorded")
        if save_path is None or not save_path.is_file():
            issues.append("exported PAL3SAVE.DAT is missing")
        else:
            persistence = read_save(save_path)
            if persistence["status"] != "pass":
                issues.extend(persistence["issues"])
    evidence_root = Path(str(parsed["path"])).parent
    screenshots = []
    for filename in BASE_SCREENSHOTS + (SAVE_SCREENSHOTS if bool(plan["save"]) else ()):
        path = evidence_root / filename
        if not path.is_file() or path.stat().st_size == 0:
            issues.append(f"screenshot {filename} is missing")
        else:
            screenshots.append(_file_meta(path))
    return {
        "name": name, "status": "pass" if not issues else "fail", "issues": issues,
        "rotation": plan["rotation"], "input": plan["input"],
        "log": {"path": parsed["path"], "size": parsed["size"], "sha256": parsed["sha256"]},
        "start_distance": start_distance, "minimum_approach_distance": min(distances, default=None),
        "confirm_count": len(confirms), "chain": {key.lower(): values.get(key, []) for key in EXPECTED_CHAIN},
        "persistence": persistence, "screenshots": screenshots,
    }


def build_report(evidence: Path, install: Path, lzo_path: Path, bda: Path | None = None) -> dict[str, object]:
    source = source_audit(install, lzo_path)
    cases = []
    for name, plan in CASES.items():
        root = evidence / name
        cases.append(audit_case(name, read_log(root / "PAL3PERF.LOG"), root / "PAL3SAVE.DAT" if bool(plan["save"]) else None))
    report: dict[str, object] = {
        "schema": "pal3-m06-natural-bridge-matrix-v1",
        "status": "pass" if source["status"] == "pass" and all(item["status"] == "pass" for item in cases) else "fail",
        "scene": "M06/3", "switch": 9, "procedure": 501, "bridge": 10,
        "source": source, "cases": cases,
    }
    if bda is not None:
        report["bda"] = _file_meta(bda)
    return report


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--evidence", type=Path, required=True)
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--lzo", type=Path, required=True)
    parser.add_argument("--bda", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = build_report(args.evidence, args.install, args.lzo, args.bda)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"M06 natural bridge matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
