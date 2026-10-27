#!/usr/bin/env python3
"""Audit natural guide-bee item use in the three retail M06 mazes."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
from pathlib import Path

from pal3_formats import CpkArchive, LzoDecoder, read_nav, read_sce
from pal3_sce import decode_sce


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
STORY_VALUE = 21500
ITEM_ID = 6401

CASES: dict[str, dict[str, object]] = {
    "m06_2": {
        "subscene": "2",
        "procedure": 2103,
        "target": (0, 149, 7),
        "rotation": "CW",
        "triangles": 10502,
        "npcs": 18,
        "initializer": 1503,
        "raw_touch": (20, 19),
        "pointer": (300, 20),
        "raw_up": 8,
        "raw_down": 4,
    },
    "m06_3": {
        "subscene": "3",
        "procedure": 2104,
        "target": (0, 195, 151),
        "rotation": "CCW",
        "triangles": 3715,
        "npcs": 18,
        "initializer": 1501,
        "raw_touch": (220, 300),
        "pointer": (300, 19),
        "raw_up": 4,
        "raw_down": 8,
    },
    "m06_4": {
        "subscene": "4",
        "procedure": 2105,
        "target": (0, 233, 49),
        "rotation": "CW",
        "triangles": 775,
        "npcs": 0,
        "initializer": 0,
        "raw_touch": (20, 19),
        "pointer": (300, 20),
        "raw_up": 8,
        "raw_down": 4,
    },
}

RETAIL_GUIDES = {
    "1": (2102, (0, 27, 14)),
    "2": (2103, (0, 149, 7)),
    "3": (2104, (0, 195, 151)),
    "4": (2105, (0, 233, 49)),
}


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _file_meta(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    return {
        "path": str(path),
        "size": len(data),
        "sha256": _sha256(data),
    }


def read_log(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    text = data.replace(b"\0", b"").replace(b"\xff", b"").decode(
        "utf-8", errors="strict"
    )
    lines = [line.strip() for line in text.splitlines() if line.strip()]
    values: dict[str, list[int]] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match:
            values.setdefault(match.group(1), []).append(
                int(match.group(2))
            )
    return {
        "path": str(path),
        "size": len(data),
        "sha256": _sha256(data),
        "lines": lines,
        "values": values,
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


def audit_case(
    parsed: dict[str, object],
    *,
    name: str,
    expected: dict[str, object],
    screenshots: tuple[Path, Path] | None = None,
) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    issues: list[str] = []
    subscene = str(expected["subscene"])
    procedure = int(expected["procedure"])
    layer, tile_x, tile_z = expected["target"]
    rotation = str(expected["rotation"])
    raw_x, raw_y = expected["raw_touch"]
    pointer_x, pointer_y = expected["pointer"]
    raw_up = int(expected["raw_up"])
    raw_down = int(expected["raw_down"])

    if parsed["size"] != 65536:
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
    if values.get("AUTOTEST_GLOBAL_ID_ABS", [])[:1] != [32768]:
        issues.append("AUTOTEST did not select the story global")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [STORY_VALUE]:
        issues.append(f"initial story global was not {STORY_VALUE}")
    if values.get("AUTOTEST_GLOBAL_RESULT", [])[:1] != [0]:
        issues.append("story-global injection failed")
    if values.get("AUTOTEST_GLOBAL_FINAL_VALUE", [])[-1:] != [STORY_VALUE]:
        issues.append("guide-bee use changed the story global")
    if values.get("AUTOTEST_ITEM_ID", [])[:1] != [ITEM_ID]:
        issues.append("AUTOTEST did not inject the retail guide bee")
    if values.get("AUTOTEST_ITEM_COUNT", [])[:1] != [1]:
        issues.append("AUTOTEST did not inject exactly one guide bee")
    if values.get("AUTOTEST_ITEM_RESULT", [])[:1] != [0]:
        issues.append("guide-bee inventory injection failed")
    if values.get("AUTOTEST_PROC", [])[:1] != [0]:
        issues.append("test called a procedure directly instead of using the menu")
    if values.get("AUTOTEST_AUTO_CONFIRM", [])[:1] != [0]:
        issues.append("test used automatic confirmation")
    if values.get("AUTOTEST_FOLLOWUP_PROC", [])[:1] != [0]:
        issues.append("test used a direct follow-up procedure")
    if _text_values(lines, "AUTOTEST_SCENE")[:1] != ["M06"]:
        issues.append("AUTOTEST scene was not M06")
    if _text_values(lines, "AUTOTEST_SUBSCENE")[:1] != [subscene]:
        issues.append(f"AUTOTEST subscene was not {subscene}")
    if values.get("AUTOTEST_SCENE_FRAME_RESULT", [])[:1] != [0]:
        issues.append("scene-frame request failed")
    if values.get("AUTOTEST_SCENE_REQUEST_RESULT", [])[:1] != [0]:
        issues.append("scene request failed")
    if _text_values(lines, "SCE_LOAD_SCENE")[-1:] != ["M06"]:
        issues.append("last loaded scene was not M06")
    if _text_values(lines, "SCE_LOAD_SUBSCENE")[-1:] != [subscene]:
        issues.append(f"last loaded subscene was not {subscene}")
    if values.get("SCE_SCENE_TRIANGLES", [])[-1:] != [
        int(expected["triangles"])
    ]:
        issues.append("licensed scene triangle count was wrong")
    if values.get("SCE_SCENE_NPCS", [])[-1:] != [int(expected["npcs"])]:
        issues.append("licensed scene NPC count was wrong")
    if values.get("SCE_SCENE_SCRIPT_PROCEDURES", [])[-1:] != [40]:
        issues.append("M06 procedure count was not 40")
    if values.get("SCE_SCENE_SCRIPT_INSTRUCTIONS", [])[-1:] != [537]:
        issues.append("M06 instruction count was not 537")
    initializer = int(expected["initializer"])
    if initializer:
        if values.get("SCE_SCENE_INITIALIZER", [])[-1:] != [initializer]:
            issues.append(f"M06/{subscene} initializer was not {initializer}")
    elif values.get("SCE_SCENE_INITIALIZER", []):
        issues.append(f"M06/{subscene} unexpectedly selected an initializer")
    if values.get("SCE_SCENE_REINIT_RESULT", [])[-1:] != [0]:
        issues.append("scene initialization did not finish successfully")

    if not _ordered(lines, [
        "MENU=OPEN",
        "MENU=ITEMS",
        f"SCE_PROC_START={procedure}",
        f"MENU_ITEM_ID={ITEM_ID}",
        f"MENU_ITEM_PROC={procedure}",
        "MENU_ITEM_COUNT=0",
        "MENU_ITEM_USE_RESULT=0",
        "SCE_NAV_BEE=FLYING",
        f"SCE_PROC_COMPLETE={procedure}",
        "SCE_NAV_BEE=COMPLETE",
        "MENU=OPEN",
        "MENU=EXIT",
        "MENU_EXIT_INPUT_RELEASED=1",
    ]):
        issues.append("natural menu/use/effect/exit sequence was incomplete")
    if values.get("SCE_PROC_START", []).count(procedure) != 1:
        issues.append(f"procedure {procedure} did not start exactly once")
    if values.get("SCE_PROC_COMPLETE", []).count(procedure) != 1:
        issues.append(f"procedure {procedure} did not complete exactly once")
    if values.get("MENU_ITEM_ID", []) != [ITEM_ID]:
        issues.append("menu did not consume exactly the retail guide bee")
    if values.get("MENU_ITEM_PROC", []) != [procedure]:
        issues.append("menu did not resolve the current scene guide procedure")
    if values.get("MENU_ITEM_COUNT", []) != [0]:
        issues.append("guide bee was not consumed exactly once")
    if values.get("MENU_ITEM_USE_RESULT", []) != [0]:
        issues.append("guide-bee menu use did not succeed")
    if lines.count("SCE_NAV_BEE=FLYING") != 1:
        issues.append("guide-bee flight did not start exactly once")
    if lines.count("SCE_NAV_BEE=COMPLETE") != 1:
        issues.append("guide-bee flight did not complete exactly once")
    if values.get("SCE_NAV_BEE_LAYER", []) != [int(layer)]:
        issues.append("guide-bee NAV layer was wrong")
    if values.get("SCE_NAV_BEE_TILE_X", []) != [int(tile_x)]:
        issues.append("guide-bee target X tile was wrong")
    if values.get("SCE_NAV_BEE_TILE_Z", []) != [int(tile_z)]:
        issues.append("guide-bee target Z tile was wrong")
    if values.get("SCE_NAV_BEE_DURATION_TICKS", []) != [180]:
        issues.append("guide-bee animation did not use 180 logical ticks")

    raw_x_values = values.get("INPUT_RAW_X", [])
    raw_y_values = values.get("INPUT_RAW_Y", [])
    pointer_x_values = values.get("INPUT_POINTER_X", [])
    pointer_y_values = values.get("INPUT_POINTER_Y", [])
    if not raw_x_values or set(raw_x_values) != {int(raw_x)}:
        issues.append("production-menu raw touch X mapping was wrong")
    if not raw_y_values or set(raw_y_values) != {int(raw_y)}:
        issues.append("production-menu raw touch Y mapping was wrong")
    if not pointer_x_values or set(pointer_x_values) != {int(pointer_x)}:
        issues.append("production-menu logical touch X mapping was wrong")
    if not pointer_y_values or set(pointer_y_values) != {int(pointer_y)}:
        issues.append("production-menu logical touch Y mapping was wrong")
    raw_keys = values.get("INPUT_RAW_KEYS", [])
    if raw_keys.count(raw_up) < 4:
        issues.append("four rotation-correct physical UP presses were absent")
    if raw_keys.count(raw_down) < 1:
        issues.append("rotation-correct physical DOWN press was absent")
    if raw_keys.count(32) < 3:
        issues.append("three physical confirmation presses were absent")

    if values.get("FINAL_SCE_STATE", [])[-1:] != [0]:
        issues.append("final SCE state was not idle")
    if values.get("FINAL_SCE_PROC", [])[-1:] != [procedure]:
        issues.append("final procedure was not the guide-bee procedure")
    if values.get("FINAL_SCE_OPCODE", [])[-1:] != [154]:
        issues.append("final opcode was not NavigationBeeFlyTo")
    if f"FINAL_ROTATION={rotation}" not in lines:
        issues.append(f"final rotation was not {rotation}")
    if values.get("AUDIO_WRITE_ERRORS", [])[-1:] != [0]:
        issues.append("audio write errors were recorded or not finalized")
    if values.get("SHUTDOWN_MEM_CURRENT", [])[-1:] != [0]:
        issues.append("shutdown memory did not return to zero")
    if values.get("MEM_FAILED_ALLOCS", [])[-1:] != [0]:
        issues.append("memory allocation failures were recorded")
    if values.get("MEM_INVALID_FREES", [])[-1:] != [0]:
        issues.append("invalid frees were recorded")

    result: dict[str, object] = {
        "case": name,
        "scene": f"M06/{subscene}",
        "procedure": procedure,
        "target": {"layer": layer, "tile_x": tile_x, "tile_z": tile_z},
        "rotation": rotation,
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "log": {
            "path": parsed["path"],
            "size": parsed["size"],
            "sha256": parsed["sha256"],
        },
    }
    if screenshots is not None:
        result["screenshots"] = {
            "items": _file_meta(screenshots[0]),
            "bee_flight": _file_meta(screenshots[1]),
        }
    return result


def audit_retail_source(install: Path, lzo: Path) -> dict[str, object]:
    archive_path = install / "scene" / "M06.cpk"
    archive = CpkArchive(archive_path, LzoDecoder(lzo))
    sce_data = archive.read("m06.sce")
    program = decode_sce(read_sce(sce_data))
    procedures = {
        procedure.source.proc_id: procedure
        for procedure in program.procedures
    }
    issues: list[str] = []
    entries: list[dict[str, object]] = []
    for subscene, (procedure_id, target) in RETAIL_GUIDES.items():
        procedure = procedures.get(procedure_id)
        expected_name = f"_YLF_m06_{subscene}"
        nav_data = archive.read(f"{subscene}/{subscene}.nav")
        nav = read_nav(nav_data)
        layer_index, tile_x, tile_z = target
        entry_issues: list[str] = []
        instruction = None
        if procedure is None:
            entry_issues.append(f"missing procedure {procedure_id}")
        else:
            if procedure.source.name.casefold() != expected_name.casefold():
                entry_issues.append("procedure name did not match the scene key")
            if len(procedure.instructions) != 1:
                entry_issues.append("procedure was not a single instruction")
            else:
                instruction = procedure.instructions[0]
                if instruction.opcode != 154:
                    entry_issues.append("procedure opcode was not 154")
                if instruction.operands != target:
                    entry_issues.append("procedure target operands were wrong")
        world: dict[str, object] = {}
        if not 0 <= layer_index < len(nav.layers):
            entry_issues.append("target NAV layer was out of range")
        else:
            layer = nav.layers[layer_index]
            if not (0 <= tile_x < layer.width and 0 <= tile_z < layer.height):
                entry_issues.append("target NAV tile was out of range")
            else:
                cell = layer.cells[tile_z * layer.width + tile_x]
                step_x = (
                    layer.max_coord[0] - layer.min_coord[0]
                ) / (layer.width + 1)
                step_z = (
                    layer.max_coord[2] - layer.min_coord[2]
                ) / (layer.height + 1)
                world = {
                    "x": layer.min_coord[0] + (tile_x + 0.5) * step_x,
                    "y": cell.height,
                    "z": layer.min_coord[2] + (tile_z + 0.5) * step_z,
                    "distance_to_border": cell.distance_to_border,
                }
                if cell.distance_to_border == 0:
                    entry_issues.append("target NAV tile was not walkable")
        issues.extend(
            f"M06/{subscene}: {issue}" for issue in entry_issues
        )
        entries.append({
            "subscene": subscene,
            "procedure": procedure_id,
            "name": procedure.source.name if procedure else "",
            "opcode": instruction.opcode if instruction else None,
            "operands": list(instruction.operands) if instruction else [],
            "target_world": world,
            "nav_sha256": _sha256(nav_data),
            "status": "pass" if not entry_issues else "fail",
            "issues": entry_issues,
        })
    return {
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "archive": _file_meta(archive_path),
        "sce_sha256": _sha256(sce_data),
        "entries": entries,
    }


def build_report(
    logs: dict[str, Path],
    *,
    bda: Path | None = None,
    manifest: Path | None = None,
    asset_bundle: Path | None = None,
    screenshots: dict[str, tuple[Path, Path]] | None = None,
    install: Path | None = None,
    lzo: Path | None = None,
) -> dict[str, object]:
    cases = [
        audit_case(
            read_log(logs[name]),
            name=name,
            expected=expected,
            screenshots=screenshots.get(name) if screenshots else None,
        )
        for name, expected in CASES.items()
    ]
    report: dict[str, object] = {
        "schema": "pal3-m06-navigation-bee-matrix-v1",
        "status": "pass" if all(
            case["status"] == "pass" for case in cases
        ) else "fail",
        "item": {"id": ITEM_ID, "name": "引路蜂", "count": 1},
        "story_value": STORY_VALUE,
        "cases": cases,
    }
    if install is not None and lzo is not None:
        source = audit_retail_source(install, lzo)
        report["retail_source"] = source
        if source["status"] != "pass":
            report["status"] = "fail"
    artifacts = {}
    for name, path in (
        ("bda", bda),
        ("manifest", manifest),
        ("asset_bundle", asset_bundle),
    ):
        if path is not None:
            artifacts[name] = _file_meta(path)
    if artifacts:
        report["artifacts"] = artifacts
    return report


def main() -> int:
    parser = argparse.ArgumentParser()
    for name in CASES:
        option = name.replace("_", "-")
        parser.add_argument(f"--{option}-log", type=Path, required=True)
        parser.add_argument(f"--{option}-items", type=Path)
        parser.add_argument(f"--{option}-bee", type=Path)
    parser.add_argument("--bda", type=Path)
    parser.add_argument("--manifest", type=Path)
    parser.add_argument("--asset-bundle", type=Path)
    parser.add_argument("--install", type=Path)
    parser.add_argument("--lzo", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if (args.install is None) != (args.lzo is None):
        parser.error("--install and --lzo must be provided together")
    logs = {
        name: getattr(args, name + "_log")
        for name in CASES
    }
    screenshots: dict[str, tuple[Path, Path]] = {}
    for name in CASES:
        items = getattr(args, name + "_items")
        bee = getattr(args, name + "_bee")
        if (items is None) != (bee is None):
            parser.error(f"{name} requires both items and bee screenshots")
        if items is not None and bee is not None:
            screenshots[name] = (items, bee)
    report = build_report(
        logs,
        bda=args.bda,
        manifest=args.manifest,
        asset_bundle=args.asset_bundle,
        screenshots=screenshots or None,
        install=args.install,
        lzo=args.lzo,
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"M06 navigation-bee matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
