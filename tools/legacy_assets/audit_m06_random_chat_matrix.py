#!/usr/bin/env python3
"""Audit the four retail M06 procedure-1406 random-chat boundaries."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
from pathlib import Path


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
PROCEDURE_ID = 1406
EARLY_DIALOGUES = [
    "米源：\\n这蓬莱派有什么了不起，自以为炼丹术冠绝天下，其实给人一打也不过如此呀！",
    "米源：\\n我看还是我们苗疆的药物天下第一，尤其是毒药，嘿嘿～",
]
LATE_DIALOGUES = [
    "米源：\\n前两天老觉得头痛，就管蓬莱派里面的老道小道要了两颗药丸吃，没想到还真有点用。",
    "米源：\\n过几天我准备从这里弄一批仙丹到其他地方去倒卖，嘿嘿～",
]


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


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


def _number_values(lines: list[str]) -> dict[str, list[int]]:
    values: dict[str, list[int]] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match:
            values.setdefault(match.group(1), []).append(
                int(match.group(2))
            )
    return values


def _target_lines(parsed: dict[str, object]) -> list[str]:
    lines = parsed["lines"]
    assert isinstance(lines, list)
    matches = [
        index
        for index in range(len(lines) - 3)
        if lines[index:index + 4] == [
            "SCE_LOAD_SCENE=", "M06",
            "SCE_LOAD_SUBSCENE=", "1",
        ]
    ]
    return lines[matches[-1]:] if matches else []


def _dialogues(lines: list[str]) -> list[str]:
    result: list[str] = []
    for index, line in enumerate(lines):
        if line != "SCE_DIALOG=":
            continue
        result.append(lines[index + 1] if index + 1 < len(lines) else "")
    return result


def _procedure_blocks(lines: list[str]) -> list[list[str]]:
    starts = [
        index for index, line in enumerate(lines)
        if line == f"SCE_PROC_START={PROCEDURE_ID}"
    ]
    blocks: list[list[str]] = []
    cursor = 0
    for start in starts:
        end = next((
            index
            for index in range(max(start + 1, cursor), len(lines))
            if lines[index] == f"SCE_PROC_COMPLETE={PROCEDURE_ID}"
        ), None)
        if end is None:
            blocks.append(lines[start:])
            cursor = len(lines)
        else:
            blocks.append(lines[start:end + 1])
            cursor = end + 1
    return blocks


def _result(
    branch: str,
    parsed: dict[str, object],
    issues: list[str],
    expected_random_outputs: list[int],
) -> dict[str, object]:
    return {
        "branch": branch,
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "expected_random_outputs": expected_random_outputs,
        "log": {
            "path": parsed["path"],
            "size": parsed["size"],
            "sha256": parsed["sha256"],
        },
    }


def audit_branch(
    parsed: dict[str, object],
    *,
    branch: str,
    story: int,
    rotation: str,
    expected_dialogues: list[str],
    final_executed: int,
) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    issues: list[str] = []
    target = _target_lines(parsed)
    target_values = _number_values(target)
    expected_random_outputs = [] if not expected_dialogues else [0, 1]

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
        issues.append("watched global was not the story global")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [story]:
        issues.append(f"initial story global was not {story}")
    if values.get("AUTOTEST_GLOBAL_RESULT", [])[:1] != [0]:
        issues.append("story-global injection failed")
    if values.get("AUTOTEST_GLOBAL_FINAL_VALUE", [])[-1:] != [story]:
        issues.append(f"random chat changed story global {story}")
    if values.get("AUTOTEST_PROC", [])[:1] != [PROCEDURE_ID]:
        issues.append("AUTOTEST did not select procedure 1406")
    if values.get("AUTOTEST_FOLLOWUP_PROC", [])[:1] != [PROCEDURE_ID]:
        issues.append("AUTOTEST did not repeat procedure 1406")
    if values.get("AUTOTEST_AUTO_CONFIRM", [])[:1] != [1]:
        issues.append("dialogue auto-confirm was not enabled")

    if not target:
        issues.append("M06/1 load sequence was not found")
    else:
        if target_values.get("SCE_SCENE_SWITCH_RESULT", [])[:1] != [0]:
            issues.append("M06/1 scene switch failed")
        if target_values.get("SCE_SCRIPT_SWITCH_RESULT", [])[:1] != [0]:
            issues.append("M06 script switch failed")
        if target_values.get("SCE_SCENE_TRIANGLES", [])[:1] != [3404]:
            issues.append("M06/1 did not have 3,404 triangles")
        if target_values.get("SCE_SCENE_NPCS", [])[:1] != [1]:
            issues.append("M06/1 did not have one authored NPC")
        if target_values.get("SCE_SCENE_SCRIPT_PROCEDURES", [])[:1] != [40]:
            issues.append("M06 script did not have 40 procedures")
        if target_values.get("SCE_SCENE_SCRIPT_INSTRUCTIONS", [])[:1] != [537]:
            issues.append("M06 script did not have 537 instructions")
        if target_values.get("SCE_SCENE_INITIALIZER", [])[:1] != [1502]:
            issues.append("M06/1 initializer 1502 was not selected")
        if target_values.get("SCE_SCENE_REINIT_RESULT", [])[:1] != [0]:
            issues.append("M06/1 initializer failed")

    starts = values.get("SCE_PROC_START", []).count(PROCEDURE_ID)
    completes = values.get("SCE_PROC_COMPLETE", []).count(PROCEDURE_ID)
    if starts != 2:
        issues.append("procedure 1406 did not start exactly twice")
    if completes != 2:
        issues.append("procedure 1406 did not complete exactly twice")
    if values.get("AUTOTEST_RESULT", []) != [0]:
        issues.append("first procedure-1406 result was not exactly one success")
    if values.get("AUTOTEST_FOLLOWUP_RESULT", []) != [0]:
        issues.append("follow-up procedure-1406 result was not one success")

    actual_dialogues = _dialogues(lines)
    if actual_dialogues != expected_dialogues:
        issues.append(
            "authored dialogue order did not identify the expected random path"
        )
    blocks = _procedure_blocks(lines)
    if len(blocks) == 2:
        expected_block_dialogues = (
            [[], []]
            if not expected_dialogues
            else [[expected_dialogues[0]], [expected_dialogues[1]]]
        )
        if [_dialogues(block) for block in blocks] != expected_block_dialogues:
            issues.append("dialogues were not paired with the two procedure calls")
        if "AUTOTEST_RESULT=0" not in blocks[0]:
            issues.append("first procedure block lacked its success result")
        if "AUTOTEST_FOLLOWUP_RESULT=0" not in blocks[1]:
            issues.append("second procedure block lacked its success result")
    else:
        issues.append("procedure-1406 call blocks were incomplete")

    if values.get("FINAL_SCE_STATE", [])[-1:] != [0]:
        issues.append("final SCE state was not idle")
    if values.get("FINAL_SCE_EXECUTED", [])[-1:] != [final_executed]:
        issues.append(f"final executed instruction count was not {final_executed}")
    if values.get("FINAL_SCE_COMPLETED", [])[-1:] != [5]:
        issues.append("final completed procedure count was not five")
    if values.get("FINAL_SCE_PROC", [])[-1:] != [PROCEDURE_ID]:
        issues.append("final procedure was not 1406")
    if values.get("FINAL_SCE_PC", [])[-1:] != [516]:
        issues.append("final relocated PC was not 516")
    if values.get("FINAL_SCE_OPCODE", [])[-1:] != [27]:
        issues.append("final opcode was not RoleInput")
    if f"FINAL_ROTATION={rotation}" not in lines:
        issues.append(f"final rotation was not {rotation}")

    expected_touch = (
        (20, 19, 300, 20, 8)
        if rotation == "CW" else (220, 300, 300, 19, 4)
    )
    raw_x, raw_y, pointer_x, pointer_y, raw_up = expected_touch
    if target_values.get("INPUT_RAW_X", [])[-1:] != [raw_x]:
        issues.append("production-menu raw touch X was wrong")
    if target_values.get("INPUT_RAW_Y", [])[-1:] != [raw_y]:
        issues.append("production-menu raw touch Y was wrong")
    if target_values.get("INPUT_POINTER_X", [])[-1:] != [pointer_x]:
        issues.append("production-menu logical touch X was wrong")
    if target_values.get("INPUT_POINTER_Y", [])[-1:] != [pointer_y]:
        issues.append("production-menu logical touch Y was wrong")
    if target_values.get("INPUT_RAW_KEYS", []).count(raw_up) < 3:
        issues.append("three rotation-correct physical UP presses were absent")
    if "MENU=EXIT" not in lines:
        issues.append("PAL3 did not close through the production menu")
    if "MENU_EXIT_INPUT_RELEASED=1" not in lines:
        issues.append("menu exit did not wait for input release")
    if values.get("AUDIO_WRITE_ERRORS", [])[-1:] != [0]:
        issues.append("audio write errors were recorded or not finalized")
    if values.get("SHUTDOWN_MEM_CURRENT", [])[-1:] != [0]:
        issues.append("shutdown memory did not return to zero")
    if values.get("MEM_FAILED_ALLOCS", [])[-1:] != [0]:
        issues.append("memory allocation failures were recorded")
    if values.get("MEM_INVALID_FREES", [])[-1:] != [0]:
        issues.append("invalid frees were recorded")
    return _result(
        branch, parsed, issues, expected_random_outputs
    )


def build_report(
    pre: Path,
    lower: Path,
    upper_inside: Path,
    late: Path,
    bda: Path | None = None,
    manifest: Path | None = None,
    asset_bundle: Path | None = None,
) -> dict[str, object]:
    branches = [
        audit_branch(
            read_log(pre), branch="pre_random_excluded",
            story=21099, rotation="CW", expected_dialogues=[],
            final_executed=40,
        ),
        audit_branch(
            read_log(lower), branch="early_lower_included",
            story=21100, rotation="CCW",
            expected_dialogues=EARLY_DIALOGUES, final_executed=46,
        ),
        audit_branch(
            read_log(upper_inside), branch="early_upper_inside",
            story=110899, rotation="CW",
            expected_dialogues=EARLY_DIALOGUES, final_executed=52,
        ),
        audit_branch(
            read_log(late), branch="late_lower_included",
            story=110900, rotation="CCW",
            expected_dialogues=LATE_DIALOGUES, final_executed=61,
        ),
    ]
    report: dict[str, object] = {
        "schema": "pal3-m06-random-chat-matrix-v1",
        "status": "pass" if all(
            branch["status"] == "pass" for branch in branches
        ) else "fail",
        "source_scene": "M06/1",
        "procedure": PROCEDURE_ID,
        "story_boundaries": [21099, 21100, 110899, 110900],
        "branches": branches,
    }
    artifacts = {}
    for name, path in (
        ("bda", bda),
        ("manifest", manifest),
        ("asset_bundle", asset_bundle),
    ):
        if path is None:
            continue
        data = path.read_bytes()
        artifacts[name] = {
            "path": str(path),
            "size": len(data),
            "sha256": _sha256(data),
        }
    if artifacts:
        report["artifacts"] = artifacts
    return report


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--pre", type=Path, required=True)
    parser.add_argument("--lower", type=Path, required=True)
    parser.add_argument("--upper-inside", type=Path, required=True)
    parser.add_argument("--late", type=Path, required=True)
    parser.add_argument("--bda", type=Path)
    parser.add_argument("--manifest", type=Path)
    parser.add_argument("--asset-bundle", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = build_report(
        args.pre, args.lower, args.upper_inside, args.late,
        args.bda, args.manifest, args.asset_bundle,
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"M06 random chat matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
