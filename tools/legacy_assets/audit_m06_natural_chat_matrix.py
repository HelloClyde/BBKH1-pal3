#!/usr/bin/env python3
"""Audit P154's natural M06 merchant-chat route and story boundaries."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
from pathlib import Path

from pal3_formats import CpkArchive, LzoDecoder, read_sce, read_scn
from pal3_sce import decode_sce
from pal3_shop import parse_shop_definition


NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
INPUT_FIELDS = (
    "INPUT_PRESSED_ACTIONS", "INPUT_RAW_KEYS", "INPUT_TOUCH_DOWN",
    "INPUT_RAW_X", "INPUT_RAW_Y", "INPUT_POINTER_X", "INPUT_POINTER_Y",
    "INPUT_PLAYER_X", "INPUT_PLAYER_Z_ABS", "INPUT_PLAYER_NAV_LAYER",
)
EARLY_DIALOGUES = (
    "米源：\\n这蓬莱派有什么了不起，自以为炼丹术冠绝天下，其实给人一打也不过如此呀！",
    "米源：\\n我看还是我们苗疆的药物天下第一，尤其是毒药，嘿嘿～",
)
LATE_DIALOGUES = (
    "米源：\\n前两天老觉得头痛，就管蓬莱派里面的老道小道要了两颗药丸吃，没想到还真有点用。",
    "米源：\\n过几天我准备从这里弄一批仙丹到其他地方去倒卖，嘿嘿～",
)
CASES: dict[str, dict[str, object]] = {
    "pre-physical-cw": {
        "story": 21499, "rotation": "CW", "active": False,
        "input": "physical", "dialogues": (), "executed": 20,
        "completed": 3,
        "screenshots": (
            "merchant-approach.png", "hidden-confirm.png", "firmware.png",
        ),
    },
    "early-lower-touch-ccw": {
        "story": 21500, "rotation": "CCW", "active": True,
        "input": "touch", "dialogues": EARLY_DIALOGUES, "executed": 54,
        "completed": 7,
        "screenshots": (
            "merchant-approach.png", "shop-1.png", "chat-1.png",
            "shop-2.png", "chat-2.png", "scene-return.png", "firmware.png",
        ),
    },
    "early-upper-physical-cw": {
        "story": 110899, "rotation": "CW", "active": True,
        "input": "physical", "dialogues": EARLY_DIALOGUES, "executed": 54,
        "completed": 7,
        "screenshots": (
            "merchant-approach.png", "shop-1.png", "chat-1.png",
            "shop-2.png", "chat-2.png", "scene-return.png", "firmware.png",
        ),
    },
    "late-touch-ccw": {
        "story": 110900, "rotation": "CCW", "active": True,
        "input": "touch", "dialogues": LATE_DIALOGUES, "executed": 63,
        "completed": 7,
        "screenshots": (
            "merchant-approach.png", "shop-1.png", "chat-1.png",
            "shop-2.png", "chat-2.png", "scene-return.png", "firmware.png",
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
    lines = data.rstrip(b"\0").decode("utf-8", errors="strict").splitlines()
    values: dict[str, list[int]] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match:
            values.setdefault(match.group(1), []).append(int(match.group(2)))
    return {
        "path": str(path), "size": len(data), "sha256": _sha256(data),
        "lines": lines, "values": values, "inputs": _input_records(lines),
    }


def _instructions(procedure: object) -> list[tuple[int, str, tuple[object, ...]]]:
    return [
        (item.pc, item.name, tuple(item.operands))
        for item in procedure.instructions
    ]


EXPECTED_1406 = [
    (0, "RoleInput", (0,)), (8, "FOP", (0,)),
    (16, "GEQ", (-32768, 21100)), (26, "FOP", (1,)),
    (34, "LS", (-32768, 110900)), (44, "TestGoto", (254,)),
    (52, "Rnd", (0, 2)), (62, "FOP", (0,)),
    (70, "EQ", (0, 0)), (80, "TestGoto", (181,)),
    (88, "Dlg", (EARLY_DIALOGUES[0],)), (173, "Goto", (516,)),
    (181, "Dlg", (EARLY_DIALOGUES[1],)), (246, "Goto", (516,)),
    (254, "FOP", (0,)), (262, "GEQ", (-32768, 110900)),
    (272, "TestGoto", (516,)), (280, "Rnd", (1, 2)),
    (290, "FOP", (0,)), (298, "EQ", (1, 0)),
    (308, "TestGoto", (415,)), (316, "Dlg", (LATE_DIALOGUES[0],)),
    (407, "Goto", (516,)), (415, "FOP", (0,)),
    (423, "EQ", (1, 1)), (433, "TestGoto", (516,)),
    (441, "Dlg", (LATE_DIALOGUES[1],)), (508, "Goto", (516,)),
    (516, "RoleInput", (1,)),
]
EXPECTED_1502 = [
    (0, "ScriptRunMode", (2,)), (8, "FOP", (0,)),
    (16, "GEQ", (-32768, 21500)), (26, "TestGoto", (176,)),
    (34, "ScriptRunMode", (2,)), (42, "ObjectActive", (3, 1)),
    (54, "ObjectActive", (9, 0)), (66, "ObjectActive", (10, 0)),
    (78, "ObjectActive", (16, 1)), (90, "ScriptRunMode", (1,)),
    (98, "RoleActive", (11, 1)), (110, "FOP", (0,)),
    (118, "EQ", (-32768, 21500)), (128, "TestGoto", (156,)),
    (136, "ObjectActive", (12, 1)), (148, "Goto", (240,)),
    (156, "ObjectActive", (12, 0)), (168, "Goto", (240,)),
    (176, "ScriptRunMode", (2,)), (184, "ObjectActive", (3, 0)),
    (196, "ObjectActive", (9, 1)), (208, "ObjectActive", (10, 1)),
    (220, "ObjectActive", (12, 0)), (232, "ScriptRunMode", (1,)),
    (240, "ScriptRunMode", (1,)),
]


def source_audit(install: Path, lzo_path: Path) -> dict[str, object]:
    decoder = LzoDecoder(lzo_path)
    scene_path = install / "scene" / "M06.cpk"
    base_path = install / "basedata" / "basedata.cpk"
    scene_archive = CpkArchive(scene_path, decoder)
    base_archive = CpkArchive(base_path, decoder)
    sce_data = scene_archive.read("m06.sce")
    scn_data = scene_archive.read("1.scn")
    program = decode_sce(read_sce(sce_data))
    procedures = {item.source.proc_id: item for item in program.procedures}
    scene = read_scn(scn_data)
    issues: list[str] = []

    expected = {
        1404: ("米源买卖", [(0, "Deal", (r"DealScript\anyShop\m06any1.txt",))]),
        1406: ("米源聊天", EXPECTED_1406),
        1502: ("_m06_1", EXPECTED_1502),
    }
    procedure_rows = []
    for proc_id, (name, expected_instructions) in expected.items():
        procedure = procedures.get(proc_id)
        actual = [] if procedure is None else _instructions(procedure)
        row_issues = []
        if procedure is None or procedure.source.name != name:
            row_issues.append("retail procedure name changed")
        if actual != expected_instructions:
            row_issues.append("retail instruction sequence changed")
        if proc_id == 1406 and (
            procedure is None or len(procedure.source.local_variables) != 2
        ):
            row_issues.append("retail random-chat locals changed")
        issues.extend(f"procedure {proc_id}: {item}" for item in row_issues)
        procedure_rows.append({
            "procedure": proc_id,
            "name": "" if procedure is None else procedure.source.name,
            "instruction_count": len(actual),
            "instructions": actual,
            "status": "pass" if not row_issues else "fail",
            "issues": row_issues,
        })

    role = next((item for item in scene.roles if item.index == 11), None)
    if role is None or not (
        role.name == "248" and role.sce_proc_id == 1404
        and role.nav_layer == 0 and abs(role.position_x + 61.63) < 0.01
        and abs(role.position_z + 136.05) < 0.01
    ):
        issues.append("retail merchant role 11 metadata changed")

    shop_path = r"DealScript\anyShop\m06any1.txt"
    shop_data = base_archive.read(shop_path)
    shop = parse_shop_definition(shop_data, shop_path)
    if not (
        shop.merchant_id == 1406 and shop.merchant_name == "米源"
        and shop.item_ids == (
            6114, 6115, 6116, 6117, 6118, 6401,
            8103, 8104, 8105, 8106,
        )
    ):
        issues.append("retail M06 merchant definition changed")
    return {
        "status": "pass" if not issues else "fail", "issues": issues,
        "scene_archive": _file_meta(scene_path),
        "base_archive": _file_meta(base_path),
        "sce_sha256": _sha256(sce_data), "scn_sha256": _sha256(scn_data),
        "shop_sha256": _sha256(shop_data), "procedures": procedure_rows,
        "merchant_role": None if role is None else {
            "index": role.index, "model": role.name,
            "position": [role.position_x, role.position_z],
            "procedure": role.sce_proc_id,
        },
        "shop": {
            "path": shop.source_path, "merchant_id": shop.merchant_id,
            "merchant_name": shop.merchant_name, "items": list(shop.item_ids),
        },
    }


def _dialogues(lines: list[str]) -> list[str]:
    return _text_values(lines, "SCE_DIALOG")


def _trigger_inputs(lines: list[str], inputs: list[dict[str, int]]) -> list[dict[str, int]]:
    result = []
    for index, line in enumerate(lines):
        if line != "TRIGGER_PROC=1404":
            continue
        preceding = [row for row in inputs if row["line_index"] < index]
        if preceding:
            result.append(preceding[-1])
    return result


def _within_merchant_range(row: dict[str, int]) -> bool:
    x = _signed(row["INPUT_PLAYER_X"])
    z = -_signed(row["INPUT_PLAYER_Z_ABS"])
    return math.hypot(x + 61.63, z + 136.05) <= 180.0


def _natural_blocks(lines: list[str]) -> list[list[str]]:
    starts = [
        index for index, line in enumerate(lines)
        if line == "SCE_PROC_START=1404"
    ]
    blocks = []
    cursor = 0
    for start in starts:
        end = next((
            index for index in range(max(start + 1, cursor), len(lines))
            if lines[index] == "SCE_PROC_COMPLETE=1404"
        ), None)
        if end is None:
            blocks.append(lines[start:])
            cursor = len(lines)
        else:
            blocks.append(lines[start:end + 1])
            cursor = end + 1
    return blocks


def audit_case(
    name: str, parsed: dict[str, object], evidence_root: Path | None = None
) -> dict[str, object]:
    expected = CASES[name]
    lines = parsed["lines"]
    values = parsed["values"]
    inputs = parsed["inputs"]
    assert isinstance(lines, list) and isinstance(values, dict)
    assert isinstance(inputs, list)
    story = int(expected["story"])
    active = bool(expected["active"])
    issues: list[str] = []

    if parsed["size"] != 65536:
        issues.append("device log was not the 64 KiB production log")
    if not lines or lines[0] != "PAL3 FOR 9588 P3":
        issues.append("missing PAL3 log header")
    if any(line.startswith("SCE_ERROR") or line == "SCE_VM=ERROR" for line in lines):
        issues.append("SCE error was recorded")
    if values.get("FRAMEBUFFER_ROTATE_180", [])[-1:] != [1]:
        issues.append("framebuffer 180-degree compensation was not active")
    if f"AUTOTEST_ROTATION={expected['rotation']}" not in lines:
        issues.append("rotation changed")
    for key in ("AUTOTEST_PROC", "AUTOTEST_FOLLOWUP_PROC", "AUTOTEST_AUTO_CONFIRM"):
        if values.get(key, [])[:1] != [0]:
            issues.append(f"{key} directly injected or auto-confirmed the merchant")
    if values.get("AUTOTEST_GLOBAL_ID_ABS", [])[:1] != [32768]:
        issues.append("watched global was not the story global")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [story] or values.get(
        "AUTOTEST_GLOBAL_FINAL_VALUE", []
    )[-1:] != [story]:
        issues.append(f"story global was not preserved at {story}")
    if _text_values(lines, "SCE_LOAD_SCENE") != ["M06"] or _text_values(
        lines, "SCE_LOAD_SUBSCENE"
    ) != ["1"] or values.get("SCE_SCENE_TRIANGLES", []) != [3404] or values.get(
        "SCE_SCENE_NPCS", []
    ) != [1] or values.get("SCE_SCENE_SCRIPT_PROCEDURES", []) != [40] or values.get(
        "SCE_SCENE_SCRIPT_INSTRUCTIONS", []
    ) != [537] or values.get("SCE_SCENE_INITIALIZER", []) != [1502] or values.get(
        "SCE_SCENE_REINIT_RESULT", []
    ) != [0]:
        issues.append("licensed M06/1 scene identity changed")
    actual_start = (
        _signed(values.get("AUTOTEST_PLAYER_X", [0])[-1]),
        _signed(values.get("AUTOTEST_PLAYER_Z", [0])[-1]),
    )
    if actual_start != (130, -139):
        issues.append("configured retail-NAV start position changed")

    role_count = values.get("SCE_ROLE_ACTIVE", []).count(11)
    if role_count != (1 if active else 0):
        issues.append("merchant visibility did not follow the 21500 initializer boundary")
    starts_1404 = values.get("SCE_PROC_START", []).count(1404)
    completes_1404 = values.get("SCE_PROC_COMPLETE", []).count(1404)
    starts_1406 = values.get("SCE_PROC_START", []).count(1406)
    completes_1406 = values.get("SCE_PROC_COMPLETE", []).count(1406)
    callbacks = values.get("SCE_SHOP_CHAT_PROC", []).count(1406)
    trigger_inputs = _trigger_inputs(lines, inputs)
    if active:
        if values.get("TRIGGER_COUNT", []) != [1, 2] or values.get(
            "TRIGGER_KIND", []
        ) != [1, 1] or values.get("TRIGGER_INDEX", []) != [11, 11] or values.get(
            "TRIGGER_PROC", []
        ) != [1404, 1404]:
            issues.append("merchant was not naturally triggered twice as role 11")
        if (starts_1404, completes_1404, starts_1406, completes_1406, callbacks) != (
            2, 2, 2, 2, 2,
        ):
            issues.append("1404/M_ID-1406 lifecycle did not complete exactly twice")
        if len(trigger_inputs) != 2 or any(
            row["INPUT_PRESSED_ACTIONS"] != 16
            or row["INPUT_RAW_KEYS"] != 32
            or row["INPUT_TOUCH_DOWN"] != 0
            or not _within_merchant_range(row)
            for row in trigger_inputs
        ):
            issues.append("merchant trigger lacked two in-range physical confirmations")
        if _dialogues(lines) != list(expected["dialogues"]):
            issues.append("licensed dialogue branch or order changed")
        blocks = _natural_blocks(lines)
        if len(blocks) != 2 or any(
            block.count("SCE_SHOP_CHAT_PROC=1406") != 1
            or block.count("SCE_PROC_START=1406") != 1
            or block.count("SCE_PROC_COMPLETE=1406") != 1
            or block[-1:] != ["SCE_PROC_COMPLETE=1404"]
            for block in blocks
        ):
            issues.append("merchant callback was not nested inside each 1404 Deal call")
        if len(blocks) == 2 and [
            _dialogues(block) for block in blocks
        ] != [[expected["dialogues"][0]], [expected["dialogues"][1]]]:
            issues.append("dialogues were not paired with their natural merchant calls")
        if expected["input"] == "touch":
            if lines.count("SCE_SHOP_INPUT=TOUCH_CHAT_TAB") != 2 or lines.count(
                "SCE_SHOP_INPUT=TOUCH_CHAT"
            ) != 2:
                issues.append("touch did not select and activate chat twice")
            if not any(
                row["INPUT_TOUCH_DOWN"] == 1
                and row["INPUT_PRESSED_ACTIONS"] in (1, 2, 4, 8)
                for row in inputs
            ):
                issues.append("touch D-pad approach was not recorded")
        else:
            if values.get("SCE_SHOP_MODE", []) != [1, 2, 1, 2] or lines.count(
                "SCE_SHOP_INPUT=PHYSICAL_CHAT"
            ) != 2:
                issues.append("physical buy/sell/chat mode route changed")
            if not any(
                row["INPUT_TOUCH_DOWN"] == 0
                and row["INPUT_RAW_KEYS"] in (1, 2, 4, 8)
                for row in inputs
            ):
                issues.append("physical D-pad approach was not recorded")
    else:
        if any((starts_1404, completes_1404, starts_1406, completes_1406, callbacks)):
            issues.append("hidden merchant procedure or callback executed")
        if any(key in values for key in ("TRIGGER_COUNT", "TRIGGER_KIND", "TRIGGER_INDEX", "TRIGGER_PROC")):
            issues.append("hidden merchant was unexpectedly triggered")
        if _dialogues(lines):
            issues.append("hidden merchant produced dialogue")
        hidden_confirms = [
            row for row in inputs
            if row["INPUT_PRESSED_ACTIONS"] == 16
            and row["INPUT_RAW_KEYS"] == 32
            and row["INPUT_TOUCH_DOWN"] == 0
            and _within_merchant_range(row)
        ]
        if len(hidden_confirms) < 2:
            issues.append("hidden boundary lacked two in-range negative confirmations")

    if any(
        key in values for key in (
            "SCE_SHOP_BUY_ITEM", "SCE_SHOP_BUY_PRICE", "SCE_SHOP_SELL_ITEM",
            "SCE_SHOP_SELL_PRICE", "SCE_SHOP_MONEY",
        )
    ):
        issues.append("chat matrix mutated shop inventory or money")
    if "STARTUP_INPUT_RELEASED=1" not in lines:
        issues.append("startup input release gate was not recorded")
    if "MENU=EXIT" not in lines or values.get("MENU_EXIT_INPUT_RELEASED", [])[-1:] != [1]:
        issues.append("application did not exit through the production menu")
    expected_trigger_count = 2 if active else 0
    expected_trigger_proc = 1404 if active else 0
    if values.get("FINAL_TRIGGER_COUNT", [])[-1:] != [expected_trigger_count] or values.get(
        "FINAL_TRIGGER_PROC", []
    )[-1:] != [expected_trigger_proc] or values.get("FINAL_SCE_STATE", [])[-1:] != [0]:
        issues.append("final trigger or VM state changed")
    if values.get("FINAL_SCE_EXECUTED", [])[-1:] != [int(expected["executed"])] or values.get(
        "FINAL_SCE_COMPLETED", []
    )[-1:] != [int(expected["completed"])]:
        issues.append("final instruction/procedure accounting changed")
    final_contract = (1404, 516, 27) if active else (0, 240, 2)
    if (
        values.get("FINAL_SCE_PROC", [])[-1:],
        values.get("FINAL_SCE_PC", [])[-1:],
        values.get("FINAL_SCE_OPCODE", [])[-1:],
    ) != ([final_contract[0]], [final_contract[1]], [final_contract[2]]):
        issues.append("final SCE location changed")
    if f"FINAL_ROTATION={expected['rotation']}" not in lines:
        issues.append("final rotation changed")
    for key in (
        "AUDIO_WRITE_ERRORS", "SHUTDOWN_MEM_CURRENT", "MEM_FAILED_ALLOCS",
        "MEM_INVALID_FREES",
    ):
        if values.get(key, [])[-1:] != [0]:
            issues.append(f"{key} was not finalized at zero")

    screenshots = []
    if evidence_root is not None:
        for filename in expected["screenshots"]:
            path = evidence_root / filename
            if not path.is_file() or path.stat().st_size == 0:
                issues.append(f"missing or empty screenshot {filename}")
            else:
                screenshots.append(_file_meta(path))
    return {
        "case": name, "status": "pass" if not issues else "fail",
        "issues": issues,
        "story": story, "rotation": expected["rotation"],
        "merchant_active": active, "input_route": expected["input"],
        "log": {key: parsed[key] for key in ("path", "size", "sha256")},
        "trigger_positions": [
            [_signed(row["INPUT_PLAYER_X"]), -_signed(row["INPUT_PLAYER_Z_ABS"])]
            for row in trigger_inputs
        ],
        "screenshots": screenshots,
    }


def build_report(
    source: dict[str, object], evidence_root: Path, bda: Path
) -> dict[str, object]:
    cases = [
        audit_case(
            name, read_log(evidence_root / name / "PAL3PERF.LOG"),
            evidence_root / name,
        )
        for name in CASES
    ]
    return {
        "schema": "pal3-m06-natural-chat-matrix-v1",
        "status": "pass" if source["status"] == "pass" and all(
            case["status"] == "pass" for case in cases
        ) else "fail",
        "source": source, "cases": cases, "bda": _file_meta(bda),
        "coverage": {
            "scene": "M06/1", "role": 11,
            "procedures": [1404, 1406, 1502],
            "story_boundaries": [21499, 21500, 110899, 110900],
            "rotations": ["CW", "CCW"],
            "shop_modes": ["buy", "sell", "talk"],
            "input_routes": ["physical", "touch", "mixed"],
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
    report = build_report(
        source_audit(args.install, args.lzo), args.evidence_root, args.bda
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"M06 natural merchant chat matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
