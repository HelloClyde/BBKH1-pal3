"""Build the strictly recoverable PAL3 FlexEffect quad subset.

The retail database has many overwritten object-type slots.  This module
only emits groups whose complete object references survive and whose class,
task, and texture features fit the bounded device renderer.  Unsupported
fields are rejected instead of approximated silently.
"""

from __future__ import annotations

import io
import math
import struct
from collections.abc import Callable
from dataclasses import dataclass

from PIL import Image

from pal3_flex_effect import (
    EffectGroup,
    EffectObjectType,
    EffectTask,
    FlexEffectDatabase,
    pal3_name_crc,
)


EFFECT_VISUAL_TEXTURE_SIZE = 64
EFFECT_VISUAL_FLAG_BILLBOARD = 0x01
_QUAD_CLASS_CRC = pal3_name_crc(b"quad")
_SUPPORTED_TASK_VALUE_INDICES = frozenset((1, 2, 3, 14, 18, 19))


@dataclass(frozen=True)
class EffectVisualTexture:
    resource_path: str
    width: int
    height: int
    pixels: bytes
    alpha: bytes


@dataclass(frozen=True)
class EffectVisualTask:
    start_ticks: int
    duration_ticks: int
    speed_x: int
    speed_y: int
    speed_z: int
    speed_alpha: int


@dataclass(frozen=True)
class EffectVisualObject:
    texture_index: int
    position: tuple[int, int, int]
    size: int
    color_rgb565: int
    initial_alpha: int
    flags: int
    tasks: tuple[EffectVisualTask, ...]


@dataclass(frozen=True)
class EffectVisualGroup:
    group_id: int
    objects: tuple[EffectVisualObject, ...]


@dataclass(frozen=True)
class EffectVisualBuild:
    groups: tuple[EffectVisualGroup, ...]
    textures: tuple[EffectVisualTexture, ...]
    sources: tuple[tuple[str, bytes], ...]


def _ticks(seconds: float) -> int:
    return int(math.floor(seconds * 30.0 + 0.5))


def _exact_integer(value: float, label: str, minimum: int, maximum: int) -> int:
    if not math.isfinite(value):
        raise ValueError(f"{label} is not finite")
    result = int(round(value))
    if abs(value - result) > 0.00001 or result < minimum or result > maximum:
        raise ValueError(f"{label} is outside exact integer device range")
    return result


def _resource_path(resource_name: str) -> str:
    path = resource_name.replace("\\", "/").strip("/").lower()
    if not path or any(part in ("", ".", "..") for part in path.split("/")):
        raise ValueError("invalid FlexEffect texture path")
    if path.endswith(".tga"):
        path = path[:-4] + ".dds"
    if not path.endswith((".dds", ".tga", ".jpg", ".jpeg", ".png")):
        raise ValueError("unsupported FlexEffect texture format")
    return path


def _rgb565(red: int, green: int, blue: int) -> int:
    return ((red & 0xF8) << 8) | ((green & 0xFC) << 3) | (blue >> 3)


def _convert_texture(path: str, source: bytes) -> EffectVisualTexture:
    if not source:
        raise ValueError(f"empty FlexEffect texture {path}")
    try:
        with Image.open(io.BytesIO(source)) as opened:
            image = opened.convert("RGBA")
    except OSError as error:
        raise ValueError(f"invalid FlexEffect texture {path}") from error
    resampling = getattr(Image, "Resampling", Image).LANCZOS
    image = image.resize(
        (EFFECT_VISUAL_TEXTURE_SIZE, EFFECT_VISUAL_TEXTURE_SIZE),
        resampling,
    )
    pixels = bytearray()
    alpha = bytearray()
    image_pixels = image.load()
    for y in range(image.height):
        for x in range(image.width):
            red, green, blue, opacity = image_pixels[x, y]
            pixels.extend(struct.pack("<H", _rgb565(red, green, blue)))
            alpha.append(opacity)
    if not any(alpha):
        raise ValueError(f"transparent FlexEffect texture {path}")
    return EffectVisualTexture(
        resource_path=path,
        width=EFFECT_VISUAL_TEXTURE_SIZE,
        height=EFFECT_VISUAL_TEXTURE_SIZE,
        pixels=bytes(pixels),
        alpha=bytes(alpha),
    )


