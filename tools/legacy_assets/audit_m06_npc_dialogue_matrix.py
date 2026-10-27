#!/usr/bin/env python3
"""Audit all retail M06/2-3 NPC bindings for procedures 1203-1205."""

from __future__ import annotations

import argparse
import json
import math
from pathlib import Path

from audit_m06_entry_secret_matrix import (
    LOG_SIZE,
    SCRIPT_INSTRUCTIONS,
    SCRIPT_PROCEDURES,
    _file_meta,
    _ordered,
    _text_values,
    read_log,
)
from pal3_formats import CpkArchive, LzoDecoder, read_nav, read_sce, read_scn
from pal3_sce import decode_sce


ARCHIVE_NAME = "M06"
STORY = 21400
DIALOGUES = {
    1203: "天玑：\\n我，我不要紧，快……快进去……救掌门……",
    1204: "景天：\\n…………",
    1205: "景天：\\n…………",
}
EXPECTED_PROCEDURES = {
    1203: (
        "天玑",
        [("RoleCtrl", (0,)), ("Dlg", (DIALOGUES[1203],))],
        8,
    ),
    1204: (
        "天玟",
        [
            ("RoleCtrl", (0,)),
            ("DlgFace", (-1, "101M", 0)),
            ("Dlg", (DIALOGUES[1204],)),
        ],
        27,
    ),
    1205: (
        "死人们",
        [
            ("RoleCtrl", (0,)),
            ("DlgFace", (-1, "101M", 0)),
            ("Dlg", (DIALOGUES[1205],)),
        ],
        27,
    ),
}

# All six retail roles with a non-zero 1203-1205 binding are covered.
CASES: dict[str, dict[str, object]] = {
    "p1203-m2-r28-physical-cw": {
        "subscene": "2", "role": 28, "procedure": 1203,
        "rotation": "CW", "input": "physical",
        "nav": (147, 56), "world": (4, -807), "facing": (-27474, 17856),
        "triangles": 10502, "initializer": 1503,
    },
    "p1204-m3-r26-touch-ccw": {
        "subscene": "3", "role": 26, "procedure": 1204,
        "rotation": "CCW", "input": "touch",
        "nav": (175, 114), "world": (656, -76), "facing": (31530, -8919),
        "triangles": 3715, "initializer": 1501,
    },
    "p1205-m2-r26-touch-cw": {
        "subscene": "2", "role": 26, "procedure": 1205,
        "rotation": "CW", "input": "touch",
        "nav": (76, 99), "world": (-845, -292), "facing": (30953, -10752),
        "triangles": 10502, "initializer": 1503,
    },
    "p1205-m2-r27-physical-ccw": {
        "subscene": "2", "role": 27, "procedure": 1205,
        "rotation": "CCW", "input": "physical",
        "nav": (149, 113), "world": (28, -124), "facing": (-29879, 13450),
        "triangles": 10502, "initializer": 1503,
    },
    "p1205-m3-r27-physical-cw": {
        "subscene": "3", "role": 27, "procedure": 1205,
        "rotation": "CW", "input": "physical",
        "nav": (238, 236), "world": (1412, 1382), "facing": (-317, 32765),
        "triangles": 3715, "initializer": 1501,
    },
    "p1205-m3-r28-touch-ccw": {
        "subscene": "3", "role": 28, "procedure": 1205,
        "rotation": "CCW", "input": "touch",
        "nav": (197, 4), "world": (920, -1391), "facing": (-32734, 1481),
        "triangles": 3715, "initializer": 1501,
    },
}

EXPECTED_ROLES = {
    ("2", 26): ("225", 1205, "38", -788.26, -311.71),
    ("2", 27): ("226", 1205, "38", -27.76, -98.90),
    ("2", 28): ("226", 1203, "22", -46.36, -774.27),
    ("3", 26): ("226", 1204, "38", 713.94, -92.39),
    ("3", 27): ("225", 1205, "38", 1411.42, 1441.91),
    ("3", 28): ("225", 1205, "38", 860.32, -1388.30),
}


