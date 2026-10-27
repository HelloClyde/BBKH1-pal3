#!/usr/bin/env python3
"""Audit the licensed M06/1-3 story-dependent scene initializers."""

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


def _target_lines(
    parsed: dict[str, object], triangles: int
) -> list[str]:
    lines = parsed["lines"]
    assert isinstance(lines, list)
    marker = f"SCE_SCENE_TRIANGLES={triangles}"
    indexes = [index for index, line in enumerate(lines) if line == marker]
    return lines[indexes[-1]:] if indexes else []


def _paired_states(
    lines: list[str], item_key: str, state_key: str
) -> list[tuple[int, int]]:
    result: list[tuple[int, int]] = []
    prefix = item_key + "="
    state_prefix = state_key + "="
    for index, line in enumerate(lines):
        if not line.startswith(prefix):
            continue
        if index + 1 >= len(lines) or not lines[index + 1].startswith(
            state_prefix
        ):
            result.append((int(line[len(prefix):]), -1))
            continue
        result.append((
            int(line[len(prefix):]),
            int(lines[index + 1][len(state_prefix):]),
        ))
    return result


def _common_issues(
    parsed: dict[str, object],
    *,
    rotation: str,
    story: int,
    triangles: int,
    npcs: int,
    initializer: int,
) -> tuple[list[str], list[str]]:
    lines = parsed["lines"]
    values = parsed["values"]
    assert isinstance(lines, list)
    assert isinstance(values, dict)
    issues: list[str] = []
    target = _target_lines(parsed, triangles)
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
        issues.append(f"initializer changed story global {story}")
    if values.get("SCE_SCENE_TRIANGLES", [])[-1:] != [triangles]:
        issues.append(f"licensed target scene did not have {triangles} triangles")
    if values.get("SCE_SCENE_NPCS", [])[-1:] != [npcs]:
        issues.append(f"target scene did not have {npcs} authored NPCs")
    if not target:
        issues.append("target-scene evidence was not found")
    elif f"SCE_PROC_START={initializer}" not in target:
        issues.append(f"initializer {initializer} did not start in target scene")
    if f"SCE_PROC_COMPLETE={initializer}" not in target:
        issues.append(f"initializer {initializer} did not complete")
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
    if values.get("SHUTDOWN_MEM_CURRENT", [])[-1:] != [0]:
        issues.append("shutdown memory did not return to zero")
    if values.get("MEM_FAILED_ALLOCS", [])[-1:] != [0]:
        issues.append("memory allocation failures were recorded")
    return issues, target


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


def _audit_m06_1(
    parsed: dict[str, object],
    *,
    branch: str,
    rotation: str,
    story: int,
    objects: list[tuple[int, int]],
    roles: list[tuple[int, int]],
) -> dict[str, object]:
    issues, target = _common_issues(
        parsed,
        rotation=rotation,
        story=story,
        triangles=3404,
        npcs=1,
        initializer=1502,
    )
    actual_objects = _paired_states(
        target, "SCE_OBJECT_ACTIVE", "SCE_OBJECT_ACTIVE_STATE"
    )
    actual_roles = _paired_states(
        target, "SCE_ROLE_ACTIVE", "SCE_ROLE_ACTIVE_STATE"
    )
    if actual_objects != objects:
        issues.append(
            f"M06/1 object states were {actual_objects}, expected {objects}"
        )
    if actual_roles != roles:
        issues.append(
            f"M06/1 role states were {actual_roles}, expected {roles}"
        )
    return _result(branch, parsed, issues)


def audit_m06_1_before(parsed: dict[str, object]) -> dict[str, object]:
    return _audit_m06_1(
        parsed,
        branch="m06_1_before_21500",
        rotation="CW",
        story=21400,
        objects=[(3, 0), (9, 1), (10, 1), (12, 0)],
        roles=[],
    )


def audit_m06_1_at(parsed: dict[str, object]) -> dict[str, object]:
    return _audit_m06_1(
        parsed,
        branch="m06_1_at_21500",
        rotation="CCW",
        story=21500,
        objects=[(3, 1), (9, 0), (10, 0), (16, 1), (12, 1)],
        roles=[(11, 1)],
    )


