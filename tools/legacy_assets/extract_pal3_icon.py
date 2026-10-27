#!/usr/bin/env python3
"""Convert the icon from a licensed PAL3 installation to BDA PNG input."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

from PIL import Image


def extract_icon(install: Path, output: Path) -> dict[str, object]:
    install = install.resolve()
    source = install / "icon.ico"
    if not source.is_file():
        raise FileNotFoundError(f"PAL3 original icon not found: {source}")

    source_data = source.read_bytes()
    with Image.open(source) as image:
        image.seek(0)
        converted = image.convert("RGBA")
        if converted.width < 32 or converted.height < 32:
            raise ValueError(
                f"PAL3 original icon is too small: {converted.size}"
            )
        output.parent.mkdir(parents=True, exist_ok=True)
        converted.save(output, format="PNG", optimize=True)

    return {
        "source": str(source),
        "source_sha256": hashlib.sha256(source_data).hexdigest(),
        "source_size": len(source_data),
        "width": converted.width,
        "height": converted.height,
        "output": str(output.resolve()),
        "output_sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = extract_icon(args.install, args.output)
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
