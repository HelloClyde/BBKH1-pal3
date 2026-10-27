#!/usr/bin/env python3
"""Install PAL3SAVE.DAT into an offline BBK 9588 emulator NAND image."""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path


TARGET = "/PAL3SAVE.DAT"
LEGACY_SAVE_SIZE = 2184
EXTENDED_SAVE_SIZE_V8 = 5312
EXTENDED_SAVE_SIZE_V9 = 5600
EXTENDED_SAVE_SIZE_V10 = 5704
EXTENDED_SAVE_SIZE = 5792
H1_SAVE_SIZE_V4 = 23328
H1_SAVE_SIZE_V4_EARLY = 23304
H1_SAVE_SIZE_V5 = 41936
SUPPORTED_SAVE_SIZES = frozenset(
    (
        LEGACY_SAVE_SIZE,
        EXTENDED_SAVE_SIZE_V8,
        EXTENDED_SAVE_SIZE_V9,
        EXTENDED_SAVE_SIZE_V10,
        EXTENDED_SAVE_SIZE,
        H1_SAVE_SIZE_V4,
        H1_SAVE_SIZE_V4_EARLY,
        H1_SAVE_SIZE_V5,
    )
)


def validate_save_size(size: int) -> None:
    if size not in SUPPORTED_SAVE_SIZES:
        supported = " or ".join(
            str(value) for value in sorted(SUPPORTED_SAVE_SIZES)
        )
        raise ValueError(
            f"save must be exactly {supported} bytes: {size}"
        )


def digest_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--emulator-root", type=Path, required=True)
    parser.add_argument("--nand", type=Path, required=True)
    parser.add_argument("--save", type=Path, required=True)
    args = parser.parse_args()

    emulator_root = args.emulator_root.resolve()
    nand = args.nand.resolve()
    save = args.save.resolve()
    if not emulator_root.is_dir():
        raise SystemExit(f"emulator root not found: {emulator_root}")
    if not nand.is_file():
        raise SystemExit(f"NAND image not found: {nand}")
    if not save.is_file():
        raise SystemExit(f"save file not found: {save}")
    try:
        validate_save_size(save.stat().st_size)
    except ValueError as error:
        raise SystemExit(str(error)) from error

    expected_hash = digest_file(save)
    sys.path.insert(0, str(emulator_root))
    from emu.qemu.nand_fs import mutate_nand_files, replace_fat_file

    def operation(fs) -> None:
        with save.open("rb") as stream:
            replace_fat_file(fs, TARGET, stream)

    def validator(fs) -> None:
        if not fs.isfile(TARGET):
            raise ValueError(f"installed save missing: {TARGET}")
        if fs.getsize(TARGET) != save.stat().st_size:
            raise ValueError(f"installed save size mismatch: {TARGET}")
        installed = hashlib.sha256()
        with fs.openbin(TARGET, "r") as stream:
            for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                installed.update(chunk)
        if installed.hexdigest() != expected_hash:
            raise ValueError(f"installed save hash mismatch: {TARGET}")

    mutate_nand_files(nand, operation, validator=validator)
    print(
        json.dumps(
            {
                "ok": True,
                "nand": str(nand),
                "source": str(save),
                "target": TARGET,
                "size": save.stat().st_size,
                "sha256": expected_hash,
            },
            ensure_ascii=False,
            indent=2,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
