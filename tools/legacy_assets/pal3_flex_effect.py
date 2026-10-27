"""Strict reader for the sparse PAL3 FlexEffect database.

The retail file is a pair of fixed-size arrays.  Some editor slots contain
unrelated stale bytes, so a set validity flag is accepted only when the type
name CRC, registered class CRC, strings, and finite numeric fields agree.
Group records are classified independently because the surviving group array
can legitimately refer to type records that were overwritten in the retail
file.
"""

from __future__ import annotations

import math
import struct
from dataclasses import dataclass


EFFECT_OBJECT_TYPE_COUNT = 1324
EFFECT_OBJECT_TYPE_SIZE = 280
EFFECT_GROUP_COUNT = 560
EFFECT_GROUP_OBJECT_COUNT = 16
EFFECT_TASKS_PER_OBJECT = 8
EFFECT_TASK_SIZE = 124
EFFECT_GROUP_SIZE = 15940
EFFECT_DATABASE_SIZE = (
    EFFECT_OBJECT_TYPE_COUNT * EFFECT_OBJECT_TYPE_SIZE
    + EFFECT_GROUP_COUNT * EFFECT_GROUP_SIZE
)

_TYPE_PREFIX = struct.Struct("<I32sI128s3if5fIi4B16f")
_GROUP_HEADER = struct.Struct("<i16I")
_TASK_FLOATS = struct.Struct("<20fif3Bxf7f")


def pal3_name_crc(data: bytes) -> int:
    """Compute the non-reflected CRC variant used by PAL3 names."""
    if not data or data[0] == 0:
        return 0
    table = []
    for value in range(256):
        crc = value << 24
        for _ in range(8):
            crc = (
                (crc << 1) ^ 0x04C11DB7
                if crc & 0x80000000 else crc << 1
            ) & 0xFFFFFFFF
        table.append(crc)
    result = 0
    prefix_size = min(4, len(data))
    for index in range(prefix_size):
        if data[index] == 0:
            break
        result |= data[index] << (24 - index * 8)
    result = (~result) & 0xFFFFFFFF
    for value in data[4:]:
        if value == 0:
            break
        result = (
            ((result << 8) & 0xFFFFFFFF) | value
        ) ^ table[result >> 24]
    return (~result) & 0xFFFFFFFF


REGISTERED_EFFECT_CLASSES = frozenset(
    pal3_name_crc(name.encode("ascii"))
    for name in (
        "particle", "quad", "action", "camera", "time",
        "cylinder", "model", "callback", "grid", "explosive",
        "meteor", "audio", "shock", "bink", "quake",
    )
)


@dataclass(frozen=True)
class EffectObjectType:
    index: int
    class_crc: int
    type_name: str
    type_crc: int
    resource_name: str
    frame_rows: int
    frame_columns: int
    frame_count: int
    frames_per_second: float
    position: tuple[float, float, float]
    start_angle: float
    size: float
    color: int
    max_quad_count: int
    additive: bool
    billboard: bool
    ignore_z: bool
    parameters: tuple[float, ...]


@dataclass(frozen=True)
class EffectTask:
    object_index: int
    task_index: int
    values: tuple[float, ...]
    required_loops: int
    create_time_slot: float
    create_new: bool
    modify_last: bool
    y_stretch_speed: float
    reserved: tuple[float, ...]

    @property
    def start_time(self) -> float:
        return self.values[18]

    @property
    def expected_time(self) -> float:
        return self.values[19]

    @property
    def end_time(self) -> float:
        return self.start_time + self.expected_time


@dataclass(frozen=True)
class EffectGroup:
    index: int
    type_crcs: tuple[int, ...]
    tasks: tuple[EffectTask, ...]

    @property
    def object_count(self) -> int:
        return len(self.type_crcs)

    @property
    def duration_seconds(self) -> float:
        return max((task.end_time for task in self.tasks), default=0.0)

    @property
    def duration_ticks(self) -> int:
        if not self.tasks:
            return 0
        ticks = int(math.floor(self.duration_seconds * 30.0 + 0.5))
        return max(1, ticks)

    @property
    def timing(self) -> EffectGroupTiming:
        return EffectGroupTiming(
            group_id=self.index,
            duration_ticks=self.duration_ticks,
            object_count=self.object_count,
            task_count=len(self.tasks),
        )


@dataclass(frozen=True)
class EffectGroupTiming:
    group_id: int
    duration_ticks: int
    object_count: int
    task_count: int


@dataclass(frozen=True)
class FlexEffectDatabase:
    object_types: tuple[EffectObjectType, ...]
    groups: tuple[EffectGroup, ...]
    corrupt_valid_type_indices: tuple[int, ...]
    structurally_invalid_group_indices: tuple[int, ...]

    @property
    def types_by_crc(self) -> dict[int, EffectObjectType]:
        return {effect.type_crc: effect for effect in self.object_types}

    @property
    def fully_resolved_groups(self) -> tuple[EffectGroup, ...]:
        known = self.types_by_crc
        return tuple(
            group for group in self.groups
            if group.type_crcs and all(crc in known for crc in group.type_crcs)
        )


