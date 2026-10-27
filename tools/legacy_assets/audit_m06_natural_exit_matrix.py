#!/usr/bin/env python3
"""Audit P150's natural M06/2 and M06/4 exits to Q04/Q04p."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
from pathlib import Path

from pal3_formats import CpkArchive, LzoDecoder, read_nav, read_sce, read_scn
from pal3_sce import decode_sce


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
INPUT_FIELDS = (
    "INPUT_PRESSED_ACTIONS", "INPUT_RAW_KEYS", "INPUT_TOUCH_DOWN",
    "INPUT_RAW_X", "INPUT_RAW_Y", "INPUT_POINTER_X", "INPUT_POINTER_Y",
    "INPUT_PLAYER_X", "INPUT_PLAYER_Z_ABS", "INPUT_PLAYER_NAV_LAYER",
)
DIRECTION_ACTIONS = (1, 2, 4, 8)
SCREENSHOTS = (
    "source.png", "approach.png", "target-note.png", "target-scene.png",
    "firmware.png",
)
M06_CPK_SHA256 = (
    "4C2FEAC3FA2C664B91C117AA373258D6CFC6F881A3487B6A1296FBEB72674A8D"
)


def _roles(first: int, last: int) -> list[tuple[int, int]]:
    return [(role_id, 1) for role_id in range(first, last + 1)]


CASES: dict[str, dict[str, object]] = {
    "p2012-lower-physical-cw": {
        "procedure": 2012, "node": 27, "story": 21399,
        "rotation": "CW", "input": "physical", "source": "2",
        "source_triangles": 10502, "source_npcs": 18,
        "start": (40, -1286), "target": "Q04", "triangles": 10191,
        "npcs": 14, "initializer": 1502, "roles": _roles(23, 25),
        "pi06": False, "final_pc": 214,
        "final_player": (4294967261, 4294966655),
    },
    "p2012-window-touch-ccw": {
        "procedure": 2012, "node": 27, "story": 21400,
        "rotation": "CCW", "input": "touch", "source": "2",
        "source_triangles": 10502, "source_npcs": 18,
        "start": (40, -1286), "target": "Q04p", "triangles": 10290,
        "npcs": 4, "initializer": 1504, "roles": _roles(13, 15),
        "pi06": True, "final_pc": 137,
        "final_player": (4294967261, 4294966655),
    },
    "p2012-upper-physical-ccw": {
        "procedure": 2012, "node": 27, "story": 110900,
        "rotation": "CCW", "input": "physical", "source": "2",
        "source_triangles": 10502, "source_npcs": 18,
        "start": (40, -1286), "target": "Q04", "triangles": 10191,
        "npcs": 14, "initializer": 1502, "roles": _roles(13, 22),
        "pi06": False, "final_pc": 214,
        "final_player": (4294967261, 4294966655),
    },
    "p2014-lower-touch-cw": {
        "procedure": 2014, "node": 2, "story": 21399,
        "rotation": "CW", "input": "touch", "source": "4",
        "source_triangles": 775, "source_npcs": 0,
        "start": (-1351, 401), "target": "Q04", "triangles": 10191,
        "npcs": 14, "initializer": 1502, "roles": _roles(23, 25),
        "pi06": False, "final_pc": 199,
        "final_player": (4294966927, 895),
    },
    "p2014-window-physical-cw": {
        "procedure": 2014, "node": 2, "story": 110899,
        "rotation": "CW", "input": "physical", "source": "4",
        "source_triangles": 775, "source_npcs": 0,
        "start": (-1351, 401), "target": "Q04p", "triangles": 10290,
        "npcs": 4, "initializer": 1504, "roles": [],
        "pi06": False, "final_pc": 122,
        "final_player": (4294966927, 895),
    },
    "p2014-upper-touch-ccw": {
        "procedure": 2014, "node": 2, "story": 110900,
        "rotation": "CCW", "input": "touch", "source": "4",
        "source_triangles": 775, "source_npcs": 0,
        "start": (-1351, 401), "target": "Q04", "triangles": 10191,
        "npcs": 14, "initializer": 1502, "roles": _roles(13, 22),
        "pi06": False, "final_pc": 199,
        "final_player": (4294966927, 895),
    },
}


SOURCE_EXITS: dict[int, dict[str, object]] = {
    2012: {
        "name": "蓬莱迷宫--〉蓬莱", "subscene": "2", "node": 27,
        "nav_min": (141, 2), "nav_max": (158, 8),
        "start_nav": (150, 16), "start": (40, -1286),
        "instructions": [
            ("FOP", (0,)), ("GEQ", (-32768, 21400)), ("FOP", (1,)),
            ("LS", (-32768, 110900)), ("TestGoto", (145,)),
            ("ScriptRunMode", (2,)), ("LoadScene", ("Q04", "Q04p")),
            ("Music", ("PI06", 0)), ("RoleSetFace", (-1, 4)),
            ("RoleSetPos", (-1, 57, 148)), ("Note", ("蓬莱御剑堂",)),
            ("ScriptRunMode", (1,)), ("Goto", (222,)),
            ("ScriptRunMode", (2,)), ("LoadScene", ("Q04", "Q04")),
            ("RoleSetFace", (-1, 4)), ("RoleSetPos", (-1, 57, 148)),
            ("Note", ("蓬莱御剑堂",)), ("ScriptRunMode", (1,)),
        ],
    },
    2014: {
        "name": "迷宫地道--〉蓬莱", "subscene": "4", "node": 2,
        "nav_min": (1, 55), "nav_max": (15, 60),
        "start_nav": (8, 47), "start": (-1351, 401),
        "instructions": [
            ("FOP", (0,)), ("GEQ", (-32768, 21400)), ("FOP", (1,)),
            ("LS", (-32768, 110900)), ("TestGoto", (130,)),
            ("ScriptRunMode", (2,)), ("LoadScene", ("Q04", "Q04p")),
            ("RoleSetFace", (-1, 0)), ("RoleSetPos", (-1, 29, 20)),
            ("Note", ("蓬莱御剑堂",)), ("ScriptRunMode", (1,)),
            ("Goto", (207,)), ("ScriptRunMode", (2,)),
            ("LoadScene", ("Q04", "Q04")), ("RoleSetFace", (-1, 0)),
            ("RoleSetPos", (-1, 29, 20)), ("Note", ("蓬莱御剑堂",)),
            ("ScriptRunMode", (1,)),
        ],
    },
}


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def _file_meta(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    return {"path": str(path), "size": len(data), "sha256": _sha256(data)}


def _signed(value: int) -> int:
    return value - 0x100000000 if value >= 0x80000000 else value


def _text_values(lines: list[str], key: str) -> list[str]:
    marker = key + "="
    return [
        lines[index + 1] if index + 1 < len(lines) else ""
        for index, line in enumerate(lines) if line == marker
    ]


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


def _distance_to_bounds(
    world_x: int | float, world_z: int | float,
    bounds: tuple[float, float, float, float],
) -> float:
    minimum_x, minimum_z, maximum_x, maximum_z = bounds
    dx = max(minimum_x - world_x, 0, world_x - maximum_x)
    dz = max(minimum_z - world_z, 0, world_z - maximum_z)
    return math.hypot(dx, dz)


def source_audit(install: Path, lzo_path: Path) -> dict[str, object]:
    decoder = LzoDecoder(lzo_path)
    archive_path = install / "scene" / "M06.cpk"
    archive_meta = _file_meta(archive_path)
    archive = CpkArchive(archive_path, decoder)
    sce_data = archive.read("m06.sce")
    program = decode_sce(read_sce(sce_data))
    procedures = {item.source.proc_id: item for item in program.procedures}
    issues: list[str] = []
    if archive_meta["sha256"] != M06_CPK_SHA256:
        issues.append("licensed M06.cpk hash changed")
    rows = []
    for procedure, expected in SOURCE_EXITS.items():
        actual_proc = procedures.get(procedure)
        actual_instructions = [] if actual_proc is None else [
            (item.name, tuple(item.operands)) for item in actual_proc.instructions
        ]
        subscene = str(expected["subscene"])
        scn_data = archive.read(f"{subscene}.scn")
        nav_data = archive.read(f"{subscene}/{subscene}.nav")
        scene = read_scn(scn_data)
        layer = read_nav(nav_data).layers[0]
        node = next(
            (item for item in scene.nodes if item.index == expected["node"]),
            None,
        )
        row_issues = []
        if actual_proc is None or actual_proc.source.name != expected["name"]:
            row_issues.append("retail procedure name changed")
        if actual_instructions != expected["instructions"]:
            row_issues.append("retail exit instruction sequence changed")
        if node is None or not (
            node.init_active == 1 and node.times == 0xFF
            and node.node_type == 0 and node.trigger_type == 1
            and node.nav_layer == 0 and node.sce_proc_id == procedure
            and node.nav_trigger_min == expected["nav_min"]
            and node.nav_trigger_max == expected["nav_max"]
        ):
            row_issues.append("retail natural exit node changed")
        minimum = _nav_world(layer, *expected["nav_min"])
        maximum = _nav_world(layer, *expected["nav_max"])
        bounds = (minimum[0], minimum[1], maximum[0], maximum[1])
        nav_x, nav_z = expected["start_nav"]
        cell = layer.cells[nav_z * layer.width + nav_x]
        start_world = _nav_world(layer, nav_x, nav_z)
        start = expected["start"]
        start_distance = _distance_to_bounds(start[0], start[1], bounds)
        if cell.distance_to_border == 0:
            row_issues.append("configured source NAV cell is blocked")
        if abs(start_world[0] - start[0]) > 1.0 or abs(
            start_world[1] - start[1]
        ) > 1.0:
            row_issues.append("configured source start no longer matches NAV")
        if start_distance <= 2.0:
            row_issues.append("configured start is already inside the exit node")
        issues.extend(f"procedure {procedure}: {item}" for item in row_issues)
        rows.append({
            "procedure": procedure,
            "name": "" if actual_proc is None else actual_proc.source.name,
            "subscene": subscene,
            "instructions": actual_instructions,
            "scn_sha256": _sha256(scn_data), "nav_sha256": _sha256(nav_data),
            "node": None if node is None else {
                "index": node.index, "procedure": node.sce_proc_id,
                "nav_min": list(node.nav_trigger_min),
                "nav_max": list(node.nav_trigger_max),
                "node_type": node.node_type, "trigger_type": node.trigger_type,
            },
            "world_bounds": list(bounds), "start_nav": [nav_x, nav_z],
            "start_world": list(start_world), "start_distance": start_distance,
            "start_distance_to_border": cell.distance_to_border,
            "status": "pass" if not row_issues else "fail",
            "issues": row_issues,
        })
    return {
        "status": "pass" if not issues else "fail", "issues": issues,
        "archive": archive_meta, "sce_sha256": _sha256(sce_data), "exits": rows,
    }


def _number_values(lines: list[str]) -> dict[str, list[int]]:
    values: dict[str, list[int]] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match:
            values.setdefault(match.group(1), []).append(int(match.group(2)))
    return values


def _target_lines(lines: list[str], target: str) -> list[str]:
    sequence = ["SCE_LOAD_SCENE=", "Q04", "SCE_LOAD_SUBSCENE=", target]
    matches = [
        index for index in range(len(lines) - 3)
        if lines[index:index + 4] == sequence
    ]
    return lines[matches[-1]:] if matches else []


def _paired_role_states(lines: list[str]) -> list[tuple[int, int]]:
    result = []
    for index, line in enumerate(lines):
        if not line.startswith("SCE_ROLE_ACTIVE="):
            continue
        role_id = int(line.split("=", 1)[1])
        state = -1
        if index + 1 < len(lines) and lines[index + 1].startswith(
            "SCE_ROLE_ACTIVE_STATE="
        ):
            state = int(lines[index + 1].split("=", 1)[1])
        result.append((role_id, state))
    return result


def _input_world(row: dict[str, int]) -> tuple[int, int]:
    return _signed(row["INPUT_PLAYER_X"]), -_signed(row["INPUT_PLAYER_Z_ABS"])


def _touch_transform_matches(row: dict[str, int], rotation: str) -> bool:
    raw_x = row["INPUT_RAW_X"]
    raw_y = row["INPUT_RAW_Y"]
    if rotation == "CW":
        expected = (319 - raw_y, raw_x)
    else:
        expected = (raw_y, 239 - raw_x)
    return (
        row["INPUT_POINTER_X"], row["INPUT_POINTER_Y"]
    ) == expected


def audit_case(
    name: str, parsed: dict[str, object], source: dict[str, object] | None = None,
    evidence_root: Path | None = None,
) -> dict[str, object]:
    expected = CASES[name]
    lines = parsed["lines"]
    values = parsed["values"]
    inputs = parsed["inputs"]
    assert isinstance(lines, list) and isinstance(values, dict)
    assert isinstance(inputs, list)
    issues: list[str] = []
    procedure = int(expected["procedure"])
    source_spec = SOURCE_EXITS[procedure]
    bounds: tuple[float, float, float, float]
    if source is None:
        nav_min = source_spec["nav_min"]
        nav_max = source_spec["nav_max"]
        if procedure == 2012:
            bounds = (-67.87, -1453.47, 135.46, -1381.61)
        else:
            bounds = (-1434.40, 496.56, -1267.06, 555.99)
    else:
        row = next(
            item for item in source["exits"] if item["procedure"] == procedure
        )
        bounds = tuple(row["world_bounds"])
    if parsed["size"] != 65536:
        issues.append("device log was not the 64 KiB production log")
    if not lines or lines[0] != "PAL3 FOR 9588 P3":
        issues.append("missing PAL3 log header")
    if any(line.startswith("SCE_ERROR") for line in lines):
        issues.append("SCE error was recorded")
    if values.get("FRAMEBUFFER_ROTATE_180", [])[-1:] != [1]:
        issues.append("framebuffer 180-degree compensation was not active")
    if f"AUTOTEST_ROTATION={expected['rotation']}" not in lines:
        issues.append("rotation changed")
    if values.get("AUTOTEST_GLOBAL_ID_ABS", [])[:1] != [32768] or values.get(
        "AUTOTEST_GLOBAL_VALUE", []
    )[:1] != [expected["story"]] or values.get(
        "AUTOTEST_GLOBAL_RESULT", []
    )[:1] != [0] or values.get("AUTOTEST_GLOBAL_FINAL_VALUE", [])[-1:] != [
        expected["story"]
    ]:
        issues.append("story boundary injection or preservation changed")
    for key in ("AUTOTEST_PROC", "AUTOTEST_FOLLOWUP_PROC", "AUTOTEST_AUTO_CONFIRM"):
        if values.get(key, [])[:1] != [0]:
            issues.append(f"{key} directly injected or confirmed the exit")
    if values.get("AUTOTEST_PLAYER_RESULT", [])[:1] != [0]:
        issues.append("configured source player start failed")
    actual_start = (
        _signed(values.get("AUTOTEST_PLAYER_X", [0])[-1]),
        _signed(values.get("AUTOTEST_PLAYER_Z", [0])[-1]),
    )
    if actual_start != expected["start"]:
        issues.append("device start position changed")
    scenes = _text_values(lines, "SCE_LOAD_SCENE")
    subscenes = _text_values(lines, "SCE_LOAD_SUBSCENE")
    if scenes != ["M06", "Q04"] or subscenes != [
        expected["source"], expected["target"]
    ]:
        issues.append("source or target scene identity changed")
    if values.get("SCE_SCENE_TRIANGLES", []) != [
        expected["source_triangles"], expected["triangles"]
    ] or values.get("SCE_SCENE_NPCS", []) != [
        expected["source_npcs"], expected["npcs"]
    ]:
        issues.append("source or target licensed scene metrics changed")
    if values.get("TRIGGER_COUNT", []) != [1] or values.get(
        "TRIGGER_KIND", []
    ) != [2] or values.get("TRIGGER_INDEX", []) != [expected["node"]] or values.get(
        "TRIGGER_PROC", []
    ) != [procedure]:
        issues.append("natural SCN exit node identity changed")
    if values.get("SCE_PROC_START", []).count(procedure) != 1 or values.get(
        "SCE_PROC_COMPLETE", []
    ).count(procedure) != 1:
        issues.append("exit procedure did not start and complete exactly once")

    trigger_line = next(
        (index for index, line in enumerate(lines) if line == f"TRIGGER_PROC={procedure}"),
        -1,
    )
    preceding = [row for row in inputs if row["line_index"] < trigger_line]
    directional = [
        row for row in preceding
        if row["INPUT_PRESSED_ACTIONS"] in DIRECTION_ACTIONS
    ]
    approach = None
    if not directional or not preceding or preceding[-1] is not directional[-1]:
        issues.append("natural exit was not immediately preceded by live movement")
    else:
        first_world = _input_world(directional[0])
        last_world = _input_world(directional[-1])
        first_distance = _distance_to_bounds(*first_world, bounds)
        last_distance = _distance_to_bounds(*last_world, bounds)
        approach = {
            "first": list(first_world), "last": list(last_world),
            "first_distance": first_distance, "last_distance": last_distance,
            "records": len(directional),
        }
        if first_distance <= last_distance + 2.0:
            issues.append("recorded movement did not approach the retail exit bounds")
        trigger_input = directional[-1]
        if trigger_input["INPUT_PLAYER_NAV_LAYER"] != 0:
            issues.append("exit approach used the wrong NAV layer")
        if expected["input"] == "physical":
            if not (
                trigger_input["INPUT_TOUCH_DOWN"] == 0
                and trigger_input["INPUT_RAW_KEYS"] in DIRECTION_ACTIONS
            ):
                issues.append("exit was not approached with the required physical D-pad")
        elif not (
            trigger_input["INPUT_TOUCH_DOWN"] == 1
            and trigger_input["INPUT_RAW_KEYS"] == 0
            and _touch_transform_matches(trigger_input, str(expected["rotation"]))
        ):
            issues.append("exit was not approached with rotation-correct touch D-pad input")

    target = _target_lines(lines, str(expected["target"]))
    target_values = _number_values(target)
    initializer = int(expected["initializer"])
    if not target:
        issues.append("target Q04 subscene load sequence was not found")
    else:
        if target_values.get("SCE_SCENE_SWITCH_RESULT", [])[:1] != [0] or target_values.get(
            "SCE_SCRIPT_SWITCH_RESULT", []
        )[:1] != [0]:
            issues.append("target scene or script switch failed")
        if target_values.get("SCE_SCENE_INITIALIZER", [])[:1] != [initializer]:
            issues.append("target initializer changed")
        if target_values.get("SCE_PROC_START", []).count(initializer) != 1 or target_values.get(
            "SCE_PROC_COMPLETE", []
        ).count(initializer) != 1:
            issues.append("target initializer did not start and complete exactly once")
        if _paired_role_states(target) != expected["roles"]:
            issues.append("target initializer role states changed")
        has_pi06 = any(
            target[index:index + 2] == ["AUDIO_MUSIC=PLAY", "PI06"]
            for index in range(max(0, len(target) - 1))
        )
        if has_pi06 != expected["pi06"]:
            issues.append("PI06 playback presence changed")
        if _text_values(target, "SCE_NOTE") != ["蓬莱御剑堂"]:
            issues.append("authored transition note changed")

    final_x, final_z = expected["final_player"]
    if values.get("FINAL_PLAYER_X", [])[-1:] != [final_x] or values.get(
        "FINAL_PLAYER_Z_ABS", []
    )[-1:] != [final_z]:
        issues.append("authored target landing changed")
    if values.get("FINAL_TRIGGER_COUNT", [])[-1:] != [1] or values.get(
        "FINAL_TRIGGER_PROC", []
    )[-1:] != [procedure] or values.get("FINAL_SCE_PROC", [])[-1:] != [
        procedure
    ] or values.get("FINAL_SCE_PC", [])[-1:] != [expected["final_pc"]] or values.get(
        "FINAL_SCE_STATE", []
    )[-1:] != [0]:
        issues.append("final trigger or relocated VM state changed")
    if f"FINAL_ROTATION={expected['rotation']}" not in lines:
        issues.append("final rotation changed")
    menu_touches = [
        row for row in inputs
        if row["INPUT_PRESSED_ACTIONS"] == 64 and row["INPUT_TOUCH_DOWN"] == 1
    ]
    if not menu_touches or not _touch_transform_matches(
        menu_touches[-1], str(expected["rotation"])
    ):
        issues.append("production menu did not use rotation-correct touch input")
    if "STARTUP_INPUT_RELEASED=1" not in lines or "MENU=EXIT" not in lines or values.get(
        "MENU_EXIT_INPUT_RELEASED", []
    )[-1:] != [1]:
        issues.append("startup or production exit input release gate failed")
    for key in (
        "AUDIO_WRITE_ERRORS", "SHUTDOWN_MEM_CURRENT", "MEM_FAILED_ALLOCS",
        "MEM_INVALID_FREES",
    ):
        if values.get(key, [])[-1:] != [0]:
            issues.append(f"{key} was not finalized at zero")

    screenshots = []
    if evidence_root is not None:
        for filename in SCREENSHOTS:
            path = evidence_root / filename
            if not path.is_file() or path.stat().st_size == 0:
                issues.append(f"missing screenshot {filename}")
            else:
                screenshots.append(_file_meta(path))
    return {
        "case": name, "status": "pass" if not issues else "fail",
        "issues": issues,
        "log": {key: parsed[key] for key in ("path", "size", "sha256")},
        "approach": approach, "input_records": len(inputs),
        "screenshots": screenshots,
    }


def build_report(
    source: dict[str, object], logs: dict[str, Path], bda: Path | None = None,
    manifest: Path | None = None, asset_bundle: Path | None = None,
    evidence_root: Path | None = None,
) -> dict[str, object]:
    cases = [
        audit_case(
            name, read_log(logs[name]), source,
            evidence_root / name if evidence_root is not None else None,
        ) for name in CASES
    ]
    artifacts = {}
    for key, path in (
        ("bda", bda), ("manifest", manifest), ("asset_bundle", asset_bundle),
    ):
        if path is not None:
            artifacts[key] = _file_meta(path)
    return {
        "schema": "pal3-m06-natural-exit-matrix-v1",
        "status": "pass" if source["status"] == "pass" and all(
            case["status"] == "pass" for case in cases
        ) else "fail",
        "source": source, "cases": cases, "artifacts": artifacts,
        "coverage": {
            "procedures": [2012, 2014], "nodes": [27, 2],
            "stories": [21399, 21400, 110899, 110900],
            "targets": ["Q04", "Q04p"], "rotations": ["CW", "CCW"],
            "approach_inputs": ["physical D-pad", "touch D-pad"],
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--lzo", type=Path, required=True)
    parser.add_argument("--evidence-root", type=Path, required=True)
    parser.add_argument("--bda", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--asset-bundle", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    logs = {
        name: args.evidence_root / name / "PAL3PERF.LOG" for name in CASES
    }
    report = build_report(
        source_audit(args.install, args.lzo), logs, args.bda, args.manifest,
        args.asset_bundle, args.evidence_root,
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    print(f"M06 natural exit matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
