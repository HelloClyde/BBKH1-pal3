"""Build a compact fixed-cell bitmap font for PAL3 dialogue text."""

from __future__ import annotations

import hashlib
import struct
from pathlib import Path
from typing import Iterable

from PIL import Image, ImageDraw, ImageFont

from pal3_pack import (
    MAGIC_FONT,
    SectionPayload,
    SectionType,
    build_pack,
    parse_pack,
)
from pal3_sce import SceListItem, SceProgram


FONT_WIDTH = 14
FONT_HEIGHT = 16
FONT_ROW_BYTES = (FONT_WIDTH + 7) // 8
FONT_INFO = struct.Struct("<6I")
FONT_GLYPH = struct.Struct("<2I")


def locate_font(explicit: Path | None = None) -> Path:
    candidates = (
        explicit,
        Path(r"C:\Windows\Fonts\simsun.ttc"),
        Path(r"C:\Windows\Fonts\simhei.ttf"),
        Path(r"C:\Windows\Fonts\msyh.ttc"),
    )
    for candidate in candidates:
        if candidate and candidate.is_file():
            return candidate.resolve()
    raise FileNotFoundError(
        "No Chinese TrueType font found; pass --font with a local font"
    )


def collect_program_codepoints(program: SceProgram) -> tuple[int, ...]:
    codepoints: set[int] = set()

    def add_text(text: str) -> None:
        codepoints.update(
            ord(character) for character in text
            if ord(character) >= 0x80
        )

    for procedure in program.procedures:
        add_text(procedure.source.name)
        for instruction in procedure.instructions:
            for operand in instruction.operands:
                if isinstance(operand, str):
                    add_text(operand)
                elif isinstance(operand, tuple):
                    for item in operand:
                        if isinstance(item, SceListItem):
                            add_text(item.text)
    return tuple(sorted(codepoints))


def collect_programs_codepoints(
    programs: Iterable[SceProgram],
) -> tuple[int, ...]:
    return tuple(sorted({
        codepoint
        for program in programs
        for codepoint in collect_program_codepoints(program)
    }))


def collect_texts_codepoints(
    texts: Iterable[str],
) -> tuple[int, ...]:
    return tuple(sorted({
        ord(character)
        for text in texts
        for character in text
        if ord(character) >= 0x80
    }))


def encode_font_pack(
    glyphs: dict[int, bytes],
    source_sha256: bytes,
    *,
    width: int = FONT_WIDTH,
    height: int = FONT_HEIGHT,
) -> bytes:
    row_bytes = (width + 7) // 8
    glyph_size = row_bytes * height
    records = bytearray()
    bitmaps = bytearray()
    for codepoint in sorted(glyphs):
        bitmap = glyphs[codepoint]
        if not 0x80 <= codepoint <= 0x10FFFF:
            raise ValueError(f"invalid non-ASCII codepoint {codepoint:#x}")
        if len(bitmap) != glyph_size:
            raise ValueError(
                f"glyph {codepoint:#x} has {len(bitmap)} bytes, "
                f"expected {glyph_size}"
            )
        records.extend(FONT_GLYPH.pack(codepoint, len(bitmaps)))
        bitmaps.extend(bitmap)
    info = FONT_INFO.pack(
        len(glyphs),
        width,
        height,
        row_bytes,
        glyph_size,
        0,
    )
    return build_pack(
        MAGIC_FONT,
        (
            SectionPayload(
                SectionType.FONT_INFO,
                info,
                count=1,
                stride=FONT_INFO.size,
            ),
            SectionPayload(
                SectionType.FONT_GLYPHS,
                bytes(records),
                count=len(glyphs),
                stride=FONT_GLYPH.size,
            ),
            SectionPayload(
                SectionType.FONT_BITMAPS,
                bytes(bitmaps),
                count=len(bitmaps),
                stride=1,
            ),
        ),
        source_sha256,
    )


