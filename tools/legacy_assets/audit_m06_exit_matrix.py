#!/usr/bin/env python3
"""Audit M06 procedures 2012/2014 and their Q04/Q04p exits."""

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


def _number_values(lines: list[str]) -> dict[str, list[int]]:
    values: dict[str, list[int]] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match:
            values.setdefault(match.group(1), []).append(
                int(match.group(2))
            )
    return values


def _target_lines(
    parsed: dict[str, object], target_subscene: str
) -> list[str]:
    lines = parsed["lines"]
    assert isinstance(lines, list)
    matches = [
        index
        for index in range(len(lines) - 3)
        if lines[index:index + 4] == [
            "SCE_LOAD_SCENE=", "Q04",
            "SCE_LOAD_SUBSCENE=", target_subscene,
        ]
    ]
    return lines[matches[-1]:] if matches else []


def _paired_role_states(lines: list[str]) -> list[tuple[int, int]]:
    result: list[tuple[int, int]] = []
    for index, line in enumerate(lines):
        if not line.startswith("SCE_ROLE_ACTIVE="):
            continue
        role_id = int(line.split("=", 1)[1])
        if (
            index + 1 >= len(lines)
            or not lines[index + 1].startswith(
                "SCE_ROLE_ACTIVE_STATE="
            )
        ):
            result.append((role_id, -1))
            continue
        result.append((
            role_id,
            int(lines[index + 1].split("=", 1)[1]),
        ))
    return result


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


def audit_branch(
    parsed: dict[str, object],
    *,
    branch: str,
    procedure: int,
    story: int,
    rotation: str,
    target_subscene: str,
    triangles: int,
    npcs: int,
    initializer: int,
    role_states: list[tuple[int, int]],
    final_pc: int,
    final_player_x: int,
    final_player_z: int,
    pi06: bool = False,
) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    issues: list[str] = []
    target = _target_lines(parsed, target_subscene)
    target_values = _number_values(target)
    if parsed["size"] != 65536:
        issues.append("device log was not the 64 KiB production log")
    if "PAL3 FOR 9588 P3" not in lines:
        issues.append("missing PAL3 log header")
    if any(line.startswith("SCE_ERROR") for line in lines):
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
        issues.append(f"exit changed story global {story}")
    if values.get("AUTOTEST_PROC", [])[:1] != [procedure]:
        issues.append(f"AUTOTEST did not select procedure {procedure}")
    if values.get("SCE_PROC_START", []).count(procedure) != 1:
        issues.append(f"procedure {procedure} did not start exactly once")
    if values.get("SCE_PROC_COMPLETE", []).count(procedure) != 1:
        issues.append(f"procedure {procedure} did not complete exactly once")
    if not target:
        issues.append(f"Q04/{target_subscene} load sequence was not found")
    else:
        if target_values.get("SCE_SCENE_SWITCH_RESULT", [])[:1] != [0]:
            issues.append("target scene switch failed")
        if target_values.get("SCE_SCRIPT_SWITCH_RESULT", [])[:1] != [0]:
            issues.append("target script switch failed")
        if target_values.get("SCE_SCENE_TRIANGLES", [])[:1] != [triangles]:
            issues.append(
                f"Q04/{target_subscene} did not have {triangles} triangles"
            )
        if target_values.get("SCE_SCENE_NPCS", [])[:1] != [npcs]:
            issues.append(
                f"Q04/{target_subscene} did not have {npcs} role records"
            )
        if target_values.get("SCE_SCENE_INITIALIZER", [])[:1] != [initializer]:
            issues.append(f"initializer {initializer} was not selected")
        if f"SCE_PROC_COMPLETE={initializer}" not in target:
            issues.append(f"initializer {initializer} did not complete")
        actual_roles = _paired_role_states(target)
        if actual_roles != role_states:
            issues.append(
                f"target role states were {actual_roles}, expected {role_states}"
            )
        has_pi06 = any(
            target[index:index + 2] == ["AUDIO_MUSIC=PLAY", "PI06"]
            for index in range(max(0, len(target) - 1))
        )
        if has_pi06 != pi06:
            issues.append(
                "PI06 playback presence did not match the authored branch"
            )
        if "SCE_NOTE=" not in target:
            issues.append("authored transition note was not executed")
    if values.get("FINAL_SCE_PROC", [])[-1:] != [procedure]:
        issues.append(f"final procedure was not {procedure}")
    if values.get("FINAL_SCE_PC", [])[-1:] != [final_pc]:
        issues.append(f"final relocated PC was not {final_pc}")
    if values.get("FINAL_SCE_STATE", [])[-1:] != [0]:
        issues.append("final SCE state was not idle")
    if values.get("FINAL_PLAYER_X", [])[-1:] != [final_player_x]:
        issues.append("final player X did not match the authored landing")
    if values.get("FINAL_PLAYER_Z_ABS", [])[-1:] != [final_player_z]:
        issues.append("final player Z did not match the authored landing")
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
    return _result(branch, parsed, issues)


