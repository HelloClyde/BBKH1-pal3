#!/usr/bin/env python3
"""Audit P157's natural M01 30400 -> Q01/x 30500 main-story chain."""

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
ARCHIVES = {
    "M01": (11100753, "D7F49D9E3D5A1BD73CF9568C544E6DEC6536B4A4122A5EB39BCB9D3DBD8B9C67"),
    "Q01": (96691705, "EA17729E0D978574F43FD74BE542555B2FAF77802F2C61473213B52B415552CE"),
    "Q05": (19735735, "90F48CA6F33CA64D45DF2A11F776CA13A29FEA8F1BA868FC907C73446739E077"),
}
SOURCE_FILES = {
    ("M01", "m01.sce"): (5542, "3776FA7887E750E7EB514F000226D0FAD66FC2FD46202D82208E2DACC2220FD2"),
    ("M01", "1.scn"): (47418, "F466CBD654436CA656629F4D80FDD8974E2C9513B2490BD99B82F66AC9D99F24"),
    ("M01", "1/1.nav"): (665812, "CCB27EBBAD88C20F35D5670103509DC151467FC8365507E698D19D301E8A6322"),
    ("Q01", "q01.sce"): (287637, "D80A836050A5F60F0793314F009FE85180480DAF6872A365E823A13496C36FE4"),
    ("Q01", "x.scn"): (24642, "DAA49E67B777FDB063E9DAB50B7392B2A5723FF8EB75831B48EA9DB1668BC8B5"),
    ("Q01", "x/x.nav"): (891578, "06207A3D39D38485055C4D93C2D136412B1118D33E9A4E0A3BDE462BFE21B6E1"),
    ("Q05", "q05.sce"): (147492, "230FEC39F06EA95CBCC9FC61125C8C7F54E161D7FE9C95B390F8BBBDC9FBD8AF"),
}
PROCEDURES = {
    ("M01", 1001): (66, "9021D4A83E7C58859BC3FEE6503ABFF88BDCA185CAE72092B7D3340812C38C6E"),
    ("M01", 2002): (57, "463A3974CCA8A4D93211AD4984ED26580B69DA764EBAA7A0E46113DBE2F381E1"),
    ("Q01", 1512): (36, "35117D7BFF7623314151CA8C4638587689EC9BF0D0815FE0D4A1C78330E143B2"),
    ("Q05", 2015): (87, "7A0F8CD649C586C1216C6E22B921FD5CD3A911CD363291FAF9345D8AABF8E684"),
}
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
    return [lines[index + 1] for index, line in enumerate(lines[:-1]) if line == key + "="]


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


def _valid(layer: object, point: tuple[int, int], forbidden: set[tuple[int, int]]) -> bool:
    x, z = point
    return (
        0 <= x < layer.width and 0 <= z < layer.height
        and point not in forbidden
        and layer.cells[z * layer.width + x].distance_to_border != 0
    )


def _nav_distance(
    layer: object, start: tuple[int, int], goals: set[tuple[int, int]],
    forbidden: set[tuple[int, int]] | None = None,
) -> tuple[int | None, int]:
    blocked = set() if forbidden is None else forbidden
    if not _valid(layer, start, blocked):
        return None, 0
    queue = deque([start])
    distances = {start: 0}
    while queue:
        point = queue.popleft()
        if point in goals:
            return distances[point], len(distances)
        x, z = point
        for neighbor in ((x - 1, z), (x + 1, z), (x, z - 1), (x, z + 1)):
            if _valid(layer, neighbor, blocked) and neighbor not in distances:
                distances[neighbor] = distances[point] + 1
                queue.append(neighbor)
    return None, len(distances)