def decode_font_pack(
    data: bytes,
) -> tuple[int, int, dict[int, bytes], bytes]:
    """Decode a validated P3F pack for deterministic incremental merging."""
    pack = parse_pack(data, MAGIC_FONT)
    info = pack.section(SectionType.FONT_INFO)
    records = pack.section(SectionType.FONT_GLYPHS)
    bitmaps = pack.section(SectionType.FONT_BITMAPS)
    if info.size != FONT_INFO.size or info.count != 1:
        raise ValueError("font info section has an invalid layout")
    glyph_count, width, height, row_bytes, glyph_size, reserved = (
        FONT_INFO.unpack(info.data)
    )
    if (
        width == 0
        or height == 0
        or row_bytes != (width + 7) // 8
        or glyph_size != row_bytes * height
        or reserved != 0
        or records.count != glyph_count
        or records.stride != FONT_GLYPH.size
        or bitmaps.size != glyph_count * glyph_size
    ):
        raise ValueError("font pack metadata is inconsistent")
    glyphs: dict[int, bytes] = {}
    for index in range(glyph_count):
        codepoint, offset = FONT_GLYPH.unpack_from(
            records.data, index * FONT_GLYPH.size
        )
        if (
            codepoint in glyphs
            or offset != index * glyph_size
            or offset + glyph_size > bitmaps.size
        ):
            raise ValueError("font glyph table is inconsistent")
        glyphs[codepoint] = bytes(bitmaps.data[offset : offset + glyph_size])
    return width, height, glyphs, pack.source_sha256


def merge_font_packs(existing: bytes, addition: bytes) -> bytes:
    """Add only previously absent glyphs while preserving existing bitmaps."""
    old_width, old_height, old_glyphs, old_source = decode_font_pack(existing)
    new_width, new_height, new_glyphs, new_source = decode_font_pack(addition)
    if (old_width, old_height) != (new_width, new_height):
        raise ValueError("cannot merge fonts with different cell sizes")
    added_codepoints = sorted(set(new_glyphs) - set(old_glyphs))
    if not added_codepoints:
        return existing
    merged = dict(old_glyphs)
    merged.update({codepoint: new_glyphs[codepoint] for codepoint in added_codepoints})
    digest = hashlib.sha256()
    digest.update(b"P3F-INCREMENTAL\0")
    digest.update(old_source)
    digest.update(new_source)
    for codepoint in added_codepoints:
        digest.update(struct.pack("<I", codepoint))
        digest.update(new_glyphs[codepoint])
    return encode_font_pack(
        merged,
        digest.digest(),
        width=old_width,
        height=old_height,
    )


def build_font_pack_for_programs(
    programs: Iterable[SceProgram],
    font_path: Path,
    *,
    extra_texts: Iterable[str] = (),
) -> bytes:
    codepoint_set = set(collect_programs_codepoints(programs))
    codepoint_set.update(collect_texts_codepoints(extra_texts))
    codepoints = tuple(sorted(codepoint_set))
    font = ImageFont.truetype(str(font_path), 14)
    glyphs: dict[int, bytes] = {}
    for codepoint in codepoints:
        image = Image.new("1", (FONT_WIDTH, FONT_HEIGHT), 0)
        ImageDraw.Draw(image).text(
            (0, 0),
            chr(codepoint),
            font=font,
            fill=1,
            stroke_width=0,
        )
        packed = bytearray()
        for y in range(FONT_HEIGHT):
            for byte_x in range(FONT_ROW_BYTES):
                value = 0
                for bit in range(8):
                    x = byte_x * 8 + bit
                    if x < FONT_WIDTH and image.getpixel((x, y)):
                        value |= 1 << (7 - bit)
                packed.append(value)
        glyphs[codepoint] = bytes(packed)
    digest = hashlib.sha256()
    with font_path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    for codepoint in codepoints:
        digest.update(struct.pack("<I", codepoint))
    return encode_font_pack(glyphs, digest.digest())


def build_font_pack(
    program: SceProgram, font_path: Path
) -> bytes:
    return build_font_pack_for_programs((program,), font_path)
