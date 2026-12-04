#!/usr/bin/env python3
"""Pack a host-side JSON regression configuration into PAL3 P3T1.

With source_pc, source_once=1 executes only that instruction (including its
wait/resume); source_once=0 continues the procedure from the chosen PC. It is
not a flag controlling how often the initial jump is applied.
"""

from __future__ import annotations

import argparse
import json
import struct
from pathlib import Path
from typing import Any


MAGIC = 0x31543350
VERSION = 3
CONFIG_OFFSET = 8
CONFIG_SIZE = 172
DISK_SIZE = CONFIG_OFFSET + CONFIG_SIZE

FIELDS: dict[str, tuple[int, str]] = {
    "procedure_id": (0, "I"),
    "global_id": (4, "h"),
    "global_value": (8, "i"),
    "auto_confirm": (13, "B"),
    "bgm_test": (14, "B"),
    "party_mask": (17, "B"),
    "item_count": (19, "B"),
    "skill_level": (22, "B"),
    "formation_slot": (26, "B"),
    "skill_usage_count": (29, "B"),
    "skill_actor_level": (30, "B"),
    "combat_unbeatable": (32, "B"),
    "combat_no_game_over": (33, "B"),
    "combat_party_mask": (37, "B"),
    "world_map_region": (40, "B"),
    "source_once": (42, "B"),
    "combat_max_round": (44, "H"),
    "effect_group_id": (46, "H"),
    "combat_ally_hp": (48, "i"),
    "mp_actor_id": (52, "I"),
    "mp_value": (56, "i"),
    "followup_procedure_id": (60, "I"),
    "item_id": (64, "I"),
    "skill_actor_id": (68, "I"),
    "skill_id": (72, "I"),
    "hp_actor_id": (76, "I"),
    "hp_value": (80, "i"),
    "sp_actor_id": (84, "I"),
    "sp_value": (88, "i"),
    "formation_actor_id": (92, "I"),
    "status_actor_id": (96, "I"),
    "status_mask": (100, "I"),
    "money": (104, "I"),
    "source_pc": (108, "I"),
}

PLAYER_TRANSFORM_FIELDS = {
    "player_x",
    "player_z",
    "player_nav_layer",
    "player_facing_x_q15",
    "player_facing_z_q15",
}

ROTATIONS = {"cw": 0, "ccw": 1}

FLAGS = {
    "global_id": 12,
    "scene": 15,
    "party_mask": 16,
    "item_id": 18,
    "monster_ids": 20,
    "skill_actor_id": 21,
    "hp_actor_id": 23,
    "sp_actor_id": 24,
    "formation_actor_id": 25,
    "status_actor_id": 27,
    "skill_usage_count": 28,
    "combat_max_round": 31,
    "combat_unbeatable": 31,
    "combat_no_game_over": 31,
    "combat_ally_hp": 34,
    "mp_actor_id": 35,
    "combat_party_mask": 36,
    "money": 38,
    "world_map_region": 39,
    "source_pc": 41,
}


def _ascii_name(value: Any, field: str) -> bytes:
    if not isinstance(value, str):
        raise ValueError(f"{field} must be a string")
    encoded = value.encode("ascii")
    if (
        not encoded
        or len(encoded) > 7
        or any(
            not (
                byte == ord("_")
                or ord("0") <= byte <= ord("9")
                or ord("A") <= byte <= ord("Z")
                or ord("a") <= byte <= ord("z")
            )
            for byte in encoded
        )
    ):
        raise ValueError(
            f"{field} must be 1..7 ASCII letters/digits/underscores"
        )
    return encoded + bytes(8 - len(encoded))