def _active_roles(first: int, last: int) -> list[tuple[int, int]]:
    return [(role_id, 1) for role_id in range(first, last + 1)]


def build_report(
    p2012_lower: Path,
    p2012_window: Path,
    p2012_upper: Path,
    p2014_lower: Path,
    p2014_window: Path,
    p2014_upper: Path,
    bda: Path | None = None,
    manifest: Path | None = None,
    asset_bundle: Path | None = None,
) -> dict[str, object]:
    branches = [
        audit_branch(
            read_log(p2012_lower), branch="2012_lower_excluded",
            procedure=2012, story=21399, rotation="CW",
            target_subscene="Q04", triangles=10191, npcs=14,
            initializer=1502, role_states=_active_roles(23, 25),
            final_pc=214, final_player_x=4294967261,
            final_player_z=4294966655,
        ),
        audit_branch(
            read_log(p2012_window), branch="2012_window_included",
            procedure=2012, story=21400, rotation="CCW",
            target_subscene="Q04p", triangles=10290, npcs=4,
            initializer=1504, role_states=_active_roles(13, 15),
            final_pc=137, final_player_x=4294967261,
            final_player_z=4294966655, pi06=True,
        ),
        audit_branch(
            read_log(p2012_upper), branch="2012_upper_excluded",
            procedure=2012, story=110900, rotation="CW",
            target_subscene="Q04", triangles=10191, npcs=14,
            initializer=1502, role_states=_active_roles(13, 22),
            final_pc=214, final_player_x=4294967261,
            final_player_z=4294966655,
        ),
        audit_branch(
            read_log(p2014_lower), branch="2014_lower_excluded",
            procedure=2014, story=21399, rotation="CCW",
            target_subscene="Q04", triangles=10191, npcs=14,
            initializer=1502, role_states=_active_roles(23, 25),
            final_pc=199, final_player_x=4294966927,
            final_player_z=895,
        ),
        audit_branch(
            read_log(p2014_window), branch="2014_window_included",
            procedure=2014, story=110899, rotation="CW",
            target_subscene="Q04p", triangles=10290, npcs=4,
            initializer=1504, role_states=[], final_pc=122,
            final_player_x=4294966927, final_player_z=895,
        ),
        audit_branch(
            read_log(p2014_upper), branch="2014_upper_excluded",
            procedure=2014, story=110900, rotation="CCW",
            target_subscene="Q04", triangles=10191, npcs=14,
            initializer=1502, role_states=_active_roles(13, 22),
            final_pc=199, final_player_x=4294966927,
            final_player_z=895,
        ),
    ]
    report: dict[str, object] = {
        "schema": "pal3-m06-q04-exit-matrix-v1",
        "status": "pass" if all(
            branch["status"] == "pass" for branch in branches
        ) else "fail",
        "source_scenes": ["M06/2", "M06/4"],
        "target_scenes": ["Q04/Q04", "Q04/Q04p"],
        "procedures": [2012, 2014, 1502, 1504],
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
    parser.add_argument("--2012-lower", dest="p2012_lower", type=Path,
                        required=True)
    parser.add_argument("--2012-window", dest="p2012_window", type=Path,
                        required=True)
    parser.add_argument("--2012-upper", dest="p2012_upper", type=Path,
                        required=True)
    parser.add_argument("--2014-lower", dest="p2014_lower", type=Path,
                        required=True)
    parser.add_argument("--2014-window", dest="p2014_window", type=Path,
                        required=True)
    parser.add_argument("--2014-upper", dest="p2014_upper", type=Path,
                        required=True)
    parser.add_argument("--bda", type=Path)
    parser.add_argument("--manifest", type=Path)
    parser.add_argument("--asset-bundle", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = build_report(
        args.p2012_lower, args.p2012_window, args.p2012_upper,
        args.p2014_lower, args.p2014_window, args.p2014_upper,
        args.bda, args.manifest, args.asset_bundle,
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"M06 Q04 exit matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