def _nav_cell_world(layer: object, x: int, z: int) -> tuple[float, float]:
    step_x = (layer.max_coord[0] - layer.min_coord[0]) / (layer.width + 1)
    step_z = (layer.max_coord[2] - layer.min_coord[2]) / (layer.height + 1)
    return layer.min_coord[0] + x * step_x, layer.min_coord[2] + z * step_z


def source_audit(
    install: Path, lzo_path: Path
) -> tuple[dict[str, object], dict[str, dict[str, object]]]:
    archive_path = install / "scene" / "M06.cpk"
    archive = CpkArchive(archive_path, LzoDecoder(lzo_path))
    sce_data = archive.read("m06.sce")
    program = decode_sce(read_sce(sce_data))
    procedures = {item.source.proc_id: item for item in program.procedures}
    scns = {sub: read_scn(archive.read(f"{sub}.scn")) for sub in ("2", "3")}
    navs = {
        sub: read_nav(archive.read(f"{sub}/{sub}.nav"))
        for sub in ("2", "3")
    }
    issues: list[str] = []
    procedure_rows: list[dict[str, object]] = []
    for proc_id, (name, expected, final_pc) in EXPECTED_PROCEDURES.items():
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
            if not procedure.instructions or procedure.instructions[-1].pc != final_pc:
                row_issues.append("final source PC changed")
        issues.extend(f"procedure {proc_id}: {item}" for item in row_issues)
        procedure_rows.append({
            "procedure": proc_id,
            "name": actual_name,
            "instruction_count": len(actual),
            "instructions": [
                {"opcode": opcode, "operands": list(operands)}
                for opcode, operands in actual
            ],
            "final_pc": final_pc,
            "status": "pass" if not row_issues else "fail",
            "issues": row_issues,
        })

    role_rows: list[dict[str, object]] = []
    for (subscene, role_id), expected in EXPECTED_ROLES.items():
        role = next(
            (item for item in scns[subscene].roles if item.index == role_id),
            None,
        )
        row_issues: list[str] = []
        if role is None:
            row_issues.append("retail role was absent")
            actual = None
        else:
            actual = {
                "name": role.name,
                "procedure": role.sce_proc_id,
                "action": role.action_name,
                "flags": role.flags,
                "nav_layer": role.nav_layer,
                "position": [role.position_x, role.position_z],
                "path_mode": role.path_mode,
                "move_speed": role.move_speed,
            }
            name, procedure, action, pos_x, pos_z = expected
            if (
                role.name != name
                or role.sce_proc_id != procedure
                or role.action_name != action
                or role.flags != 0
                or role.nav_layer != 0
                or role.path_mode != 0
                or role.move_speed != 0
                or abs(role.position_x - pos_x) > 0.01
                or abs(role.position_z - pos_z) > 0.01
            ):
                row_issues.append("retail role binding or transform changed")
        issues.extend(
            f"M06/{subscene} role {role_id}: {item}" for item in row_issues
        )
        role_rows.append({
            "subscene": subscene,
            "role": role_id,
            "actual": actual,
            "status": "pass" if not row_issues else "fail",
            "issues": row_issues,
        })

    configs: dict[str, dict[str, object]] = {}
    case_rows: list[dict[str, object]] = []
    for name, expected in CASES.items():
        subscene = str(expected["subscene"])
        role_id = int(expected["role"])
        nav_x, nav_z = expected["nav"]
        world_x, world_z = expected["world"]
        face_x, face_z = expected["facing"]
        layer = navs[subscene].layers[0]
        role = next(item for item in scns[subscene].roles if item.index == role_id)
        row_issues: list[str] = []
        if not (0 <= nav_x < layer.width and 0 <= nav_z < layer.height):
            row_issues.append("selected NAV cell was outside the retail grid")
        elif layer.cells[nav_z * layer.width + nav_x].distance_to_border == 0:
            row_issues.append("selected NAV cell was blocked")
        cell_world = _nav_cell_world(layer, int(nav_x), int(nav_z))
        if abs(cell_world[0] - int(world_x)) > 1.1 or abs(cell_world[1] - int(world_z)) > 1.1:
            row_issues.append("selected player world position did not match NAV")
        distance = math.hypot(
            role.position_x - int(world_x), role.position_z - int(world_z)
        )
        if not 35.0 <= distance <= 85.0:
            row_issues.append("selected player position was outside the interaction proof band")
        competitors = [
            math.hypot(
                item.position_x - int(world_x), item.position_z - int(world_z)
            )
            for item in scns[subscene].roles
            if item.index != role_id and item.sce_proc_id != 0
        ]
        if competitors and min(competitors) <= distance + 20.0:
            row_issues.append("another scripted NPC could win interaction selection")
        configs[name] = {
            "scene": ARCHIVE_NAME,
            "subscene": subscene,
            "global_id": -32768,
            "global_value": STORY,
            "player_x": int(world_x),
            "player_z": int(world_z),
            "player_nav_layer": 0,
            "player_facing_x_q15": int(face_x),
            "player_facing_z_q15": int(face_z),
            "rotation": str(expected["rotation"]).lower(),
        }
        issues.extend(f"{name}: {item}" for item in row_issues)
        case_rows.append({
            "case": name,
            "subscene": subscene,
            "role": role_id,
            "procedure": int(expected["procedure"]),
            "nav": [int(nav_x), int(nav_z)],
            "world": [int(world_x), int(world_z)],
            "role_distance": distance,
            "status": "pass" if not row_issues else "fail",
            "issues": row_issues,
        })
    return ({
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "archive": _file_meta(archive_path),
        "procedures": procedure_rows,
        "roles": role_rows,
        "cases": case_rows,
    }, configs)


