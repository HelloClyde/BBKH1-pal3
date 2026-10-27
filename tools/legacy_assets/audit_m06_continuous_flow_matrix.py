#!/usr/bin/env python3
"""Audit P148's continuous, naturally triggered M06 device routes."""

from __future__ import annotations

import argparse
from collections import deque
import hashlib
import json
import re
from pathlib import Path

from pal3_formats import CpkArchive, LzoDecoder, read_nav, read_sce, read_scn
from pal3_sce import decode_sce


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
INPUT_FIELDS = (
    "INPUT_PRESSED_ACTIONS", "INPUT_RAW_KEYS", "INPUT_TOUCH_DOWN",
    "INPUT_RAW_X", "INPUT_RAW_Y", "INPUT_POINTER_X", "INPUT_POINTER_Y",
)
CASES: dict[str, dict[str, object]] = {
    "entry-loop-physical-cw": {
        "rotation": "CW",
        "triggers": [101, 102, 1602],
        "nodes": [1, 1, 11],
        "subscenes": ["1", "2", "1"],
        "triangles": [3404, 10502, 3404],
        "screenshots": [
            "101-note.png", "102-note.png", "1602-choice.png",
            "1602-options.png", "entry-loop-result.png", "firmware.png",
        ],
    },
    "secret-loop-touch-ccw": {
        "rotation": "CCW",
        "triggers": [103, 104],
        "nodes": [2, 1],
        "subscenes": ["1", "4", "1"],
        "triangles": [3404, 775, 3404],
        "screenshots": [
            "103-note.png", "104-note.png", "secret-loop-result.png",
            "firmware.png",
        ],
    },
}
EXPECTED_PROCEDURES = {
    101: ("从码头到迷宫1", [
        "ScriptRunMode", "LoadScene", "RoleSetFace", "RoleSetPos",
        "CameraDefault", "Note", "ScriptRunMode",
    ]),
    102: ("从迷宫1到码头", [
        "ScriptRunMode", "LoadScene", "RoleSetFace", "RoleSetPos",
        "CameraDefault", "Note", "ScriptRunMode",
    ]),
    103: ("从码头到密道", [
        "ScriptRunMode", "LoadScene", "RoleSetFace", "RoleSetPos",
        "CameraDefault", "Note", "ScriptRunMode",
    ]),
    104: ("从密道到码头", [
        "FOP", "GEQ", "TestGoto", "ScriptRunMode", "LoadScene",
        "CameraDefault", "RoleSetFace", "RoleSetPos", "Note",
        "ScriptRunMode", "Goto", "RoleInput", "RoleCtrl", "ScriptRunMode",
        "DlgFace", "Dlg", "RolePathTo", "ScriptRunMode", "RoleInput",
    ]),
    1602: ("离开蓬莱码头", [
        "FOP", "EQ", "TestGoto", "Dlg", "DlgSel", "GetDlgSel", "FOP",
        "EQ", "TestGoto", "RoleInput", "CameraDefault", "RolePathTo",
        "Idle", "RoleActive", "CameraFree", "CameraSet", "PlaySound",
        "ObjectMove", "Idle", "FadeOut", "CameraDefault", "FOP", "EQ",
        "TestGoto", "LoadScene", "Music", "Call", "Goto", "CameraDefault",
        "Goto", "RoleInput", "RolePathTo", "RoleInput",
    ]),
}
NODE_BINDINGS = {
    "1": {1: 101, 2: 103, 11: 1602},
    "2": {1: 102},
    "4": {1: 104},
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
        for index, line in enumerate(lines) if line == marker
    ]


def _input_records(lines: list[str]) -> list[dict[str, int]]:
    records: list[dict[str, int]] = []
    current: dict[str, int] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match is None or match.group(1) not in INPUT_FIELDS:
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
        if match:
            values.setdefault(match.group(1), []).append(int(match.group(2)))
    return {
        "path": str(path), "size": len(data), "sha256": _sha256(data),
        "lines": lines, "values": values, "inputs": _input_records(lines),
    }


def _shortest_distance(layer: object, start: tuple[int, int], node: object) -> int | None:
    targets = {
        (x, z)
        for z in range(node.nav_trigger_min[1], node.nav_trigger_max[1] + 1)
        for x in range(node.nav_trigger_min[0], node.nav_trigger_max[0] + 1)
        if 0 <= x < layer.width and 0 <= z < layer.height
        and layer.cells[z * layer.width + x].distance_to_border != 0
    }
    queue = deque([(start[0], start[1], 0)])
    seen = {start}
    while queue:
        x, z, distance = queue.popleft()
        if (x, z) in targets:
            return distance
        for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nxt = (x + dx, z + dz)
            if nxt in seen or not (0 <= nxt[0] < layer.width and 0 <= nxt[1] < layer.height):
                continue
            if layer.cells[nxt[1] * layer.width + nxt[0]].distance_to_border == 0:
                continue
            seen.add(nxt)
            queue.append((nxt[0], nxt[1], distance + 1))
    return None


