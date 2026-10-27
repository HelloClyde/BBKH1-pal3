#!/usr/bin/env python3
"""Audit P156's natural Q05 30200 -> 30400 -> M01 main-story chain."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
from collections import deque
from pathlib import Path

from pal3_formats import CpkArchive, LzoDecoder, read_nav, read_sce, read_scn
from pal3_sce import decode_sce


LOG_SIZE = 131072
Q05_CPK_SHA256 = "90F48CA6F33CA64D45DF2A11F776CA13A29FEA8F1BA868FC907C73446739E077"
SOURCE_FILES = {
    "q05.sce": (147492, "230FEC39F06EA95CBCC9FC61125C8C7F54E161D7FE9C95B390F8BBBDC9FBD8AF"),
    "q05.scn": (47966, "4C00AB054476261B44CD28EAA2131E1DF083BB07393764C7D7DE389B62BE96E6"),
    "n05.scn": (2138, "D7BD8C4E5118A01B157D52132380F68646B9E8B14DDC27163A59D80CBD286B33"),
    "q05/q05.nav": (577204, "695A918530B9CAD9ECC279A1F9D920FE953760A64736017987CC6243DFA47567"),
    "n05/n05.nav": (13026, "A6A8B2AA85A0CC6227CD0569A2A06347370AE4371D99FC15DB0EBF228527119F"),
}
PROCEDURES = {
    509: (173, "20B0778B519E845BEB7E6B82A5CCD69C3FC4BE11EA4D429A34FE6BD660AC6A67"),
    510: (6, "51FE857EAFAD272EA0DF93C7CC6139421E73382F18AD3AD42ED25C6079E620AD"),
    1011: (54, "A64E69485A88F20E4C1059FCA21E8482EC4920995CFA17E554F6ADB3373F1D1B"),
    1003: (85, "9296B3B3424F211782DEDA0A2D0CD77CE1D7E6D99342EA6B1D6AB4063F205D8E"),
    2015: (87, "7A0F8CD649C586C1216C6E22B921FD5CD3A911CD363291FAF9345D8AABF8E684"),
}
NODES = {
    ("q05", 3): (14, 3, 509, (60, 208), (63, 210)),
    ("n05", 1): (0, 1, 510, (42, 14), (44, 19)),
    ("q05", 54): (0, 1, 1011, (54, 279), (67, 283)),
    ("q05", 36): (0, 1, 1003, (48, 297), (71, 299)),
    ("q05", 27): (0, 1, 2015, (45, 310), (83, 317)),
}
ROUTES = (
    ("q05", (150, 60), (60, 208, 63, 210), 241, "P155 provenance"),
    ("q05", (60, 211), (60, 208, 63, 210), 1, "P156 fixture"),
    ("n05", (29, 15), (42, 14, 44, 19), 13, "509 landing to 510"),
    ("q05", (62, 212), (54, 279, 67, 283), 67, "510 landing to 1011"),
    ("q05", (61, 294), (48, 297, 71, 299), 3, "1011 exit to unavoidable node 36"),
    ("q05", (61, 299), (45, 310, 83, 317), 11, "node 36 to 2015"),
)
NUMBER_LINE = re.compile(r"^([A-Z0-9_]+)=(\d+)$")
INPUT_FIELDS = (
    "INPUT_PRESSED_ACTIONS", "INPUT_RAW_KEYS", "INPUT_TOUCH_DOWN",
    "INPUT_RAW_X", "INPUT_RAW_Y", "INPUT_POINTER_X", "INPUT_POINTER_Y",
    "INPUT_PLAYER_X", "INPUT_PLAYER_Z_ABS", "INPUT_PLAYER_NAV_LAYER",
)


def _sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def _meta(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    return {"path": str(path), "size": len(data), "sha256": _sha(data)}


def _instruction_hash(procedure: object) -> str:
    rows = [(item.pc, item.name, tuple(item.operands)) for item in procedure.instructions]
    return _sha("\n".join(repr(row) for row in rows).encode("utf-8"))


def _texts(lines: list[str], key: str) -> list[str]:
    return [lines[i + 1] for i, line in enumerate(lines[:-1]) if line == key + "="]


def _subsequence(values: list[int], expected: list[int]) -> bool:
    at = 0
    for value in values:
        if at < len(expected) and value == expected[at]:
            at += 1
    return at == len(expected)


def _inputs(lines: list[str]) -> list[dict[str, int]]:
    records: list[dict[str, int]] = []
    current: dict[str, int] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match is None or match.group(1) not in INPUT_FIELDS:
            continue
        key, value = match.group(1), int(match.group(2))
        if key == INPUT_FIELDS[0]:
            current = {}
        current[key] = value
        if all(field in current for field in INPUT_FIELDS):
            records.append(current)
            current = {}
    return records


def read_log(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    first_nul = data.find(b"\0")
    used = data if first_nul < 0 else data[:first_nul]
    padding_clean = first_nul < 0 or not data[first_nul:].strip(b"\0")
    lines = used.decode("utf-8").splitlines()
    values: dict[str, list[int]] = {}
    for line in lines:
        match = NUMBER_LINE.fullmatch(line)
        if match:
            values.setdefault(match.group(1), []).append(int(match.group(2)))
    return {
        "path": str(path), "size": len(data), "used": len(used),
        "sha256": _sha(data), "padding_clean": padding_clean,
        "lines": lines, "values": values, "inputs": _inputs(lines),
    }


def _nav_distance(layer: object, start: tuple[int, int], bounds: tuple[int, int, int, int]) -> int | None:
    def valid(point: tuple[int, int]) -> bool:
        x, z = point
        return (0 <= x < layer.width and 0 <= z < layer.height and
                layer.cells[z * layer.width + x].distance_to_border > 0)
    minimum_x, minimum_z, maximum_x, maximum_z = bounds
    goals = {(x, z) for z in range(minimum_z, maximum_z + 1)
             for x in range(minimum_x, maximum_x + 1) if valid((x, z))}
    if not valid(start):
        return None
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
    archive_path = install / "scene/Q05.cpk"
    archive = CpkArchive(archive_path, LzoDecoder(lzo_path))
    blobs = {name: archive.read(name) for name in SOURCE_FILES}
    issues: list[str] = []
    if _sha(archive_path.read_bytes()) != Q05_CPK_SHA256:
        issues.append("licensed Q05.cpk changed")
    files = {}
    for name, expected in SOURCE_FILES.items():
        files[name] = {"size": len(blobs[name]), "sha256": _sha(blobs[name])}
        if (files[name]["size"], files[name]["sha256"]) != expected:
            issues.append(f"licensed {name} changed")

    program = decode_sce(read_sce(blobs["q05.sce"]))
    by_id = {item.source.proc_id: item for item in program.procedures}
    procedure_rows = []
    for procedure_id, (count, digest) in PROCEDURES.items():
        procedure = by_id.get(procedure_id)
        row_issues = []
        if procedure is None or len(procedure.instructions) != count:
            row_issues.append("instruction count changed or procedure missing")
        if procedure is None or _instruction_hash(procedure) != digest:
            row_issues.append("full instruction sequence changed")
        issues.extend(f"procedure {procedure_id}: {item}" for item in row_issues)
        procedure_rows.append({"procedure": procedure_id, "instruction_count": count,
                               "instruction_sha256": digest,
                               "status": "pass" if not row_issues else "fail"})
    semantic = {
        509: (("Let", (-32768, 30300)), ("LoadScene", ("Q05", "n05"))),
        510: (("LoadScene", ("Q05", "q05")), ("RoleSetPos", (-1, 62, 212))),
        1011: (("Let", (-32768, 30400)),),
        2015: (("LoadScene", ("M01", "1")), ("RoleSetPos", (-1, 194, 265))),
    }
    for procedure_id, expected_rows in semantic.items():
        actual = {(item.name, tuple(item.operands)) for item in by_id[procedure_id].instructions}
        if any(row not in actual for row in expected_rows):
            issues.append(f"procedure {procedure_id} story/scene semantics changed")

    scenes = {"q05": read_scn(blobs["q05.scn"]), "n05": read_scn(blobs["n05.scn"])}
    node_rows = []
    for (subscene, index), expected in NODES.items():
        node = next((item for item in scenes[subscene].nodes if item.index == index), None)
        actual = None if node is None else (
            node.node_type, node.trigger_type, node.sce_proc_id,
            node.nav_trigger_min, node.nav_trigger_max,
        )
        ok = (actual == expected and node is not None and node.init_active == 1
              and node.times == 255 and node.nav_layer == 0)
        if not ok:
            issues.append(f"{subscene} node {index} changed")
        node_rows.append({"subscene": subscene, "index": index,
                          "procedure": expected[2], "nav_min": list(expected[3]),
                          "nav_max": list(expected[4]), "status": "pass" if ok else "fail"})

    navs = {"q05": read_nav(blobs["q05/q05.nav"]).layers[0],
            "n05": read_nav(blobs["n05/n05.nav"]).layers[0]}
    if (navs["q05"].width, navs["q05"].height) != (217, 321):
        issues.append("Q05/q05 NAV dimensions changed")
    if (navs["n05"].width, navs["n05"].height) != (46, 34):
        issues.append("Q05/n05 NAV dimensions changed")
    route_rows = []
    for subscene, start, bounds, expected_distance, label in ROUTES:
        distance = _nav_distance(navs[subscene], start, bounds)
        if distance != expected_distance:
            issues.append(f"{label} NAV distance changed")
        route_rows.append({"label": label, "subscene": subscene,
                           "start": list(start), "bounds": list(bounds),
                           "shortest_steps": distance, "expected_steps": expected_distance})
    return {"status": "pass" if not issues else "fail", "issues": issues,
            "archive": _meta(archive_path), "files": files,
            "procedures": procedure_rows, "nodes": node_rows, "routes": route_rows}


def audit_case(parsed: dict[str, object], evidence_root: Path | None = None) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    inputs = parsed["inputs"]
    assert isinstance(lines, list) and isinstance(values, dict) and isinstance(inputs, list)
    issues: list[str] = []
    if parsed["size"] != LOG_SIZE or not parsed["padding_clean"]:
        issues.append("128 KiB log size or zero padding changed")
    if "PAL3 FOR 9588 P3" not in lines or any(
            line.startswith(("SCE_ERROR", "ASSET_LOAD=FAILED")) for line in lines):
        issues.append("PAL3 header missing or runtime error recorded")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [30200]:
        issues.append("initial story was not 30200")
    for key in ("AUTOTEST_PROC", "AUTOTEST_AUTO_CONFIRM", "AUTOTEST_FOLLOWUP_PROC"):
        if values.get(key) != [0]:
            issues.append(f"{key} was not disabled")
    if any(line.startswith("AUTOTEST_SOURCE_PC=") for line in lines):
        issues.append("source-PC injection was present")
    natural_procedures = [509, 510, 1011, 1003, 2015]
    if values.get("TRIGGER_PROC") != natural_procedures:
        issues.append(
            "natural trigger sequence was not "
            "509 -> 510 -> 1011 -> 1003 -> 2015"
        )
    if values.get("TRIGGER_INDEX") != [3, 1, 54, 36, 27]:
        issues.append("natural trigger node sequence changed")
    starts = values.get("SCE_PROC_START", [])
    completes = values.get("SCE_PROC_COMPLETE", [])
    if not _subsequence(starts, natural_procedures) or not _subsequence(
            completes, natural_procedures):
        issues.append("main procedure lifecycle did not complete in order")
    for procedure_id in natural_procedures:
        if starts.count(procedure_id) != 1 or completes.count(procedure_id) != 1:
            issues.append(f"procedure {procedure_id} did not run exactly once")
    dialogs = _texts(lines, "SCE_DIALOG")
    if len(dialogs) != 33:
        issues.append("licensed 509/1011 dialogue count changed")
    load_scenes = _texts(lines, "SCE_LOAD_SCENE")
    load_subscenes = _texts(lines, "SCE_LOAD_SUBSCENE")
    loads = list(zip(load_scenes, load_subscenes))
    expected_loads = [
        ("Q05", "q05"), ("Q05", "n05"),
        ("Q05", "q05"), ("M01", "1"),
    ]
    if loads != expected_loads:
        issues.append("Q05/n05/q05/M01 scene chain changed")
    triangles = values.get("SCE_SCENE_TRIANGLES", [])
    if 27426 not in triangles or triangles[-1:] != [34324]:
        issues.append("licensed Q05 or M01 scene identity changed")
    if "AUTOTEST_ROTATION=CW" not in lines or "FINAL_ROTATION=CW" not in lines:
        issues.append("landscape CW rotation changed")
    if not any(row["INPUT_TOUCH_DOWN"] == 1 for row in inputs):
        issues.append("touch confirmation was not recorded")
    if not any(row["INPUT_TOUCH_DOWN"] == 0 and row["INPUT_RAW_KEYS"] != 0 for row in inputs):
        issues.append("physical D-pad/confirmation was not recorded")
    if (values.get("FINAL_TRIGGER_COUNT", [])[-1:] != [5]
            or values.get("FINAL_TRIGGER_PROC", [])[-1:] != [2015]
            or values.get("FINAL_SCE_STATE", [])[-1:] != [0]):
        issues.append("final trigger or VM state changed")
    if "MENU=EXIT" not in lines or values.get("MENU_EXIT_INPUT_RELEASED", [])[-1:] != [1]:
        issues.append("production menu exit was not clean")
    for key in ("AUDIO_WRITE_ERRORS", "SHUTDOWN_MEM_CURRENT", "MEM_FAILED_ALLOCS", "MEM_INVALID_FREES"):
        if values.get(key, [])[-1:] != [0]:
            issues.append(f"{key} was not finalized at zero")
    screenshots = []
    if evidence_root is not None:
        required = ("source-q05-30200.png", "natural-proc509.png", "natural-proc510.png",
                    "natural-proc1011.png", "natural-proc2015.png",
                    "result-m01-bishan.png", "firmware.png")
        for filename in required:
            path = evidence_root / filename
            if not path.is_file() or path.stat().st_size == 0:
                issues.append(f"missing screenshot {filename}")
            else:
                screenshots.append(_meta(path))
        if len(list(evidence_root.glob("p509-dialog-*.png"))) < 25:
            issues.append("509 dialogue screenshots are incomplete")
        if len(list(evidence_root.glob("p1011-dialog-*.png"))) < 8:
            issues.append("1011 dialogue screenshots are incomplete")
    return {"case": "hall-to-bishan-mixed-cw",
            "status": "pass" if not issues else "fail", "issues": issues,
            "dialogues": len(dialogs), "loads": loads,
            "log": {key: parsed[key] for key in ("path", "size", "used", "sha256")},
            "screenshots": screenshots}


def build_report(source: dict[str, object], evidence_root: Path, bda: Path) -> dict[str, object]:
    root = evidence_root / "hall-to-bishan-mixed-cw"
    case = audit_case(read_log(root / "PAL3PERF.LOG"), root)
    status = "pass" if source["status"] == "pass" and case["status"] == "pass" else "fail"
    return {"schema": "pal3-q05-natural-main-matrix-v1", "status": status,
            "source": source, "case": case, "bda": _meta(bda),
            "coverage": {"story": [30200, 30300, 30400],
                         "procedures": [509, 510, 1011, 1003, 2015],
                         "target": "M01/1", "rotation": "CW",
                         "inputs": ["touch confirm", "physical D-pad", "physical confirm"]}}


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
    print(f"Q05 natural main matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