def source_audit(install: Path, lzo_path: Path) -> dict[str, object]:
    decoder = LzoDecoder(lzo_path)
    archives: dict[str, CpkArchive] = {}
    archive_rows: dict[str, dict[str, object]] = {}
    blobs: dict[tuple[str, str], bytes] = {}
    issues: list[str] = []
    for scene, expected in ARCHIVES.items():
        path = install / "scene" / f"{scene}.cpk"
        archives[scene] = CpkArchive(path, decoder)
        archive_rows[scene] = _meta(path)
        if (path.stat().st_size, archive_rows[scene]["sha256"]) != expected:
            issues.append(f"licensed {scene}.cpk changed")
    file_rows = []
    for key, expected in SOURCE_FILES.items():
        scene, name = key
        data = archives[scene].read(name)
        blobs[key] = data
        row = {"scene": scene, "name": name, "size": len(data), "sha256": _sha(data)}
        if (row["size"], row["sha256"]) != expected:
            issues.append(f"licensed {scene}/{name} changed")
        file_rows.append(row)

    programs = {
        scene: decode_sce(read_sce(blobs[(scene, scene.lower() + ".sce")]))
        for scene in ("M01", "Q01", "Q05")
    }
    by_scene = {
        scene: {item.source.proc_id: item for item in program.procedures}
        for scene, program in programs.items()
    }
    procedure_rows = []
    for (scene, procedure_id), (count, digest) in PROCEDURES.items():
        procedure = by_scene[scene].get(procedure_id)
        row_issues = []
        if procedure is None or len(procedure.instructions) != count:
            row_issues.append("instruction count changed or procedure missing")
        if procedure is None or _instruction_hash(procedure) != digest:
            row_issues.append("full instruction sequence changed")
        issues.extend(f"{scene} procedure {procedure_id}: {item}" for item in row_issues)
        procedure_rows.append({
            "scene": scene, "procedure": procedure_id,
            "instruction_count": count, "instruction_sha256": digest,
            "status": "pass" if not row_issues else "fail",
        })

    semantic = {
        ("Q05", 2015): (
            ("LoadScene", ("M01", "1")), ("RoleSetPos", (-1, 194, 265)),
        ),
        ("M01", 2002): (
            ("EQ", (-32768, 30400)), ("LoadScene", ("Q01", "x")),
            ("RoleSetPos", (-1, 14, 45)), ("Let", (-32768, 30500)),
        ),
    }
    for key, expected_rows in semantic.items():
        procedure = by_scene[key[0]][key[1]]
        actual = {(item.name, tuple(item.operands)) for item in procedure.instructions}
        if any(row not in actual for row in expected_rows):
            issues.append(f"{key[0]} procedure {key[1]} story/scene semantics changed")

    m01_scene = read_scn(blobs[("M01", "1.scn")])
    expected_nodes = {
        28: (0, 1, 1001, (229, 48), (232, 73)),
        12: (0, 1, 2002, (239, -5), (260, 33)),
    }
    node_rows = []
    nodes = {item.index: item for item in m01_scene.nodes}
    for index, expected in expected_nodes.items():
        node = nodes.get(index)
        actual = None if node is None else (
            node.node_type, node.trigger_type, node.sce_proc_id,
            node.nav_trigger_min, node.nav_trigger_max,
        )
        ok = (
            actual == expected and node is not None and node.init_active == 1
            and node.times == 255 and node.nav_layer == 0
        )
        if not ok:
            issues.append(f"M01/1 node {index} changed")
        node_rows.append({
            "index": index, "procedure": expected[2],
            "nav_min": list(expected[3]), "nav_max": list(expected[4]),
            "status": "pass" if ok else "fail",
        })

    layer = read_nav(blobs[("M01", "1/1.nav")]).layers[0]
    node12_cells = {
        (x, z) for z in range(0, 34) for x in range(239, 261)
        if _valid(layer, (x, z), set())
    }
    node28_cells = {
        (x, z) for z in range(48, 74) for x in range(229, 233)
    }
    distance, visited = _nav_distance(layer, (194, 265), node12_cells)
    bypass_distance, bypass_visited = _nav_distance(
        layer, (194, 265), node12_cells, node28_cells
    )
    if (layer.width, layer.height) != (261, 293) or distance != 295:
        issues.append("M01/1 authored landing-to-node-12 route changed")
    if bypass_distance is not None:
        issues.append("M01/1 node 28 unexpectedly became bypassable")

    q01_layer = read_nav(blobs[("Q01", "x/x.nav")]).layers[0]
    q01_scene = read_scn(blobs[("Q01", "x.scn")])
    landing = q01_layer.cells[45 * q01_layer.width + 14].distance_to_border
    if (q01_layer.width, q01_layer.height) != (374, 292) or landing == 0:
        issues.append("Q01/x retail landing changed or is not walkable")
    if len(q01_scene.roles) != 17:
        issues.append("Q01/x retail role count changed")

    return {
        "status": "pass" if not issues else "fail", "issues": issues,
        "archives": archive_rows, "files": file_rows,
        "procedures": procedure_rows, "nodes": node_rows,
        "route": {
            "start": [194, 265], "target_node": 12,
            "shortest_steps": distance, "visited_cells": visited,
            "mandatory_node": 28, "bypass_steps": bypass_distance,
            "bypass_reachable_cells": bypass_visited,
        },
        "target": {
            "scene": "Q01", "subscene": "x", "landing": [14, 45],
            "landing_distance_to_border": landing, "roles": len(q01_scene.roles),
        },
    }


