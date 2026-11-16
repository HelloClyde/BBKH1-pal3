"""Recover retail FlexEffect without changing the CPK raw/compressed rules.

The Steam PAL3 member is a complete LZO stream followed by unused allocation
bytes, despite its CPK raw flag.  Only the verified member fingerprint gets
this repair.  The original 0x4CE000 lookup uses the first valid type CRC; the
editor contains legal duplicate control types with uninitialized draw fields.
"""
from __future__ import annotations

import ctypes
import hashlib
from dataclasses import dataclass

from pal3_flex_effect import (
    EFFECT_DATABASE_SIZE, EFFECT_GROUP_COUNT, EFFECT_OBJECT_TYPE_COUNT,
    EFFECT_OBJECT_TYPE_SIZE, EffectObjectType, EffectTask, FlexEffectDatabase,
    _TYPE_PREFIX, _fixed_gbk, _read_group, _read_object_type, pal3_name_crc,
)

RETAIL_MEMBER_SHA256 = "b53da89ad9a131a222a854dd7eec8c9081a2f9f50efe53c541b61873544bbb23"
RETAIL_STREAM_BYTES = 180295
RETAIL_DATABASE_SHA256 = "b9233e9e8b866b064fc262bafdc3ace37950a6c7053cebe080a5c5be31e66a70"
CLASS_NAMES = (
    "particle", "quad", "action", "camera", "time", "cylinder", "model",
    "callback", "grid", "explosive", "meteor", "audio", "shock", "bink", "quake",
)
CLASS_BY_CRC = {pal3_name_crc(name.encode()): name for name in CLASS_NAMES}
CONTROL_CLASSES = frozenset(pal3_name_crc(name.encode()) for name in ("action", "camera", "time"))
COMBO_ROOTS = dict(zip(range(501, 511), (439, 440, 441, 442, 449, 443, 444, 445, 446, 447)))


def decode_retail_member(data: bytes, lzo) -> bytes:
    """Decode a known allocation-wrapper, or accept a fully decoded database."""
    digest = hashlib.sha256(data).hexdigest()
    if digest == RETAIL_DATABASE_SHA256:
        return data
    if digest != RETAIL_MEMBER_SHA256:
        raise ValueError("unrecognized retail FlexEffect member; no raw-CPK reinterpretation applied")
    function = lzo.dll.lzo1x_decompress_safe
    function.argtypes = (ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p,
                         ctypes.POINTER(ctypes.c_size_t), ctypes.c_void_p)
    function.restype = ctypes.c_int
    source = ctypes.create_string_buffer(data[:RETAIL_STREAM_BYTES])
    output = ctypes.create_string_buffer(EFFECT_DATABASE_SIZE)
    length = ctypes.c_size_t(EFFECT_DATABASE_SIZE)
    result = function(source, RETAIL_STREAM_BYTES, output, ctypes.byref(length), None)
    if result or length.value != EFFECT_DATABASE_SIZE:
        raise ValueError(f"retail FlexEffect stream failed safe decode: {result}/{length.value}")
    decoded = output.raw
    if hashlib.sha256(decoded).hexdigest() != RETAIL_DATABASE_SHA256:
        raise ValueError("retail FlexEffect decoded fingerprint mismatch")
    return decoded


