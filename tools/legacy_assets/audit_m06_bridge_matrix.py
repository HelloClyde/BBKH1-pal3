#!/usr/bin/env python3
"""Audit the real M06/3 switch 9 -> procedure 501 -> bridge 10 chain."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
from pathlib import Path


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
INPUT_FIELDS = (
    "INPUT_PRESSED_ACTIONS",
    "INPUT_RAW_KEYS",
    "INPUT_TOUCH_DOWN",
    "INPUT_RAW_X",
    "INPUT_RAW_Y",
    "INPUT_POINTER_X",
    "INPUT_POINTER_Y",
)
EXPECTED_VALUES = {
    "SCE_SWITCH_OBJECT": 9,
    "SCE_SWITCH_STATE": 1,
    "SCE_SWITCH_REMAINING": 0,
    "SCE_SWITCH_ANIMATION_TICKS": 160,
    "TRIGGER_KIND": 2,
    "TRIGGER_INDEX": 9,
    "TRIGGER_PROC": 501,
    "SCE_START_RESULT": 0,
    "SCE_PROC_START": 501,
    "SCE_OBJECT_ACTIVE": 10,
    "SCE_OBJECT_ACTIVE_STATE": 1,
    "SCE_OBJECT_TRIGGER": 10,
    "SCE_OBJECT_TRIGGER_STATE": 1,
    "SCE_OBJECT_TRIGGER_MOVE_TICKS": 75,
    "SCE_PROC_COMPLETE": 501,
    "SCE_OBJECT_MOVE_COMPLETE": 10,
    "SCE_OBJECT_MOVE_TRIGGERED": 1,
    "SCE_OBJECT_MOVE_OFFSET_Y_Q16": 37 * 65536,
}
EXPECTED_PERSISTENCE = {
    "MENU_SAVE_RESULT": 0,
    "SAVE_SWITCHES": 2,
    "SCE_OBJECT_RESTORE": 10,
    "SCE_OBJECT_RESTORE_ACTIVE": 1,
    "SCE_OBJECT_RESTORE_STATE": 1,
    "SCE_OBJECT_RESTORE_OFFSET_Y_Q16": 37 * 65536,
    "LOAD_SWITCHES": 2,
    "MENU_LOAD_RESULT": 0,
    "LOAD_SCENE_INIT_RESULT": 0,
}


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _records(lines: list[str]) -> list[dict[str, int]]:
    records: list[dict[str, int]] = []
    current: dict[str, int] = {}
    field_set = set(INPUT_FIELDS)
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if not match or match.group(1) not in field_set:
            continue
        key, text = match.groups()
        if key == INPUT_FIELDS[0] and current:
            records.append(current)
            current = {}
        current[key] = int(text)
        if all(field in current for field in INPUT_FIELDS):
            records.append(current)
            current = {}
    if current:
        records.append(current)
    return records


def read_log(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    text = data.replace(b"\0", b"").replace(b"\xff", b"").decode(
        "ascii", errors="ignore"
    )
    lines = [line.strip() for line in text.splitlines() if line.strip()]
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
        "inputs": _records(lines),
    }


def audit_mode(mode: str, parsed: dict[str, object]) -> dict[str, object]:
    issues: list[str] = []
    lines = parsed["lines"]
    values = parsed["values"]
    inputs = parsed["inputs"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    assert isinstance(inputs, list)
    expected_rotation = "CW" if mode == "physical-cw" else "CCW"

    if "PAL3 FOR 9588 P3" not in lines:
        issues.append("missing PAL3 log header")
    if any(line.startswith("SCE_ERROR") for line in lines):
        issues.append("SCE error was recorded")
    if values.get("FRAMEBUFFER_ROTATE_180", [])[-1:] != [1]:
        issues.append("framebuffer 180-degree compensation was not active")
    if values.get("AUTOTEST_PLAYER_RESULT", [])[-1:] != [0]:
        issues.append("autotest player placement did not succeed")
    if f"AUTOTEST_ROTATION={expected_rotation}" not in lines:
        issues.append(f"AUTOTEST rotation was not {expected_rotation}")
    for field, expected in EXPECTED_VALUES.items():
        if values.get(field, [])[-1:] != [expected]:
            issues.append(f"{field} did not end at {expected}")

    complete_inputs = [
        record
        for record in inputs
        if all(field in record for field in INPUT_FIELDS)
    ]
    if mode == "physical-cw":
        if not any(
            record["INPUT_PRESSED_ACTIONS"] & 16
            and record["INPUT_RAW_KEYS"] != 0
            and record["INPUT_TOUCH_DOWN"] == 0
            for record in complete_inputs
        ):
            issues.append("no physical confirm input was recorded")
    elif mode == "touch-ccw":
        if not any(
            record["INPUT_PRESSED_ACTIONS"] & 16
            and record["INPUT_RAW_KEYS"] == 0
            and record["INPUT_TOUCH_DOWN"] == 1
            and record["INPUT_POINTER_X"] >= 250
            and record["INPUT_POINTER_Y"] >= 150
            and record["INPUT_RAW_X"] <= 89
            and record["INPUT_RAW_Y"] >= 250
            for record in complete_inputs
        ):
            issues.append("no CCW raw-touch confirm mapping was recorded")
    else:
        raise ValueError(f"unknown mode: {mode}")

    return {
        "mode": mode,
        "rotation": expected_rotation,
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "log": {
            "path": parsed["path"],
            "size": parsed["size"],
            "sha256": parsed["sha256"],
        },
        "inputs": complete_inputs,
        "chain": {
            field.lower(): values.get(field, [])[-1]
            for field in EXPECTED_VALUES
            if values.get(field)
        },
    }


def audit_persistence(parsed: dict[str, object]) -> dict[str, object]:
    issues: list[str] = []
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    if "PAL3 FOR 9588 P3" not in lines:
        issues.append("missing PAL3 log header")
    if any(line.startswith("SCE_ERROR") for line in lines):
        issues.append("SCE error was recorded")
    for field, expected in EXPECTED_PERSISTENCE.items():
        if values.get(field, [])[-1:] != [expected]:
            issues.append(f"{field} did not end at {expected}")
    return {
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "log": {
            "path": parsed["path"],
            "size": parsed["size"],
            "sha256": parsed["sha256"],
        },
        "restored": {
            field.lower(): values.get(field, [])[-1]
            for field in EXPECTED_PERSISTENCE
            if values.get(field)
        },
    }


def build_report(
    physical_cw: Path,
    touch_ccw: Path,
    bda: Path | None = None,
    save_load: Path | None = None,
) -> dict[str, object]:
    modes = [
        audit_mode("physical-cw", read_log(physical_cw)),
        audit_mode("touch-ccw", read_log(touch_ccw)),
    ]
    persistence = audit_persistence(read_log(save_load)) if save_load else None
    report: dict[str, object] = {
        "schema": "pal3-m06-bridge-input-matrix-v1",
        "status": "pass" if (
            all(m["status"] == "pass" for m in modes)
            and (persistence is None or persistence["status"] == "pass")
        ) else "fail",
        "scene": "M06/3",
        "switch": 9,
        "procedure": 501,
        "bridge": 10,
        "modes": modes,
    }
    if persistence is not None:
        report["save_load"] = persistence
    if bda is not None:
        data = bda.read_bytes()
        report["bda"] = {
            "path": str(bda),
            "size": len(data),
            "sha256": _sha256(data),
        }
    return report


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--physical-cw", type=Path, required=True)
    parser.add_argument("--touch-ccw", type=Path, required=True)
    parser.add_argument("--save-load", type=Path, required=True)
    parser.add_argument("--bda", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = build_report(
        args.physical_cw,
        args.touch_ccw,
        args.bda,
        args.save_load,
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"M06 bridge input matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
