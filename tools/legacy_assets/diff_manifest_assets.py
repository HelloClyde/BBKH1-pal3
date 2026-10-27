#!/usr/bin/env python3
"""Create an exact include list for a bounded emulator asset update."""

from __future__ import annotations

import argparse
from pathlib import Path

from build_assets import decode_manifest_file_entries


def changed_asset_paths(old_data: bytes, new_data: bytes) -> tuple[str, ...]:
    old = decode_manifest_file_entries(old_data)
    new = decode_manifest_file_entries(new_data)
    removed = sorted(set(old) - set(new))
    if removed:
        raise ValueError(
            "incremental deployment cannot remove manifest paths: "
            + ", ".join(removed)
        )
    return tuple(sorted(
        path for path, metadata in new.items()
        if old.get(path) != metadata
    ))


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--old", type=Path, required=True)
    parser.add_argument("--new", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--extra", action="append", default=[])
    args = parser.parse_args()
    changed = changed_asset_paths(
        args.old.read_bytes(), args.new.read_bytes()
    )
    lines = ["manifest.p3m", *args.extra, *changed]
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        "\n".join(dict.fromkeys(lines)) + "\n", encoding="utf-8"
    )
    print(
        f"Manifest delta: changed={len(changed)}, "
        f"extras={len(args.extra)} -> {args.output}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