def _convert_task(task: EffectTask, group_id: int) -> EffectVisualTask:
    if (
        task.required_loops != 0
        or task.create_time_slot != 0.0
        or task.create_new
        or task.modify_last
        or task.y_stretch_speed != 0.0
        or any(value != 0.0 for value in task.reserved)
        or any(
            value != 0.0 and index not in _SUPPORTED_TASK_VALUE_INDICES
            for index, value in enumerate(task.values)
        )
    ):
        raise ValueError(f"effect group {group_id} uses unsupported quad task")
    start_ticks = _ticks(task.start_time)
    duration_ticks = _ticks(task.expected_time)
    if not 0 <= start_ticks <= 0xFFFF or not 1 <= duration_ticks <= 0xFFFF:
        raise ValueError(f"effect group {group_id} task time is outside device range")
    return EffectVisualTask(
        start_ticks=start_ticks,
        duration_ticks=duration_ticks,
        speed_x=_exact_integer(task.values[1], "quad speed X", -32768, 32767),
        speed_y=_exact_integer(task.values[2], "quad speed Y", -32768, 32767),
        speed_z=_exact_integer(task.values[3], "quad speed Z", -32768, 32767),
        speed_alpha=_exact_integer(
            task.values[14], "quad alpha speed", -32768, 32767
        ),
    )


def _convert_object(
    effect_type: EffectObjectType,
    tasks: tuple[EffectTask, ...],
    texture_index: int,
    group_id: int,
) -> EffectVisualObject:
    alpha = (effect_type.color >> 24) & 0xFF
    rgb = effect_type.color & 0xFFFFFF
    if (
        effect_type.class_crc != _QUAD_CLASS_CRC
        or effect_type.frame_rows != 1
        or effect_type.frame_columns != 1
        or effect_type.frame_count != 1
        or effect_type.frames_per_second != 0.0
        or effect_type.max_quad_count != 1
        or effect_type.additive
        or not effect_type.billboard
        or effect_type.ignore_z
        or rgb != 0xFFFFFF
        or not tasks
    ):
        raise ValueError(f"effect group {group_id} uses unsupported object type")
    position = tuple(
        _exact_integer(value, "quad position", -32768, 32767)
        for value in effect_type.position
    )
    size = _exact_integer(effect_type.size, "quad size", 1, 0xFFFF)
    converted_tasks = tuple(
        _convert_task(task, group_id)
        for task in sorted(tasks, key=lambda value: value.task_index)
    )
    return EffectVisualObject(
        texture_index=texture_index,
        position=position,
        size=size,
        color_rgb565=0xFFFF,
        initial_alpha=alpha,
        flags=EFFECT_VISUAL_FLAG_BILLBOARD,
        tasks=converted_tasks,
    )


def build_supported_effect_visuals(
    database: FlexEffectDatabase,
    read_resource: Callable[[str], bytes],
) -> EffectVisualBuild:
    """Convert every fully closed group supported by the device renderer."""
    types = database.types_by_crc
    textures: list[EffectVisualTexture] = []
    texture_indices: dict[str, int] = {}
    sources: list[tuple[str, bytes]] = []
    groups: list[EffectVisualGroup] = []
    for group in database.fully_resolved_groups:
        objects: list[EffectVisualObject] = []
        for object_index, type_crc in enumerate(group.type_crcs):
            effect_type = types[type_crc]
            path = _resource_path(effect_type.resource_name)
            texture_index = texture_indices.get(path)
            if texture_index is None:
                source = read_resource(path)
                texture_index = len(textures)
                texture_indices[path] = texture_index
                textures.append(_convert_texture(path, source))
                sources.append((path, source))
            object_tasks = tuple(
                task for task in group.tasks
                if task.object_index == object_index
            )
            objects.append(_convert_object(
                effect_type,
                object_tasks,
                texture_index,
                group.index,
            ))
        if objects:
            groups.append(EffectVisualGroup(group.index, tuple(objects)))
    return EffectVisualBuild(
        groups=tuple(groups),
        textures=tuple(textures),
        sources=tuple(sources),
    )
