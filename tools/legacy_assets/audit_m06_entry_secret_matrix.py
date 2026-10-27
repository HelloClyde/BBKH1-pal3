#!/usr/bin/env python3
"""Audit retail M06 procedures 101-104 through their original SCN nodes."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
from pathlib import Path

from pal3_formats import (
    CpkArchive,
    LzoDecoder,
    read_nav,
    read_sce,
    read_scn,
)
from pal3_sce import decode_sce


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
LOG_SIZE = 65536
ARCHIVE_NAME = "M06"
SCRIPT_PROCEDURES = 40
SCRIPT_INSTRUCTIONS = 537
FLOODED_DIALOG = "景天：\\n啊！洞口被水淹没了～～不能从这里走！"
INPUT_FIELDS = (
    "INPUT_PRESSED_ACTIONS",
    "INPUT_RAW_KEYS",
    "INPUT_TOUCH_DOWN",
    "INPUT_RAW_X",
    "INPUT_RAW_Y",
    "INPUT_POINTER_X",
    "INPUT_POINTER_Y",
)

CASES: dict[str, dict[str, object]] = {
    "p101-physical-cw": {
        "rotation": "CW",
        "input": "physical",
        "story": 21500,
        "source_subscene": "1",
        "node": 1,
        "procedure": 101,
        "target_subscene": "2",
        "landing_nav": (184, 211),
        "note": "蓬莱迷宫",
        "triangles": 10502,
        "npcs": 18,
        "initializer": 1503,
        "scene_switch": True,
    },
    "p102-touch-ccw": {
        "rotation": "CCW",
        "input": "touch",
        "story": 21500,
        "source_subscene": "2",
        "node": 1,
        "procedure": 102,
        "target_subscene": "1",
        "landing_nav": (26, 19),
        "note": "蓬莱码头",
        "triangles": 3404,
        "npcs": 1,
        "initializer": 1502,
        "scene_switch": True,
    },
    "p103-touch-cw": {
        "rotation": "CW",
        "input": "touch",
        "story": 21500,
        "source_subscene": "1",
        "node": 2,
        "procedure": 103,
        "target_subscene": "4",
        "landing_nav": (231, 47),
        "note": "蓬莱秘道",
        "triangles": 775,
        "npcs": 0,
        "initializer": None,
        "scene_switch": True,
    },
    "p104-open-physical-ccw": {
        "rotation": "CCW",
        "input": "physical",
        "story": 21500,
        "source_subscene": "4",
        "node": 1,
        "procedure": 104,
        "target_subscene": "1",
        "landing_nav": (55, 98),
        "note": "蓬莱码头",
        "triangles": 3404,
        "npcs": 1,
        "initializer": 1502,
        "scene_switch": True,
    },
    "p104-flooded-touch-cw": {
        "rotation": "CW",
        "input": "touch",
        "story": 21499,
        "source_subscene": "4",
        "node": 1,
        "procedure": 104,
        "target_subscene": "4",
        "landing_nav": (233, 45),
        "dialog": FLOODED_DIALOG,
        "triangles": 775,
        "npcs": 0,
        "initializer": None,
        "scene_switch": False,
    },
}

EXPECTED_PROCEDURES: dict[int, tuple[str, list[tuple[str, tuple[object, ...]]]]] = {
    101: ("从码头到迷宫1", [
        ("ScriptRunMode", (2,)),
        ("LoadScene", ("M06", "2")),
        ("RoleSetFace", (-1, 4)),
        ("RoleSetPos", (-1, 184, 211)),
        ("CameraDefault", (0,)),
        ("Note", ("蓬莱迷宫",)),
        ("ScriptRunMode", (1,)),
    ]),
    102: ("从迷宫1到码头", [
        ("ScriptRunMode", (2,)),
        ("LoadScene", ("M06", "1")),
        ("RoleSetFace", (-1, 0)),
        ("RoleSetPos", (-1, 26, 19)),
        ("CameraDefault", (0,)),
        ("Note", ("蓬莱码头",)),
        ("ScriptRunMode", (1,)),
    ]),
    103: ("从码头到密道", [
        ("ScriptRunMode", (2,)),
        ("LoadScene", ("M06", "4")),
        ("RoleSetFace", (-1, 4)),
        ("RoleSetPos", (-1, 231, 47)),
        ("CameraDefault", (0,)),
        ("Note", ("蓬莱秘道",)),
        ("ScriptRunMode", (1,)),
    ]),
    104: ("从密道到码头", [
        ("FOP", (0,)),
        ("GEQ", (-32768, 21500)),
        ("TestGoto", (115,)),
        ("ScriptRunMode", (2,)),
        ("LoadScene", ("M06", "1")),
        ("CameraDefault", (0,)),
        ("RoleSetFace", (-1, 6)),
        ("RoleSetPos", (-1, 55, 98)),
        ("Note", ("蓬莱码头",)),
        ("ScriptRunMode", (1,)),
        ("Goto", (245,)),
        ("RoleInput", (0,)),
        ("RoleCtrl", (0,)),
        ("ScriptRunMode", (2,)),
        ("DlgFace", (-1, "101E", 0)),
        ("Dlg", (FLOODED_DIALOG,)),
        ("RolePathTo", (-1, 233, 45, 0)),
        ("ScriptRunMode", (1,)),
        ("RoleInput", (1,)),
    ]),
}


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def _file_meta(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    return {"path": str(path), "size": len(data), "sha256": _sha256(data)}


def _text_values(lines: list[str], key: str) -> list[str]:
    marker = key + "="
    return [
        lines[index + 1] if index + 1 < len(lines) else ""
        for index, line in enumerate(lines)
        if line == marker
    ]


def _ordered(lines: list[str], expected: list[str]) -> bool:
    cursor = 0
    for value in expected:
        try:
            cursor = lines.index(value, cursor) + 1
        except ValueError:
            return False
    return True


def _input_records(lines: list[str]) -> list[dict[str, int]]:
    records: list[dict[str, int]] = []
    current: dict[str, int] = {}
    fields = set(INPUT_FIELDS)
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match is None or match.group(1) not in fields:
            continue
        key, value = match.groups()
        if key == INPUT_FIELDS[0] and current:
            current = {}
        current[key] = int(value)
        if all(field in current for field in INPUT_FIELDS):
            records.append(current)
            current = {}
    return records


def read_log(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    lines = data.rstrip(b"\0").decode("utf-8").splitlines()
    values: dict[str, list[int]] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match is not None:
            values.setdefault(match.group(1), []).append(int(match.group(2)))
    return {
        "path": str(path),
        "size": len(data),
        "sha256": _sha256(data),
        "lines": lines,
        "values": values,
        "inputs": _input_records(lines),
    }


def _nav_world(layer: object, nav_x: int, nav_z: int) -> tuple[int, int]:
    step_x = (layer.max_coord[0] - layer.min_coord[0]) / (layer.width + 1)
    step_z = (layer.max_coord[2] - layer.min_coord[2]) / (layer.height + 1)
    origin_x_q16 = round(layer.min_coord[0] * 65536.0)
    origin_z_q16 = round(layer.min_coord[2] * 65536.0)
    step_x_q16 = round(step_x * 65536.0)
    step_z_q16 = round(step_z * 65536.0)
    return (
        (origin_x_q16 + nav_x * step_x_q16) >> 16,
        (origin_z_q16 + nav_z * step_z_q16) >> 16,
    )


def _trigger_world(layer: object, node: object) -> tuple[int, int, int, int]:
    cell_x = (node.nav_trigger_min[0] + node.nav_trigger_max[0]) / 2.0
    cell_z = (node.nav_trigger_min[1] + node.nav_trigger_max[1]) / 2.0
    step_x = (layer.max_coord[0] - layer.min_coord[0]) / (layer.width + 1)
    step_z = (layer.max_coord[2] - layer.min_coord[2]) / (layer.height + 1)
    world_x = round(layer.min_coord[0] + (cell_x + 0.5) * step_x)
    world_z = round(layer.min_coord[2] + (cell_z + 0.5) * step_z)
    return world_x, world_z, round(cell_x), round(cell_z)


def source_audit(
    install: Path, lzo_path: Path
) -> tuple[dict[str, object], dict[str, dict[str, object]]]:
    archive_path = install / "scene" / "M06.cpk"
    archive_data = archive_path.read_bytes()
    archive = CpkArchive(archive_path, LzoDecoder(lzo_path))
    sce_data = archive.read("m06.sce")
    program = decode_sce(read_sce(sce_data))
    procedures = {item.source.proc_id: item for item in program.procedures}
    scn_data = {sub: archive.read(f"{sub}.scn") for sub in ("1", "2", "4")}
    nav_data = {
        sub: archive.read(f"{sub}/{sub}.nav") for sub in ("1", "2", "4")
    }
    scns = {sub: read_scn(data) for sub, data in scn_data.items()}
    navs = {sub: read_nav(data) for sub, data in nav_data.items()}
    issues: list[str] = []
    procedure_rows: list[dict[str, object]] = []
    for proc_id, (name, expected) in EXPECTED_PROCEDURES.items():
        procedure = procedures.get(proc_id)
        row_issues: list[str] = []
        actual: list[tuple[str, tuple[object, ...]]] = []
        actual_name = ""
        if procedure is None:
            row_issues.append("procedure was absent")
        else:
            actual_name = procedure.source.name
            actual = [
                (instruction.name, tuple(instruction.operands))
                for instruction in procedure.instructions
            ]
            if actual_name != name:
                row_issues.append("procedure name changed")
            if actual != expected:
                row_issues.append("instruction sequence changed")
        issues.extend(f"procedure {proc_id}: {item}" for item in row_issues)
        procedure_rows.append({
            "procedure": proc_id,
            "name": actual_name,
            "instruction_count": len(actual),
            "instructions": [
                {"opcode": opcode, "operands": list(operands)}
                for opcode, operands in actual
            ],
            "status": "pass" if not row_issues else "fail",
            "issues": row_issues,
        })

    configs: dict[str, dict[str, object]] = {}
    case_rows: list[dict[str, object]] = []
    for case_name, expected in CASES.items():
        source_subscene = str(expected["source_subscene"])
        target_subscene = str(expected["target_subscene"])
        node_id = int(expected["node"])
        procedure_id = int(expected["procedure"])
        row_issues: list[str] = []
        candidates = [
            node for node in scns[source_subscene].nodes
            if node.index == node_id
        ]
        node = candidates[0] if candidates else None
        if node is None:
            row_issues.append("original SCN node was absent")
            start_world = (0, 0)
            trigger_cell = (0, 0)
        else:
            if (
                node.sce_proc_id != procedure_id
                or node.node_type != 0
                or node.trigger_type != 1
                or node.times != 0xff
                or node.init_active != 1
                or node.nav_layer != 0
            ):
                row_issues.append("original SCN node metadata changed")
            source_nav = navs[source_subscene]
            if len(source_nav.layers) != 1:
                row_issues.append("source NAV layer count changed")
                start_world = (0, 0)
                trigger_cell = (0, 0)
            else:
                start_x, start_z, cell_x, cell_z = _trigger_world(
                    source_nav.layers[0], node
                )
                start_world = (start_x, start_z)
                trigger_cell = (cell_x, cell_z)
                layer = source_nav.layers[0]
                if (
                    cell_x < 0 or cell_z < 0
                    or cell_x >= layer.width or cell_z >= layer.height
                    or layer.cells[cell_z * layer.width + cell_x].distance_to_border == 0
                ):
                    row_issues.append("selected trigger center was not walkable")

        target_nav = navs[target_subscene]
        land_x, land_z = expected["landing_nav"]
        if len(target_nav.layers) != 1:
            row_issues.append("target NAV layer count changed")
            landing_world = (0, 0)
            landing_border = 0
        else:
            layer = target_nav.layers[0]
            landing_world = _nav_world(layer, int(land_x), int(land_z))
            if (
                int(land_x) < 0 or int(land_z) < 0
                or int(land_x) >= layer.width or int(land_z) >= layer.height
            ):
                landing_border = 0
                row_issues.append("retail landing coordinate was outside NAV")
            else:
                landing_border = int(
                    layer.cells[int(land_z) * layer.width + int(land_x)].distance_to_border
                )
                if landing_border == 0:
                    row_issues.append("retail landing coordinate was blocked")

        configs[case_name] = {
            "scene": "M06",
            "subscene": source_subscene,
            "global_id": -32768,
            "global_value": int(expected["story"]),
            "player_x": start_world[0],
            "player_z": start_world[1],
            "player_nav_layer": 0,
            "player_facing_x_q15": 0,
            "player_facing_z_q15": 32767,
            "rotation": str(expected["rotation"]).lower(),
        }
        issues.extend(f"{case_name}: {item}" for item in row_issues)
        case_rows.append({
            "case": case_name,
            "source_subscene": source_subscene,
            "target_subscene": target_subscene,
            "node": node_id,
            "procedure": procedure_id,
            "story": int(expected["story"]),
            "trigger_nav_center": list(trigger_cell),
            "start_world": list(start_world),
            "landing_nav": [int(land_x), int(land_z)],
            "landing_world": list(landing_world),
            "landing_distance_to_border": landing_border,
            "status": "pass" if not row_issues else "fail",
            "issues": row_issues,
        })

    report = {
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "archive": {
            "path": str(archive_path),
            "size": len(archive_data),
            "sha256": _sha256(archive_data),
        },
        "sce_sha256": _sha256(sce_data),
        "procedures": procedure_rows,
        "scn_sha256": {sub: _sha256(data) for sub, data in scn_data.items()},
        "nav_sha256": {sub: _sha256(data) for sub, data in nav_data.items()},
        "cases": case_rows,
        "configs": configs,
    }
    return report, configs


def write_configs(configs: dict[str, dict[str, object]], output: Path) -> None:
    output.mkdir(parents=True, exist_ok=True)
    for name, config in configs.items():
        (output / f"{name}.json").write_text(
            json.dumps(config, ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )


def audit_case(
    name: str,
    parsed: dict[str, object],
    landing_world: tuple[int, int],
    evidence_root: Path | None = None,
) -> dict[str, object]:
    expected = CASES[name]
    lines = parsed["lines"]
    values = parsed["values"]
    inputs = parsed["inputs"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    assert isinstance(inputs, list)
    issues: list[str] = []
    rotation = str(expected["rotation"])
    source_subscene = str(expected["source_subscene"])
    target_subscene = str(expected["target_subscene"])
    procedure = int(expected["procedure"])
    node = int(expected["node"])
    story = int(expected["story"])
    scene_switch = bool(expected["scene_switch"])

    if parsed["size"] != LOG_SIZE:
        issues.append("device log was not the 64 KiB production log")
    if "PAL3 FOR 9588 P3" not in lines:
        issues.append("missing PAL3 log header")
    if any(line.startswith("SCE_ERROR") or line == "SCE_VM=ERROR" for line in lines):
        issues.append("SCE error was recorded")
    if values.get("FRAMEBUFFER_ROTATE_180", [])[-1:] != [1]:
        issues.append("framebuffer 180-degree compensation was not active")
    if f"AUTOTEST_ROTATION={rotation}" not in lines:
        issues.append(f"AUTOTEST rotation was not {rotation}")
    if values.get("AUTOTEST_PROC", [])[:1] != [0]:
        issues.append("test called a route procedure directly")
    if values.get("AUTOTEST_FOLLOWUP_PROC", [])[:1] != [0]:
        issues.append("test called a follow-up procedure directly")
    if values.get("AUTOTEST_AUTO_CONFIRM", [])[:1] != [0]:
        issues.append("test used automatic confirmation")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [story]:
        issues.append("initial story boundary was wrong")
    if values.get("AUTOTEST_GLOBAL_FINAL_VALUE", [])[-1:] != [story]:
        issues.append("route changed the story boundary")
    if _text_values(lines, "AUTOTEST_SCENE")[:1] != [ARCHIVE_NAME]:
        issues.append("AUTOTEST scene was not M06")
    if _text_values(lines, "AUTOTEST_SUBSCENE")[:1] != [source_subscene]:
        issues.append("AUTOTEST source subscene was wrong")
    if values.get("AUTOTEST_PLAYER_RESULT", [])[:1] != [0]:
        issues.append("original-trigger player placement failed")

    expected_values = {
        "TRIGGER_COUNT": 1,
        "TRIGGER_KIND": 2,
        "TRIGGER_INDEX": node,
        "TRIGGER_PROC": procedure,
        "SCE_START_RESULT": 0,
        "SCE_SCENE_TRIANGLES": int(expected["triangles"]),
        "SCE_SCENE_NPCS": int(expected["npcs"]),
        "SCE_SCENE_SCRIPT_PROCEDURES": SCRIPT_PROCEDURES,
        "SCE_SCENE_SCRIPT_INSTRUCTIONS": SCRIPT_INSTRUCTIONS,
        "FINAL_TRIGGER_COUNT": 1,
        "FINAL_TRIGGER_PROC": procedure,
        "FINAL_SCE_STATE": 0,
        "FINAL_SCE_PROC": procedure,
        "FINAL_PLAYER_X": landing_world[0] & 0xffffffff,
        "FINAL_PLAYER_Z_ABS": (-landing_world[1]) & 0xffffffff,
        "MENU_EXIT_INPUT_RELEASED": 1,
        "AUDIO_WRITE_ERRORS": 0,
        "SHUTDOWN_MEM_CURRENT": 0,
        "MEM_FAILED_ALLOCS": 0,
        "MEM_INVALID_FREES": 0,
    }
    for field, value in expected_values.items():
        if values.get(field, [])[-1:] != [value]:
            issues.append(f"{field} did not end at {value}")
    if values.get("SCE_PROC_START", []).count(procedure) != 1:
        issues.append(f"procedure {procedure} did not start exactly once")
    if values.get("SCE_PROC_COMPLETE", []).count(procedure) != 1:
        issues.append(f"procedure {procedure} did not complete exactly once")
    if 0 in values.get("TRIGGER_PROC", []):
        issues.append("scene change generated a spurious procedure-0 trigger")
    if _text_values(lines, "SCE_LOAD_SUBSCENE")[-1:] != [target_subscene]:
        issues.append("final M06 subscene was wrong")
    expected_switches = 2 if scene_switch else 1
    if values.get("SCE_SCENE_SWITCH_RESULT", []).count(0) != expected_switches:
        issues.append("scene-switch count did not match the retail branch")
    initializer = expected["initializer"]
    if initializer is not None and values.get("SCE_SCENE_INITIALIZER", [])[-1:] != [initializer]:
        issues.append("target scene initializer was wrong")

    ordered = [
        "AUTOTEST_PLAYER_RESULT=0",
        f"TRIGGER_INDEX={node}",
        f"TRIGGER_PROC={procedure}",
        f"SCE_PROC_START={procedure}",
    ]
    if scene_switch:
        ordered.extend([
            "SCE_LOAD_SCENE=", "M06",
            "SCE_LOAD_SUBSCENE=", target_subscene,
            "SCE_SCENE_SWITCH_RESULT=0",
            f"SCE_SCENE_TRIANGLES={expected['triangles']}",
        ])
        note = str(expected["note"])
        if _text_values(lines, "SCE_NOTE")[-1:] != [note]:
            issues.append("retail destination Note was wrong")
        if "SCE_DIALOG=" in lines:
            issues.append("normal route unexpectedly showed flooded dialogue")
        ordered.extend(["SCE_NOTE=", note])
    else:
        dialog = str(expected["dialog"])
        if _text_values(lines, "SCE_DIALOG")[-1:] != [dialog]:
            issues.append("retail flooded dialogue was wrong")
        if "SCE_NOTE=" in lines:
            issues.append("flooded route unexpectedly loaded a destination Note")
        if lines.count("SCE_ROLE_PATH=COMPLETE") != 1:
            issues.append("flooded retreat path did not complete exactly once")
        ordered.extend(["SCE_DIALOG=", dialog, "SCE_ROLE_PATH=COMPLETE"])
    ordered.extend([
        f"SCE_PROC_COMPLETE={procedure}",
        "MENU=OPEN", "MENU=EXIT", "MENU_EXIT_INPUT_RELEASED=1",
    ])
    if not _ordered(lines, ordered):
        issues.append("natural trigger/branch/input/exit event order was wrong")

    if expected["input"] == "physical":
        if not any(
            record["INPUT_PRESSED_ACTIONS"] & 16
            and record["INPUT_RAW_KEYS"] != 0
            and record["INPUT_TOUCH_DOWN"] == 0
            for record in inputs
        ):
            issues.append("no physical confirm input was recorded")
    elif rotation == "CCW":
        if not any(
            record["INPUT_PRESSED_ACTIONS"] & 16
            and record["INPUT_RAW_KEYS"] == 0
            and record["INPUT_TOUCH_DOWN"] == 1
            and record["INPUT_RAW_X"] <= 89
            and record["INPUT_RAW_Y"] >= 250
            and record["INPUT_POINTER_X"] >= 250
            and record["INPUT_POINTER_Y"] >= 150
            for record in inputs
        ):
            issues.append("no CCW raw-touch confirm mapping was recorded")
    else:
        if not any(
            record["INPUT_PRESSED_ACTIONS"] & 16
            and record["INPUT_RAW_KEYS"] == 0
            and record["INPUT_TOUCH_DOWN"] == 1
            and 150 <= record["INPUT_RAW_X"] <= 220
            and record["INPUT_RAW_Y"] <= 89
            and record["INPUT_POINTER_X"] >= 250
            and 150 <= record["INPUT_POINTER_Y"] <= 220
            for record in inputs
        ):
            issues.append("no CW raw-touch confirm mapping was recorded")

    screenshots: dict[str, object] = {}
    if evidence_root is not None:
        for filename in ("prompt.png", "result.png", "firmware.png"):
            path = evidence_root / filename
            if not path.is_file():
                issues.append(f"missing device screenshot {filename}")
            else:
                screenshots[filename] = _file_meta(path)
    return {
        "case": name,
        "rotation": rotation,
        "story": story,
        "source_subscene": source_subscene,
        "target_subscene": target_subscene,
        "node": node,
        "procedure": procedure,
        "landing_nav": list(expected["landing_nav"]),
        "landing_world": list(landing_world),
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "log": {
            "path": parsed["path"],
            "size": parsed["size"],
            "sha256": parsed["sha256"],
        },
        "screenshots": screenshots,
        "input_records": inputs,
    }


def build_report(
    source: dict[str, object],
    logs: dict[str, Path],
    *,
    evidence_root: Path | None = None,
    bda: Path | None = None,
    manifest: Path | None = None,
    asset_bundle: Path | None = None,
) -> dict[str, object]:
    source_cases = {
        str(item["case"]): item for item in source.get("cases", [])
    }
    cases = []
    for name in CASES:
        source_case = source_cases.get(name, {})
        landing = source_case.get("landing_world", [0, 0])
        cases.append(audit_case(
            name,
            read_log(logs[name]),
            (int(landing[0]), int(landing[1])),
            None if evidence_root is None else evidence_root / name,
        ))
    issues = [
        f"{case['case']}: {issue}"
        for case in cases for issue in case["issues"]
    ]
    if source.get("status") != "pass":
        issues.extend(f"source: {issue}" for issue in source.get("issues", []))
    artifacts: dict[str, object] = {}
    for key, path in (
        ("bda", bda), ("manifest", manifest), ("asset_bundle", asset_bundle)
    ):
        if path is not None:
            artifacts[key] = _file_meta(path)
    return {
        "schema": "pal3-m06-entry-secret-matrix-v1",
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "procedure_coverage": [101, 102, 103, 104],
        "branch_coverage": [
            "101-dock-to-maze",
            "102-maze-to-dock",
            "103-dock-to-secret",
            "104-open-at-21500",
            "104-flooded-at-21499",
        ],
        "cases": cases,
        "licensed_source": source,
        "artifacts": artifacts,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--lzo", type=Path, required=True)
    parser.add_argument("--logs-root", type=Path)
    parser.add_argument("--evidence-root", type=Path)
    parser.add_argument("--write-configs", type=Path)
    parser.add_argument("--bda", type=Path)
    parser.add_argument("--manifest", type=Path)
    parser.add_argument("--asset-bundle", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    source, configs = source_audit(args.install.resolve(), args.lzo.resolve())
    if args.write_configs is not None:
        write_configs(configs, args.write_configs.resolve())
    if args.logs_root is None:
        print(f"M06 entry/secret source audit: {source['status']}")
        for issue in source["issues"]:
            print(f"- {issue}")
        return 0 if source["status"] == "pass" else 1
    if args.output is None:
        parser.error("--output is required with --logs-root")
    logs_root = args.logs_root.resolve()
    report = build_report(
        source,
        {name: logs_root / name / "PAL3PERF.LOG" for name in CASES},
        evidence_root=(
            args.evidence_root.resolve() if args.evidence_root else None
        ),
        bda=args.bda.resolve() if args.bda else None,
        manifest=args.manifest.resolve() if args.manifest else None,
        asset_bundle=args.asset_bundle.resolve() if args.asset_bundle else None,
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"M06 entry/secret matrix: {report['status']}")
    print(f"Report: {args.output}")
    for issue in report["issues"]:
        print(f"- {issue}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
