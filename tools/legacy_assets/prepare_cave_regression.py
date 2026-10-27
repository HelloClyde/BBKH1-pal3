#!/usr/bin/env python3
"""Prepare deterministic, fast-loading M18 cave regression packs."""

from __future__ import annotations

import argparse
import hashlib
import struct
from pathlib import Path

from pack_scene import NAV_LAYER, SCN_NODE, SCN_WAYPOINT
from pal3_pack import (
    MAGIC_MANIFEST,
    MAGIC_SCENE,
    ParsedPack,
    SectionPayload,
    SectionType,
    build_pack,
    parse_pack,
)
from pal3_storage import decode_storage_blob, encode_storage_blob


MANIFEST_ENTRY = struct.Struct("<4I32s5I")
ENTRY_ACTOR = 2
ACTOR_FLAG_PRELOAD = 1


def _rebuild(
    pack: ParsedPack,
    replacements: dict[int, bytes],
    source_sha256: bytes | None = None,
) -> bytes:
    sections = [
        SectionPayload(
            section.type,
            replacements.get(section.type, bytes(section.data)),
            count=section.count,
            stride=section.stride,
            flags=section.flags,
        )
        for section in pack.sections
    ]
    return build_pack(
        pack.magic,
        sections,
        source_sha256 or pack.source_sha256,
        flags=pack.flags,
    )


def trim_manifest_preloads(
    stored: bytes, keep_paths: frozenset[str]
) -> bytes:
    pack = parse_pack(decode_storage_blob(stored), MAGIC_MANIFEST)
    entries = bytearray(
        pack.section(SectionType.MANIFEST_ENTRIES).data
    )
    strings = bytes(pack.section(SectionType.STRINGS).data)
    changed = 0
    for offset in range(0, len(entries), MANIFEST_ENTRY.size):
        fields = list(MANIFEST_ENTRY.unpack_from(entries, offset))
        kind, path_offset, path_size = fields[:3]
        path = strings[path_offset : path_offset + path_size].decode(
            "utf-8"
        )
        if (
            kind == ENTRY_ACTOR
            and fields[8] & ACTOR_FLAG_PRELOAD
            and path not in keep_paths
        ):
            fields[8] &= ~ACTOR_FLAG_PRELOAD
            MANIFEST_ENTRY.pack_into(entries, offset, *fields)
            changed += 1
    if changed == 0:
        raise ValueError("manifest had no removable actor preloads")
    digest = hashlib.sha256()
    digest.update(entries)
    digest.update(strings)
    rebuilt = _rebuild(
        pack,
        {int(SectionType.MANIFEST_ENTRIES): bytes(entries)},
        digest.digest(),
    )
    return encode_storage_blob(rebuilt)


def collapse_cave_waypoints(
    stored: bytes, nav_x: int, nav_z: int
) -> bytes:
    pack = parse_pack(decode_storage_blob(stored), MAGIC_SCENE)
    nav_section = pack.section(SectionType.SCENE_NAV_LAYERS)
    waypoint_section = pack.section(SectionType.SCENE_WAYPOINTS)
    node_section = pack.section(SectionType.SCENE_NODES)
    if nav_section.count == 0 or waypoint_section.count < 6:
        raise ValueError("cave scene needs a NAV layer and six waypoints")
    nav = NAV_LAYER.unpack_from(nav_section.data, 0)
    if nav_x < 0 or nav_z < 0 or nav_x >= nav[4] or nav_z >= nav[5]:
        raise ValueError("target NAV cell is outside the cave scene")
    world_x_q16 = nav[0] + nav_x * nav[2]
    world_z_q16 = nav[1] + nav_z * nav[3]
    waypoints = bytearray(waypoint_section.data)
    first = waypoint_section.count - 6
    for index in range(first, waypoint_section.count):
        SCN_WAYPOINT.pack_into(
            waypoints,
            index * SCN_WAYPOINT.size,
            world_x_q16,
            0,
            world_z_q16,
        )
    nodes = bytearray(node_section.data)
    cave_nodes = 0
    for index in range(node_section.count):
        offset = index * SCN_NODE.size
        fields = list(SCN_NODE.unpack_from(nodes, offset))
        if fields[4] != 43:
            continue
        fields[8] = world_x_q16
        fields[9] = 0
        fields[10] = world_z_q16
        SCN_NODE.pack_into(nodes, offset, *fields)
        cave_nodes += 1
    if cave_nodes < 6:
        raise ValueError("cave scene needs six type 43 route nodes")
    rebuilt = _rebuild(
        pack,
        {
            int(SectionType.SCENE_NODES): bytes(nodes),
            int(SectionType.SCENE_WAYPOINTS): bytes(waypoints),
        },
    )
    return encode_storage_blob(rebuilt)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--scene", type=Path, required=True)
    parser.add_argument("--nav-x", type=int, default=57)
    parser.add_argument("--nav-z", type=int, default=75)
    parser.add_argument(
        "--keep-preload",
        action="append",
        default=["role/101_J01.p3a"],
    )
    args = parser.parse_args()
    args.manifest.write_bytes(
        trim_manifest_preloads(
            args.manifest.read_bytes(),
            frozenset(args.keep_preload),
        )
    )
    args.scene.write_bytes(
        collapse_cave_waypoints(
            args.scene.read_bytes(), args.nav_x, args.nav_z
        )
    )
    print(
        f"Prepared cave regression packs: {args.manifest}, "
        f"{args.scene}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
