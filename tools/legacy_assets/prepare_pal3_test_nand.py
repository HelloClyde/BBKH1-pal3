#!/usr/bin/env python3
"""Remove unrelated applications and game data from a PAL3 test NAND copy."""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path, PurePosixPath


PROGRAM_DIRECTORY = "/应用/程序"
GAME_DATA_DIRECTORY = "/应用/数据/游戏"
PAL3_DATA_DIRECTORY = GAME_DATA_DIRECTORY + "/PAL3"
PAL3_ENTRY = "/应用/程序/宠物单词.bda"
C200_PATH = "/系统/数据/C200.bin"


def _digest_file(fs, path: str) -> str:
    digest = hashlib.sha256()
    with fs.openbin(path, "r") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _tree_files(fs, directory: str) -> list[dict[str, object]]:
    result: list[dict[str, object]] = []
    for info in fs.scandir(directory, namespaces=["basic", "details"]):
        name = str(info.name)
        if name in {".", ".."}:
            continue
        path = str(PurePosixPath(directory) / name)
        if info.is_dir:
            result.extend(_tree_files(fs, path))
        else:
            result.append({"path": path, "size": int(info.size or 0)})
    return result


def _remove_unrelated_game_data(fs) -> None:
    for name in list(fs.listdir(GAME_DATA_DIRECTORY)):
        path = str(PurePosixPath(GAME_DATA_DIRECTORY) / str(name))
        if path == PAL3_DATA_DIRECTORY:
            continue
        if fs.isdir(path):
            fs.removetree(path)
        else:
            fs.remove(path)


def _program_bdas(fs) -> list[dict[str, object]]:
    result = []
    for info in fs.scandir(PROGRAM_DIRECTORY, namespaces=["basic", "details"]):
        name = str(info.name)
        if info.is_dir or not name.casefold().endswith(".bda"):
            continue
        result.append({
            "path": str(PurePosixPath(PROGRAM_DIRECTORY) / name),
            "size": int(info.size or 0),
        })
    return sorted(result, key=lambda item: str(item["path"]).casefold())


def prepare_filesystem(fs, state: dict[str, object]) -> dict[str, int]:
    """Remove unrelated payloads from an already mounted test filesystem."""
    for required in (
        PROGRAM_DIRECTORY, GAME_DATA_DIRECTORY, PAL3_ENTRY, C200_PATH
    ):
        if not (fs.isdir(required) or fs.isfile(required)):
            raise FileNotFoundError(f"required NAND path missing: {required}")
    state["c200_before"] = _digest_file(fs, C200_PATH)
    state["pal3_entry_before"] = _digest_file(fs, PAL3_ENTRY)
    bdas = _program_bdas(fs)
    game_files = [
        item for item in _tree_files(fs, GAME_DATA_DIRECTORY)
        if not str(item["path"]).startswith(PAL3_DATA_DIRECTORY + "/")
    ]
    removed_bdas = [item for item in bdas if item["path"] != PAL3_ENTRY]
    for item in removed_bdas:
        fs.remove(str(item["path"]))
    _remove_unrelated_game_data(fs)
    state["removed_bdas"] = removed_bdas
    state["removed_game_files"] = sorted(
        game_files, key=lambda item: str(item["path"]).casefold()
    )
    return {
        "removed_bda_count": len(removed_bdas),
        "removed_game_file_count": len(game_files),
    }


def validate_filesystem(fs, state: dict[str, object]) -> None:
    """Verify that cleanup kept the PAL3 slot and firmware database intact."""
    remaining = _program_bdas(fs)
    if [item["path"] for item in remaining] != [PAL3_ENTRY]:
        raise ValueError(f"unexpected BDA entries remain: {remaining}")
    unexpected_game_entries = [
        name for name in fs.listdir(GAME_DATA_DIRECTORY)
        if str(PurePosixPath(GAME_DATA_DIRECTORY) / str(name)) !=
            PAL3_DATA_DIRECTORY
    ]
    if unexpected_game_entries:
        raise ValueError(
            "unrelated game data directory was not emptied: "
            f"{unexpected_game_entries}"
        )
    state["c200_after"] = _digest_file(fs, C200_PATH)
    state["pal3_entry_after"] = _digest_file(fs, PAL3_ENTRY)
    if state["c200_after"] != state["c200_before"]:
        raise ValueError("C200.bin changed while preparing test NAND")
    if state["pal3_entry_after"] != state["pal3_entry_before"]:
        raise ValueError("PAL3 target BDA changed during cleanup")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--emulator-root", type=Path, required=True)
    parser.add_argument("--project-root", type=Path, required=True)
    parser.add_argument("--nand", type=Path, required=True)
    parser.add_argument("--output-report", type=Path)
    args = parser.parse_args()

    emulator_root = args.emulator_root.resolve()
    project_root = args.project_root.resolve()
    nand = args.nand.resolve()
    temporary_root = (project_root / "tmp").resolve()
    try:
        nand.relative_to(temporary_root)
    except ValueError as exc:
        raise SystemExit(
            f"test NAND must be inside the project tmp directory: {nand}"
        ) from exc
    if not emulator_root.is_dir():
        raise SystemExit(f"emulator root not found: {emulator_root}")
    if not nand.is_file():
        raise SystemExit(f"test NAND not found: {nand}")

    sys.path.insert(0, str(emulator_root))
    from emu.qemu.nand_fs import mutate_nand_files

    state: dict[str, object] = {}

    summary = mutate_nand_files(
        nand,
        lambda fs: prepare_filesystem(fs, state),
        validator=lambda fs: validate_filesystem(fs, state),
    )
    removed_bdas = state["removed_bdas"]
    removed_game_files = state["removed_game_files"]
    assert isinstance(removed_bdas, list)
    assert isinstance(removed_game_files, list)
    report = {
        "schema": "pal3-dedicated-test-nand-v1",
        "status": "pass",
        "nand": str(nand),
        "preserved_bda": PAL3_ENTRY,
        "c200_sha256": state["c200_after"],
        "pal3_entry_sha256": state["pal3_entry_after"],
        "removed_bda_count": summary["removed_bda_count"],
        "removed_bda_bytes": sum(int(item["size"]) for item in removed_bdas),
        "removed_game_file_count": summary["removed_game_file_count"],
        "removed_game_bytes": sum(
            int(item["size"]) for item in removed_game_files
        ),
        "removed_bdas": removed_bdas,
        "removed_game_files": removed_game_files,
    }
    output = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.output_report:
        report_path = args.output_report.resolve()
        report_path.parent.mkdir(parents=True, exist_ok=True)
        report_path.write_text(output, encoding="utf-8")
    print(output, end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
