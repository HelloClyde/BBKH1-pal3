"""Encode quantized PAL3 actor animation into a versioned .p3a pack."""

from __future__ import annotations

import struct
from typing import Sequence

from pal3_pack import (
    MAGIC_ACTOR,
    SectionPayload,
    SectionType,
    build_pack,
)


TEXTURE_SIZE = 256
ACTOR_INFO = struct.Struct("<6I")
ACTOR_TIMING = struct.Struct("<I")
FRAME_VERTEX = struct.Struct("<3h")
ACTOR_CORNER = struct.Struct("<H2i")
ACTOR_TEXTURE_INDEX = struct.Struct("<H")
ACTOR_TRIANGLE_SIZE = ACTOR_CORNER.size * 3 + ACTOR_TEXTURE_INDEX.size


def encode_actor_pack(
    frames: Sequence[Sequence[tuple[int, int, int]]],
    triangles: Sequence[Sequence[tuple[int, int, int]]],
    texture: Sequence[int] | Sequence[Sequence[int]],
    source_sha256: bytes,
    duration_ticks: int | None = None,
) -> bytes:
    if not frames or not frames[0]:
        raise ValueError("actor has no animation frames")
    vertex_count = len(frames[0])
    if any(len(frame) != vertex_count for frame in frames):
        raise ValueError("actor topology changes between frames")
    if duration_ticks is None:
        duration_ticks = max(1, len(frames) * 2)
    if not 0 < duration_ticks <= 0xFFFFFFFF:
        raise ValueError("actor duration is out of range")
    expected_texels = TEXTURE_SIZE * TEXTURE_SIZE
    if texture and isinstance(texture[0], int):
        textures = [texture]
    else:
        textures = list(texture)
    if not textures:
        raise ValueError("actor has no textures")
    for texture_index, pixels in enumerate(textures):
        if len(pixels) != expected_texels:
            raise ValueError(
                f"actor texture {texture_index} has {len(pixels)} "
                f"texels, expected {expected_texels}"
            )

    frame_bytes = bytearray()
    for frame in frames:
        for vertex in frame:
            frame_bytes.extend(FRAME_VERTEX.pack(*vertex))

    triangle_bytes = bytearray()
    for triangle in triangles:
        if len(triangle) != 3:
            raise ValueError("actor triangle does not have three corners")
        texture_index = (
            triangle[0][3] if len(triangle[0]) >= 4 else 0
        )
        if not 0 <= texture_index < len(textures):
            raise ValueError(
                f"actor texture index out of range: {texture_index}"
            )
        for corner in triangle:
            vertex, u, v = corner[:3]
            corner_texture = corner[3] if len(corner) >= 4 else 0
            if corner_texture != texture_index:
                raise ValueError(
                    "actor triangle corners use different textures"
                )
            if not 0 <= vertex < vertex_count:
                raise ValueError(f"actor vertex index out of range: {vertex}")
            triangle_bytes.extend(ACTOR_CORNER.pack(vertex, u, v))
        triangle_bytes.extend(ACTOR_TEXTURE_INDEX.pack(texture_index))

    flat_textures = [
        pixel for pixels in textures for pixel in pixels
    ]
    texture_bytes = struct.pack(
        f"<{len(flat_textures)}H", *flat_textures
    )
    info = ACTOR_INFO.pack(
        len(frames),
        vertex_count,
        len(triangles),
        TEXTURE_SIZE,
        TEXTURE_SIZE,
        len(textures),
    )
    return build_pack(
        MAGIC_ACTOR,
        [
            SectionPayload(
                SectionType.ACTOR_INFO,
                info,
                count=1,
                stride=ACTOR_INFO.size,
            ),
            SectionPayload(
                SectionType.ACTOR_FRAMES,
                bytes(frame_bytes),
                count=len(frames) * vertex_count,
                stride=FRAME_VERTEX.size,
            ),
            SectionPayload(
                SectionType.ACTOR_TRIANGLES,
                bytes(triangle_bytes),
                count=len(triangles),
                stride=ACTOR_TRIANGLE_SIZE,
            ),
            SectionPayload(
                SectionType.ACTOR_TEXTURE,
                texture_bytes,
                count=len(textures),
                stride=expected_texels * 2,
            ),
            SectionPayload(
                SectionType.ACTOR_TIMING,
                ACTOR_TIMING.pack(duration_ticks),
                count=1,
                stride=ACTOR_TIMING.size,
            ),
        ],
        source_sha256,
        flags=1,  # Canonical top-left UV origin; never apply legacy V repair.
    )