def _fixed_gbk(raw: bytes) -> str:
    end = raw.find(b"\0")
    if end < 0:
        raise ValueError("fixed string has no terminator")
    return raw[:end].decode("gbk")


def _read_object_type(
    data: bytes, index: int
) -> EffectObjectType | None:
    offset = index * EFFECT_OBJECT_TYPE_SIZE
    values = _TYPE_PREFIX.unpack_from(data, offset)
    valid = values[15]
    if valid != 1:
        return None
    class_crc = values[0]
    raw_type_name = values[1]
    type_crc = values[2]
    try:
        type_name = _fixed_gbk(raw_type_name)
        resource_name = _fixed_gbk(values[3])
    except (UnicodeDecodeError, ValueError):
        return None
    type_bytes = raw_type_name.split(b"\0", 1)[0]
    numeric = (*values[7:13], *values[19:])
    if (
        not type_name
        or class_crc not in REGISTERED_EFFECT_CLASSES
        or pal3_name_crc(type_bytes) != type_crc
        or not all(math.isfinite(value) for value in numeric)
        or values[4] < 0
        or values[5] < 0
        or values[6] < 0
        or values[14] < 0
        or any(flag not in (0, 1) for flag in values[15:19])
    ):
        return None
    return EffectObjectType(
        index=index,
        class_crc=class_crc,
        type_name=type_name,
        type_crc=type_crc,
        resource_name=resource_name,
        frame_rows=values[4],
        frame_columns=values[5],
        frame_count=values[6],
        frames_per_second=values[7],
        position=(values[8], values[9], values[10]),
        start_angle=values[11],
        size=values[12],
        color=values[13],
        max_quad_count=values[14],
        additive=bool(values[16]),
        billboard=bool(values[17]),
        ignore_z=bool(values[18]),
        parameters=tuple(values[19:]),
    )


def _read_group(data: bytes, index: int) -> EffectGroup | None:
    base = EFFECT_OBJECT_TYPE_COUNT * EFFECT_OBJECT_TYPE_SIZE
    offset = base + index * EFFECT_GROUP_SIZE
    header = _GROUP_HEADER.unpack_from(data, offset)
    object_count = header[0]
    if object_count < 0 or object_count > EFFECT_GROUP_OBJECT_COUNT:
        return None
    tasks = []
    structurally_valid = True
    for object_index in range(EFFECT_GROUP_OBJECT_COUNT):
        for task_index in range(EFFECT_TASKS_PER_OBJECT):
            task_offset = offset + _GROUP_HEADER.size + (
                object_index * EFFECT_TASKS_PER_OBJECT + task_index
            ) * EFFECT_TASK_SIZE
            values = _TASK_FLOATS.unpack_from(data, task_offset)
            flags = values[22:25]
            if any(flag not in (0, 1) for flag in flags):
                structurally_valid = False
                continue
            if values[22] != 1:
                continue
            numeric = (*values[:20], values[21], *values[25:])
            if (
                object_index >= object_count
                or not all(math.isfinite(value) for value in numeric)
                or values[18] < 0.0
                or values[19] < 0.0
                or values[18] + values[19] > 2184.0
            ):
                structurally_valid = False
                continue
            tasks.append(EffectTask(
                object_index=object_index,
                task_index=task_index,
                values=tuple(values[:20]),
                required_loops=values[20],
                create_time_slot=values[21],
                create_new=bool(values[23]),
                modify_last=bool(values[24]),
                y_stretch_speed=values[25],
                reserved=tuple(values[26:]),
            ))
    if not structurally_valid:
        return None
    return EffectGroup(
        index=index,
        type_crcs=tuple(header[1:1 + object_count]),
        tasks=tuple(tasks),
    )


def read_flex_effect_database(data: bytes) -> FlexEffectDatabase:
    if len(data) != EFFECT_DATABASE_SIZE:
        raise ValueError(
            f"invalid FlexEffect size {len(data)} != {EFFECT_DATABASE_SIZE}"
        )
    object_types = []
    corrupt_valid = []
    for index in range(EFFECT_OBJECT_TYPE_COUNT):
        offset = index * EFFECT_OBJECT_TYPE_SIZE
        raw_valid = data[offset + 212]
        effect = _read_object_type(data, index)
        if effect is not None:
            object_types.append(effect)
        elif raw_valid == 1:
            corrupt_valid.append(index)
    if len({effect.type_crc for effect in object_types}) != len(object_types):
        raise ValueError("duplicate valid FlexEffect type CRC")
    groups = []
    invalid_groups = []
    for index in range(EFFECT_GROUP_COUNT):
        group = _read_group(data, index)
        if group is None:
            invalid_groups.append(index)
        else:
            groups.append(group)
    return FlexEffectDatabase(
        object_types=tuple(object_types),
        groups=tuple(groups),
        corrupt_valid_type_indices=tuple(corrupt_valid),
        structurally_invalid_group_indices=tuple(invalid_groups),
    )