def audit_m06_1_post(parsed: dict[str, object]) -> dict[str, object]:
    return _audit_m06_1(
        parsed,
        branch="m06_1_after_21500",
        rotation="CW",
        story=21501,
        objects=[(3, 1), (9, 0), (10, 0), (16, 1), (12, 0)],
        roles=[(11, 1)],
    )


def _audit_role_initializer(
    parsed: dict[str, object],
    *,
    branch: str,
    rotation: str,
    story: int,
    triangles: int,
    initializer: int,
    roles: list[tuple[int, int]],
) -> dict[str, object]:
    issues, target = _common_issues(
        parsed,
        rotation=rotation,
        story=story,
        triangles=triangles,
        npcs=18,
        initializer=initializer,
    )
    actual_roles = _paired_states(
        target, "SCE_ROLE_ACTIVE", "SCE_ROLE_ACTIVE_STATE"
    )
    if actual_roles != roles:
        issues.append(
            f"{branch} role states were {actual_roles}, expected {roles}"
        )
    if _paired_states(
        target, "SCE_OBJECT_ACTIVE", "SCE_OBJECT_ACTIVE_STATE"
    ):
        issues.append(f"{branch} unexpectedly changed scene objects")
    return _result(branch, parsed, issues)


def audit_m06_2_before(parsed: dict[str, object]) -> dict[str, object]:
    return _audit_role_initializer(
        parsed,
        branch="m06_2_at_or_before_21400",
        rotation="CCW",
        story=21400,
        triangles=10502,
        initializer=1503,
        roles=[(26, 1), (27, 1), (28, 1)],
    )


def audit_m06_2_after(parsed: dict[str, object]) -> dict[str, object]:
    return _audit_role_initializer(
        parsed,
        branch="m06_2_after_21400",
        rotation="CW",
        story=21500,
        triangles=10502,
        initializer=1503,
        roles=[],
    )


def audit_m06_3_before(parsed: dict[str, object]) -> dict[str, object]:
    return _audit_role_initializer(
        parsed,
        branch="m06_3_at_or_before_21400",
        rotation="CW",
        story=21400,
        triangles=3715,
        initializer=1501,
        roles=[(11, 1), (26, 1), (27, 1), (28, 1)],
    )


def audit_m06_3_after(parsed: dict[str, object]) -> dict[str, object]:
    return _audit_role_initializer(
        parsed,
        branch="m06_3_after_21400",
        rotation="CCW",
        story=21500,
        triangles=3715,
        initializer=1501,
        roles=[],
    )


def build_report(
    m06_1_before: Path,
    m06_1_at: Path,
    m06_1_post: Path,
    m06_2_before: Path,
    m06_2_after: Path,
    m06_3_before: Path,
    m06_3_after: Path,
    bda: Path | None = None,
) -> dict[str, object]:
    branches = [
        audit_m06_1_before(read_log(m06_1_before)),
        audit_m06_1_at(read_log(m06_1_at)),
        audit_m06_1_post(read_log(m06_1_post)),
        audit_m06_2_before(read_log(m06_2_before)),
        audit_m06_2_after(read_log(m06_2_after)),
        audit_m06_3_before(read_log(m06_3_before)),
        audit_m06_3_after(read_log(m06_3_after)),
    ]
    report: dict[str, object] = {
        "schema": "pal3-m06-initializer-matrix-v1",
        "status": "pass" if all(
            branch["status"] == "pass" for branch in branches
        ) else "fail",
        "scenes": ["M06/1", "M06/2", "M06/3"],
        "procedures": [1501, 1502, 1503],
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
    parser.add_argument("--m06-1-before", type=Path, required=True)
    parser.add_argument("--m06-1-at", type=Path, required=True)
    parser.add_argument("--m06-1-post", type=Path, required=True)
    parser.add_argument("--m06-2-before", type=Path, required=True)
    parser.add_argument("--m06-2-after", type=Path, required=True)
    parser.add_argument("--m06-3-before", type=Path, required=True)
    parser.add_argument("--m06-3-after", type=Path, required=True)
    parser.add_argument("--bda", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = build_report(
        args.m06_1_before,
        args.m06_1_at,
        args.m06_1_post,
        args.m06_2_before,
        args.m06_2_after,
        args.m06_3_before,
        args.m06_3_after,
        args.bda,
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"M06 initializer matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
