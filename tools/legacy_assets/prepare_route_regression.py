#!/usr/bin/env python3
"""Prepare private scene/script packs for a short natural-route regression."""

from __future__ import annotations

import argparse
from pathlib import Path

from pack_scene import SCN_NODE
from pack_script import SCRIPT_INSTRUCTION, SCRIPT_PROCEDURE
from pal3_pack import (
    MAGIC_SCENE,
    MAGIC_SCRIPT,
    ParsedPack,
    SectionPayload,
    SectionType,
    build_pack,
    parse_pack,
)
from pal3_storage import decode_storage_blob, encode_storage_blob


LOAD_SCENE_OPCODE = 63
ROLE_SET_POS_OPCODE = 21
SWITCH_NODE_TYPE = 23


def _rebuild(pack: ParsedPack, replacements: dict[int, bytes]) -> bytes:
    return build_pack(
        pack.magic,
        (
            SectionPayload(
                section.type,
                replacements.get(section.type, bytes(section.data)),
                count=section.count,
                stride=section.stride,
                flags=section.flags,
            )
            for section in pack.sections
        ),
        pack.source_sha256,
        flags=pack.flags,
    )


def preset_switch(stored: bytes, object_id: int) -> bytes:
    pack = parse_pack(decode_storage_blob(stored), MAGIC_SCENE)
    section = pack.section(SectionType.SCENE_NODES)
    nodes = bytearray(section.data)
    matches = 0
    for index in range(section.count):
        offset = index * section.stride
        fields = list(SCN_NODE.unpack_from(nodes, offset))
        if fields[0] != object_id:
            continue
        if fields[4] != SWITCH_NODE_TYPE:
            raise ValueError(
                f"SCN object {object_id} is not a type 23 switch"
            )
        fields[3] = 1
        SCN_NODE.pack_into(nodes, offset, *fields)
        matches += 1
    if matches != 1:
        raise ValueError(
            f"expected one SCN switch {object_id}, found {matches}"
        )
    rebuilt = _rebuild(
        pack, {int(SectionType.SCENE_NODES): bytes(nodes)}
    )
    return encode_storage_blob(rebuilt)


def patch_landing(
    stored: bytes, procedure_id: int, nav_x: int, nav_z: int
) -> bytes:
    if nav_x < 0 or nav_z < 0:
        raise ValueError("route landing NAV coordinates must be non-negative")
    pack = parse_pack(decode_storage_blob(stored), MAGIC_SCRIPT)
    procedures = pack.section(SectionType.SCRIPT_PROCEDURES)
    code_section = pack.section(SectionType.SCRIPT_CODE)
    code = bytearray(code_section.data)
    matches = 0
    for procedure_index in range(procedures.count):
        procedure = SCRIPT_PROCEDURE.unpack_from(
            procedures.data,
            procedure_index * procedures.stride,
        )
        if procedure[0] != procedure_id:
            continue
        saw_load = False
        first_instruction = procedure[1]
        instruction_count = procedure[2]
        for local_index in range(instruction_count):
            offset = (
                first_instruction + local_index
            ) * code_section.stride
            fields = list(SCRIPT_INSTRUCTION.unpack_from(code, offset))
            if fields[0] == LOAD_SCENE_OPCODE:
                saw_load = True
            elif fields[0] == ROLE_SET_POS_OPCODE and saw_load:
                if fields[2] < 3:
                    raise ValueError(
                        f"procedure {procedure_id} has malformed RoleSetPos"
                    )
                fields[6] = nav_x
                fields[7] = nav_z
                SCRIPT_INSTRUCTION.pack_into(code, offset, *fields)
                matches += 1
                break
    if matches != 1:
        raise ValueError(
            f"expected one landing in procedure {procedure_id}, "
            f"found {matches}"
        )
    rebuilt = _rebuild(
        pack, {int(SectionType.SCRIPT_CODE): bytes(code)}
    )
    return encode_storage_blob(rebuilt)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--scene", type=Path, required=True)
    parser.add_argument("--script", type=Path, required=True)
    parser.add_argument("--switch-node", type=int, required=True)
    parser.add_argument("--procedure", type=int, required=True)
    parser.add_argument("--nav-x", type=int, required=True)
    parser.add_argument("--nav-z", type=int, required=True)
    args = parser.parse_args()
    args.scene.write_bytes(
        preset_switch(args.scene.read_bytes(), args.switch_node)
    )
    args.script.write_bytes(
        patch_landing(
            args.script.read_bytes(),
            args.procedure,
            args.nav_x,
            args.nav_z,
        )
    )
    print(
        f"Prepared route regression: switch {args.switch_node}, "
        f"procedure {args.procedure} landing "
        f"({args.nav_x}, {args.nav_z})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