def source_audit(install: Path, lzo_path: Path) -> dict[str, object]:
    archive_path = install / "scene" / "M06.cpk"
    archive_bytes = archive_path.read_bytes()
    archive = CpkArchive(archive_path, LzoDecoder(lzo_path))
    sce_data = archive.read("m06.sce")
    program = decode_sce(read_sce(sce_data))
    procedures = {item.source.proc_id: item for item in program.procedures}
    issues: list[str] = []
    procedure_rows: list[dict[str, object]] = []
    for proc_id, (expected_name, expected_opcodes) in EXPECTED_PROCEDURES.items():
        procedure = procedures.get(proc_id)
        actual_name = procedure.source.name if procedure else ""
        opcodes = [item.name for item in procedure.instructions] if procedure else []
        row_issues: list[str] = []
        if actual_name != expected_name:
            row_issues.append("retail procedure name changed")
        if opcodes != expected_opcodes:
            row_issues.append("retail opcode sequence changed")
        if proc_id == 1602 and procedure is not None:
            choices = [item for item in procedure.instructions if item.name == "DlgSel"]
            if len(choices) != 1 or "2.再等一会儿。" not in repr(choices[0].operands):
                row_issues.append("retail wait choice changed")
        issues.extend(f"procedure {proc_id}: {item}" for item in row_issues)
        procedure_rows.append({
            "procedure": proc_id, "name": actual_name, "opcodes": opcodes,
            "status": "pass" if not row_issues else "fail", "issues": row_issues,
        })

    scn_data = {sub: archive.read(f"{sub}.scn") for sub in ("1", "2", "4")}
    nav_data = {sub: archive.read(f"{sub}/{sub}.nav") for sub in ("1", "2", "4")}
    scns = {sub: read_scn(data) for sub, data in scn_data.items()}
    navs = {sub: read_nav(data) for sub, data in nav_data.items()}
    node_rows: list[dict[str, object]] = []
    for subscene, bindings in NODE_BINDINGS.items():
        for node_id, procedure_id in bindings.items():
            matches = [node for node in scns[subscene].nodes if node.index == node_id]
            node = matches[0] if matches else None
            row_issues: list[str] = []
            if node is None:
                row_issues.append("retail SCN node absent")
            elif (
                node.sce_proc_id != procedure_id or node.node_type != 0
                or node.trigger_type != 1 or node.times != 0xFF
                or node.init_active != 1 or node.nav_layer != 0
            ):
                row_issues.append("retail SCN node metadata changed")
            issues.extend(f"M06/{subscene} node {node_id}: {item}" for item in row_issues)
            node_rows.append({
                "subscene": subscene, "node": node_id, "procedure": procedure_id,
                "status": "pass" if not row_issues else "fail", "issues": row_issues,
            })

    route_specs = [
        ("entry-101-to-102", "2", (184, 211), 1, 3),
        ("entry-102-to-1602", "1", (26, 19), 11, 93),
        ("secret-103-to-104", "4", (231, 47), 1, 2),
    ]
    routes: list[dict[str, object]] = []
    for name, subscene, start, node_id, expected in route_specs:
        node = next(node for node in scns[subscene].nodes if node.index == node_id)
        distance = _shortest_distance(navs[subscene].layers[0], start, node)
        row_issues = [] if distance == expected else [
            f"shortest retail NAV distance was {distance}, expected {expected}"
        ]
        issues.extend(f"{name}: {item}" for item in row_issues)
        routes.append({
            "route": name, "subscene": subscene, "start": list(start),
            "target_node": node_id, "shortest_cell_distance": distance,
            "status": "pass" if not row_issues else "fail", "issues": row_issues,
        })
    return {
        "status": "pass" if not issues else "fail", "issues": issues,
        "archive": {"path": str(archive_path), "size": len(archive_bytes), "sha256": _sha256(archive_bytes)},
        "sce_sha256": _sha256(sce_data),
        "scn_sha256": {key: _sha256(value) for key, value in scn_data.items()},
        "nav_sha256": {key: _sha256(value) for key, value in nav_data.items()},
        "procedures": procedure_rows, "nodes": node_rows, "routes": routes,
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
    triggers = list(expected["triggers"])
    nodes = list(expected["nodes"])
    if not lines or lines[0] != "PAL3 FOR 9588 P3":
        issues.append("missing PAL3 log header")
    if any(line.startswith("SCE_ERROR") for line in lines):
        issues.append("SCE error was recorded")
    if values.get("FRAMEBUFFER_ROTATE_180", [])[-1:] != [1]:
        issues.append("framebuffer compensation was not active")
    if f"AUTOTEST_ROTATION={expected['rotation']}" not in lines:
        issues.append("rotation did not match the continuous case")
    for key in ("AUTOTEST_PROC", "AUTOTEST_FOLLOWUP_PROC", "AUTOTEST_AUTO_CONFIRM"):
        if values.get(key, [])[:1] != [0]:
            issues.append(f"{key} directly injected or auto-confirmed the route")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [21500] or values.get(
        "AUTOTEST_GLOBAL_FINAL_VALUE", []
    )[-1:] != [21500]:
        issues.append("story global was not preserved at 21500")
    if values.get("TRIGGER_PROC", []) != triggers:
        issues.append("natural trigger procedure sequence changed")
    if values.get("TRIGGER_INDEX", []) != nodes:
        issues.append("natural trigger node sequence changed")
    if values.get("TRIGGER_KIND", []) != [2] * len(triggers):
        issues.append("one or more routes did not use automatic NAV triggers")
    if values.get("TRIGGER_COUNT", []) != list(range(1, len(triggers) + 1)):
        issues.append("trigger counts were not continuous")
    starts = values.get("SCE_PROC_START", [])
    completes = values.get("SCE_PROC_COMPLETE", [])
    if [value for value in starts if value in triggers] != triggers:
        issues.append("target procedures did not start exactly once and in order")
    if [value for value in completes if value in triggers] != triggers:
        issues.append("target procedures did not complete exactly once and in order")
    if _text_values(lines, "SCE_LOAD_SUBSCENE") != list(expected["subscenes"]):
        issues.append("licensed subscene sequence changed")
    if values.get("SCE_SCENE_TRIANGLES", []) != list(expected["triangles"]):
        issues.append("licensed scene triangle sequence changed")
    if any(value.casefold() != "m06" for value in _text_values(lines, "SCE_LOAD_SCENE")):
        issues.append("continuous route unexpectedly loaded a non-M06 scene")

    if name == "entry-loop-physical-cw":
        if values.get("SCE_DIALOG_OPTIONS", []).count(2) != 1 or values.get(
            "SCE_DIALOG_SELECTION", []
        ) != [1]:
            issues.append("procedure 1602 did not select the retail wait branch")
        if not any(row["INPUT_RAW_KEYS"] == 32 and row["INPUT_PRESSED_ACTIONS"] == 16 for row in inputs):
            issues.append("physical confirmation input was not recorded")
        if not any(row["INPUT_RAW_KEYS"] in (1, 5) for row in inputs):
            issues.append("physical direction input was not recorded")
        if not any(row["INPUT_TOUCH_DOWN"] == 1 and row["INPUT_PRESSED_ACTIONS"] in (5, 6, 9, 10) for row in inputs):
            issues.append("touch D-pad route input was not recorded")
        if not any(
            row["INPUT_RAW_X"] == 96 and row["INPUT_RAW_Y"] == 159
            and row["INPUT_POINTER_X"] == 160 and row["INPUT_POINTER_Y"] == 96
            for row in inputs
        ):
            issues.append("CW second-row touch selection was not recorded")
    else:
        if not any(
            row["INPUT_RAW_X"] == 24 and row["INPUT_RAW_Y"] == 30
            and row["INPUT_POINTER_X"] == 30 and row["INPUT_POINTER_Y"] == 215
            and row["INPUT_PRESSED_ACTIONS"] == 6 for row in inputs
        ):
            issues.append("CCW touch D-pad route input was not recorded")
        if sum(
            row["INPUT_RAW_X"] == 39 and row["INPUT_RAW_Y"] == 287
            and row["INPUT_PRESSED_ACTIONS"] == 16 for row in inputs
        ) < 2:
            issues.append("both CCW touch note confirmations were not recorded")

    if "MENU=EXIT" not in lines or values.get("MENU_EXIT_INPUT_RELEASED", [])[-1:] != [1]:
        issues.append("application did not exit cleanly through the production menu")
    for key in ("AUDIO_WRITE_ERRORS", "SHUTDOWN_MEM_CURRENT", "MEM_FAILED_ALLOCS", "MEM_INVALID_FREES"):
        if values.get(key, [])[-1:] != [0]:
            issues.append(f"{key} was not finalized at zero")
    if values.get("FINAL_SCE_STATE", [])[-1:] != [0]:
        issues.append("final SCE state was not idle")
    if values.get("FINAL_TRIGGER_COUNT", [])[-1:] != [len(triggers)]:
        issues.append("final trigger count did not match the continuous route")

    screenshots: list[dict[str, object]] = []
    if evidence_root is not None:
        for filename in expected["screenshots"]:
            path = evidence_root / filename
            if not path.is_file():
                issues.append(f"missing screenshot {filename}")
            else:
                screenshots.append(_file_meta(path))
    return {
        "case": name, "status": "pass" if not issues else "fail",
        "issues": issues,
        "log": {key: parsed[key] for key in ("path", "size", "sha256")},
        "screenshots": screenshots,
        "trigger_sequence": triggers, "node_sequence": nodes,
        "input_record_count": len(inputs),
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
        "schema": "pal3-m06-continuous-flow-matrix-v1",
        "status": "pass" if source["status"] == "pass" and all(
            case["status"] == "pass" for case in cases
        ) else "fail",
        "source": source, "cases": cases, "bda": _file_meta(bda),
        "coverage": {
            "procedures": [101, 102, 103, 104, 1602],
            "rotations": ["CW", "CCW"],
            "inputs": ["physical", "touch"],
            "continuous_routes": 2,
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
    logs = {
        name: args.evidence_root / name / "PAL3PERF.LOG" for name in CASES
    }
    report = build_report(
        source_audit(args.install, args.lzo), logs, args.bda,
        args.evidence_root,
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"M06 continuous flow matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