def audit_case(parsed: dict[str, object], evidence_root: Path | None = None) -> dict[str, object]:
    lines = parsed["lines"]
    values = parsed["values"]
    inputs = parsed["inputs"]
    assert isinstance(lines, list) and isinstance(values, dict) and isinstance(inputs, list)
    issues: list[str] = []
    if parsed["size"] != LOG_SIZE or not parsed["padding_clean"]:
        issues.append("128 KiB log size or zero padding changed")
    if "PAL3 FOR 9588 P3" not in lines or any(
        line.startswith(("SCE_ERROR", "ASSET_LOAD=FAILED")) for line in lines
    ):
        issues.append("PAL3 header missing or runtime error recorded")
    if values.get("AUTOTEST_GLOBAL_VALUE", [])[:1] != [30400]:
        issues.append("initial story was not 30400")
    for key in ("AUTOTEST_PROC", "AUTOTEST_AUTO_CONFIRM", "AUTOTEST_FOLLOWUP_PROC"):
        if values.get(key) != [0]:
            issues.append(f"{key} was not disabled")
    if any(line.startswith("AUTOTEST_SOURCE_PC=") for line in lines):
        issues.append("source-PC injection was present")
    if values.get("AUTOTEST_PLAYER_X", [])[:1] != [489] or values.get(
        "AUTOTEST_PLAYER_Z", []
    )[:1] != [1422]:
        issues.append("M01/1 authored landing checkpoint changed")

    expected_indexes = [63, 67, 68, 67, 68, 65, 28, 12]
    expected_procedures = [0, 0, 0, 0, 0, 0, 1001, 2002]
    if values.get("TRIGGER_COUNT") != list(range(1, 9)):
        issues.append("natural trigger count was not contiguous 1..8")
    if values.get("TRIGGER_KIND") != [2] * 8:
        issues.append("natural triggers were not authored nodes")
    if values.get("TRIGGER_INDEX") != expected_indexes:
        issues.append("natural M01 trigger node sequence changed")
    if values.get("TRIGGER_PROC") != expected_procedures:
        issues.append("natural M01 procedure sequence changed")
    starts = values.get("SCE_PROC_START", [])
    completes = values.get("SCE_PROC_COMPLETE", [])
    for procedure_id in (1001, 2002, 1512):
        if starts.count(procedure_id) != 1 or completes.count(procedure_id) != 1:
            issues.append(f"procedure {procedure_id} did not run exactly once")
    if starts.index(1001) > starts.index(2002) if 1001 in starts and 2002 in starts else True:
        issues.append("mandatory procedure 1001 did not precede 2002")

    loads = list(zip(_texts(lines, "SCE_LOAD_SCENE"), _texts(lines, "SCE_LOAD_SUBSCENE")))
    if loads != [("M01", "1"), ("Q01", "x")]:
        issues.append("M01/1 to Q01/x scene chain changed")
    if values.get("SCE_SCENE_TRIANGLES") != [34324, 13078]:
        issues.append("licensed M01/1 or Q01/x triangle identity changed")
    if values.get("SCE_SCENE_NPCS") != [18, 17]:
        issues.append("licensed M01/1 or Q01/x role identity changed")
    if values.get("SCE_SCENE_INITIALIZER") != [1502, 1512]:
        issues.append("M01/1 or Q01/x initializer sequence changed")
    if len(_texts(lines, "SCE_NOTE")) != 1 or len(_texts(lines, "SCE_DIALOG")) != 1:
        issues.append("licensed proc2002 note/dialogue count changed")

    first_modal = next(
        (
            index for index, row in enumerate(inputs)
            if row["INPUT_PRESSED_ACTIONS"] == 16
        ),
        len(inputs),
    )
    movement = inputs[:first_modal]
    if len(movement) < 250 or any(row["INPUT_TOUCH_DOWN"] for row in movement):
        issues.append("long M01 route was not physical-D-pad-only")
    if not any(row["INPUT_RAW_KEYS"] in (8, 10) for row in movement):
        issues.append("M01 northward physical key/chord was not recorded")
    if not any(
        row["INPUT_PRESSED_ACTIONS"] == 16
        and row["INPUT_TOUCH_DOWN"] == 1
        and row["INPUT_RAW_X"] == 181 and row["INPUT_RAW_Y"] == 33
        for row in inputs
    ):
        issues.append("CW touch confirmation was not recorded")
    if not any(
        row["INPUT_PRESSED_ACTIONS"] == 16
        and row["INPUT_TOUCH_DOWN"] == 0 and row["INPUT_RAW_KEYS"] == 32
        for row in inputs
    ):
        issues.append("physical confirmation was not recorded")
    if "AUTOTEST_ROTATION=CW" not in lines or "FINAL_ROTATION=CW" not in lines:
        issues.append("landscape CW rotation changed")
    if (
        values.get("FINAL_TRIGGER_COUNT", [])[-1:] != [8]
        or values.get("FINAL_TRIGGER_PROC", [])[-1:] != [2002]
        or values.get("FINAL_SCE_STATE", [])[-1:] != [0]
        or values.get("FINAL_SCE_PC", [])[-1:] != [705]
    ):
        issues.append("final trigger, VM state, or proc2002 PC changed")
    if "MENU=EXIT" not in lines or values.get("MENU_EXIT_INPUT_RELEASED", [])[-1:] != [1]:
        issues.append("production menu exit was not clean")
    for key in ("AUDIO_WRITE_ERRORS", "SHUTDOWN_MEM_CURRENT", "MEM_FAILED_ALLOCS", "MEM_INVALID_FREES"):
        if values.get(key, [])[-1:] != [0]:
            issues.append(f"{key} was not finalized at zero")

    screenshots = []
    if evidence_root is not None:
        required = (
            "source-m01-30400.png", "natural-proc2002.png",
            "p2002-note-01.png", "p2002-dialog-01.png",
            "result-q01-yuzhou-30500.png", "firmware.png",
        )
        for filename in required:
            path = evidence_root / filename
            if not path.is_file() or path.stat().st_size == 0:
                issues.append(f"missing screenshot {filename}")
            else:
                screenshots.append(_meta(path))
    return {
        "case": "bishan-to-yuzhou-mixed-cw",
        "status": "pass" if not issues else "fail", "issues": issues,
        "loads": loads, "trigger_nodes": values.get("TRIGGER_INDEX", []),
        "trigger_procedures": values.get("TRIGGER_PROC", []),
        "dialogues": len(_texts(lines, "SCE_DIALOG")),
        "log": {key: parsed[key] for key in ("path", "size", "used", "sha256")},
        "screenshots": screenshots,
    }


def build_report(source: dict[str, object], evidence_root: Path, bda: Path) -> dict[str, object]:
    root = evidence_root / "bishan-to-yuzhou-mixed-cw"
    case = audit_case(read_log(root / "PAL3PERF.LOG"), root)
    status = "pass" if source["status"] == "pass" and case["status"] == "pass" else "fail"
    return {
        "schema": "pal3-m01-natural-main-matrix-v1", "status": status,
        "source": source, "case": case, "bda": _meta(bda),
        "coverage": {
            "story": [30400, 30500], "procedures": [1001, 2002, 1512],
            "source_provenance": "Q05/2015 RoleSetPos(194,265)",
            "target": "Q01/x", "rotation": "CW",
            "inputs": ["physical D-pad", "touch confirm", "physical confirm"],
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
        json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    print(f"M01 natural main matrix: {report['status']}")
    print(f"Report: {args.output}")
    return 0 if report["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
