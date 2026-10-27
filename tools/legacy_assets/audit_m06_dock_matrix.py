#!/usr/bin/env python3
"""Audit M06 dock entry, skip, stay, and Q05 departure branches."""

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


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _input_records(lines: list[str]) -> list[dict[str, int]]:
    records: list[dict[str, int]] = []
    current: dict[str, int] = {}
    fields = set(INPUT_FIELDS)
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if not match or match.group(1) not in fields:
            continue
        key, raw_value = match.groups()
        if key == INPUT_FIELDS[0] and current:
            records.append(current)
            current = {}
        current[key] = int(raw_value)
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


def _has_line_pair(lines: list[str], first: str, second: str) -> bool:
    return any(
        lines[index] == first and lines[index + 1].casefold() == second.casefold()
        for index in range(len(lines) - 1)
    )


def _has_subsequence(values: list[int], expected: list[int]) -> bool:
    index = 0
    for value in values:
        if index < len(expected) and value == expected[index]:
            index += 1
    return index == len(expected)


def _common_issues(
    parsed: dict[str, object],
    rotation: str,
    initial_global: int,
    final_global: int,
) -> list[str]:
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    issues: list[str] = []
    if "PAL3 FOR 9588 P3" not in lines:
        issues.append("missing PAL3 log header")
    if any(line.startswith("SCE_ERROR") for line in lines):
        issues.append("SCE error was recorded")
    if values.get("FRAMEBUFFER_ROTATE_180", [])[-1:] != [1]:
        issues.append("framebuffer 180-degree compensation was not active")
    if f"AUTOTEST_ROTATION={rotation}" not in lines:
        issues.append(f"AUTOTEST rotation was not {rotation}")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [initial_global]:
        issues.append(f"initial story global was not {initial_global}")
    if values.get("AUTOTEST_GLOBAL_FINAL_VALUE", [])[-1:] != [final_global]:
        issues.append(f"final story global was not {final_global}")
    if values.get("FINAL_SCE_STATE", [])[-1:] != [0]:
        issues.append("final SCE state was not idle")
    if "MENU=EXIT" not in lines:
        issues.append("PAL3 did not close through the production menu")
    if values.get("AUDIO_WRITE_ERRORS", [])[-1:] != [0]:
        issues.append("audio write errors were recorded or not finalized")
    return issues


def audit_entry(parsed: dict[str, object]) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    issues = _common_issues(parsed, "CW", 21100, 21300)
    if 1601 not in values.get("SCE_PROC_START", []):
        issues.append("M06 procedure 1601 did not start")
    if 1601 not in values.get("SCE_PROC_COMPLETE", []):
        issues.append("M06 procedure 1601 did not complete")
    if "SCE_ROLE_PATH=COMPLETE" not in lines:
        issues.append("dock entry role path did not complete")
    if values.get("AUDIO_BLOCKS", [])[-1:] == [0]:
        issues.append("dock entry audio did not stream")
    return _result("entry", parsed, issues)


def audit_skip(parsed: dict[str, object]) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    issues = _common_issues(parsed, "CW", 21300, 21300)
    if 1602 not in values.get("SCE_PROC_START", []):
        issues.append("M06 procedure 1602 did not start")
    if 1602 not in values.get("SCE_PROC_COMPLETE", []):
        issues.append("M06 procedure 1602 did not complete")
    if values.get("SCE_DIALOG_OPTIONS"):
        issues.append("skip branch unexpectedly displayed a selection")
    if _has_line_pair(lines, "SCE_LOAD_SCENE=", "q05"):
        issues.append("skip branch unexpectedly loaded Q05")
    return _result("skip", parsed, issues)


