#!/usr/bin/env python3
"""Export one file from an offline BBK 9588 emulator NAND image."""

from __future__ import annotations

import argparse
import sys
from pathlib import Path


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--emulator-root", type=Path, required=True)
    parser.add_argument("--nand", type=Path, required=True)
    parser.add_argument("--source", required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    emulator_root = args.emulator_root.resolve()
    nand = args.nand.resolve()
    output = args.output.resolve()
    if not emulator_root.is_dir():
        raise SystemExit(
            f"emulator root not found: {emulator_root}"
        )
    if not nand.is_file():
        raise SystemExit(f"NAND image not found: {nand}")

    sys.path.insert(0, str(emulator_root))
    from emu.qemu.nand_fs import read_nand_file

    normalized, data = read_nand_file(nand, args.source)
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_suffix(output.suffix + ".tmp")
    temporary.write_bytes(data)
    temporary.replace(output)
    print(
        f"Exported {normalized}: {len(data)} bytes -> {output}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