def write_configs(configs: dict[str, dict[str, object]], output: Path) -> None:
    output.mkdir(parents=True, exist_ok=True)
    for name, config in configs.items():
        (output / f"{name}.json").write_text(
            json.dumps(config, ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )


def _confirm_records(
    inputs: list[dict[str, int]], rotation: str, input_mode: str
) -> list[dict[str, int]]:
    if input_mode == "physical":
        return [
            record for record in inputs
            if record["INPUT_PRESSED_ACTIONS"] & 16
            and record["INPUT_RAW_KEYS"] != 0
            and record["INPUT_TOUCH_DOWN"] == 0
        ]
    if rotation == "CCW":
        return [
            record for record in inputs
            if record["INPUT_PRESSED_ACTIONS"] & 16
            and record["INPUT_RAW_KEYS"] == 0
            and record["INPUT_TOUCH_DOWN"] == 1
            and record["INPUT_RAW_X"] <= 89
            and record["INPUT_RAW_Y"] >= 250
            and record["INPUT_POINTER_X"] >= 250
            and record["INPUT_POINTER_Y"] >= 150
        ]
    return [
        record for record in inputs
        if record["INPUT_PRESSED_ACTIONS"] & 16
        and record["INPUT_RAW_KEYS"] == 0
        and record["INPUT_TOUCH_DOWN"] == 1
        and 150 <= record["INPUT_RAW_X"] <= 220
        and record["INPUT_RAW_Y"] <= 89
        and record["INPUT_POINTER_X"] >= 250
        and 150 <= record["INPUT_POINTER_Y"] <= 220
    ]


def audit_case(
    name: str,
    parsed: dict[str, object],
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
    subscene = str(expected["subscene"])
    role = int(expected["role"])
    procedure = int(expected["procedure"])
    rotation = str(expected["rotation"])
    world_x, world_z = expected["world"]
    final_pc = int(EXPECTED_PROCEDURES[procedure][2])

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
    for field in ("AUTOTEST_PROC", "AUTOTEST_FOLLOWUP_PROC", "AUTOTEST_AUTO_CONFIRM"):
        if values.get(field, [])[:1] != [0]:
            issues.append(f"{field} bypassed natural NPC interaction")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [STORY]:
        issues.append("initial story value did not expose the retail NPC")
    if values.get("AUTOTEST_GLOBAL_FINAL_VALUE", [])[-1:] != [STORY]:
        issues.append("NPC dialogue changed the story value")
    if _text_values(lines, "AUTOTEST_SCENE")[:1] != [ARCHIVE_NAME]:
        issues.append("AUTOTEST scene was not M06")
    if _text_values(lines, "AUTOTEST_SUBSCENE")[:1] != [subscene]:
        issues.append("AUTOTEST subscene was wrong")
    if values.get("AUTOTEST_PLAYER_RESULT", [])[:1] != [0]:
        issues.append("near-NPC player placement failed")

    expected_values = {
        "TRIGGER_COUNT": 1,
        "TRIGGER_KIND": 1,
        "TRIGGER_INDEX": role,
        "TRIGGER_PROC": procedure,
        "SCE_START_RESULT": 0,
        "SCE_SCENE_TRIANGLES": int(expected["triangles"]),
        "SCE_SCENE_NPCS": 18,
        "SCE_SCENE_SCRIPT_PROCEDURES": SCRIPT_PROCEDURES,
        "SCE_SCENE_SCRIPT_INSTRUCTIONS": SCRIPT_INSTRUCTIONS,
        "SCE_SCENE_INITIALIZER": int(expected["initializer"]),
        "FINAL_TRIGGER_COUNT": 1,
        "FINAL_TRIGGER_PROC": procedure,
        "FINAL_SCE_STATE": 0,
        "FINAL_SCE_PROC": procedure,
        "FINAL_SCE_PC": final_pc,
        "FINAL_SCE_OPCODE": 62,
        "FINAL_PLAYER_X": int(world_x) & 0xffffffff,
        "FINAL_PLAYER_Z_ABS": (-int(world_z)) & 0xffffffff,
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
    if _text_values(lines, "SCE_LOAD_SUBSCENE")[-1:] != [subscene]:
        issues.append("dialogue did not remain in the source subscene")
    if values.get("SCE_SCENE_SWITCH_RESULT", []).count(0) != 1:
        issues.append("NPC dialogue unexpectedly switched scene")
    if _text_values(lines, "SCE_DIALOG") != [DIALOGUES[procedure]]:
        issues.append("retail NPC dialogue text or count was wrong")
    if "SCE_NOTE=" in lines:
        issues.append("NPC dialogue unexpectedly emitted a scene Note")
    if not _ordered(lines, [
        "AUTOTEST_PLAYER_RESULT=0",
        "TRIGGER_KIND=1",
        f"TRIGGER_INDEX={role}",
        f"TRIGGER_PROC={procedure}",
        f"SCE_PROC_START={procedure}",
        "SCE_DIALOG=", DIALOGUES[procedure],
        f"SCE_PROC_COMPLETE={procedure}",
        "MENU=OPEN", "MENU=EXIT", "MENU_EXIT_INPUT_RELEASED=1",
    ]):
        issues.append("natural NPC/dialogue/exit event order was wrong")
    if len(_confirm_records(inputs, rotation, str(expected["input"]))) < 2:
        issues.append("NPC trigger and dialogue close did not use the required input twice")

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
        "subscene": subscene,
        "role": role,
        "procedure": procedure,
        "rotation": rotation,
        "input": expected["input"],
        "nav": list(expected["nav"]),
        "world": list(expected["world"]),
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
    logs_root: Path,
    *,
    evidence_root: Path | None = None,
    bda: Path | None = None,
    manifest: Path | None = None,
    asset_bundle: Path | None = None,
) -> dict[str, object]:
    cases = [
        audit_case(
            name,
            read_log(logs_root / name / "PAL3PERF.LOG"),
            None if evidence_root is None else evidence_root / name,
        )
        for name in CASES
    ]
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
        "schema": "pal3-m06-npc-dialogue-matrix-v1",
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "procedure_coverage": [1203, 1204, 1205],
        "role_binding_coverage": [
            f"M06/{subscene}:role-{role}"
            for subscene, role in EXPECTED_ROLES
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
        print(f"M06 NPC dialogue source audit: {source['status']}")
        for issue in source["issues"]:
            print(f"- {issue}")
        return 0 if source["status"] == "pass" else 1
    if args.output is None:
        parser.error("--output is required with --logs-root")
    report = build_report(
        source,
        args.logs_root.resolve(),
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
    print(f"M06 NPC dialogue matrix: {report['status']}")
    print(f"Report: {args.output}")
    for issue in report["issues"]:
        print(f"- {issue}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
