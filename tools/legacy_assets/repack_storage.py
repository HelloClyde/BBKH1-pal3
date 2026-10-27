#!/usr/bin/env python3
"""Recompress generated random-access PAL3 packs in place."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path

from pal3_storage import decode_storage_blob, encode_storage_blob


PACK_SUFFIXES = frozenset(
    {".p3m", ".p3s", ".p3a", ".p3b", ".p3c", ".p3f", ".p3i"}
)


@dataclass(frozen=True)
class RepackResult:
    input_size: int
    output_size: int
    changed: bool


def repack_file(path: Path) -> RepackResult:
    stored = path.read_bytes()
    raw = decode_storage_blob(stored)
    output = encode_storage_blob(raw)
    if decode_storage_blob(output) != raw:
        raise ValueError(f"PAL3 storage round trip failed: {path}")
    if output == stored:
        return RepackResult(len(stored), len(output), False)
    temporary = path.with_name(path.name + ".repack.tmp")
    temporary.write_bytes(output)
    temporary.replace(path)
    return RepackResult(len(stored), len(output), True)


def repack_tree(root: Path) -> tuple[int, int, int]:
    paths = sorted(
        path
        for path in root.rglob("*")
        if path.is_file() and path.suffix.casefold() in PACK_SUFFIXES
    )
    if not paths:
        raise ValueError(f"no PAL3 random-access packs below {root}")
    input_size = 0
    output_size = 0
    changed = 0
    for path in paths:
        result = repack_file(path)
        input_size += result.input_size
        output_size += result.output_size
        changed += int(result.changed)
    return input_size, output_size, changed


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    args = parser.parse_args()
    root = args.root.resolve()
    if not root.is_dir():
        raise SystemExit(f"PAL3 pack root not found: {root}")
    input_size, output_size, changed = repack_tree(root)
    print(
        f"Repacked {changed} PAL3 packs below {root}: "
        f"{input_size} -> {output_size} bytes "
        f"({input_size - output_size} saved)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
