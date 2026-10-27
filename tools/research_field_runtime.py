"""Extract auditable field-item rules from an already captured retail image.

This tool never launches or attaches to a process and never modifies the image.
The image is a local evidence artifact and must not be redistributed.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct


def inspect(image: Path) -> dict:
    from capstone import Cs, CS_ARCH_X86, CS_MODE_32
    raw = image.read_bytes()
    base = 0x400000
    ranges = {
        "purple_item_dispatch": (0x49D143, 0x49D165),
        "purple_enable": (0x410580, 0x41059B),
        "ordinary_group_override": (0x4075B1, 0x4075E1),
        "field_effect_expiry": (0x40C541, 0x40C57C),
        "mouse_item_dispatch": (0x49D34B, 0x49D383),
        "mouse_select_collectable": (0x421EA0, 0x421F15),
        "earth_orb_consumption_exemption": (0x49E5FD, 0x49E620),
        "rare_chest_resolution": (0x428BAC, 0x428E00),
    }
    if len(raw) <= 0x590535 - base:
        raise ValueError("Expected the captured image mapped from 0x400000")
    decoder = Cs(CS_ARCH_X86, CS_MODE_32)
    return {
        "image_sha256": hashlib.sha256(raw).hexdigest(),
        "image_base": hex(base),
        "purple_duration_seconds": struct.unpack_from("<f", raw, 0x56A6E0 - base)[0],
        "chest_threshold_rows_water_fire_wind_thunder_earth": [
            list(raw[0x59050C - base + row * 5:0x59050C - base + (row + 1) * 5])
            for row in range(5)],
        "chest_xp_percentages": list(struct.unpack_from("<3I", raw, 0x590528 - base)),
        "chest_base_xp": struct.unpack_from("<I", raw, 0x590534 - base)[0],
        "disassembly": {name: [f"{ins.address:08x}: {ins.mnemonic} {ins.op_str}"
            for ins in decoder.disasm(raw[start-base:end-base], start)]
            for name, (start, end) in ranges.items()},
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", type=Path, required=True)
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    report = inspect(args.image)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Saved field evidence: {args.report}; image SHA-256={report['image_sha256']}")


if __name__ == "__main__":
    main()