def audit_wait(parsed: dict[str, object]) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    inputs = parsed["inputs"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    assert isinstance(inputs, list)
    issues = _common_issues(parsed, "CCW", 21500, 21500)
    if values.get("SCE_DIALOG_OPTIONS", [])[-1:] != [2]:
        issues.append("departure dialog did not expose two options")
    if values.get("SCE_DIALOG_SELECTION", [])[-1:] != [1]:
        issues.append("wait branch did not select option 1")
    if 1602 not in values.get("SCE_PROC_COMPLETE", []):
        issues.append("M06 procedure 1602 did not complete")
    if _has_line_pair(lines, "SCE_LOAD_SCENE=", "q05"):
        issues.append("wait branch unexpectedly loaded Q05")
    if "MENU_EXIT_INPUT_RELEASED=1" not in lines:
        issues.append("touch exit did not wait for the input release")
    complete_inputs = [
        record
        for record in inputs
        if all(field in record for field in INPUT_FIELDS)
    ]
    if not any(
        record["INPUT_PRESSED_ACTIONS"] == 0
        and record["INPUT_RAW_KEYS"] == 0
        and record["INPUT_TOUCH_DOWN"] == 1
        and 138 <= record["INPUT_RAW_X"] <= 148
        and 155 <= record["INPUT_RAW_Y"] <= 165
        and 155 <= record["INPUT_POINTER_X"] <= 165
        and 91 <= record["INPUT_POINTER_Y"] <= 101
        for record in complete_inputs
    ):
        issues.append("CCW raw-touch selection of the second row was not recorded")
    return _result("wait", parsed, issues, complete_inputs)


def audit_confirm(parsed: dict[str, object]) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    issues = _common_issues(parsed, "CW", 21500, 30200)
    starts = values.get("SCE_PROC_START", [])
    completes = values.get("SCE_PROC_COMPLETE", [])
    if not _has_subsequence(starts, [1602, 1605, 1004]):
        issues.append("M06 1602 -> Q05 1605 -> Q05 1004 did not start in order")
    if not _has_subsequence(completes, [1004, 1605, 1602]):
        issues.append("Q05 1004 -> Q05 1605 -> M06 1602 did not unwind in order")
    if not _has_line_pair(lines, "SCE_LOAD_SCENE=", "q05"):
        issues.append("confirm branch did not request Q05")
    if values.get("SCE_SCENE_TRIANGLES", [])[-1:] != [27426]:
        issues.append("confirm branch did not load the licensed Q05 scene")
    if 2 not in values.get("SCE_DIALOG_OPTIONS", []):
        issues.append("departure dialog did not expose two options")
    if 3 not in values.get("SCE_DIALOG_OPTIONS", []):
        issues.append("Q05 story dialog did not expose its three options")
    if values.get("SCE_DIALOG_SELECTION", []).count(0) < 2:
        issues.append("automatic confirmation did not select both first options")
    if not values.get("AUDIO_BLOCKS") or values["AUDIO_BLOCKS"][-1] == 0:
        issues.append("Q05 story audio did not stream")
    return _result("confirm", parsed, issues)


def _result(
    branch: str,
    parsed: dict[str, object],
    issues: list[str],
    inputs: list[dict[str, int]] | None = None,
) -> dict[str, object]:
    result: dict[str, object] = {
        "branch": branch,
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "log": {
            "path": parsed["path"],
            "size": parsed["size"],
            "sha256": parsed["sha256"],
        },
    }
    if inputs is not None:
        result["inputs"] = inputs
    return result


def build_report(
    entry: Path,
    skip: Path,
    wait: Path,
    confirm: Path,
    bda: Path | None = None,
) -> dict[str, object]:
    branches = [
        audit_entry(read_log(entry)),
        audit_skip(read_log(skip)),
        audit_wait(read_log(wait)),
        audit_confirm(read_log(confirm)),
    ]
    report: dict[str, object] = {
        "schema": "pal3-m06-dock-branch-matrix-v1",
        "status": "pass" if all(
            branch["status"] == "pass" for branch in branches
        ) else "fail",
        "source_scene": "M06/1",
        "target_scene": "Q05/q05",
        "procedures": [1601, 1602, 1605, 1004],
        "branches": branches,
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
    parser.add_argument("--entry", type=Path, required=True)
    parser.add_argument("--skip", type=Path, required=True)
    parser.add_argument("--wait", type=Path, required=True)
    parser.add_argument("--confirm", type=Path, required=True)
    parser.add_argument("--bda", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = build_report(
        args.entry, args.skip, args.wait, args.confirm, args.bda
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"M06 dock branch matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