def read_retail_database(data: bytes) -> FlexEffectDatabase:
    if len(data) != EFFECT_DATABASE_SIZE:
        raise ValueError("invalid decoded FlexEffect database length")
    objects, corrupt, seen = [], [], set()
    retail_layout = hashlib.sha256(data).hexdigest() == RETAIL_DATABASE_SHA256
    for index in range(EFFECT_OBJECT_TYPE_COUNT):
        offset = index * EFFECT_OBJECT_TYPE_SIZE
        effect = _read_object_type(data, index)
        if effect is None and retail_layout and data[offset + 212] == 1:
            # The retail quad Configure (4d10bc) copies these BOOL bytes;
            # Draw (4d1325) tests nonzero, including editor garbage 0xcc.
            # Normalize metadata only; offline execution keeps the raw bytes.
            record = bytearray(data[offset:offset + EFFECT_OBJECT_TYPE_SIZE])
            record[213:216] = bytes(bool(v) for v in record[213:216])
            parsed = _read_object_type(record, 0)
            if parsed is not None:
                from dataclasses import replace
                effect = replace(parsed, index=index)
        if effect is None and data[offset + 212] == 1:
            values = _TYPE_PREFIX.unpack_from(data, offset)
            # CEffAction/Camera/Time constructors do not read texture/quad params.
            # Retain their actual useful prefix and normalize only uninitialized
            # non-draw flags/parameters, without accepting a bad name or CRC.
            if values[0] in CONTROL_CLASSES:
                try:
                    name = _fixed_gbk(values[1])
                    resource = _fixed_gbk(values[3])
                    raw_name = values[1].split(b"\0", 1)[0]
                    if name and pal3_name_crc(raw_name) == values[2]:
                        effect = EffectObjectType(index, values[0], name, values[2], resource,
                            values[4], values[5], values[6], values[7], tuple(values[8:11]),
                            values[11], values[12], values[13], values[14],
                            values[16] == 1, values[17] == 1, False, (0.0,) * 16)
                except (ValueError, UnicodeDecodeError):
                    pass
            if effect is None:
                corrupt.append(index)
        if effect is not None and effect.type_crc not in seen:
            seen.add(effect.type_crc)
            objects.append(effect)
    groups, invalid = [], []
    for index in range(EFFECT_GROUP_COUNT):
        group = _read_group(data, index)
        if group is None:
            invalid.append(index)
        else:
            groups.append(group)
    return FlexEffectDatabase(tuple(objects), tuple(groups), tuple(corrupt), tuple(invalid))


@dataclass(frozen=True)
class RetailTrack:
    group_id: int
    object_index: int
    instance: int
    offset_seconds: float
    offset: tuple[float, float, float]
    effect: EffectObjectType
    tasks: tuple[EffectTask, ...]


def combo_tracks(database: FlexEffectDatabase, combo_id: int, *, root_group=None) -> tuple[RetailTrack, ...]:
    """Expand CEffCallback dependencies, keeping each group's original origin.

    Original callback Update 0x4C2F30 uses four child slots [0,8,5,14].
    Their xyz fields are [1,2,3], [10,11,12], [6,7,9], [15,16,17].
    Child groups start at the containing task's start time, not at group end.
    """
    groups = {group.index: group for group in database.groups}
    types = database.types_by_crc
    tracks = []
    instance = 0
    def visit(group_id, time_offset, origin, stack):
        nonlocal instance
        if group_id in stack or len(stack) > 16:
            raise ValueError(f"cyclic FlexEffect callback {stack}/{group_id}")
        if group_id not in groups:
            raise ValueError(f"missing FlexEffect group {group_id}")
        group = groups[group_id]
        instance += 1
        current_instance = instance
        for object_index, type_crc in enumerate(group.type_crcs):
            if type_crc not in types:
                raise ValueError(f"unresolved FlexEffect type {type_crc:#x} in group {group_id}")
            effect = types[type_crc]
            tasks = tuple(task for task in group.tasks if task.object_index == object_index)
            tracks.append(RetailTrack(group_id, object_index, current_instance,
                                      time_offset, origin, effect, tasks))
            if CLASS_BY_CRC[effect.class_crc] == "callback":
                for task in tasks:
                    for index, xyz in ((0, (1, 2, 3)), (8, (10, 11, 12)),
                                       (5, (6, 7, 9)), (14, (15, 16, 17))):
                        target = task.values[index]
                        if target:
                            if target != int(target) or not 0 < target < EFFECT_GROUP_COUNT:
                                raise ValueError(f"invalid callback group {target}")
                            child_origin = tuple(origin[i] + task.values[j] for i, j in enumerate(xyz))
                            visit(int(target), time_offset + task.start_time, child_origin, (*stack, group_id))
    visit(COMBO_ROOTS[combo_id] if root_group is None else root_group, 0.0, (0.0, 0.0, 0.0), ())
    return tuple(tracks)
