#!/usr/bin/env python3
"""Audit M06 four-square and wounded-disciple story branch logs."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
from pathlib import Path


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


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
    }


def _common_issues(
    parsed: dict[str, object],
    *,
    rotation: str,
    party_mask: int,
    global_id_abs: int,
    initial_global: int,
    final_global: int,
    triangles: int,
    player_restore: bool,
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
    if values.get("AUTOTEST_PARTY_MASK", [])[:1] != [party_mask]:
        issues.append(f"party mask was not {party_mask}")
    if values.get("AUTOTEST_PARTY_RESULT", [])[:1] != [0]:
        issues.append("party injection failed")
    if values.get("AUTOTEST_GLOBAL_ID_ABS", [])[:1] != [global_id_abs]:
        issues.append(f"watched global was not {global_id_abs}")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [initial_global]:
        issues.append(f"initial watched global was not {initial_global}")
    if values.get("AUTOTEST_GLOBAL_RESULT", [])[:1] != [0]:
        issues.append("global injection failed")
    if values.get("AUTOTEST_GLOBAL_FINAL_VALUE", [])[-1:] != [final_global]:
        issues.append(f"final watched global was not {final_global}")
    if values.get("SCE_SCENE_TRIANGLES", [])[-1:] != [triangles]:
        issues.append(f"licensed target scene did not have {triangles} triangles")
    if values.get("AUTOTEST_TEAM_OPEN_RESULT", [])[-1:] != [0]:
        issues.append("team-open staging failed")
    if player_restore and values.get("AUTOTEST_PLAYER_RESULT", [])[-1:] != [0]:
        issues.append("player transform restoration failed")
    if values.get("FINAL_SCE_STATE", [])[-1:] != [0]:
        issues.append("final SCE state was not idle")
    if f"FINAL_ROTATION={rotation}" not in lines:
        issues.append(f"final rotation was not {rotation}")
    if "MENU=EXIT" not in lines:
        issues.append("PAL3 did not close through the production menu")
    if "MENU_EXIT_INPUT_RELEASED=1" not in lines:
        issues.append("menu exit did not wait for input release")
    if values.get("AUDIO_WRITE_ERRORS", [])[-1:] != [0]:
        issues.append("audio write errors were recorded or not finalized")
    return issues


def _result(
    branch: str, parsed: dict[str, object], issues: list[str]
) -> dict[str, object]:
    return {
        "branch": branch,
        "status": "pass" if not issues else "fail",
        "issues": issues,
        "log": {
            "path": parsed["path"],
            "size": parsed["size"],
            "sha256": parsed["sha256"],
        },
    }


def audit_square_first(parsed: dict[str, object]) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    issues = _common_issues(
        parsed,
        rotation="CCW",
        party_mask=9,
        global_id_abs=32727,
        initial_global=0,
        final_global=1,
        triangles=3404,
        player_restore=False,
    )
    if values.get("SCE_PROC_START", []).count(1201) != 2:
        issues.append("procedure 1201 did not start for first and repeat calls")
    if values.get("SCE_PROC_COMPLETE", []).count(1201) != 2:
        issues.append("procedure 1201 did not complete both calls")
    if lines.count("SCE_DIALOG=") != 7:
        issues.append("four-square introduction did not show seven dialogues")
    if lines.count("SCE_ROLE_PATH=COMPLETE") != 3:
        issues.append("four-square introduction did not complete three role paths")
    if values.get("AUTOTEST_FOLLOWUP_RESULT", [])[-1:] != [0]:
        issues.append("repeat call to procedure 1201 did not start")
    if values.get("FINAL_SCE_PC", [])[-1:] != [34]:
        issues.append("repeat procedure 1201 did not take its idempotent skip")
    return _result("square_first_repeat", parsed, issues)


def audit_square_no_zixuan(parsed: dict[str, object]) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    issues = _common_issues(
        parsed,
        rotation="CW",
        party_mask=1,
        global_id_abs=32727,
        initial_global=0,
        final_global=0,
        triangles=3404,
        player_restore=False,
    )
    if values.get("SCE_PROC_START", []).count(1201) != 1:
        issues.append("procedure 1201 did not start exactly once")
    if values.get("SCE_PROC_COMPLETE", []).count(1201) != 1:
        issues.append("procedure 1201 did not complete exactly once")
    if lines.count("SCE_DIALOG=") != 0:
        issues.append("missing-Zi-Xuan branch unexpectedly showed dialogue")
    if values.get("FINAL_SCE_PC", [])[-1:] != [34]:
        issues.append("missing-Zi-Xuan branch did not stop at the condition gate")
    return _result("square_no_zixuan", parsed, issues)


def audit_disciple_first(parsed: dict[str, object]) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    issues = _common_issues(
        parsed,
        rotation="CW",
        party_mask=11,
        global_id_abs=32768,
        initial_global=21400,
        final_global=21400,
        triangles=3715,
        player_restore=True,
    )
    if values.get("SCE_PROC_START", []).count(1202) != 2:
        issues.append("procedure 1202 did not start for first and repeat calls")
    if values.get("SCE_PROC_COMPLETE", []).count(1202) != 2:
        issues.append("procedure 1202 did not complete both calls")
    if lines.count("SCE_DIALOG=") != 16:
        issues.append("wounded-disciple story did not show sixteen dialogues")
    if lines.count("SCE_ROLE_PATH=COMPLETE") != 7:
        issues.append("first/repeat wounded-disciple paths were incomplete")
    if values.get("AUTOTEST_FOLLOWUP_RESULT", [])[-1:] != [0]:
        issues.append("repeat call to procedure 1202 did not start")
    if values.get("FINAL_SCE_PC", [])[-1:] != [2100]:
        issues.append("repeat procedure 1202 did not take its short reaction branch")
    return _result("disciple_first_repeat", parsed, issues)


def _audit_disciple_skip(
    parsed: dict[str, object],
    *,
    branch: str,
    party_mask: int,
    story_global: int,
) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    issues = _common_issues(
        parsed,
        rotation="CCW",
        party_mask=party_mask,
        global_id_abs=32768,
        initial_global=story_global,
        final_global=story_global,
        triangles=3715,
        player_restore=True,
    )
    if values.get("SCE_PROC_START", []).count(1202) != 1:
        issues.append("procedure 1202 did not start exactly once")
    if values.get("SCE_PROC_COMPLETE", []).count(1202) != 1:
        issues.append("procedure 1202 did not complete exactly once")
    if lines.count("SCE_DIALOG=") != 0:
        issues.append(f"{branch} unexpectedly showed dialogue")
    if values.get("FINAL_SCE_PC", [])[-1:] != [1950]:
        issues.append(f"{branch} did not stop at the combined condition gate")
    return _result(branch, parsed, issues)


def audit_disciple_progress_skip(
    parsed: dict[str, object]
) -> dict[str, object]:
    return _audit_disciple_skip(
        parsed,
        branch="disciple_progress_skip",
        party_mask=11,
        story_global=21500,
    )


def audit_disciple_no_xuejian(
    parsed: dict[str, object]
) -> dict[str, object]:
    return _audit_disciple_skip(
        parsed,
        branch="disciple_no_xuejian",
        party_mask=9,
        story_global=21400,
    )


def build_report(
    square_first: Path,
    square_no_zixuan: Path,
    disciple_first: Path,
    disciple_progress_skip: Path,
    disciple_no_xuejian: Path,
    bda: Path | None = None,
) -> dict[str, object]:
    branches = [
        audit_square_first(read_log(square_first)),
        audit_square_no_zixuan(read_log(square_no_zixuan)),
        audit_disciple_first(read_log(disciple_first)),
        audit_disciple_progress_skip(read_log(disciple_progress_skip)),
        audit_disciple_no_xuejian(read_log(disciple_no_xuejian)),
    ]
    report: dict[str, object] = {
        "schema": "pal3-m06-story-branch-matrix-v1",
        "status": "pass" if all(
            branch["status"] == "pass" for branch in branches
        ) else "fail",
        "scenes": ["M06/1", "M06/3"],
        "procedures": [1201, 1202],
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
    parser.add_argument("--square-first", type=Path, required=True)
    parser.add_argument("--square-no-zixuan", type=Path, required=True)
    parser.add_argument("--disciple-first", type=Path, required=True)
    parser.add_argument("--disciple-progress-skip", type=Path, required=True)
    parser.add_argument("--disciple-no-xuejian", type=Path, required=True)
    parser.add_argument("--bda", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = build_report(
        args.square_first,
        args.square_no_zixuan,
        args.disciple_first,
        args.disciple_progress_skip,
        args.disciple_no_xuejian,
        args.bda,
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"M06 story branch matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
