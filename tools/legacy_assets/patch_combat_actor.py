#!/usr/bin/env python3
"""Create a bounded test-only combat pack with one actor stat override."""

from __future__ import annotations

import argparse
import hashlib
import json
import struct
import zlib
from pathlib import Path

from pack_combat import COMBAT_ACTOR
from pal3_pack import (
    HEADER,
    HEADER_SIZE,
    MAGIC_COMBAT,
    SectionType,
    parse_pack,
)
from pal3_storage import decode_storage_blob, encode_storage_blob


ACTOR_ID_OFFSET = 0
ACTOR_HP_OFFSET = struct.calcsize("<5Ii")
ACTOR_SPEED_OFFSET = ACTOR_HP_OFFSET + 5 * 4
PATCH_DOMAIN = b"PAL3 TEST COMBAT ACTOR PATCH V1\0"


def patch_combat_actor(
    stored_data: bytes,
    actor_id: int,
    *,
    hp: int | None = None,
    speed: int | None = None,
) -> bytes:
    """Return a valid P3B/P3Z1 fixture with one actor overridden.

    This deliberately changes the pack source digest so an accelerated test
    fixture cannot be mistaken for the licensed production conversion.
    """
    if not 0 < actor_id <= 0xFFFFFFFF:
        raise ValueError("actor ID must fit a non-zero u32")
    if hp is None and speed is None:
        raise ValueError("at least one of hp or speed must be provided")
    for label, value in (("hp", hp), ("speed", speed)):
        if value is not None and not 0 < value <= 0x7FFFFFFF:
            raise ValueError(f"{label} must fit a positive s32")

    raw_data = decode_storage_blob(stored_data)
    parsed = parse_pack(raw_data, MAGIC_COMBAT)
    actors = parsed.section(SectionType.COMBAT_ACTORS)
    if actors.stride != COMBAT_ACTOR.size or actors.count == 0:
        raise ValueError("combat actor section has an invalid layout")

    output = bytearray(raw_data)
    match_offset: int | None = None
    for index in range(actors.count):
        offset = actors.offset + index * actors.stride
        current_id = struct.unpack_from(
            "<I", raw_data, offset + ACTOR_ID_OFFSET
        )[0]
        if current_id != actor_id:
            continue
        if match_offset is not None:
            raise ValueError(f"combat actor {actor_id} is duplicated")
        match_offset = offset
    if match_offset is None:
        raise ValueError(f"combat actor {actor_id} was not found")

    if hp is not None:
        struct.pack_into("<i", output, match_offset + ACTOR_HP_OFFSET, hp)
    if speed is not None:
        struct.pack_into(
            "<i", output, match_offset + ACTOR_SPEED_OFFSET, speed
        )

    header = list(HEADER.unpack_from(output))
    patch_identity = hashlib.sha256()
    patch_identity.update(PATCH_DOMAIN)
    patch_identity.update(raw_data)
    patch_identity.update(struct.pack("<I", actor_id))
    patch_identity.update(struct.pack("<i", hp if hp is not None else -1))
    patch_identity.update(
        struct.pack("<i", speed if speed is not None else -1)
    )
    header[8] = patch_identity.digest()
    output[:HEADER_SIZE] = HEADER.pack(*header)
    header[7] = zlib.crc32(output[HEADER_SIZE:]) & 0xFFFFFFFF
    output[:HEADER_SIZE] = HEADER.pack(*header)
    parse_pack(bytes(output), MAGIC_COMBAT)
    return encode_storage_blob(bytes(output))


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--actor-id", type=int, required=True)
    parser.add_argument("--hp", type=int)
    parser.add_argument("--speed", type=int)
    args = parser.parse_args()

    source = args.input.read_bytes()
    result = patch_combat_actor(
        source, args.actor_id, hp=args.hp, speed=args.speed
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(result)
    print(json.dumps({
        "actor_id": args.actor_id,
        "hp": args.hp,
        "speed": args.speed,
        "input_bytes": len(source),
        "output_bytes": len(result),
        "output_sha256": hashlib.sha256(result).hexdigest(),
        "output": str(args.output),
    }, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
