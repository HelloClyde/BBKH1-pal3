#!/usr/bin/env python3
"""Audit P155's natural M06 dock skip, wait, and Q05 departure routes."""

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
INPUT_FIELDS = (
    "INPUT_PRESSED_ACTIONS", "INPUT_RAW_KEYS", "INPUT_TOUCH_DOWN",
    "INPUT_RAW_X", "INPUT_RAW_Y", "INPUT_POINTER_X", "INPUT_POINTER_Y",
    "INPUT_PLAYER_X", "INPUT_PLAYER_Z_ABS", "INPUT_PLAYER_NAV_LAYER",
)
M06_CPK_SHA256 = "4C2FEAC3FA2C664B91C117AA373258D6CFC6F881A3487B6A1296FBEB72674A8D"
Q05_CPK_SHA256 = "90F48CA6F33CA64D45DF2A11F776CA13A29FEA8F1BA868FC907C73446739E077"
SOURCE_FILES = {
    "m06.sce": (11259, "3D3B4A53FD2585686CF86E70123002B4D8096502EC5E26FD6B8902416F48DA97"),
    "1.scn": (11146, "90FDF771F475D9A1670A67E9AC9E0D35C10A82C2DD46ACBB6007A99042859E6A"),
    "1/1.nav": (99298, "3B21BD1635DD54193E0846E38EECAE35562D968046F6D7FB52DC225E80BD26DD"),
    "q05.sce": (147492, "230FEC39F06EA95CBCC9FC61125C8C7F54E161D7FE9C95B390F8BBBDC9FBD8AF"),
}
PROCEDURES = {
    1602: ("离开蓬莱码头", 1, 33, "965D59AA3F15F083D36AE49930D0D2FEDB7CDA5C0536988E2AA36D85A660C217"),
    1605: ("进入唐家堡码头", 0, 25, "AB8AA3B7EAAEABA7C45240621F6E643A903296E6173901706086C659D52A066D"),
    1004: ("紫萱与两人分开", 1, 382, "421EA7B11EEDE2D9B51B31974C32AB7458448761F28D9EDA878A061AF2213740"),
}
DEPARTURE_PROMPT = "船要出海，准备好了吗？"
Q05_DIALOGUES = (
    "紫萱：\\n这里就是唐家堡了，我要尽快上蜀山，所以只能送你们到这里了。",
    "雪见：\\n紫萱姐姐！我、也想跟你一起上蜀山……",
    "紫萱：\\n不要任性，这很危险的。\\n等蜀山的事情解决了，我和长卿再来看你们，好不好？",
    "雪见：\\n说好了哦！一定要来看我哦！",
    "景天：\\n你……多保重。", "紫萱：\\n好……再会！",
    "雪见：\\n真不晓得什么时候才能再见到紫萱姐……\\n唉，天天都得对着个傻瓜……",
    "景天：\\n你说什么，雪见？能不能大声点儿？", "雪见：\\n……",
    "雪见：\\n喂、喂！！\\n不要看了啦，都走远了！既然依依不舍就跟去啊！",
    "景天：\\n你以为我不想啊？\\n我从小做梦就是拜入蜀山门下，学会御剑飞行，现在虽然学了一点蜀山仙术，可是连蜀山派大门什么样子都没见过，好不容易有这个机会……",
    "雪见：\\n那、那你为什么不去？",
    "景天：\\n还不是因为你～～\\n留你一个人，要是被唐门的人欺负了，谁帮你啊？",
    "雪见：\\n我、我才不用你帮呢……", "景天：\\n现在我们去哪里？",
    "雪见：\\n你在这里等我一下，我进去偷偷看一眼爷爷就走，好不好？",
    "景天：\\n他们不会为难你吗？我跟你一起去吧！",
    "雪见：\\n不要啦！\\n爷爷的房间离后门很近，平常也没有什么人……\\n我小心些，不会被人发现的！一下下就回来！",
    "景天：\\n……这么久了，怎么还不出来？不会有事吧？",
    "景天：\\n哎，花楹～你别随便乱跑啊，要是走丢了，雪见会打死我的……",
    "景天：\\n好吧！我也进去看看！",
)
Q05_DIALOG_PCS = (275, 383, 479, 619, 840, 926, 1248, 1382, 1494, 1642,
                  1758, 1942, 2022, 2172, 5205, 5309, 5403, 5497, 5916,
                  6344, 6550)
