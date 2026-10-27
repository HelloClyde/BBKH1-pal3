#!/usr/bin/env python3
"""Losslessly migrate generated streaming P3V files to the current codec."""

from __future__ import annotations

import argparse
from pathlib import Path

from build_assets import (
    ENTRY_MOVIE,
    MAGIC_MANIFEST,
    ManifestInput,
    upsert_manifest_entries,
    write_atomic,
)
from pack_movie import transcode_movie
from pal3_pack import parse_pack
from pal3_storage import decode_storage_blob


def repack_movie_tree(root: Path) -> tuple[int, int, int]:
    manifest_path = root / "manifest.p3m"
    if not manifest_path.is_file():
        raise ValueError(f"PAL3 manifest is missing below {root}")
    replacements: list[ManifestInput] = []
    input_size = 0
    output_size = 0
    for path in sorted((root / "movie").glob("*.p3v")):
        source = path.read_bytes()
        output = transcode_movie(source)
        input_size += len(source)
        output_size += len(output)
        if output != source:
            replacements.append(ManifestInput(
                ENTRY_MOVIE,
                path.relative_to(root).as_posix(),
                output,
            ))
    if not input_size:
        raise ValueError(f"no P3V streams below {root}")
    if replacements:
        manifest = upsert_manifest_entries(
            manifest_path.read_bytes(), replacements
        )
        parse_pack(decode_storage_blob(manifest), MAGIC_MANIFEST)
        for entry in replacements:
            write_atomic(root / entry.relative_path, entry.data)
        write_atomic(manifest_path, manifest)
    return input_size, output_size, len(replacements)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    args = parser.parse_args()
    root = args.root.resolve()
    if not root.is_dir():
        raise SystemExit(f"PAL3 asset root not found: {root}")
    input_size, output_size, changed = repack_movie_tree(root)
    print(
        f"Repacked {changed} P3V streams below {root}: "
        f"{input_size} -> {output_size} bytes "
        f"({input_size - output_size} saved)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