def encode_autotest(config: dict[str, Any]) -> bytes:
    if not isinstance(config, dict):
        raise ValueError("autotest config must be a JSON object")
    known = (
        set(FIELDS)
        | {"scene", "subscene", "monster_ids", "rotation"}
        | PLAYER_TRANSFORM_FIELDS
    )
    unknown = sorted(set(config) - known)
    if unknown:
        raise ValueError(f"unknown autotest fields: {', '.join(unknown)}")
    output = bytearray(DISK_SIZE)
    struct.pack_into("<IHH", output, 0, MAGIC, VERSION, DISK_SIZE)
    for name, value in config.items():
        if name in FIELDS:
            offset, code = FIELDS[name]
            try:
                struct.pack_into("<" + code, output, CONFIG_OFFSET + offset, value)
            except (struct.error, TypeError) as error:
                raise ValueError(f"invalid {name}: {value!r}") from error
    if "scene" in config or "subscene" in config:
        if "scene" not in config or "subscene" not in config:
            raise ValueError("scene and subscene must be provided together")
        output[CONFIG_OFFSET + 136 : CONFIG_OFFSET + 144] = _ascii_name(
            config["scene"], "scene"
        )
        output[CONFIG_OFFSET + 144 : CONFIG_OFFSET + 152] = _ascii_name(
            config["subscene"], "subscene"
        )
    if "monster_ids" in config:
        monsters = config["monster_ids"]
        if not isinstance(monsters, list) or len(monsters) != 6:
            raise ValueError("monster_ids must contain exactly six IDs")
        struct.pack_into("<6I", output, CONFIG_OFFSET + 112, *monsters)
    transform_fields = PLAYER_TRANSFORM_FIELDS & set(config)
    if transform_fields:
        missing = sorted(PLAYER_TRANSFORM_FIELDS - transform_fields)
        if missing:
            raise ValueError(
                "player transform requires: " + ", ".join(missing)
            )
        if "scene" not in config:
            raise ValueError("player transform requires scene and subscene")
        player_x = int(config["player_x"])
        player_z = int(config["player_z"])
        nav_layer = int(config["player_nav_layer"])
        facing_x = int(config["player_facing_x_q15"])
        facing_z = int(config["player_facing_z_q15"])
        if not -32768 <= player_x <= 32767:
            raise ValueError("player_x must fit Q16.16 world range")
        if not -32768 <= player_z <= 32767:
            raise ValueError("player_z must fit Q16.16 world range")
        if not 0 <= nav_layer <= 0xFF:
            raise ValueError("player_nav_layer must fit u8")
        if not -32768 <= facing_x <= 32767:
            raise ValueError("player_facing_x_q15 must fit s16")
        if not -32768 <= facing_z <= 32767:
            raise ValueError("player_facing_z_q15 must fit s16")
        if facing_x == 0 and facing_z == 0:
            raise ValueError("player facing vector must be non-zero")
        output[CONFIG_OFFSET + 152] = 1
        output[CONFIG_OFFSET + 153] = nav_layer
        struct.pack_into(
            "<2x2i2h",
            output,
            CONFIG_OFFSET + 154,
            player_x,
            player_z,
            facing_x,
            facing_z,
        )
    if "rotation" in config:
        rotation = config["rotation"]
        if not isinstance(rotation, str) or rotation.lower() not in ROTATIONS:
            raise ValueError("rotation must be 'cw' or 'ccw'")
        output[CONFIG_OFFSET + 168] = 1
        output[CONFIG_OFFSET + 169] = ROTATIONS[rotation.lower()]
    for field, offset in FLAGS.items():
        if field in config:
            output[CONFIG_OFFSET + offset] = 1
    procedure = int(config.get("procedure_id", 0))
    if (
        procedure == 0
        and "scene" not in config
        and "status_actor_id" not in config
        and int(config.get("effect_group_id", 0)) == 0
    ):
        raise ValueError(
            "config needs procedure_id, scene, status_actor_id, "
            "or effect_group_id"
        )
    return bytes(output)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    config = json.loads(args.input.read_text(encoding="utf-8"))
    data = encode_autotest(config)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(data)
    print(f"Packed P3T1: {len(data)} bytes -> {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
