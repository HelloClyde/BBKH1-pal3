#!/usr/bin/env python3
"""Audit P151's natural M06/2 switch 24 -> 25 state-machine evidence."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import struct
import zlib
from pathlib import Path

from pal3_formats import CpkArchive, LzoDecoder, read_nav, read_scn


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
INPUT_FIELDS = (
    "INPUT_PRESSED_ACTIONS", "INPUT_RAW_KEYS", "INPUT_TOUCH_DOWN",
    "INPUT_RAW_X", "INPUT_RAW_Y", "INPUT_POINTER_X", "INPUT_POINTER_Y",
    "INPUT_PLAYER_X", "INPUT_PLAYER_Z_ABS", "INPUT_PLAYER_NAV_LAYER",
)
SWITCH_FIELDS = (
    "SCE_SWITCH_OBJECT", "SCE_SWITCH_STATE", "SCE_SWITCH_REMAINING",
    "SCE_SWITCH_ANIMATION_TICKS",
)
EXPECTED_SWITCHES = (
    {"object": 24, "state": 1, "remaining": 0, "animation_ticks": 160},
    {"object": 25, "state": 1, "remaining": 0, "animation_ticks": 20},
)
CASES: dict[str, dict[str, object]] = {
    "physical-cw": {"rotation": "CW", "input": "physical", "save": False},
    "touch-ccw": {"rotation": "CCW", "input": "touch", "save": False},
    "save-load-cw": {"rotation": "CW", "input": "physical", "save": True},
}
START = (-1108, 343)
NODE_24_POSITION = (-1108.3431396484375, 5.58056640625)
NODE_25_POSITION = (-944.3431396484375, -353.41943359375)
INTERACTION_RANGE = 300.0
SCENE_KEY = 0xBD61D7B7
M06_CPK_SHA256 = "4C2FEAC3FA2C664B91C117AA373258D6CFC6F881A3487B6A1296FBEB72674A8D"
SCN_SHA256 = "BE28E123062B66BB87BF6D68CED8C8CC28432BDBCF77873ADCAA6B259AC987B6"
NAV_SHA256 = "F4F500761B18EA451268305771DEEAA7D6C5BCE21E9F0A9A2723D8F22F55F9D9"
BASE_SCREENSHOTS = ("source.png", "approach.png", "switched.png", "exhausted.png", "firmware.png")
SAVE_SCREENSHOTS = ("saved.png", "loaded.png", "post-load-repeat.png")


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def _file_meta(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    return {"path": str(path), "size": len(data), "sha256": _sha256(data)}


def _signed(value: int) -> int:
    return value - 0x100000000 if value >= 0x80000000 else value


def _world_position(record: dict[str, int]) -> tuple[int, int]:
    return _signed(record["INPUT_PLAYER_X"]), -_signed(record["INPUT_PLAYER_Z_ABS"])


def _records(lines: list[str], fields: tuple[str, ...]) -> list[dict[str, int]]:
    records: list[dict[str, int]] = []
    current: dict[str, int] = {}
    start = -1
    for index, line in enumerate(lines):
        match = NUMBER_LINE.fullmatch(line)
        if match is None or match.group(1) not in fields:
            continue
        key, value = match.groups()
        if key == fields[0]:
            current = {}
            start = index
        current[key] = int(value)
        if all(field in current for field in fields):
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
    switches = _records(lines, SWITCH_FIELDS)
    return {
        "path": str(path), "size": len(data), "sha256": _sha256(data),
        "lines": lines, "values": values,
        "inputs": _records(lines, INPUT_FIELDS), "switches": switches,
    }


def source_audit(install: Path, lzo_path: Path) -> dict[str, object]:
    archive_path = install / "scene" / "M06.cpk"
    archive_meta = _file_meta(archive_path)
    archive = CpkArchive(archive_path, LzoDecoder(lzo_path))
    scn_data = archive.read("2.scn")
    nav_data = archive.read("2/2.nav")
    scene = read_scn(scn_data)
    layer = read_nav(nav_data).layers[0]
    issues: list[str] = []
    if archive_meta["sha256"] != M06_CPK_SHA256:
        issues.append("licensed M06.cpk hash changed")
    if _sha256(scn_data) != SCN_SHA256 or _sha256(nav_data) != NAV_SHA256:
        issues.append("licensed M06/2 SCN or NAV hash changed")
    expected = {
        24: (1, 1, 0, "_e.cvd", NODE_24_POSITION, 23, 0, 2, 0, (0, 0, 0, 0, 0, 0), 0, 25, "wg001"),
        25: (1, 1, 0, "_d.cvd", NODE_25_POSITION, 23, 0, 2, 0, (1, 1, 0, 0, 0, 0), 0, 65535, "wg005"),
    }
    rows = []
    for object_id, wanted in expected.items():
        node = next((item for item in scene.nodes if item.index == object_id), None)
        if node is None:
            issues.append(f"licensed switch {object_id} is missing")
            continue
        actual = (
            node.init_active, node.times, node.switch_state, node.name,
            (node.position[0], node.position[2]), node.node_type, node.nav_layer,
            node.trigger_type, node.is_non_blocking, node.parameters,
            node.sce_proc_id, node.linked_object_id, node.sfx_name,
        )
        if actual != wanted:
            issues.append(f"licensed switch {object_id} definition changed")
        rows.append({
            "object": object_id, "name": node.name,
            "position": [node.position[0], node.position[2]],
            "times": node.times, "parameters": list(node.parameters),
            "linked_object": node.linked_object_id,
        })
    start_cell = layer.cells[152 * layer.width + 54]
    step_x = (layer.max_coord[0] - layer.min_coord[0]) / (layer.width + 1)
    step_z = (layer.max_coord[2] - layer.min_coord[2]) / (layer.height + 1)
    start_world = (layer.min_coord[0] + 54 * step_x, layer.min_coord[2] + 152 * step_z)
    d24 = math.dist(start_world, NODE_24_POSITION)
    d25 = math.dist(start_world, NODE_25_POSITION)
    if start_cell.distance_to_border == 0 or d24 <= INTERACTION_RANGE or d25 <= INTERACTION_RANGE:
        issues.append("authored NAV start is not legal and outside both switch ranges")
    return {
        "status": "pass" if not issues else "fail", "issues": issues,
        "archive": archive_meta,
        "scn": {"size": len(scn_data), "sha256": _sha256(scn_data)},
        "nav": {"size": len(nav_data), "sha256": _sha256(nav_data), "width": layer.width, "height": layer.height},
        "switches": rows,
        "start": {"nav": [54, 152], "world": list(start_world), "distance_to_border": start_cell.distance_to_border, "distance_to_24": d24, "distance_to_25": d25},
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
        valid = (
            magic == 0x00563350 and version == 3 and header_size == 24
            and payload_size == 1068 and (zlib.crc32(payload) & 0xFFFFFFFF) == crc
        )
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
        slots.append({
            "index": index, "valid": valid, "sequence": sequence,
            "scene": scene, "subscene": subscene,
            "global_count": global_count, "switch_count": switch_count,
            "payload_crc32": f"{crc:08X}", "switches": switches,
        })
    valid_slots = [slot for slot in slots if slot["valid"]]
    latest = max(valid_slots, key=lambda slot: int(slot["sequence"]), default=None)
    expected = [
        {"scene_key": SCENE_KEY, "object": 24, "value": 1},
        {"scene_key": SCENE_KEY, "object": 25, "value": 1},
    ]
    issues = []
    if latest is None:
        issues.append("no valid PAL3 v3 save slot with a matching CRC")
    elif latest["scene"] != "M06" or latest["subscene"] != "2" or latest["switches"] != expected:
        issues.append("latest save slot does not contain exact M06/2 switch 24/25 state")
    return {
        "status": "pass" if not issues else "fail", "issues": issues,
        "file": _file_meta(path), "slots": slots, "latest": latest,
    }


def audit_case(name: str, parsed: dict[str, object], save_path: Path | None = None) -> dict[str, object]:
    plan = CASES[name]
    lines = parsed["lines"]
    values = parsed["values"]
    inputs = parsed["inputs"]
    switches = parsed["switches"]
    assert isinstance(lines, list) and isinstance(values, dict)
    assert isinstance(inputs, list) and isinstance(switches, list)
    issues: list[str] = []
    if parsed["size"] != 65536 or "PAL3 FOR 9588 P3" not in lines:
        issues.append("device log is not a complete 64 KiB PAL3 log")
    required_values = {
        "FRAMEBUFFER_ROTATE_180": 1, "AUTOTEST_GLOBAL_ID_ABS": 32768,
        "AUTOTEST_GLOBAL_VALUE": 21500, "AUTOTEST_GLOBAL_RESULT": 0,
        "AUTOTEST_PROC": 0, "AUTOTEST_FOLLOWUP_PROC": 0,
        "AUTOTEST_AUTO_CONFIRM": 0, "AUTOTEST_PLAYER_RESULT": 0,
        "AUTOTEST_PLAYER_X": START[0] & 0xFFFFFFFF,
        "AUTOTEST_PLAYER_Z": START[1], "FINAL_TRIGGER_COUNT": 0,
        "AUDIO_WRITE_ERRORS": 0, "SHUTDOWN_MEM_CURRENT": 0,
        "MEM_FAILED_ALLOCS": 0, "MEM_INVALID_FREES": 0,
    }
    for key, expected in required_values.items():
        if values.get(key, [])[-1:] != [expected]:
            issues.append(f"{key} did not end at {expected}")
    if f"AUTOTEST_ROTATION={plan['rotation']}" not in lines or f"FINAL_ROTATION={plan['rotation']}" not in lines:
        issues.append("rotation did not match the case")
    if "STARTUP_INPUT_RELEASED=1" not in lines or "MENU=EXIT" not in lines or values.get("MENU_EXIT_INPUT_RELEASED", [])[-1:] != [1]:
        issues.append("startup release or clean production exit is missing")
    if any(line.startswith("SCE_ERROR") for line in lines):
        issues.append("SCE error was recorded")
    if "SCE_LOAD_SCENE=" not in lines or "M06" not in lines or values.get("SCE_SCENE_TRIANGLES", [])[:1] != [10502] or values.get("SCE_SCENE_NPCS", [])[:1] != [18]:
        issues.append("licensed M06/2 scene metrics are missing")
    switch_view = [
        {"object": item["SCE_SWITCH_OBJECT"], "state": item["SCE_SWITCH_STATE"],
         "remaining": item["SCE_SWITCH_REMAINING"], "animation_ticks": item["SCE_SWITCH_ANIMATION_TICKS"]}
        for item in switches
    ]
    if switch_view != list(EXPECTED_SWITCHES):
        issues.append("switch evidence is not the unique exhausted 24 -> 25 chain")
    start_d24 = math.dist(START, NODE_24_POSITION)
    start_d25 = math.dist(START, NODE_25_POSITION)
    if start_d24 <= INTERACTION_RANGE or start_d25 <= INTERACTION_RANGE:
        issues.append("configured start is not outside both interaction ranges")
    direction = [record for record in inputs if record["INPUT_PRESSED_ACTIONS"] & 15]
    before_switch = switches[0]["line_index"] if switches else 1 << 30
    approach = [record for record in direction if record["line_index"] < before_switch]
    distances = [math.dist(_world_position(record), NODE_24_POSITION) for record in approach]
    if not distances or min(distances) >= INTERACTION_RANGE or min(distances) >= start_d24:
        issues.append("live movement did not approach switch 24 from outside its range")
    if plan["input"] == "physical":
        if not any(record["INPUT_RAW_KEYS"] != 0 and record["INPUT_TOUCH_DOWN"] == 0 for record in approach):
            issues.append("physical D-pad approach is missing")
    else:
        if not any(record["INPUT_RAW_KEYS"] == 0 and record["INPUT_TOUCH_DOWN"] == 1 for record in approach):
            issues.append("pure-touch CCW D-pad approach is missing")
    confirms = [record for record in inputs if record["INPUT_PRESSED_ACTIONS"] & 16]
    activation = [record for record in confirms if record["line_index"] < before_switch]
    post_switch = [record for record in confirms if switches and record["line_index"] > switches[-1]["line_index"]]
    if not activation or not post_switch:
        issues.append("activation confirm or exhausted-switch repeat confirm is missing")
    elif plan["input"] == "physical" and not (
        activation[-1]["INPUT_RAW_KEYS"] != 0 and activation[-1]["INPUT_TOUCH_DOWN"] == 0
    ):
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
            "LOAD_SCENE_INIT_RESULT": 0,
        }.items():
            if values.get(key, [])[-1:] != [expected]:
                issues.append(f"{key} did not prove persistence")
        load_line = next((index for index, line in enumerate(lines) if line == "LOAD_SCENE_INIT_RESULT=0"), None)
        if load_line is None or not any(record["line_index"] > load_line for record in post_switch):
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
        "start_distance": {"switch_24": start_d24, "switch_25": start_d25},
        "minimum_approach_distance": min(distances, default=None),
        "switches": switch_view, "confirm_count": len(confirms),
        "persistence": persistence, "screenshots": screenshots,
    }


def build_report(evidence: Path, install: Path, lzo_path: Path, bda: Path | None = None) -> dict[str, object]:
    source = source_audit(install, lzo_path)
    cases = []
    for name, plan in CASES.items():
        root = evidence / name
        cases.append(audit_case(
            name, read_log(root / "PAL3PERF.LOG"),
            root / "PAL3SAVE.DAT" if bool(plan["save"]) else None,
        ))
    report: dict[str, object] = {
        "schema": "pal3-m06-natural-switch-matrix-v1",
        "status": "pass" if source["status"] == "pass" and all(item["status"] == "pass" for item in cases) else "fail",
        "scene": "M06/2", "switch_link": "24->25", "source": source, "cases": cases,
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
    print(f"M06 natural switch matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
