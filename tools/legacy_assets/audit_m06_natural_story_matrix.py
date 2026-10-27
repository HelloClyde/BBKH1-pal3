#!/usr/bin/env python3
"""Audit natural M06/1 camp and M06/3 disciple story evidence."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
from collections import deque
from pathlib import Path

from pal3_formats import CpkArchive, LzoDecoder, read_nav, read_sce, read_scn
from pal3_sce import decode_sce


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
LOG_SIZE = 65536
M06_CPK_SHA256 = "4C2FEAC3FA2C664B91C117AA373258D6CFC6F881A3487B6A1296FBEB72674A8D"
SOURCE_FILES = {
    "m06.sce": (11259, "3D3B4A53FD2585686CF86E70123002B4D8096502EC5E26FD6B8902416F48DA97"),
    "1.scn": (11146, "90FDF771F475D9A1670A67E9AC9E0D35C10A82C2DD46ACBB6007A99042859E6A"),
    "1/1.nav": (99298, "3B21BD1635DD54193E0846E38EECAE35562D968046F6D7FB52DC225E80BD26DD"),
    "3.scn": (30058, "A783953054BE95394DCDD2A060D428F6F743CCC79ABF86AE17DE2D084DF98EF5"),
    "3/3.nav": (480134, "849DDA2A2BCF4952867973FAB4EE968D61E63BF20091B9E940D4281384A213E2"),
}
INPUT_FIELDS = (
    "INPUT_PRESSED_ACTIONS", "INPUT_RAW_KEYS", "INPUT_TOUCH_DOWN",
    "INPUT_RAW_X", "INPUT_RAW_Y", "INPUT_POINTER_X", "INPUT_POINTER_Y",
    "INPUT_PLAYER_X", "INPUT_PLAYER_Z_ABS", "INPUT_PLAYER_NAV_LAYER",
)
TRIGGER_FIELDS = (
    "TRIGGER_COUNT", "TRIGGER_KIND", "TRIGGER_INDEX", "TRIGGER_PROC",
)
SQUARE_START = (237, -818)
SQUARE_NODE4_BOUNDS = (237, -676, 262, -627)
DISCIPLE_START = (-1336, -16)
DISCIPLE_POSITION = (-1084.52001953125, -52.939998626708984)
DISCIPLE_RANGE = 180.0

CASES: dict[str, dict[str, object]] = {
    "square-first-repeat-touch-ccw": {
        "subscene": "1", "procedure": 1201, "rotation": "CCW",
        "input": "touch", "party": 9, "global_id": 32727,
        "global_value": 0, "triangles": 3404, "npcs": 1,
        "start": SQUARE_START,
        "triggers": ((2, 4, 1201), (2, 6, 1201)),
        "starts": 2, "completes": 2, "dialogs": 7, "paths": 3,
        "final_pc": 34, "inferred_local": 1,
        "screenshots": (
            "source.png", "approach.png", "first-dialogue.png",
            "first-complete.png", "repeat-approach.png",
            "repeat-complete.png", "firmware.png",
        ),
    },
    "square-no-zixuan-physical-cw": {
        "subscene": "1", "procedure": 1201, "rotation": "CW",
        "input": "physical", "party": 1, "global_id": 32727,
        "global_value": 0, "triangles": 3404, "npcs": 1,
        "start": SQUARE_START, "triggers": ((2, 4, 1201),),
        "starts": 1, "completes": 1, "dialogs": 0, "paths": 0,
        "final_pc": 34, "inferred_local": 0,
        "screenshots": (
            "source.png", "approach.png", "first-complete.png",
            "firmware.png",
        ),
    },
    "disciple-first-repeat-physical-cw": {
        "subscene": "3", "procedure": 1202, "rotation": "CW",
        "input": "physical", "party": 11, "global_id": 32768,
        "global_value": 21400, "triangles": 3715, "npcs": 18,
        "start": DISCIPLE_START,
        "triggers": ((1, 11, 1202), (1, 11, 1202)),
        "starts": 2, "completes": 2, "dialogs": 16, "paths": 7,
        "final_pc": 2100, "role_active": True, "confirm_count": 1,
        "screenshots": (
            "source.png", "approach.png", "first-dialogue.png",
            "first-complete.png", "repeat-complete.png", "firmware.png",
        ),
    },
    "disciple-no-xuejian-touch-cw": {
        "subscene": "3", "procedure": 1202, "rotation": "CW",
        "input": "touch", "party": 9, "global_id": 32768,
        "global_value": 21400, "triangles": 3715, "npcs": 18,
        "start": DISCIPLE_START, "triggers": ((1, 11, 1202),),
        "starts": 1, "completes": 1, "dialogs": 0, "paths": 0,
        "final_pc": 1950, "role_active": True, "confirm_count": 1,
        "screenshots": (
            "source.png", "approach.png", "first-complete.png",
            "firmware.png",
        ),
    },
    "disciple-progress-hidden-touch-ccw": {
        "subscene": "3", "procedure": 1202, "rotation": "CCW",
        "input": "touch", "party": 11, "global_id": 32768,
        "global_value": 21500, "triangles": 3715, "npcs": 18,
        "start": DISCIPLE_START, "triggers": (),
        "starts": 0, "completes": 0, "dialogs": 0, "paths": 0,
        "final_pc": 90, "role_active": False, "confirm_count": 2,
        "screenshots": (
            "source.png", "approach.png", "hidden-confirm.png",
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


def _world_position(record: dict[str, int]) -> tuple[int, int]:
    return _signed(record["INPUT_PLAYER_X"]), -_signed(record["INPUT_PLAYER_Z_ABS"])


def _records(
    lines: list[str], fields: tuple[str, ...]
) -> list[dict[str, int]]:
    records: list[dict[str, int]] = []
    current: dict[str, int] = {}
    start = -1
    for index, line in enumerate(lines):
        match = NUMBER_LINE.fullmatch(line)
        if match is None or match.group(1) not in fields:
            continue
        key, value = match.groups()
        if key == fields[0]:
            current = {}
            start = index
        current[key] = int(value)
        if all(field in current for field in fields):
            current["line_index"] = start
            records.append(current)
            current = {}
    return records


def _text_values(lines: list[str], key: str) -> list[str]:
    marker = key + "="
    return [
        lines[index + 1] if index + 1 < len(lines) else ""
        for index, line in enumerate(lines)
        if line == marker
    ]


def read_log(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    body = data.rstrip(b"\0")
    lines = body.decode("utf-8").splitlines()
    values: dict[str, list[int]] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match:
            values.setdefault(match.group(1), []).append(int(match.group(2)))
    return {
        "path": str(path), "size": len(data), "sha256": _sha256(data),
        "lines": lines, "values": values,
        "inputs": _records(lines, INPUT_FIELDS),
        "triggers": _records(lines, TRIGGER_FIELDS),
        "padding_clean": b"\0" not in body,
    }


def _nav_world(layer: object, x: int, z: int) -> tuple[float, float]:
    step_x = (layer.max_coord[0] - layer.min_coord[0]) / (layer.width + 1)
    step_z = (layer.max_coord[2] - layer.min_coord[2]) / (layer.height + 1)
    return layer.min_coord[0] + x * step_x, layer.min_coord[2] + z * step_z


def _nav_distance(
    layer: object, start: tuple[int, int], goal: tuple[int, int]
) -> int | None:
    def valid(cell: tuple[int, int]) -> bool:
        x, z = cell
        return (
            0 <= x < layer.width and 0 <= z < layer.height
            and layer.cells[z * layer.width + x].distance_to_border != 0
        )

    if not valid(start) or not valid(goal):
        return None
    queue = deque([start])
    distances = {start: 0}
    while queue:
        x, z = queue.popleft()
        if (x, z) == goal:
            return distances[(x, z)]
        for neighbor in (
            (x - 1, z), (x + 1, z), (x, z - 1), (x, z + 1),
        ):
            if valid(neighbor) and neighbor not in distances:
                distances[neighbor] = distances[(x, z)] + 1
                queue.append(neighbor)
    return None


def _instruction_view(procedure: object) -> list[tuple[str, tuple[object, ...]]]:
    return [
        (instruction.name, tuple(instruction.operands))
        for instruction in procedure.instructions
    ]


def source_audit(install: Path, lzo_path: Path) -> dict[str, object]:
    archive_path = install / "scene" / "M06.cpk"
    archive_meta = _file_meta(archive_path)
    archive = CpkArchive(archive_path, LzoDecoder(lzo_path))
    data = {name: archive.read(name) for name in SOURCE_FILES}
    scn1 = read_scn(data["1.scn"])
    scn3 = read_scn(data["3.scn"])
    nav1 = read_nav(data["1/1.nav"]).layers[0]
    nav3 = read_nav(data["3/3.nav"]).layers[0]
    program = decode_sce(read_sce(data["m06.sce"]))
    procedures = {item.source.proc_id: item for item in program.procedures}
    issues: list[str] = []

    if archive_meta["sha256"] != M06_CPK_SHA256:
        issues.append("licensed M06.cpk hash changed")
    file_rows: dict[str, dict[str, object]] = {}
    for name, (expected_size, expected_hash) in SOURCE_FILES.items():
        actual = data[name]
        row = {"size": len(actual), "sha256": _sha256(actual)}
        file_rows[name] = row
        if row != {"size": expected_size, "sha256": expected_hash}:
            issues.append(f"licensed {name} changed")

    procedure_rows: list[dict[str, object]] = []
    expected_procedures = {
        1201: {
            "name": "蓬莱宿营", "count": 77, "dialogs": 7, "paths": 3,
            "prefix": [
                ("FOP", (0,)), ("EQ", (-32727, 0)),
                ("FOP", (1,)), ("IfInTeam", (3,)),
                ("TestGoto", (1190,)),
            ],
            "required": [("Let", (-32727, 1))],
        },
        1202: {
            "name": "蓬莱弟子", "count": 131, "dialogs": 16,
            "paths": 7,
            "prefix": [
                ("FOP", (0,)), ("EQ", (-32726, 0)),
                ("FOP", (1,)), ("LEQ", (-32768, 21400)),
                ("FOP", (1,)), ("IfInTeam", (3,)),
                ("FOP", (1,)), ("IfInTeam", (1,)),
                ("TestGoto", (1932,)),
            ],
            "required": [
                ("Let", (-32726, 1)), ("EQ", (-32726, 1)),
                ("TestGoto", (2108,)),
            ],
        },
    }
    for proc_id, expected in expected_procedures.items():
        procedure = procedures.get(proc_id)
        row_issues: list[str] = []
        actual: list[tuple[str, tuple[object, ...]]] = []
        if procedure is None:
            row_issues.append("procedure is missing")
            name = ""
        else:
            name = procedure.source.name
            actual = _instruction_view(procedure)
            if name != expected["name"] or len(actual) != expected["count"]:
                row_issues.append("name or instruction count changed")
            prefix = expected["prefix"]
            if actual[:len(prefix)] != prefix:
                row_issues.append("party/story/local gate changed")
            if any(item not in actual for item in expected["required"]):
                row_issues.append("required state/repeat instruction changed")
            if sum(opcode == "Dlg" for opcode, _ in actual) != expected["dialogs"]:
                row_issues.append("dialogue count changed")
            if sum(opcode == "RolePathTo" for opcode, _ in actual) != expected["paths"]:
                row_issues.append("role-path count changed")
        issues.extend(f"procedure {proc_id}: {item}" for item in row_issues)
        procedure_rows.append({
            "procedure": proc_id, "name": name,
            "instruction_count": len(actual),
            "dialogues": sum(opcode == "Dlg" for opcode, _ in actual),
            "role_paths": sum(opcode == "RolePathTo" for opcode, _ in actual),
            "status": "pass" if not row_issues else "fail",
            "issues": row_issues,
        })

    initializer = procedures.get(1501)
    expected_initializer = [
        ("ScriptRunMode", (2,)), ("FOP", (0,)),
        ("LEQ", (-32768, 21400)), ("TestGoto", (90,)),
        ("RoleActive", (11, 1)), ("RoleActive", (26, 1)),
        ("RoleActive", (27, 1)), ("RoleActive", (28, 1)),
        ("Goto", (90,)), ("ScriptRunMode", (1,)),
    ]
    initializer_actual = [] if initializer is None else _instruction_view(initializer)
    if (
        initializer is None or initializer.source.name != "_m06_3"
        or initializer_actual != expected_initializer
    ):
        issues.append("M06/3 initializer visibility gate changed")

    expected_nodes = {
        4: ((37, 47), (39, 51)),
        5: ((34, 50), (36, 59)),
        6: ((35, 60), (44, 61)),
    }
    node_rows: list[dict[str, object]] = []
    for node_id, (minimum, maximum) in expected_nodes.items():
        node = next((item for item in scn1.nodes if item.index == node_id), None)
        row_issues: list[str] = []
        if node is None or not (
            node.init_active == 1 and node.times == 255
            and node.node_type == 0 and node.nav_layer == 0
            and node.trigger_type == 1 and node.sce_proc_id == 1201
            and node.nav_trigger_min == minimum and node.nav_trigger_max == maximum
        ):
            row_issues.append("retail automatic trigger definition changed")
        issues.extend(f"M06/1 node {node_id}: {item}" for item in row_issues)
        node_rows.append({
            "node": node_id, "nav_min": list(minimum), "nav_max": list(maximum),
            "status": "pass" if not row_issues else "fail",
            "issues": row_issues,
        })

    role = next((item for item in scn3.roles if item.index == 11), None)
    role_issues: list[str] = []
    if role is None or not (
        role.name == "225" and role.sce_proc_id == 1202
        and role.action_name == "22" and role.flags == 0
        and role.nav_layer == 0 and role.path_mode == 0 and role.move_speed == 0
        and abs(role.position_x - DISCIPLE_POSITION[0]) < 0.001
        and abs(role.position_z - DISCIPLE_POSITION[1]) < 0.001
    ):
        role_issues.append("retail role 11 binding or transform changed")
    issues.extend(f"M06/3 role 11: {item}" for item in role_issues)

    square_start_nav = (37, 35)
    square_first_goal = (37, 47)
    square_repeat_start = (44, 56)
    square_repeat_goal = (44, 60)
    disciple_start_nav = (9, 119)
    disciple_goal_nav = (22, 117)
    route_rows = {
        "square_first": {
            "start_nav": list(square_start_nav),
            "goal_nav": list(square_first_goal),
            "steps": _nav_distance(nav1, square_start_nav, square_first_goal),
        },
        "square_repeat": {
            "start_nav": list(square_repeat_start),
            "goal_nav": list(square_repeat_goal),
            "steps": _nav_distance(nav1, square_repeat_start, square_repeat_goal),
        },
        "disciple": {
            "start_nav": list(disciple_start_nav),
            "goal_nav": list(disciple_goal_nav),
            "steps": _nav_distance(nav3, disciple_start_nav, disciple_goal_nav),
        },
    }
    square_world = _nav_world(nav1, *square_start_nav)
    disciple_world = _nav_world(nav3, *disciple_start_nav)
    if (nav1.width, nav1.height) != (76, 129):
        issues.append("M06/1 NAV dimensions changed")
    if (nav3.width, nav3.height) != (241, 242):
        issues.append("M06/3 NAV dimensions changed")
    if any(row["steps"] is None for row in route_rows.values()):
        issues.append("authored natural story NAV route is disconnected")
    if (
        math.dist(square_world, SQUARE_START) > 1.1
        or _distance_to_bounds(*SQUARE_START, SQUARE_NODE4_BOUNDS) == 0
    ):
        issues.append("M06/1 start is not the authored outside-trigger position")
    if (
        math.dist(disciple_world, DISCIPLE_START) > 1.1
        or math.dist(DISCIPLE_START, DISCIPLE_POSITION) <= DISCIPLE_RANGE
    ):
        issues.append("M06/3 start is not the authored outside-role position")

    return {
        "status": "pass" if not issues else "fail", "issues": issues,
        "archive": archive_meta, "files": file_rows,
        "procedures": procedure_rows,
        "initializer": {
            "procedure": 1501, "name": "" if initializer is None else initializer.source.name,
            "instruction_count": len(initializer_actual),
            "activates_at_or_below": 21400, "hidden_above": 21400,
        },
        "nodes": node_rows,
        "role_11": {
            "position": list(DISCIPLE_POSITION), "procedure": 1202,
            "status": "pass" if not role_issues else "fail",
        },
        "nav": {
            "1": {"width": nav1.width, "height": nav1.height},
            "3": {"width": nav3.width, "height": nav3.height},
            "routes": route_rows,
        },
    }


def _distance_to_bounds(
    x: int, z: int, bounds: tuple[int, int, int, int]
) -> float:
    minimum_x, minimum_z, maximum_x, maximum_z = bounds
    dx = max(minimum_x - x, 0, x - maximum_x)
    dz = max(minimum_z - z, 0, z - maximum_z)
    return math.hypot(dx, dz)


def _touch_direction_matches(rotation: str, record: dict[str, int]) -> bool:
    points = (
        ((53, 100), (53, 20), (99, 58), (9, 58))
        if rotation == "CCW"
        else ((140, 261), (230, 261), (186, 309), (186, 213))
    )
    return any(
        abs(record["INPUT_RAW_X"] - x) <= 2
        and abs(record["INPUT_RAW_Y"] - y) <= 2
        for x, y in points
    )


def _confirm_matches(
    input_kind: str, rotation: str, record: dict[str, int]
) -> bool:
    if not (record["INPUT_PRESSED_ACTIONS"] & 16):
        return False
    if input_kind == "physical":
        return record["INPUT_RAW_KEYS"] == 32 and record["INPUT_TOUCH_DOWN"] == 0
    if record["INPUT_RAW_KEYS"] != 0 or record["INPUT_TOUCH_DOWN"] != 1:
        return False
    expected = (39, 288) if rotation == "CCW" else (181, 33)
    return (
        abs(record["INPUT_RAW_X"] - expected[0]) <= 2
        and abs(record["INPUT_RAW_Y"] - expected[1]) <= 2
    )


def audit_case(
    name: str,
    parsed: dict[str, object],
    evidence_root: Path | None = None,
) -> dict[str, object]:
    expected = CASES[name]
    lines = parsed["lines"]
    values = parsed["values"]
    inputs = parsed["inputs"]
    triggers = parsed["triggers"]
    assert isinstance(lines, list) and isinstance(values, dict)
    assert isinstance(inputs, list) and isinstance(triggers, list)
    issues: list[str] = []
    procedure = int(expected["procedure"])
    rotation = str(expected["rotation"])
    input_kind = str(expected["input"])
    subscene = str(expected["subscene"])
    start_x, start_z = expected["start"]

    if parsed["size"] != LOG_SIZE or not parsed.get("padding_clean", False):
        issues.append("device log is not a clean 64 KiB production log")
    if "PAL3 FOR 9588 P3" not in lines:
        issues.append("PAL3 production log header is missing")
    if any(line.startswith("SCE_ERROR") or line == "SCE_VM=ERROR" for line in lines):
        issues.append("SCE error was recorded")
    for field in ("AUTOTEST_PROC", "AUTOTEST_FOLLOWUP_PROC", "AUTOTEST_AUTO_CONFIRM"):
        if values.get(field, [])[:1] != [0]:
            issues.append(f"{field} did not prove natural story isolation")
    required_values = {
        "FRAMEBUFFER_ROTATE_180": 1,
        "AUTOTEST_PARTY_MASK": int(expected["party"]),
        "AUTOTEST_PARTY_RESULT": 0,
        "AUTOTEST_GLOBAL_ID_ABS": int(expected["global_id"]),
        "AUTOTEST_GLOBAL_VALUE": int(expected["global_value"]),
        "AUTOTEST_GLOBAL_RESULT": 0,
        "AUTOTEST_PLAYER_RESULT": 0,
        "AUTOTEST_PLAYER_X": int(start_x) & 0xFFFFFFFF,
        "AUTOTEST_PLAYER_Z": int(start_z) & 0xFFFFFFFF,
        "AUTOTEST_GLOBAL_FINAL_VALUE": int(expected["global_value"]),
        "SCE_SCENE_TRIANGLES": int(expected["triangles"]),
        "SCE_SCENE_NPCS": int(expected["npcs"]),
        "STARTUP_INPUT_RELEASED": 1,
        "FINAL_TRIGGER_COUNT": len(expected["triggers"]),
        "FINAL_TRIGGER_PROC": procedure if expected["triggers"] else 0,
        "FINAL_SCE_STATE": 0,
        "FINAL_SCE_PC": int(expected["final_pc"]),
        "MENU_EXIT_INPUT_RELEASED": 1,
        "AUDIO_WRITE_ERRORS": 0,
        "SHUTDOWN_MEM_CURRENT": 0,
        "MEM_FAILED_ALLOCS": 0,
        "MEM_INVALID_FREES": 0,
    }
    for field, wanted in required_values.items():
        if values.get(field, [])[-1:] != [wanted]:
            issues.append(f"{field} did not end at {wanted}")
    if _text_values(lines, "AUTOTEST_SCENE")[:1] != ["M06"]:
        issues.append("AUTOTEST scene was not M06")
    if _text_values(lines, "AUTOTEST_SUBSCENE")[:1] != [subscene]:
        issues.append(f"AUTOTEST subscene was not {subscene}")
    if f"AUTOTEST_ROTATION={rotation}" not in lines or f"FINAL_ROTATION={rotation}" not in lines:
        issues.append("rotation did not match the case")
    if "MENU=EXIT" not in lines:
        issues.append("application did not return through the production menu")

    actual_triggers = [
        (item["TRIGGER_KIND"], item["TRIGGER_INDEX"], item["TRIGGER_PROC"])
        for item in triggers
    ]
    if actual_triggers != list(expected["triggers"]):
        issues.append("natural SCN/NPC trigger sequence was not exact")
    if values.get("SCE_PROC_START", []).count(procedure) != expected["starts"]:
        issues.append(f"procedure {procedure} start count was not exact")
    if values.get("SCE_PROC_COMPLETE", []).count(procedure) != expected["completes"]:
        issues.append(f"procedure {procedure} completion count was not exact")
    if lines.count("SCE_DIALOG=") != expected["dialogs"]:
        issues.append("story dialogue branch count was not exact")
    if lines.count("SCE_ROLE_PATH=COMPLETE") != expected["paths"]:
        issues.append("story role-path branch count was not exact")

    if subscene == "3":
        if values.get("SCE_PROC_START", []).count(1501) != 1 or values.get(
            "SCE_PROC_COMPLETE", []
        ).count(1501) != 1:
            issues.append("M06/3 initializer 1501 did not run exactly once")
        role_active = values.get("SCE_ROLE_ACTIVE", []).count(11)
        if bool(expected["role_active"]) != (role_active == 1):
            issues.append("role 11 visibility did not match the story boundary")

    first_trigger_line = (
        triggers[0]["line_index"] if triggers
        else next((index for index, line in enumerate(lines) if line == "MENU=OPEN"), len(lines))
    )
    direction = [
        record for record in inputs
        if record["line_index"] < first_trigger_line
        and record["INPUT_PRESSED_ACTIONS"] & 15
    ]
    if input_kind == "physical":
        mapped = [
            record for record in direction
            if record["INPUT_RAW_KEYS"] in (1, 2, 4, 8)
            and record["INPUT_TOUCH_DOWN"] == 0
        ]
    else:
        mapped = [
            record for record in direction
            if record["INPUT_RAW_KEYS"] == 0
            and record["INPUT_TOUCH_DOWN"] == 1
            and _touch_direction_matches(rotation, record)
        ]
    if not mapped:
        issues.append("required physical/touch D-pad mapping was not recorded")

    if subscene == "1":
        start_distance = _distance_to_bounds(start_x, start_z, SQUARE_NODE4_BOUNDS)
        distances = [
            _distance_to_bounds(*_world_position(record), SQUARE_NODE4_BOUNDS)
            for record in inputs if record["line_index"] < first_trigger_line
        ]
        if (
            start_distance <= 0 or not distances
            or min(distances) >= start_distance - 5 or min(distances) > 60
        ):
            issues.append("player did not naturally approach node 4 from outside")
    else:
        start_distance = math.dist((start_x, start_z), DISCIPLE_POSITION)
        distances = [
            math.dist(_world_position(record), DISCIPLE_POSITION)
            for record in inputs if record["line_index"] < first_trigger_line
        ]
        if (
            start_distance <= DISCIPLE_RANGE or not distances
            or min(distances) >= start_distance - 5
            or min(distances) > DISCIPLE_RANGE
        ):
            issues.append("player did not naturally approach role 11 from outside")
        matching_confirms = [
            record for record in inputs
            if _confirm_matches(input_kind, rotation, record)
            and record["line_index"] < (
                triggers[0]["line_index"] if triggers else len(lines)
            )
        ]
        if len(matching_confirms) < int(expected["confirm_count"]):
            issues.append("natural NPC confirm mapping/count was not recorded")

    if name == "square-first-repeat-touch-ccw":
        if not (
            actual_triggers == [(2, 4, 1201), (2, 6, 1201)]
            and lines.count("SCE_DIALOG=") == 7
            and lines.count("SCE_ROLE_PATH=COMPLETE") == 3
        ):
            issues.append("local -32727=1 transition was not uniquely inferred")
    if name == "disciple-first-repeat-physical-cw":
        second_complete = [
            index for index, line in enumerate(lines)
            if line == "SCE_PROC_COMPLETE=1202"
        ]
        menu_exit = next(
            (index for index, line in enumerate(lines) if line == "MENU=EXIT"),
            -1,
        )
        if len(second_complete) != 2 or menu_exit <= second_complete[-1]:
            issues.append("repeat completed cleanly before menu exit was not proven")

    screenshots: list[dict[str, object]] = []
    if evidence_root is not None:
        actual_names = {path.name for path in evidence_root.glob("*.png")}
        expected_names = set(expected["screenshots"])
        if actual_names != expected_names:
            issues.append("screenshot names/count did not match the case")
        for filename in expected["screenshots"]:
            path = evidence_root / str(filename)
            if not path.is_file() or path.stat().st_size == 0:
                issues.append(f"screenshot {filename} is missing or empty")
            else:
                screenshots.append(_file_meta(path))

    return {
        "name": name, "status": "pass" if not issues else "fail",
        "issues": issues, "rotation": rotation, "input": input_kind,
        "log": {
            "path": parsed["path"], "size": parsed["size"],
            "sha256": parsed["sha256"],
        },
        "triggers": actual_triggers,
        "dialogues": lines.count("SCE_DIALOG="),
        "role_paths": lines.count("SCE_ROLE_PATH=COMPLETE"),
        "minimum_approach_distance": min(distances, default=None),
        "inferred_local_final": expected.get("inferred_local"),
        "screenshots": screenshots,
    }


def build_report(
    evidence: Path,
    install: Path,
    lzo_path: Path,
    bda: Path | None = None,
) -> dict[str, object]:
    source = source_audit(install, lzo_path)
    cases = []
    for name in CASES:
        root = evidence / name
        cases.append(audit_case(name, read_log(root / "PAL3PERF.LOG"), root))
    report: dict[str, object] = {
        "schema": "pal3-m06-natural-story-matrix-v1",
        "status": "pass" if source["status"] == "pass" and all(
            item["status"] == "pass" for item in cases
        ) else "fail",
        "scenes": ["M06/1", "M06/3"],
        "procedures": [1201, 1202], "source": source, "cases": cases,
    }
    if bda is not None:
        report["bda"] = _file_meta(bda)
    return report


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--evidence", type=Path, required=True)
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--lzo", type=Path, required=True)
    parser.add_argument("--bda", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = build_report(args.evidence, args.install, args.lzo, args.bda)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"M06 natural story matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
