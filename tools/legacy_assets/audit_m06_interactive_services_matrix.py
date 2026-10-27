#!/usr/bin/env python3
"""Audit P149's natural M06 camp and merchant interaction routes."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
from pathlib import Path

from pal3_formats import CpkArchive, LzoDecoder, read_nav, read_sce, read_scn
from pal3_sce import decode_sce
from pal3_shop import parse_shop_definition


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
INPUT_FIELDS = (
    "INPUT_PRESSED_ACTIONS", "INPUT_RAW_KEYS", "INPUT_TOUCH_DOWN",
    "INPUT_RAW_X", "INPUT_RAW_Y", "INPUT_POINTER_X", "INPUT_POINTER_Y",
    "INPUT_PLAYER_X", "INPUT_PLAYER_Z_ABS", "INPUT_PLAYER_NAV_LAYER",
)
CASES: dict[str, dict[str, object]] = {
    "encamp-touch-ccw": {
        "rotation": "CCW", "procedure": 119, "kind": 2, "index": 8,
        "start": (487, -556), "target": (594.9663, -559.3572),
        "range": 100.0, "start_nav": (58, 57),
        "screenshots": (
            "scene-interaction.png", "service-approach.png",
            "encamp-spinning.png", "encamp-result.png",
            "scene-return.png", "firmware.png",
        ),
    },
    "shop-physical-cw": {
        "rotation": "CW", "procedure": 1404, "kind": 1, "index": 11,
        "start": (130, -139), "target": (-61.63, -136.05),
        "range": 180.0, "start_nav": (28, 92),
        "screenshots": (
            "scene-interaction.png", "service-approach.png",
            "shop-open.png", "shop-buy.png", "scene-return.png",
            "firmware.png",
        ),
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


def source_audit(install: Path, lzo_path: Path) -> dict[str, object]:
    decoder = LzoDecoder(lzo_path)
    scene_path = install / "scene" / "M06.cpk"
    base_path = install / "basedata" / "basedata.cpk"
    scene_archive = CpkArchive(scene_path, decoder)
    base_archive = CpkArchive(base_path, decoder)
    sce_data = scene_archive.read("m06.sce")
    scn_data = scene_archive.read("1.scn")
    nav_data = scene_archive.read("1/1.nav")
    program = decode_sce(read_sce(sce_data))
    procedures = {item.source.proc_id: item for item in program.procedures}
    scene = read_scn(scn_data)
    layer = read_nav(nav_data).layers[0]
    issues: list[str] = []

    expected_procedures = {
        119: ("宿营-东", [
            ("ScriptRunMode", (2,)), ("ENCAMP_Entry", (0,)),
            ("ScriptRunMode", (1,)),
        ]),
        1404: ("米源买卖", [
            ("Deal", (r"DealScript\anyShop\m06any1.txt",)),
        ]),
    }
    procedure_rows = []
    for proc_id, (name, expected) in expected_procedures.items():
        procedure = procedures.get(proc_id)
        actual = [] if procedure is None else [
            (item.name, tuple(item.operands)) for item in procedure.instructions
        ]
        row_issues = []
        if procedure is None or procedure.source.name != name:
            row_issues.append("retail procedure name changed")
        if actual != expected:
            row_issues.append("retail instruction sequence changed")
        issues.extend(f"procedure {proc_id}: {item}" for item in row_issues)
        procedure_rows.append({
            "procedure": proc_id, "name": "" if procedure is None else procedure.source.name,
            "instructions": actual, "status": "pass" if not row_issues else "fail",
            "issues": row_issues,
        })

    node = next((item for item in scene.nodes if item.index == 8), None)
    role = next((item for item in scene.roles if item.index == 11), None)
    if node is None or not (
        node.name.casefold() == "wz07.pol" and node.node_type == 16
        and node.trigger_type == 2 and node.sce_proc_id == 119
        and node.init_active == 1 and node.times == 0xFF
    ):
        issues.append("retail camp node 8 metadata changed")
    if role is None or not (
        role.name == "248" and role.sce_proc_id == 1404
        and role.nav_layer == 0 and abs(role.position_x + 61.63) < 0.01
        and abs(role.position_z + 136.05) < 0.01
    ):
        issues.append("retail merchant role 11 metadata changed")

    start_rows = []
    for name, expected in CASES.items():
        nav_x, nav_z = expected["start_nav"]
        cell = layer.cells[nav_z * layer.width + nav_x]
        world = _nav_world(layer, nav_x, nav_z)
        start = expected["start"]
        target = expected["target"]
        distance = math.hypot(start[0] - target[0], start[1] - target[1])
        row_issues = []
        if cell.distance_to_border == 0:
            row_issues.append("configured start NAV cell is blocked")
        if abs(world[0] - start[0]) > 1.0 or abs(world[1] - start[1]) > 1.0:
            row_issues.append("configured start no longer matches retail NAV")
        if distance <= float(expected["range"]):
            row_issues.append("configured start is already inside interaction range")
        issues.extend(f"{name}: {item}" for item in row_issues)
        start_rows.append({
            "case": name, "nav": [nav_x, nav_z], "world": list(world),
            "distance_to_service": distance,
            "distance_to_border": cell.distance_to_border,
            "status": "pass" if not row_issues else "fail", "issues": row_issues,
        })

    shop_path = r"DealScript\anyShop\m06any1.txt"
    shop_data = base_archive.read(shop_path)
    shop = parse_shop_definition(shop_data, shop_path)
    if not (
        shop.merchant_id == 1406 and shop.merchant_name == "米源"
        and shop.item_ids == (6114, 6115, 6116, 6117, 6118, 6401,
                              8103, 8104, 8105, 8106)
    ):
        issues.append("retail M06 merchant definition changed")
    return {
        "status": "pass" if not issues else "fail", "issues": issues,
        "scene_archive": _file_meta(scene_path), "base_archive": _file_meta(base_path),
        "sce_sha256": _sha256(sce_data), "scn_sha256": _sha256(scn_data),
        "nav_sha256": _sha256(nav_data), "shop_sha256": _sha256(shop_data),
        "procedures": procedure_rows,
        "camp_node": None if node is None else {
            "index": node.index, "name": node.name, "position": list(node.position),
            "type": node.node_type, "trigger_type": node.trigger_type,
            "procedure": node.sce_proc_id,
        },
        "merchant_role": None if role is None else {
            "index": role.index, "model": role.name,
            "position": [role.position_x, role.position_z],
            "procedure": role.sce_proc_id,
        },
        "starts": start_rows,
        "shop": {
            "path": shop.source_path, "merchant_id": shop.merchant_id,
            "merchant_name": shop.merchant_name, "items": list(shop.item_ids),
        },
    }


def audit_case(
    name: str, parsed: dict[str, object], evidence_root: Path | None = None
) -> dict[str, object]:
    expected = CASES[name]
    lines = parsed["lines"]
    values = parsed["values"]
    inputs = parsed["inputs"]
    assert isinstance(lines, list) and isinstance(values, dict) and isinstance(inputs, list)
    issues: list[str] = []
    procedure = int(expected["procedure"])
    target_x, target_z = expected["target"]
    start_x, start_z = expected["start"]
    start_distance = math.hypot(start_x - target_x, start_z - target_z)

    if not lines or lines[0] != "PAL3 FOR 9588 P3":
        issues.append("missing PAL3 log header")
    if any(line.startswith("SCE_ERROR") for line in lines):
        issues.append("SCE error was recorded")
    if f"AUTOTEST_ROTATION={expected['rotation']}" not in lines:
        issues.append("rotation changed")
    for key in ("AUTOTEST_PROC", "AUTOTEST_FOLLOWUP_PROC", "AUTOTEST_AUTO_CONFIRM"):
        if values.get(key, [])[:1] != [0]:
            issues.append(f"{key} directly injected or auto-confirmed the service")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [21500] or values.get(
        "AUTOTEST_GLOBAL_FINAL_VALUE", []
    )[-1:] != [21500]:
        issues.append("story global was not preserved at 21500")
    if _text_values(lines, "SCE_LOAD_SCENE") != ["M06"] or _text_values(
        lines, "SCE_LOAD_SUBSCENE"
    ) != ["1"] or values.get("SCE_SCENE_TRIANGLES", []) != [3404]:
        issues.append("licensed M06/1 scene identity changed")
    if start_distance <= float(expected["range"]):
        issues.append("declared start was not outside interaction range")
    actual_start = (
        _signed(values.get("AUTOTEST_PLAYER_X", [0])[-1]),
        _signed(values.get("AUTOTEST_PLAYER_Z", [0])[-1]),
    )
    if actual_start != (start_x, start_z):
        issues.append("device start position changed")
    if values.get("TRIGGER_COUNT", []) != [1] or values.get(
        "TRIGGER_KIND", []
    ) != [expected["kind"]] or values.get("TRIGGER_INDEX", []) != [
        expected["index"]
    ] or values.get("TRIGGER_PROC", []) != [procedure]:
        issues.append("natural service trigger identity changed")
    if values.get("SCE_PROC_START", []).count(procedure) != 1 or values.get(
        "SCE_PROC_COMPLETE", []
    ).count(procedure) != 1:
        issues.append("service procedure did not start and complete exactly once")

    trigger_line = next((i for i, line in enumerate(lines) if line == f"TRIGGER_PROC={procedure}"), -1)
    preceding = [row for row in inputs if row["line_index"] < trigger_line]
    trigger_input = preceding[-1] if preceding else None
    trigger_position = None
    if trigger_input is None:
        issues.append("service trigger has no preceding live input")
    else:
        px = _signed(trigger_input["INPUT_PLAYER_X"])
        pz = -_signed(trigger_input["INPUT_PLAYER_Z_ABS"])
        trigger_position = [px, pz]
        if math.hypot(px - target_x, pz - target_z) > float(expected["range"]):
            issues.append("service triggered outside retail interaction range")

    if name == "encamp-touch-ccw":
        if trigger_input is None or not (
            trigger_input["INPUT_PRESSED_ACTIONS"] == 16
            and trigger_input["INPUT_RAW_KEYS"] == 0
            and trigger_input["INPUT_TOUCH_DOWN"] == 1
            and trigger_input["INPUT_RAW_X"] == 39
            and trigger_input["INPUT_RAW_Y"] == 287
            and trigger_input["INPUT_POINTER_X"] == 287
            and trigger_input["INPUT_POINTER_Y"] == 200
        ):
            issues.append("camp was not naturally confirmed by the required CCW touch")
        if not any(
            row["INPUT_TOUCH_DOWN"] == 1 and row["INPUT_PRESSED_ACTIONS"] in (1, 2, 4, 8)
            for row in inputs
        ):
            issues.append("touch D-pad approach was not recorded")
        if values.get("SCE_ENCAMP_DIRECTION", []) != [0] or values.get(
            "SCE_ENCAMP_RESTORED", []
        ) != [1] or values.get("SCE_ENCAMP_MATCH_ROLE", []) != [0]:
            issues.append("camp recovery result changed")
        recovery = values.get("SCE_ENCAMP_RECOVERY_PERCENT", [])
        if len(recovery) != 1 or not 5 <= recovery[0] <= 100:
            issues.append("camp recovery percentage is invalid")
        for line in (
            "SCE_ENCAMP_INPUT=TOUCH_STOP", "SCE_ENCAMP_SPECIAL=FULL_ATTRIBUTES",
            "SCE_ENCAMP_INPUT=TOUCH_RETURN", "SCE_ENCAMP=COMPLETE",
        ):
            if line not in lines:
                issues.append(f"missing {line}")
    else:
        if trigger_input is None or not (
            trigger_input["INPUT_PRESSED_ACTIONS"] == 16
            and trigger_input["INPUT_RAW_KEYS"] == 32
            and trigger_input["INPUT_TOUCH_DOWN"] == 0
        ):
            issues.append("merchant was not naturally confirmed by the physical key")
        if not any(
            row["INPUT_TOUCH_DOWN"] == 0 and row["INPUT_RAW_KEYS"] in (1, 2, 4, 8)
            for row in inputs
        ):
            issues.append("physical D-pad approach was not recorded")
        items = values.get("SCE_SHOP_BUY_ITEM", [])
        prices = values.get("SCE_SHOP_BUY_PRICE", [])
        money = values.get("SCE_SHOP_MONEY", [])
        if items != [6114] or prices != [400] or money != [99600] or values.get(
            "AUTOTEST_MONEY", []
        ) != [100000]:
            issues.append("licensed shop transaction or money accounting changed")
        for line in (
            "SCE_SHOP_INPUT=PHYSICAL_TRANSACTION",
            "SCE_SHOP_INPUT=PHYSICAL_CLOSE", "SCE_SHOP=COMPLETE",
        ):
            if line not in lines:
                issues.append(f"missing {line}")

    if "STARTUP_INPUT_RELEASED=1" not in lines:
        issues.append("startup input release gate was not recorded")
    if "MENU=EXIT" not in lines or values.get("MENU_EXIT_INPUT_RELEASED", [])[-1:] != [1]:
        issues.append("application did not exit through the production menu")
    if values.get("FINAL_TRIGGER_COUNT", [])[-1:] != [1] or values.get(
        "FINAL_TRIGGER_PROC", []
    )[-1:] != [procedure] or values.get("FINAL_SCE_STATE", [])[-1:] != [0]:
        issues.append("final trigger or VM state changed")
    for key in ("AUDIO_WRITE_ERRORS", "SHUTDOWN_MEM_CURRENT", "MEM_FAILED_ALLOCS", "MEM_INVALID_FREES"):
        if values.get(key, [])[-1:] != [0]:
            issues.append(f"{key} was not finalized at zero")

    screenshots = []
    if evidence_root is not None:
        for filename in expected["screenshots"]:
            path = evidence_root / filename
            if not path.is_file():
                issues.append(f"missing screenshot {filename}")
            else:
                screenshots.append(_file_meta(path))
    return {
        "case": name, "status": "pass" if not issues else "fail",
        "issues": issues, "log": {key: parsed[key] for key in ("path", "size", "sha256")},
        "start_distance": start_distance, "trigger_position": trigger_position,
        "input_record_count": len(inputs), "screenshots": screenshots,
    }


def build_report(
    source: dict[str, object], logs: dict[str, Path], bda: Path,
    evidence_root: Path | None = None,
) -> dict[str, object]:
    cases = [
        audit_case(
            name, read_log(logs[name]),
            evidence_root / name if evidence_root is not None else None,
        ) for name in CASES
    ]
    return {
        "schema": "pal3-m06-interactive-services-matrix-v1",
        "status": "pass" if source["status"] == "pass" and all(
            case["status"] == "pass" for case in cases
        ) else "fail",
        "source": source, "cases": cases, "bda": _file_meta(bda),
        "coverage": {
            "procedures": [119, 1404], "rotations": ["CCW", "CW"],
            "approach_inputs": ["touch D-pad", "physical D-pad"],
            "natural_interactions": ["node 8", "role 11"],
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--lzo", type=Path, required=True)
    parser.add_argument("--evidence-root", type=Path, required=True)
    parser.add_argument("--bda", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    logs = {name: args.evidence_root / name / "PAL3PERF.LOG" for name in CASES}
    report = build_report(
        source_audit(args.install, args.lzo), logs, args.bda, args.evidence_root
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    print(f"M06 interactive services matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
