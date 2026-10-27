#!/usr/bin/env python3
"""Audit the M06/2 node 24 -> 25 input regression logs."""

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
    "INPUT_POINTER_X",
    "INPUT_POINTER_Y",
)
SWITCH_FIELDS = (
    "SCE_SWITCH_OBJECT",
    "SCE_SWITCH_STATE",
    "SCE_SWITCH_REMAINING",
    "SCE_SWITCH_ANIMATION_TICKS",
)
EXPECTED_SWITCHES = (
    {
        "object": 24,
        "state": 1,
        "remaining": 0,
        "animation_ticks": 160,
    },
    {
        "object": 25,
        "state": 1,
        "remaining": 0,
        "animation_ticks": 20,
    },
)


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _records(lines: list[str], fields: tuple[str, ...]) -> list[dict[str, int]]:
    records: list[dict[str, int]] = []
    current: dict[str, int] = {}
    first = fields[0]
    field_set = set(fields)
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if not match or match.group(1) not in field_set:
            continue
        key, value_text = match.groups()
        if key == first and current:
            records.append(current)
            current = {}
        current[key] = int(value_text)
        if all(field in current for field in fields):
            records.append(current)
            current = {}
    if current:
        records.append(current)
    return records


def read_log(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    text = data.replace(b"\x00", b"").replace(b"\xff", b"").decode(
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
        "header_ok": "PAL3 FOR 9588 P3" in lines,
        "values": values,
        "inputs": _records(lines, INPUT_FIELDS),
        "switches": _records(lines, SWITCH_FIELDS),
    }


def _input_view(record: dict[str, int]) -> dict[str, int]:
    return {
        "pressed_actions": record["INPUT_PRESSED_ACTIONS"],
        "raw_keys": record["INPUT_RAW_KEYS"],
        "touch_down": record["INPUT_TOUCH_DOWN"],
        "pointer_x": record["INPUT_POINTER_X"],
        "pointer_y": record["INPUT_POINTER_Y"],
    }


def _switch_view(record: dict[str, int]) -> dict[str, int]:
    return {
        "object": record["SCE_SWITCH_OBJECT"],
        "state": record["SCE_SWITCH_STATE"],
        "remaining": record["SCE_SWITCH_REMAINING"],
        "animation_ticks": record["SCE_SWITCH_ANIMATION_TICKS"],
    }


def audit_mode(mode: str, parsed: dict[str, object]) -> dict[str, object]:
    issues: list[str] = []
    values = parsed["values"]
    assert isinstance(values, dict)
    if not parsed["header_ok"]:
        issues.append("missing PAL3 log header")
    if values.get("FRAMEBUFFER_ROTATE_180", [])[-1:] != [1]:
        issues.append("framebuffer 180-degree compensation was not active")
    if values.get("AUTOTEST_PLAYER_RESULT", [])[-1:] != [0]:
        issues.append("autotest player placement did not succeed")

    input_records = [
        _input_view(record)
        for record in parsed["inputs"]
        if all(field in record for field in INPUT_FIELDS)
    ]
    switch_records = [
        _switch_view(record)
        for record in parsed["switches"]
        if all(field in record for field in SWITCH_FIELDS)
    ]
    if switch_records[-2:] != list(EXPECTED_SWITCHES):
        issues.append("M06/2 switch sequence is not 24->25 with expected state")

    physical = [
        record
        for record in input_records
        if record["raw_keys"] != 0 and record["touch_down"] == 0
    ]
    touch_confirm = [
        record
        for record in input_records
        if record["pressed_actions"] & 16
        and record["raw_keys"] == 0
        and record["touch_down"] == 1
        and record["pointer_x"] >= 250
        and record["pointer_y"] >= 150
    ]
    if mode == "physical":
        if not any(record["pressed_actions"] & 16 for record in physical):
            issues.append("no physical confirm input was recorded")
    elif mode == "touch":
        if not touch_confirm:
            issues.append("no pure-touch confirm input was recorded")
    elif mode == "mixed":
        physical_direction_index = next(
            (
                index
                for index, record in enumerate(input_records)
                if record in physical and record["pressed_actions"] & 15
            ),
            None,
        )
        touch_confirm_index = next(
            (
                index
                for index, record in enumerate(input_records)
                if record in touch_confirm
            ),
            None,
        )
        if physical_direction_index is None or touch_confirm_index is None:
            issues.append("mixed physical-direction/touch-confirm inputs are missing")
        elif physical_direction_index >= touch_confirm_index:
            issues.append("mixed inputs occurred in the wrong order")
    else:
        raise ValueError(f"unknown mode: {mode}")

    return {
        "mode": mode,
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "log": {
            "path": parsed["path"],
            "size": parsed["size"],
            "sha256": parsed["sha256"],
        },
        "inputs": input_records,
        "switches": switch_records[-2:],
    }


def build_report(paths: dict[str, Path], bda: Path | None = None) -> dict[str, object]:
    modes = [audit_mode(mode, read_log(path)) for mode, path in paths.items()]
    report: dict[str, object] = {
        "schema": "pal3-m06-switch-input-matrix-v1",
        "status": "pass" if all(item["status"] == "pass" for item in modes) else "fail",
        "scene": "M06/2",
        "switch_link": "24->25",
        "modes": modes,
    }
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
    parser.add_argument("--physical", type=Path, required=True)
    parser.add_argument("--touch", type=Path, required=True)
    parser.add_argument("--mixed", type=Path, required=True)
    parser.add_argument("--bda", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = build_report(
        {
            "physical": args.physical,
            "touch": args.touch,
            "mixed": args.mixed,
        },
        args.bda,
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"M06 switch input matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
