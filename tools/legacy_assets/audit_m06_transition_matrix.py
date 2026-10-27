#!/usr/bin/env python3
"""Audit original-node M06 upper/lower maze transition routes."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
from pathlib import Path

from audit_scene_routes import audit_assets
from pal3_formats import CpkArchive, LzoDecoder, read_nav, read_sce
from pal3_sce import decode_sce


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
STORY_VALUE = 21500
LOG_SIZE = 65536
# INPUT_RAW_KEYS is the sanitized bitmask from src/input.c.  Cancel and
# confirmation may occur during the Note/menu flow but cannot prove movement.
RAW_DIRECTION_MASK = 0x0F

# Each run starts inside one original SCN trigger.  All second transitions
# are reached by ordinary device direction input after the first Note closes.
CASES: dict[str, dict[str, object]] = {
    "p107": {
        "rotation": "CW",
        "source_subscene": "2",
        "start_node": 2,
        "triggers": ((2, 107), (1, 108)),
        "final_subscene": "2",
    },
    "p109": {
        "rotation": "CW",
        "source_subscene": "2",
        "start_node": 3,
        "triggers": ((3, 109), (2, 110)),
        "final_subscene": "2",
    },
    "p111": {
        "rotation": "CW",
        "source_subscene": "2",
        "start_node": 4,
        "triggers": ((4, 111), (5, 112)),
        "final_subscene": "2",
    },
    "p113": {
        "rotation": "CW",
        "source_subscene": "2",
        "start_node": 26,
        "triggers": ((26, 113), (8, 118)),
        "final_subscene": "2",
    },
    "p114": {
        "rotation": "CCW",
        "source_subscene": "2",
        "start_node": 8,
        "triggers": ((8, 114),),
        "final_subscene": "2",
    },
    "p115": {
        "rotation": "CW",
        "source_subscene": "2",
        "start_node": 10,
        "triggers": ((10, 115),),
        "final_subscene": "3",
    },
    "p116": {
        "rotation": "CW",
        "source_subscene": "2",
        "start_node": 16,
        "triggers": ((16, 116), (6, 118)),
        "final_subscene": "2",
    },
    "p117": {
        "rotation": "CW",
        "source_subscene": "2",
        "start_node": 6,
        "triggers": ((6, 117), (7, 118)),
        "final_subscene": "2",
    },
}

SCENES = {
    "2": {"triangles": 10502, "npcs": 18, "initializer": 1503},
    "3": {"triangles": 3715, "npcs": 18, "initializer": 1501},
}


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def _file_meta(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    return {"path": str(path), "size": len(data), "sha256": _sha256(data)}


def read_log(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    text = data.rstrip(b"\0").decode("utf-8")
    lines = text.splitlines()
    values: dict[str, list[int]] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match:
            values.setdefault(match.group(1), []).append(int(match.group(2)))
    return {
        "path": str(path),
        "size": len(data),
        "sha256": _sha256(data),
        "lines": lines,
        "values": values,
    }


def _number_values(lines: list[str]) -> dict[str, list[int]]:
    values: dict[str, list[int]] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match is not None:
            values.setdefault(match.group(1), []).append(int(match.group(2)))
    return values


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


def _signed_log_value(value: int) -> int:
    return value if value < 0x80000000 else value - 0x100000000


def _source_inventory(
    install: Path, lzo: Path, assets: Path
) -> dict[str, object]:
    archive_path = install / "scene" / "M06.cpk"
    archive_data = archive_path.read_bytes()
    archive = CpkArchive(archive_path, LzoDecoder(lzo))
    sce_data = archive.read("m06.sce")
    program = decode_sce(read_sce(sce_data))
    procedures = {
        procedure.source.proc_id: procedure for procedure in program.procedures
    }
    route_report = audit_assets(assets, "M06")
    edges = {
        (int(edge["procedure_id"]), int(edge["node_id"])): edge
        for edge in route_report["edges"]
    }
    navs = {
        subscene: read_nav(archive.read(f"{subscene}/{subscene}.nav"))
        for subscene in ("2", "3")
    }
    issues: list[str] = []
    configs: dict[str, dict[str, object]] = {}
    source_cases: list[dict[str, object]] = []
    covered: set[int] = set()

    for name, expected in CASES.items():
        source_subscene = str(expected["source_subscene"])
        start_node = int(expected["start_node"])
        first_procedure = int(expected["triggers"][0][1])
        edge = edges.get((first_procedure, start_node))
        entry_issues: list[str] = []
        if edge is None:
            entry_issues.append("selected original trigger edge was absent")
            world_x = 0
            world_z = 0
        else:
            if str(edge["source_subscene"]) != source_subscene:
                entry_issues.append("selected edge source subscene was wrong")
            minimum_x = int(edge["trigger_min_x"])
            maximum_x = int(edge["trigger_max_x"])
            minimum_z = int(edge["trigger_min_z"])
            maximum_z = int(edge["trigger_max_z"])
            cell_x = (minimum_x + maximum_x) / 2.0
            cell_z = (minimum_z + maximum_z) / 2.0
            layer = navs[source_subscene].layers[0]
            step_x = (layer.max_coord[0] - layer.min_coord[0]) / (
                layer.width + 1
            )
            step_z = (layer.max_coord[2] - layer.min_coord[2]) / (
                layer.height + 1
            )
            world_x = round(layer.min_coord[0] + (cell_x + 0.5) * step_x)
            world_z = round(layer.min_coord[2] + (cell_z + 0.5) * step_z)
            cell = layer.cells[round(cell_z) * layer.width + round(cell_x)]
            if cell.distance_to_border == 0:
                entry_issues.append("selected trigger center was not walkable")

        for node_id, procedure_id in expected["triggers"]:
            covered.add(int(procedure_id))
            route_edge = edges.get((int(procedure_id), int(node_id)))
            if route_edge is None:
                entry_issues.append(
                    f"missing original node {node_id} route {procedure_id}"
                )
                continue
            procedure = procedures.get(int(procedure_id))
            if procedure is None:
                entry_issues.append(f"missing procedure {procedure_id}")
                continue
            loads = [
                instruction for instruction in procedure.instructions
                if instruction.name == "LoadScene"
            ]
            positions = [
                instruction for instruction in procedure.instructions
                if instruction.name == "RoleSetPos"
            ]
            notes = [
                instruction for instruction in procedure.instructions
                if instruction.name == "Note"
            ]
            if len(loads) != 1 or tuple(loads[0].operands) != (
                "M06", str(route_edge["target_subscene"])
            ):
                entry_issues.append(
                    f"procedure {procedure_id} LoadScene did not match route"
                )
            expected_position = (
                -1,
                int(route_edge["landing_nav_x"]),
                int(route_edge["landing_nav_z"]),
            )
            if len(positions) != 1 or tuple(positions[0].operands) != expected_position:
                entry_issues.append(
                    f"procedure {procedure_id} landing did not match route"
                )
            if len(notes) != 1:
                entry_issues.append(
                    f"procedure {procedure_id} did not have one retail Note"
                )

        configs[name] = {
            "scene": "M06",
            "subscene": source_subscene,
            "rotation": str(expected["rotation"]).lower(),
            "global_id": -32768,
            "global_value": STORY_VALUE,
            "player_x": world_x,
            "player_z": world_z,
            "player_nav_layer": 0,
            "player_facing_x_q15": 0,
            "player_facing_z_q15": 32767,
        }
        issues.extend(f"{name}: {issue}" for issue in entry_issues)
        source_cases.append({
            "case": name,
            "start_node": start_node,
            "start_world": {"x": world_x, "z": world_z},
            "procedures": [int(item[1]) for item in expected["triggers"]],
            "status": "pass" if not entry_issues else "fail",
            "issues": entry_issues,
        })

    if covered != set(range(107, 119)):
        issues.append("device matrix did not cover every procedure 107 through 118")
    return {
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "archive": {
            "path": str(archive_path),
            "size": len(archive_data),
            "sha256": _sha256(archive_data),
        },
        "sce_sha256": _sha256(sce_data),
        "route_counts": {
            "automatic_triggers": route_report["automatic_trigger_count"],
            "route_triggers": route_report["route_trigger_count"],
            "branch_edges": route_report["branch_edge_count"],
        },
        "nav_sha256": {
            subscene: _sha256(archive.read(f"{subscene}/{subscene}.nav"))
            for subscene in ("2", "3")
        },
        "cases": source_cases,
        "configs": configs,
    }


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
    expected: dict[str, object],
    case_root: Path | None = None,
) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    issues: list[str] = []
    triggers = tuple(expected["triggers"])
    procedures = [int(item[1]) for item in triggers]
    node_ids = [int(item[0]) for item in triggers]
    rotation = str(expected["rotation"])
    final_subscene = str(expected["final_subscene"])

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
        issues.append("test called a transition procedure directly")
    if values.get("AUTOTEST_FOLLOWUP_PROC", [])[:1] != [0]:
        issues.append("test called a direct follow-up procedure")
    if values.get("AUTOTEST_AUTO_CONFIRM", [])[:1] != [0]:
        issues.append("test used automatic confirmation")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [STORY_VALUE]:
        issues.append("initial story global was wrong")
    if values.get("AUTOTEST_GLOBAL_FINAL_VALUE", [])[-1:] != [STORY_VALUE]:
        issues.append("transition route changed the story global")
    if _text_values(lines, "AUTOTEST_SCENE")[:1] != ["M06"]:
        issues.append("AUTOTEST scene was not M06")
    if _text_values(lines, "AUTOTEST_SUBSCENE")[:1] != [
        str(expected["source_subscene"])
    ]:
        issues.append("AUTOTEST source subscene was wrong")
    if values.get("AUTOTEST_PLAYER_RESULT", [])[:1] != [0]:
        issues.append("original-trigger player placement failed")

    if values.get("TRIGGER_COUNT", [])[:len(triggers)] != list(
        range(1, len(triggers) + 1)
    ):
        issues.append("trigger event sequence was not monotonic")
    if values.get("TRIGGER_KIND", [])[:len(triggers)] != [2] * len(triggers):
        issues.append("route was not started by original scene nodes")
    if values.get("TRIGGER_INDEX", [])[:len(triggers)] != node_ids:
        issues.append("original trigger-node sequence was wrong")
    if values.get("TRIGGER_PROC", [])[:len(triggers)] != procedures:
        issues.append("trigger procedure sequence was wrong")
    if 0 in values.get("TRIGGER_PROC", []):
        issues.append("scene change generated a spurious procedure-0 trigger")
    if any(value != 0 for value in values.get("SCE_START_RESULT", [])):
        issues.append("a trigger failed to start its procedure")
    for procedure in procedures:
        if values.get("SCE_PROC_START", []).count(procedure) != 1:
            issues.append(f"procedure {procedure} did not start exactly once")
        if values.get("SCE_PROC_COMPLETE", []).count(procedure) != 1:
            issues.append(f"procedure {procedure} did not complete exactly once")

    ordered = ["AUTOTEST_PLAYER_RESULT=0"]
    for node_id, procedure in triggers:
        ordered.extend([
            f"TRIGGER_INDEX={node_id}",
            f"TRIGGER_PROC={procedure}",
            f"SCE_PROC_START={procedure}",
            "SCE_SCENE_SWITCH_RESULT=0",
            "SCE_NOTE=",
            f"SCE_PROC_COMPLETE={procedure}",
        ])
    ordered.extend(["MENU=OPEN", "MENU=EXIT", "MENU_EXIT_INPUT_RELEASED=1"])
    if not _ordered(lines, ordered):
        issues.append("trigger/load/Note/input/exit order was incomplete")

    if _text_values(lines, "SCE_LOAD_SUBSCENE")[-1:] != [final_subscene]:
        issues.append("final loaded M06 subscene was wrong")
    scene = SCENES[final_subscene]
    if values.get("SCE_SCENE_TRIANGLES", [])[-1:] != [scene["triangles"]]:
        issues.append("final licensed scene triangle count was wrong")
    if values.get("SCE_SCENE_NPCS", [])[-1:] != [scene["npcs"]]:
        issues.append("final licensed scene NPC count was wrong")
    if values.get("SCE_SCENE_INITIALIZER", [])[-1:] != [scene["initializer"]]:
        issues.append("final licensed scene initializer was wrong")
    if values.get("SCE_SCENE_SCRIPT_PROCEDURES", [])[-1:] != [40]:
        issues.append("M06 procedure count was wrong")
    if values.get("SCE_SCENE_SCRIPT_INSTRUCTIONS", [])[-1:] != [537]:
        issues.append("M06 instruction count was wrong")

    raw_keys = values.get("INPUT_RAW_KEYS", [])
    touch_down = values.get("INPUT_TOUCH_DOWN", [])
    if 32 not in raw_keys and not (
        rotation == "CCW" and 16 in values.get("INPUT_PRESSED_ACTIONS", [])
    ):
        issues.append("no production input closed the retail Note")
    if len(triggers) > 1 and not any(
        value & RAW_DIRECTION_MASK for value in raw_keys
    ):
        issues.append("paired route had no physical direction input")
    if 1 not in touch_down:
        issues.append("production touch menu input was absent")

    final_procedure = procedures[-1]
    if values.get("FINAL_TRIGGER_COUNT", [])[-1:] != [len(triggers)]:
        issues.append("final trigger count was wrong")
    if values.get("FINAL_TRIGGER_PROC", [])[-1:] != [final_procedure]:
        issues.append("final trigger procedure was wrong")
    if values.get("FINAL_SCE_STATE", [])[-1:] != [0]:
        issues.append("final SCE state was not idle")
    if values.get("FINAL_SCE_PROC", [])[-1:] != [final_procedure]:
        issues.append("final SCE procedure was wrong")
    if values.get("FINAL_SCE_OPCODE", [])[-1:] != [2]:
        issues.append("final transition opcode was not ScriptRunMode")
    if f"FINAL_ROTATION={rotation}" not in lines:
        issues.append("final rotation was wrong")
    if values.get("AUDIO_WRITE_ERRORS", [])[-1:] != [0]:
        issues.append("audio write errors were recorded")
    if values.get("SHUTDOWN_MEM_CURRENT", [])[-1:] != [0]:
        issues.append("shutdown memory did not return to zero")
    if values.get("MEM_FAILED_ALLOCS", [])[-1:] != [0]:
        issues.append("memory allocation failures were recorded")
    if values.get("MEM_INVALID_FREES", [])[-1:] != [0]:
        issues.append("invalid frees were recorded")

    screenshots: dict[str, object] = {}
    if case_root is not None:
        for filename in ("roundtrip.png", "firmware.png"):
            path = case_root / filename
            if not path.is_file():
                issues.append(f"missing device screenshot {filename}")
            else:
                screenshots[filename] = _file_meta(path)
    return {
        "case": name,
        "rotation": rotation,
        "triggers": [
            {"node": int(node), "procedure": int(procedure)}
            for node, procedure in triggers
        ],
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "log": {
            "path": parsed["path"],
            "size": parsed["size"],
            "sha256": parsed["sha256"],
        },
        "screenshots": screenshots,
    }


def build_report(
    logs: dict[str, list[str] | Path],
    *,
    source: dict[str, object] | None = None,
    case_root: Path | None = None,
    bda: Path | None = None,
    manifest: Path | None = None,
    asset_bundle: Path | None = None,
) -> dict[str, object]:
    cases = []
    for name, expected in CASES.items():
        value = logs[name]
        if isinstance(value, Path):
            parsed = read_log(value)
        else:
            data = ("\n".join(value) + "\n").encode("utf-8")
            parsed = {
                "path": f"<{name}>",
                "size": LOG_SIZE,
                "sha256": _sha256(data),
                "lines": value,
                "values": _number_values(value),
            }
        cases.append(audit_case(
            name,
            parsed,
            expected,
            case_root / name if case_root is not None else None,
        ))
    issues = [
        f"{case['case']}: {issue}"
        for case in cases for issue in case["issues"]
    ]
    if source is not None and source["status"] != "pass":
        issues.extend(f"source: {issue}" for issue in source["issues"])
    artifacts = {}
    for name, path in (
        ("bda", bda), ("manifest", manifest), ("asset_bundle", asset_bundle)
    ):
        if path is not None:
            artifacts[name] = _file_meta(path)
    return {
        "schema": "pal3-m06-transition-matrix-v1",
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "procedure_coverage": list(range(107, 119)),
        "cases": cases,
        "licensed_source": source,
        "artifacts": artifacts,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--logs-root", type=Path)
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--lzo", type=Path, required=True)
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument("--write-configs", type=Path)
    parser.add_argument("--bda", type=Path)
    parser.add_argument("--manifest", type=Path)
    parser.add_argument("--asset-bundle", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()

    source = _source_inventory(
        args.install.resolve(), args.lzo.resolve(), args.assets.resolve()
    )
    if args.write_configs:
        write_configs(source["configs"], args.write_configs.resolve())
    if args.logs_root is None:
        print(f"M06 transition source audit: {source['status']}")
        return 0 if source["status"] == "pass" else 1

    logs_root = args.logs_root.resolve()
    logs = {
        name: logs_root / name / "PAL3PERF.LOG" for name in CASES
    }
    report = build_report(
        logs,
        source=source,
        case_root=logs_root,
        bda=args.bda.resolve() if args.bda else None,
        manifest=args.manifest.resolve() if args.manifest else None,
        asset_bundle=args.asset_bundle.resolve() if args.asset_bundle else None,
    )
    encoded = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(encoded, encoding="utf-8")
    print(f"M06 transition matrix: {report['status']}")
    if args.output:
        print(f"Report: {args.output}")
    for issue in report["issues"]:
        print(f"- {issue}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