CASES = {
    "skip-physical-cw": {"story": 21300, "rotation": "CW", "input": "physical", "branch": "skip"},
    "wait-touch-ccw": {"story": 21500, "rotation": "CCW", "input": "touch", "branch": "wait"},
    "depart-physical-cw": {"story": 21500, "rotation": "CW", "input": "physical", "branch": "depart"},
}


def _sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def _meta(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    return {"path": str(path), "size": len(data), "sha256": _sha(data)}


def _signed(value: int) -> int:
    return value - 0x100000000 if value >= 0x80000000 else value


def _texts(lines: list[str], key: str) -> list[str]:
    return [lines[i + 1] for i, line in enumerate(lines[:-1]) if line == key + "="]


def _inputs(lines: list[str]) -> list[dict[str, int]]:
    records: list[dict[str, int]] = []
    current: dict[str, int] = {}
    start = -1
    for index, line in enumerate(lines):
        match = NUMBER_LINE.fullmatch(line)
        if match is None or match.group(1) not in INPUT_FIELDS:
            continue
        key, value = match.group(1), int(match.group(2))
        if key == INPUT_FIELDS[0]:
            current = {}
            start = index
        current[key] = value
        if all(field in current for field in INPUT_FIELDS):
            current["line_index"] = start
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
    return {"path": str(path), "size": len(data), "sha256": _sha(data),
            "lines": lines, "values": values, "inputs": _inputs(lines)}


def _subsequence(values: list[int], expected: list[int]) -> bool:
    at = 0
    for value in values:
        if at < len(expected) and value == expected[at]:
            at += 1
    return at == len(expected)


def _instruction_hash(procedure: object) -> str:
    rows = [(item.pc, item.name, tuple(item.operands)) for item in procedure.instructions]
    return _sha("\n".join(repr(row) for row in rows).encode("utf-8"))


def _nav_world(layer: object, x: int, z: int) -> tuple[float, float]:
    step_x = (layer.max_coord[0] - layer.min_coord[0]) / (layer.width + 1)
    step_z = (layer.max_coord[2] - layer.min_coord[2]) / (layer.height + 1)
    return layer.min_coord[0] + x * step_x, layer.min_coord[2] + z * step_z


def _nav_distance(layer: object, start: tuple[int, int], goals: set[tuple[int, int]]) -> int | None:
    def valid(point: tuple[int, int]) -> bool:
        x, z = point
        return (0 <= x < layer.width and 0 <= z < layer.height and
                layer.cells[z * layer.width + x].distance_to_border > 0)
    queue = deque([start])
    distances = {start: 0}
    while queue:
        point = queue.popleft()
        if point in goals:
            return distances[point]
        x, z = point
        for neighbor in ((x - 1, z), (x + 1, z), (x, z - 1), (x, z + 1)):
            if valid(neighbor) and neighbor not in distances:
                distances[neighbor] = distances[point] + 1
                queue.append(neighbor)
    return None


def source_audit(install: Path, lzo_path: Path) -> dict[str, object]:
    decoder = LzoDecoder(lzo_path)
    m06_path, q05_path = install / "scene/M06.cpk", install / "scene/Q05.cpk"
    m06, q05 = CpkArchive(m06_path, decoder), CpkArchive(q05_path, decoder)
    data = {"m06.sce": m06.read("m06.sce"), "1.scn": m06.read("1.scn"),
            "1/1.nav": m06.read("1/1.nav"), "q05.sce": q05.read("q05.sce")}
    issues: list[str] = []
    if _sha(m06_path.read_bytes()) != M06_CPK_SHA256:
        issues.append("licensed M06.cpk changed")
    if _sha(q05_path.read_bytes()) != Q05_CPK_SHA256:
        issues.append("licensed Q05.cpk changed")
    files = {}
    for name, (size, digest) in SOURCE_FILES.items():
        files[name] = {"size": len(data[name]), "sha256": _sha(data[name])}
        if files[name] != {"size": size, "sha256": digest}:
            issues.append(f"licensed {name} changed")
    m06_program = decode_sce(read_sce(data["m06.sce"]))
    q05_program = decode_sce(read_sce(data["q05.sce"]))
    m06_procedures = {item.source.proc_id: item for item in m06_program.procedures}
    q05_procedures = {item.source.proc_id: item for item in q05_program.procedures}
    procedures = {1602: m06_procedures.get(1602),
                  1605: q05_procedures.get(1605),
                  1004: q05_procedures.get(1004)}
    rows = []
    for proc_id, (name, locals_count, count, digest) in PROCEDURES.items():
        proc = procedures.get(proc_id)
        row_issues = []
        if proc is None or proc.source.name != name:
            row_issues.append("name changed or procedure missing")
        if proc is None or len(proc.source.local_variables) != locals_count or len(proc.instructions) != count:
            row_issues.append("locals or instruction count changed")
        if proc is None or _instruction_hash(proc) != digest:
            row_issues.append("full instruction sequence changed")
        issues.extend(f"procedure {proc_id}: {item}" for item in row_issues)
        rows.append({"procedure": proc_id, "name": name, "instruction_count": count,
                     "instruction_sha256": digest,
                     "status": "pass" if not row_issues else "fail", "issues": row_issues})
    scene = read_scn(data["1.scn"])
    node = next((item for item in scene.nodes if item.index == 11), None)
    if node is None or not (node.init_active == 1 and node.times == 255 and node.node_type == 0
                            and node.trigger_type == 1 and node.nav_layer == 0
                            and node.sce_proc_id == 1602 and node.nav_trigger_min == (16, 107)
                            and node.nav_trigger_max == (23, 112)):
        issues.append("M06/1 natural node 11 changed")
    layer = read_nav(data["1/1.nav"]).layers[0]
    goals = {(x, z) for x in range(16, 24) for z in range(107, 113)
             if layer.cells[z * layer.width + x].distance_to_border > 0}
    distance = _nav_distance(layer, (28, 92), goals)
    start_world = _nav_world(layer, 28, 92)
    if (layer.width, layer.height) != (76, 129) or distance != 22:
        issues.append("M06/1 authored start-to-node NAV route changed")
    if math.dist(start_world, (130, -139)) > 1.0:
        issues.append("configured range-outside start no longer matches NAV")
    proc1004 = procedures.get(1004)
    by_pc = {} if proc1004 is None else {item.pc: item for item in proc1004.instructions}
    source_dialogues = [by_pc[pc].operands[0] for pc in Q05_DIALOG_PCS if pc in by_pc]
    if source_dialogues != list(Q05_DIALOGUES):
        issues.append("Q05 first-choice licensed dialogue path changed")
    if proc1004 is None or not any(item.pc == 6617 and item.name == "Let" and
                                   tuple(item.operands) == (-32768, 30200)
                                   for item in proc1004.instructions):
        issues.append("Q05 first-choice final story transition changed")
    return {"status": "pass" if not issues else "fail", "issues": issues,
            "archives": {"M06": _meta(m06_path), "Q05": _meta(q05_path)},
            "files": files, "procedures": rows,
            "node": {"index": 11, "procedure": 1602, "nav_min": [16, 107], "nav_max": [23, 112]},
            "nav": {"dimensions": [layer.width, layer.height], "start": [28, 92],
                    "start_world": list(start_world), "shortest_steps": distance},
            "selected_q05_dialogues": source_dialogues, "final_story": 30200}


def audit_case(name: str, parsed: dict[str, object], evidence_root: Path | None = None) -> dict[str, object]:
    expected = CASES[name]
    lines, values, inputs = parsed["lines"], parsed["values"], parsed["inputs"]
    assert isinstance(lines, list) and isinstance(values, dict) and isinstance(inputs, list)
    issues: list[str] = []
    if "PAL3 FOR 9588 P3" not in lines or any(line.startswith("SCE_ERROR") for line in lines):
        issues.append("PAL3 header missing or SCE error recorded")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [expected["story"]]:
        issues.append("initial story value changed")
    if f"AUTOTEST_ROTATION={expected['rotation']}" not in lines or f"FINAL_ROTATION={expected['rotation']}" not in lines:
        issues.append("landscape rotation changed")
    for key in ("AUTOTEST_PROC", "AUTOTEST_AUTO_CONFIRM", "AUTOTEST_FOLLOWUP_PROC"):
        if values.get(key, []) != [0]:
            issues.append(f"{key} was not disabled")
    if any(line.startswith("AUTOTEST_SOURCE_PC=") for line in lines):
        issues.append("source PC injection was present")
    if (values.get("TRIGGER_COUNT") != [1] or values.get("TRIGGER_KIND") != [2]
            or values.get("TRIGGER_INDEX") != [11] or values.get("TRIGGER_PROC") != [1602]):
        issues.append("M06/1 node 11 did not naturally trigger 1602 exactly once")
    positions = [(_signed(row["INPUT_PLAYER_X"]), -_signed(row["INPUT_PLAYER_Z_ABS"])) for row in inputs]
    if (130, -139) not in positions or len(set(positions)) < 4:
        issues.append("range-outside start or live movement positions were missing")
    physical_moves = [row for row in inputs if row["INPUT_TOUCH_DOWN"] == 0 and row["INPUT_RAW_KEYS"] in (1, 2, 4, 8)]
    touch_moves = [row for row in inputs if row["INPUT_TOUCH_DOWN"] == 1 and
                   (row["INPUT_RAW_X"], row["INPUT_RAW_Y"]) in ((52, 19), (53, 20), (9, 58), (99, 58))]
    if expected["input"] == "physical" and not physical_moves:
        issues.append("physical D-pad approach was not recorded")
    if expected["input"] == "touch" and not touch_moves:
        issues.append("CCW touch D-pad approach was not recorded")
    if _texts(lines, "SCE_LOAD_SCENE")[:1] != ["M06"] or _texts(lines, "SCE_LOAD_SUBSCENE")[:1] != ["1"]:
        issues.append("licensed M06/1 source scene was not loaded")
    if values.get("SCE_SCENE_TRIANGLES", [])[:1] != [3404]:
        issues.append("licensed M06/1 scene identity changed")
    branch = expected["branch"]
    dialogs = _texts(lines, "SCE_DIALOG")
    loads = _texts(lines, "SCE_LOAD_SCENE")
    starts, completes = values.get("SCE_PROC_START", []), values.get("SCE_PROC_COMPLETE", [])
    if branch == "skip":
        if dialogs or values.get("SCE_DIALOG_OPTIONS") or "q05" in loads:
            issues.append("21300 skip branch displayed UI or loaded Q05")
        if starts.count(1602) != 1 or completes.count(1602) != 1:
            issues.append("skip 1602 lifecycle changed")
    elif branch == "wait":
        if dialogs != [DEPARTURE_PROMPT] or values.get("SCE_DIALOG_OPTIONS") != [2] or values.get("SCE_DIALOG_SELECTION") != [1]:
            issues.append("retail wait prompt or second-option selection changed")
        if "q05" in loads or completes.count(1602) != 1 or "SCE_ROLE_PATH=COMPLETE" not in lines:
            issues.append("wait branch loaded Q05 or failed to return on M06")
        if not any(row["INPUT_TOUCH_DOWN"] == 1 and 138 <= row["INPUT_RAW_X"] <= 148
                   and 155 <= row["INPUT_RAW_Y"] <= 165 and
                   155 <= row["INPUT_POINTER_X"] <= 165 and 91 <= row["INPUT_POINTER_Y"] <= 101
                   for row in inputs):
            issues.append("CCW second-row raw touch was not recorded")
    else:
        if dialogs != [DEPARTURE_PROMPT, *Q05_DIALOGUES]:
            issues.append("licensed departure/Q05 first-choice dialogue path changed")
        if values.get("SCE_DIALOG_OPTIONS") != [2, 3] or values.get("SCE_DIALOG_SELECTION") != [0, 0]:
            issues.append("departure and Q05 first-option selections changed")
        if values.get("SCE_DIALOG_PAGE") != [1, 1] or _texts(lines, "SCE_NOTE") != ["一个时辰之后"]:
            issues.append("Q05 dialogue paging or elapsed-time note changed")
        if not _subsequence(starts, [1602, 1605, 1004]) or not _subsequence(completes, [1004, 1605, 1602]):
            issues.append("1602 -> 1605 -> 1004 nesting or unwind changed")
        if loads[-1:] != ["q05"] or values.get("SCE_SCENE_TRIANGLES", [])[-1:] != [27426]:
            issues.append("licensed Q05/q05 scene was not loaded")
        if values.get("FINAL_SCE_EXECUTED", [])[-1:] != [417] or values.get("FINAL_SCE_COMPLETED", [])[-1:] != [8]:
            issues.append("full Q05 instruction/procedure accounting changed")
        if not values.get("AUDIO_BLOCKS") or values["AUDIO_BLOCKS"][-1] == 0:
            issues.append("Q05 licensed audio did not stream")
    if (values.get("FINAL_TRIGGER_COUNT", [])[-1:] != [1]
            or values.get("FINAL_TRIGGER_PROC", [])[-1:] != [1602]
            or values.get("FINAL_SCE_STATE", [])[-1:] != [0]):
        issues.append("final trigger or VM state changed")
    if "STARTUP_INPUT_RELEASED=1" not in lines or "MENU=EXIT" not in lines or values.get("MENU_EXIT_INPUT_RELEASED", [])[-1:] != [1]:
        issues.append("startup or production menu release/exit failed")
    for key in ("AUDIO_WRITE_ERRORS", "SHUTDOWN_MEM_CURRENT", "MEM_FAILED_ALLOCS", "MEM_INVALID_FREES"):
        if values.get(key, [])[-1:] != [0]:
            issues.append(f"{key} was not finalized at zero")
    screenshots = []
    if evidence_root is not None:
        required = ["source.png", "dock-trigger.png", "result.png", "firmware.png"]
        if branch != "skip":
            required += ["departure-prompt.png", "departure-options.png"]
        for filename in required:
            path = evidence_root / filename
            if not path.is_file() or path.stat().st_size == 0:
                issues.append(f"missing screenshot {filename}")
            else:
                screenshots.append(_meta(path))
        if branch == "depart":
            if len(list(evidence_root.glob("dialog-*.png"))) < 21 or len(list(evidence_root.glob("page-*.png"))) < 2:
                issues.append("full Q05 dialogue/page screenshots were not retained")
    return {"case": name, "status": "pass" if not issues else "fail", "issues": issues,
            "branch": branch, "story": expected["story"], "rotation": expected["rotation"],
            "input_route": expected["input"], "dialogues": len(dialogs),
            "log": {key: parsed[key] for key in ("path", "size", "sha256")},
            "screenshots": screenshots}


def build_report(source: dict[str, object], evidence_root: Path, bda: Path) -> dict[str, object]:
    cases = [audit_case(name, read_log(evidence_root / name / "PAL3PERF.LOG"), evidence_root / name) for name in CASES]
    return {"schema": "pal3-m06-natural-dock-matrix-v1",
            "status": "pass" if source["status"] == "pass" and all(case["status"] == "pass" for case in cases) else "fail",
            "source": source, "cases": cases, "bda": _meta(bda),
            "coverage": {"source": "M06/1", "target": "Q05/q05", "node": 11,
                         "procedures": [1602, 1605, 1004], "stories": [21300, 21500, 30200],
                         "branches": ["skip", "wait", "depart"], "rotations": ["CW", "CCW"],
                         "inputs": ["physical D-pad", "touch D-pad", "physical confirm"]}}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--lzo", type=Path, required=True)
    parser.add_argument("--evidence-root", type=Path, required=True)
    parser.add_argument("--bda", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = build_report(source_audit(args.install, args.lzo), args.evidence_root, args.bda)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"M06 natural dock matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
