#!/usr/bin/env python3
"""Audit the retail M06/2 brazier interaction and procedure-500 drop."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
from pathlib import Path

from pal3_formats import (
    CpkArchive,
    LzoDecoder,
    read_nav,
    read_pol,
    read_sce,
    read_scn,
)
from pal3_sce import decode_sce


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
LOG_SIZE = 65536
SOURCE_SCENE = "M06"
SOURCE_SUBSCENE = "2"
TARGET_SUBSCENE = "3"
BRAZIER_NODE = 9
PROCEDURE = 500
STORY_VALUE = 21500
LANDING_NAV = (216, 197)
START_NAV = (179, 173)
INPUT_FIELDS = (
    "INPUT_PRESSED_ACTIONS",
    "INPUT_RAW_KEYS",
    "INPUT_TOUCH_DOWN",
    "INPUT_RAW_X",
    "INPUT_RAW_Y",
    "INPUT_POINTER_X",
    "INPUT_POINTER_Y",
)
CASES = {
    "physical-cw": "CW",
    "touch-ccw": "CCW",
}


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def _file_meta(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    return {
        "path": str(path),
        "size": len(data),
        "sha256": _sha256(data),
    }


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
        key, text = match.groups()
        if key == INPUT_FIELDS[0] and current:
            current = {}
        current[key] = int(text)
        if all(field in current for field in INPUT_FIELDS):
            records.append(current)
            current = {}
    return records


def read_log(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    text = data.rstrip(b"\0").decode("utf-8")
    lines = text.splitlines()
    values: dict[str, list[int]] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match is not None:
            values.setdefault(match.group(1), []).append(
                int(match.group(2))
            )
    return {
        "path": str(path),
        "size": len(data),
        "sha256": _sha256(data),
        "lines": lines,
        "values": values,
        "inputs": _input_records(lines),
    }


def _nav_world(layer: object, nav_x: int, nav_z: int) -> tuple[int, int]:
    step_x = (layer.max_coord[0] - layer.min_coord[0]) / (
        layer.width + 1
    )
    step_z = (layer.max_coord[2] - layer.min_coord[2]) / (
        layer.height + 1
    )
    # Match pack_scene.py and the device's Q16 RoleSetPos calculation.
    origin_x_q16 = round(layer.min_coord[0] * 65536.0)
    origin_z_q16 = round(layer.min_coord[2] * 65536.0)
    step_x_q16 = round(step_x * 65536.0)
    step_z_q16 = round(step_z * 65536.0)
    return (
        (origin_x_q16 + nav_x * step_x_q16) >> 16,
        (origin_z_q16 + nav_z * step_z_q16) >> 16,
    )


def source_audit(
    install: Path, lzo_path: Path
) -> tuple[dict[str, object], dict[str, dict[str, object]]]:
    archive_path = install / "scene" / "M06.cpk"
    archive_data = archive_path.read_bytes()
    archive = CpkArchive(archive_path, LzoDecoder(lzo_path))
    sce_data = archive.read("m06.sce")
    program = decode_sce(read_sce(sce_data))
    procedure = next(
        (item for item in program.procedures
         if item.source.proc_id == PROCEDURE),
        None,
    )
    source_scn_data = archive.read("2.scn")
    target_scn_data = archive.read("3.scn")
    source_scn = read_scn(source_scn_data)
    target_scn = read_scn(target_scn_data)
    node = next(
        (item for item in source_scn.nodes if item.index == BRAZIER_NODE),
        None,
    )
    source_nav_data = archive.read("2/2.nav")
    target_nav_data = archive.read("3/3.nav")
    source_nav = read_nav(source_nav_data)
    target_nav = read_nav(target_nav_data)
    pol_data = archive.read("2/_a.pol")
    pol = read_pol(pol_data)
    issues: list[str] = []

    expected_instructions = [
        ("ScriptRunMode", (2,)),
        ("LoadScene", ("M06", "3")),
        ("CameraDefault", (0,)),
        ("RoleSetFace", (-1, 0)),
        ("RoleSetPos", (-1, 216, 197)),
        ("Note", ("蓬莱地下迷宫",)),
        ("ScriptRunMode", (1,)),
    ]
    actual_instructions: list[tuple[str, tuple[object, ...]]] = []
    procedure_name = ""
    if procedure is None:
        issues.append("retail procedure 500 was absent")
    else:
        procedure_name = procedure.source.name
        actual_instructions = [
            (instruction.name, tuple(instruction.operands))
            for instruction in procedure.instructions
        ]
        if actual_instructions != expected_instructions:
            issues.append("retail procedure 500 instruction sequence changed")
        if procedure_name != "推香炉掉落到下层":
            issues.append("retail procedure 500 name changed")

    if node is None:
        issues.append("M06/2 retail node 9 was absent")
    else:
        if (
            node.name.lower() != "_a.pol"
            or node.node_type != 11
            or node.trigger_type != 2
            or node.times != 0xff
            or node.init_active != 1
            or node.nav_layer != 0
            or node.sce_proc_id != PROCEDURE
        ):
            issues.append("M06/2 retail brazier node metadata changed")

    if len(source_nav.layers) != 1 or len(target_nav.layers) != 1:
        issues.append("M06/2 or M06/3 NAV layer count changed")
        start_world = (0, 0)
        landing_world = (0, 0)
        start_distance = 0.0
        start_border = 0
        landing_border = 0
    else:
        source_layer = source_nav.layers[0]
        target_layer = target_nav.layers[0]
        start_x, start_z = START_NAV
        land_x, land_z = LANDING_NAV
        if (
            start_x >= source_layer.width
            or start_z >= source_layer.height
            or land_x >= target_layer.width
            or land_z >= target_layer.height
        ):
            issues.append("brazier start or landing NAV coordinate is outside")
            start_world = (0, 0)
            landing_world = (0, 0)
            start_distance = 0.0
            start_border = 0
            landing_border = 0
        else:
            start_world = _nav_world(source_layer, start_x, start_z)
            landing_world = _nav_world(target_layer, land_x, land_z)
            start_cell = source_layer.cells[
                start_z * source_layer.width + start_x
            ]
            landing_cell = target_layer.cells[
                land_z * target_layer.width + land_x
            ]
            start_border = int(start_cell.distance_to_border)
            landing_border = int(landing_cell.distance_to_border)
            if node is None:
                start_distance = 0.0
            else:
                start_distance = math.hypot(
                    start_world[0] - node.position[0],
                    start_world[1] - node.position[2],
                )
            if start_border == 0 or not 60.0 <= start_distance <= 100.0:
                issues.append("selected natural-interaction start is not valid")
            if landing_border == 0:
                issues.append("procedure-500 retail landing is not walkable")

    vertex_count = sum(len(mesh.vertices) for mesh in pol)
    triangle_count = sum(
        len(material.triangles)
        for mesh in pol
        for material in mesh.materials
    )
    textures = sorted({
        texture
        for mesh in pol
        for material in mesh.materials
        for texture in material.texture_names
    })
    if (
        len(pol) != 1
        or vertex_count != 383
        or triangle_count != 312
        or textures != ["Q04N02-03.tga"]
    ):
        issues.append("retail brazier POL geometry changed")

    facing_dx = 0 if node is None else node.position[0] - start_world[0]
    facing_dz = 1 if node is None else node.position[2] - start_world[1]
    facing_length = max(1.0, math.hypot(facing_dx, facing_dz))
    config_base = {
        "scene": SOURCE_SCENE,
        "subscene": SOURCE_SUBSCENE,
        "global_id": -32768,
        "global_value": STORY_VALUE,
        "player_x": start_world[0],
        "player_z": start_world[1],
        "player_nav_layer": 0,
        "player_facing_x_q15": round(facing_dx / facing_length * 32767),
        "player_facing_z_q15": round(facing_dz / facing_length * 32767),
    }
    configs = {
        "physical-cw": {**config_base, "rotation": "cw"},
        "touch-ccw": {**config_base, "rotation": "ccw"},
    }
    report = {
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "archive": {
            "path": str(archive_path),
            "size": len(archive_data),
            "sha256": _sha256(archive_data),
        },
        "sce": {
            "sha256": _sha256(sce_data),
            "procedure": PROCEDURE,
            "name": procedure_name,
            "instructions": [
                {"name": name, "operands": list(operands)}
                for name, operands in actual_instructions
            ],
        },
        "source_scene": {
            "scn_sha256": _sha256(source_scn_data),
            "nav_sha256": _sha256(source_nav_data),
            "node": None if node is None else {
                "index": node.index,
                "name": node.name,
                "node_type": node.node_type,
                "trigger_type": node.trigger_type,
                "times": node.times,
                "procedure": node.sce_proc_id,
                "position": list(node.position),
            },
            "brazier_pol": {
                "sha256": _sha256(pol_data),
                "meshes": len(pol),
                "vertices": vertex_count,
                "triangles": triangle_count,
                "textures": textures,
            },
            "start_nav": list(START_NAV),
            "start_world": list(start_world),
            "start_distance": start_distance,
            "start_distance_to_border": start_border,
        },
        "target_scene": {
            "scn_sha256": _sha256(target_scn_data),
            "nav_sha256": _sha256(target_nav_data),
            "landing_nav": list(LANDING_NAV),
            "landing_world": list(landing_world),
            "landing_distance_to_border": landing_border,
        },
        "configs": configs,
    }
    return report, configs


def write_configs(
    configs: dict[str, dict[str, object]], output: Path
) -> None:
    output.mkdir(parents=True, exist_ok=True)
    for name, config in configs.items():
        (output / f"{name}.json").write_text(
            json.dumps(config, ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )


def audit_case(
    name: str,
    parsed: dict[str, object],
    landing_world: tuple[int, int] = (1148, 915),
    evidence_root: Path | None = None,
) -> dict[str, object]:
    if name not in CASES:
        raise ValueError(f"unknown case: {name}")
    rotation = CASES[name]
    lines = parsed["lines"]
    values = parsed["values"]
    inputs = parsed["inputs"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    assert isinstance(inputs, list)
    issues: list[str] = []

    if parsed["size"] != LOG_SIZE:
        issues.append("device log was not the 64 KiB production log")
    if "PAL3 FOR 9588 P3" not in lines:
        issues.append("missing PAL3 log header")
    if any(
        line.startswith("SCE_ERROR") or line == "SCE_VM=ERROR"
        for line in lines
    ):
        issues.append("SCE error was recorded")
    if values.get("FRAMEBUFFER_ROTATE_180", [])[-1:] != [1]:
        issues.append("framebuffer 180-degree compensation was not active")
    if f"AUTOTEST_ROTATION={rotation}" not in lines:
        issues.append(f"AUTOTEST rotation was not {rotation}")
    if values.get("AUTOTEST_PROC", [])[:1] != [0]:
        issues.append("test called procedure 500 directly")
    if values.get("AUTOTEST_FOLLOWUP_PROC", [])[:1] != [0]:
        issues.append("test called a follow-up procedure directly")
    if values.get("AUTOTEST_AUTO_CONFIRM", [])[:1] != [0]:
        issues.append("test used automatic confirmation")
    if _text_values(lines, "AUTOTEST_SCENE")[:1] != [SOURCE_SCENE]:
        issues.append("AUTOTEST source scene was wrong")
    if _text_values(lines, "AUTOTEST_SUBSCENE")[:1] != [SOURCE_SUBSCENE]:
        issues.append("AUTOTEST source subscene was wrong")
    if values.get("AUTOTEST_PLAYER_RESULT", [])[:1] != [0]:
        issues.append("natural-interaction player placement failed")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [STORY_VALUE]:
        issues.append("initial story global was wrong")
    if values.get("AUTOTEST_GLOBAL_FINAL_VALUE", [])[-1:] != [STORY_VALUE]:
        issues.append("brazier drop changed the story global")

    expected_values = {
        "TRIGGER_COUNT": 1,
        "TRIGGER_KIND": 2,
        "TRIGGER_INDEX": BRAZIER_NODE,
        "TRIGGER_PROC": PROCEDURE,
        "SCE_START_RESULT": 0,
        "SCE_SCENE_TRIANGLES": 3715,
        "SCE_SCENE_NPCS": 18,
        "SCE_SCENE_SCRIPT_PROCEDURES": 40,
        "SCE_SCENE_SCRIPT_INSTRUCTIONS": 537,
        "SCE_SCENE_INITIALIZER": 1501,
        "SCE_SCENE_REINIT_RESULT": 0,
        "FINAL_TRIGGER_COUNT": 1,
        "FINAL_TRIGGER_PROC": PROCEDURE,
        "FINAL_SCE_STATE": 0,
        "FINAL_SCE_PROC": PROCEDURE,
        "FINAL_PLAYER_X": landing_world[0],
        "FINAL_PLAYER_Z_ABS": (-landing_world[1]) & 0xffffffff,
        "MENU_EXIT_INPUT_RELEASED": 1,
        "AUDIO_WRITE_ERRORS": 0,
        "SHUTDOWN_MEM_CURRENT": 0,
        "MEM_FAILED_ALLOCS": 0,
        "MEM_INVALID_FREES": 0,
    }
    for field, expected in expected_values.items():
        if values.get(field, [])[-1:] != [expected]:
            issues.append(f"{field} did not end at {expected}")

    if values.get("SCE_PROC_START", []).count(PROCEDURE) != 1:
        issues.append("procedure 500 did not start exactly once")
    if values.get("SCE_PROC_COMPLETE", []).count(PROCEDURE) != 1:
        issues.append("procedure 500 did not complete exactly once")
    if _text_values(lines, "SCE_LOAD_SCENE")[-1:] != [SOURCE_SCENE]:
        issues.append("final loaded scene was not M06")
    if _text_values(lines, "SCE_LOAD_SUBSCENE")[-1:] != [TARGET_SUBSCENE]:
        issues.append("procedure 500 did not load M06/3")
    if _text_values(lines, "SCE_NOTE")[-1:] != ["蓬莱地下迷宫"]:
        issues.append("retail lower-maze note was not shown")
    if not _ordered(lines, [
        "TRIGGER_INDEX=9",
        "TRIGGER_PROC=500",
        "SCE_PROC_START=500",
        "SCE_LOAD_SCENE=",
        "M06",
        "SCE_LOAD_SUBSCENE=",
        "3",
        "SCE_SCENE_TRIANGLES=3715",
        "SCE_PROC_START=1501",
        "SCE_PROC_COMPLETE=1501",
        "SCE_NOTE=",
        "蓬莱地下迷宫",
        "SCE_PROC_COMPLETE=500",
        "MENU_EXIT_INPUT_RELEASED=1",
    ]):
        issues.append("natural brazier-to-lower-maze event order was wrong")

    if name == "physical-cw":
        if not any(
            record["INPUT_PRESSED_ACTIONS"] & 16
            and record["INPUT_RAW_KEYS"] != 0
            and record["INPUT_TOUCH_DOWN"] == 0
            for record in inputs
        ):
            issues.append("no physical confirm input was recorded")
    else:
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

    screenshots: list[dict[str, object]] = []
    if evidence_root is not None:
        for filename in ("before.png", "lower-maze.png", "firmware.png"):
            path = evidence_root / filename
            if not path.is_file():
                issues.append(f"missing evidence screenshot {filename}")
            else:
                screenshots.append(_file_meta(path))

    return {
        "case": name,
        "rotation": rotation,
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
    bda: Path | None = None,
    evidence_roots: dict[str, Path] | None = None,
) -> dict[str, object]:
    landing = source.get("target_scene", {}).get(
        "landing_world", [1148, 915]
    )
    landing_world = (int(landing[0]), int(landing[1]))
    cases = [
        audit_case(
            name,
            read_log(logs[name]),
            landing_world,
            None if evidence_roots is None else evidence_roots.get(name),
        )
        for name in CASES
    ]
    report: dict[str, object] = {
        "schema": "pal3-m06-brazier-drop-matrix-v1",
        "status": "pass" if (
            source.get("status") == "pass"
            and all(case["status"] == "pass" for case in cases)
        ) else "fail",
        "scene": "M06/2 -> M06/3",
        "node": BRAZIER_NODE,
        "procedure": PROCEDURE,
        "source": source,
        "cases": cases,
    }
    if bda is not None:
        report["bda"] = _file_meta(bda)
    return report


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--lzo", type=Path, required=True)
    parser.add_argument("--physical-cw", type=Path)
    parser.add_argument("--touch-ccw", type=Path)
    parser.add_argument("--evidence-root", type=Path)
    parser.add_argument("--bda", type=Path)
    parser.add_argument("--write-configs", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    source, configs = source_audit(args.install, args.lzo)
    if args.write_configs is not None:
        write_configs(configs, args.write_configs)
    if args.physical_cw is None and args.touch_ccw is None:
        print(f"M06 brazier source audit: {source['status']}")
        if source["issues"]:
            for issue in source["issues"]:
                print(f"- {issue}")
        return 0 if source["status"] == "pass" else 1
    if args.physical_cw is None or args.touch_ccw is None:
        parser.error("both device logs are required")
    evidence_roots = None
    if args.evidence_root is not None:
        evidence_roots = {
            name: args.evidence_root / name for name in CASES
        }
    report = build_report(
        source,
        {
            "physical-cw": args.physical_cw,
            "touch-ccw": args.touch_ccw,
        },
        args.bda,
        evidence_roots,
    )
    if args.output is None:
        parser.error("--output is required with device logs")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"M06 brazier drop matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
