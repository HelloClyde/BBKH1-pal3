"""Versioned little-endian pack format shared by PAL3 host tools."""

from __future__ import annotations

import hashlib
import struct
import zlib
from dataclasses import dataclass
from enum import IntEnum
from pathlib import Path
from typing import Iterable


FORMAT_VERSION = 1
HEADER = struct.Struct("<4sHHIIIII32sI")
SECTION = struct.Struct("<6I")
HEADER_SIZE = HEADER.size
SECTION_SIZE = SECTION.size

MAGIC_MANIFEST = b"P3M\0"
MAGIC_SCENE = b"P3S\0"
MAGIC_ACTOR = b"P3A\0"
MAGIC_SCRIPT = b"P3C\0"
MAGIC_FONT = b"P3F\0"
MAGIC_IMAGE = b"P3I\0"
MAGIC_COMBAT = b"P3B\0"
VALID_MAGICS = {
    MAGIC_MANIFEST,
    MAGIC_SCENE,
    MAGIC_ACTOR,
    MAGIC_SCRIPT,
    MAGIC_FONT,
    MAGIC_IMAGE,
    MAGIC_COMBAT,
}


class SectionType(IntEnum):
    MANIFEST_INFO = 0x00010001
    MANIFEST_ENTRIES = 0x00010002
    STRINGS = 0x00010003
    SCENE_INFO = 0x00020001
    SCENE_TRIANGLES = 0x00020002
    SCENE_TEXTURES = 0x00020003
    SCENE_NAV_LAYERS = 0x00020004
    SCENE_NAV_CELLS = 0x00020005
    SCENE_SECTORS = 0x00020006
    SCENE_SCN_INFO = 0x00020007
    SCENE_ROLES = 0x00020008
    SCENE_NODES = 0x00020009
    SCENE_WAYPOINTS = 0x0002000A
    SCENE_STRINGS = 0x0002000B
    SCENE_LIGHT_INFO = 0x0002000C
    SCENE_LIGHTS = 0x0002000D
    SCENE_OBJECT_ANIMATIONS = 0x0002000E
    SCENE_OBJECT_ANIMATION_VERTICES = 0x0002000F
    SCENE_SKI_PATH = 0x00020010
    SCENE_SKI_REWARDS = 0x00020011
    SCENE_ENCOUNTERS = 0x00020012
    SCENE_PICKUPS = 0x00020013
    ACTOR_INFO = 0x00030001
    ACTOR_FRAMES = 0x00030002
    ACTOR_TRIANGLES = 0x00030003
    ACTOR_TEXTURE = 0x00030004
    ACTOR_TIMING = 0x00030005
    SCRIPT_INFO = 0x00040001
    SCRIPT_CODE = 0x00040002
    SCRIPT_PROCEDURES = 0x00040003
    SCRIPT_CONSTANTS = 0x00040004
    SCRIPT_LOCALS = 0x00040005
    SCRIPT_RESTS = 0x00040006
    SCRIPT_SHOPS = 0x00040007
    SCRIPT_SHOP_ITEMS = 0x00040008
    FONT_INFO = 0x00050001
    FONT_GLYPHS = 0x00050002
    FONT_BITMAPS = 0x00050003
    IMAGE_INFO = 0x00060001
    IMAGE_PIXELS = 0x00060002
    IMAGE_ALPHA = 0x00060003
    COMBAT_INFO = 0x00070001
    COMBAT_ACTORS = 0x00070002
    COMBAT_STRINGS = 0x00070003
    COMBAT_SKILLS = 0x00070004
    COMBAT_ITEMS = 0x00070005
    COMBAT_FORMATION = 0x00070006
    COMBAT_LEVEL_EXPERIENCE = 0x00070007
    COMBAT_EFFECTS = 0x00070008
    COMBAT_EFFECT_SFX = 0x00070009
    COMBAT_EFFECT_GROUPS = 0x0007000A
    COMBAT_EFFECT_VISUAL_GROUPS = 0x0007000B
    COMBAT_EFFECT_VISUAL_OBJECTS = 0x0007000C
    COMBAT_EFFECT_VISUAL_TASKS = 0x0007000D
    COMBAT_EFFECT_VISUAL_TEXTURES = 0x0007000E
    COMBAT_EFFECT_VISUAL_PIXELS = 0x0007000F
    COMBAT_EFFECT_VISUAL_ALPHA = 0x00070010


@dataclass(frozen=True)
class SectionPayload:
    type: int
    data: bytes
    count: int = 0
    stride: int = 0
    flags: int = 0

    def validate(self) -> None:
        if not 0 < self.type <= 0xFFFFFFFF:
            raise ValueError(f"invalid section type {self.type!r}")
        if not 0 <= self.flags <= 0xFFFFFFFF:
            raise ValueError(f"invalid section flags {self.flags!r}")
        if not 0 <= self.count <= 0xFFFFFFFF:
            raise ValueError(f"invalid section count {self.count!r}")
        if not 0 <= self.stride <= 0xFFFFFFFF:
            raise ValueError(f"invalid section stride {self.stride!r}")
        if self.stride and self.count * self.stride != len(self.data):
            raise ValueError(
                f"section {self.type:#x}: count*stride does not match size"
            )


@dataclass(frozen=True)
class ParsedSection:
    type: int
    flags: int
    offset: int
    size: int
    count: int
    stride: int
    data: memoryview


@dataclass(frozen=True)
class ParsedPack:
    magic: bytes
    version: int
    flags: int
    source_sha256: bytes
    sections: tuple[ParsedSection, ...]

    def section(self, section_type: int) -> ParsedSection:
        matches = [
            section for section in self.sections
            if section.type == int(section_type)
        ]
        if len(matches) != 1:
            raise ValueError(
                f"expected one section {int(section_type):#x}, "
                f"found {len(matches)}"
            )
        return matches[0]


def align4(value: int) -> int:
    return (value + 3) & ~3


def source_digest(chunks: Iterable[bytes]) -> bytes:
    digest = hashlib.sha256()
    for chunk in chunks:
        digest.update(chunk)
    return digest.digest()


def build_pack(
    magic: bytes,
    sections: Iterable[SectionPayload],
    source_sha256: bytes,
    *,
    flags: int = 0,
) -> bytes:
    section_list = list(sections)
    if magic not in VALID_MAGICS:
        raise ValueError(f"unsupported pack magic {magic!r}")
    if len(source_sha256) != 32:
        raise ValueError("source_sha256 must contain 32 raw bytes")
    if not section_list:
        raise ValueError("a pack must contain at least one section")
    if len(section_list) > 0xFFFF:
        raise ValueError("too many sections")
    for section in section_list:
        section.validate()
    types = [section.type for section in section_list]
    if len(set(types)) != len(types):
        raise ValueError("duplicate section type")

    table_offset = HEADER_SIZE
    payload_offset = align4(
        table_offset + len(section_list) * SECTION_SIZE
    )
    cursor = payload_offset
    table = bytearray()
    payload = bytearray()
    for section in section_list:
        aligned = align4(cursor)
        payload.extend(b"\0" * (aligned - cursor))
        cursor = aligned
        table.extend(
            SECTION.pack(
                section.type,
                section.flags,
                cursor,
                len(section.data),
                section.count,
                section.stride,
            )
        )
        payload.extend(section.data)
        cursor += len(section.data)

    table_padding = payload_offset - (
        table_offset + len(section_list) * SECTION_SIZE
    )
    body = bytes(table) + b"\0" * table_padding + bytes(payload)
    file_size = HEADER_SIZE + len(body)
    header = HEADER.pack(
        magic,
        FORMAT_VERSION,
        HEADER_SIZE,
        flags,
        len(section_list),
        table_offset,
        file_size,
        zlib.crc32(body) & 0xFFFFFFFF,
        source_sha256,
        0,
    )
    return header + body


def parse_pack(data: bytes, expected_magic: bytes | None = None) -> ParsedPack:
    if len(data) < HEADER_SIZE:
        raise ValueError("pack is smaller than its header")
    (
        magic,
        version,
        header_size,
        flags,
        section_count,
        table_offset,
        file_size,
        payload_crc32,
        source_sha256,
        reserved,
    ) = HEADER.unpack_from(data)
    if magic not in VALID_MAGICS:
        raise ValueError(f"unknown pack magic {magic!r}")
    if expected_magic is not None and magic != expected_magic:
        raise ValueError(
            f"pack magic mismatch: expected {expected_magic!r}, got {magic!r}"
        )
    if version != FORMAT_VERSION:
        raise ValueError(f"unsupported pack version {version}")
    if header_size != HEADER_SIZE or table_offset != HEADER_SIZE:
        raise ValueError("unsupported header or section table layout")
    if reserved != 0:
        raise ValueError("reserved header field is not zero")
    if file_size != len(data):
        raise ValueError(
            f"file size mismatch: header={file_size}, actual={len(data)}"
        )
    table_end = table_offset + section_count * SECTION_SIZE
    if section_count == 0 or table_end > len(data):
        raise ValueError("section table is empty or out of bounds")
    if zlib.crc32(data[HEADER_SIZE:]) & 0xFFFFFFFF != payload_crc32:
        raise ValueError("pack CRC32 mismatch")

    parsed: list[ParsedSection] = []
    seen_types: set[int] = set()
    ranges: list[tuple[int, int]] = []
    for index in range(section_count):
        entry_offset = table_offset + index * SECTION_SIZE
        section_type, section_flags, offset, size, count, stride = (
            SECTION.unpack_from(data, entry_offset)
        )
        end = offset + size
        if section_type == 0 or section_type in seen_types:
            raise ValueError("section type is zero or duplicated")
        if offset & 3 or offset < align4(table_end) or end > len(data):
            raise ValueError(f"section {section_type:#x} is out of bounds")
        if stride and count * stride != size:
            raise ValueError(
                f"section {section_type:#x} has inconsistent count/stride"
            )
        for other_start, other_end in ranges:
            if offset < other_end and other_start < end:
                raise ValueError("section payloads overlap")
        seen_types.add(section_type)
        ranges.append((offset, end))
        parsed.append(
            ParsedSection(
                section_type,
                section_flags,
                offset,
                size,
                count,
                stride,
                memoryview(data)[offset:end],
            )
        )
    return ParsedPack(
        magic,
        version,
        flags,
        source_sha256,
        tuple(parsed),
    )


def write_pack(
    path: Path,
    magic: bytes,
    sections: Iterable[SectionPayload],
    source_sha256: bytes,
    *,
    flags: int = 0,
) -> None:
    data = build_pack(magic, sections, source_sha256, flags=flags)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
