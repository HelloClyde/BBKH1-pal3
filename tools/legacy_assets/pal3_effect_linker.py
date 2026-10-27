"""Read PAL3's licensed combat effect-link table.

Each 60-byte record contains an action ID followed by two independent
28-byte effect-group definitions.  This module describes only that metadata;
it does not contain or redistribute PAL3 data.
"""

from __future__ import annotations

import math
import struct
from dataclasses import dataclass


EFFECT_LINK_RECORD = struct.Struct("<Ii4B5fi4B5f")
EFFECT_LINK_RECORD_COUNT = 384
EFFECT_LINK_NONE = 0xFFFF

EFFECT_CENTERED_CASTER = 1 << 0
EFFECT_CENTERED_RECEIVER = 1 << 1
EFFECT_CASTER_ACTOR = 1 << 2
EFFECT_RECEIVER_ACTOR = 1 << 3


@dataclass(frozen=True)
class EffectGroup:
    effect_id: int
    flags: int
    position: tuple[float, float, float]
    wait_q4: int
    duration_q4: int


@dataclass(frozen=True)
class EffectLink:
    groups: tuple[EffectGroup, EffectGroup]


def _read_group(values: tuple[object, ...], start: int) -> EffectGroup:
    raw_effect_id = int(values[start])
    raw_flags = tuple(int(value) for value in values[start + 1:start + 5])
    position = tuple(
        float(value) for value in values[start + 5:start + 8]
    )
    wait = float(values[start + 8])
    duration = float(values[start + 9])
    if raw_effect_id < -1 or raw_effect_id > 0xFFFE:
        raise ValueError("effect link has out-of-range effect ID")
    if any(value not in (0, 1) for value in raw_flags):
        raise ValueError("effect link has a non-boolean placement flag")
    if (
        not all(math.isfinite(value) for value in position)
        or not math.isfinite(wait)
        or not math.isfinite(duration)
        or wait < 0.0
        or duration < 0.0
        or wait >= 16.0
        or duration >= 16.0
    ):
        raise ValueError("effect link has an invalid position or duration")
    wait_q4 = int(round(wait * 16.0))
    duration_q4 = int(round(duration * 16.0))
    if wait_q4 > 0xFF or duration_q4 > 0xFF:
        raise ValueError("effect link duration is outside device range")
    flags = sum(value << index for index, value in enumerate(raw_flags))
    if raw_effect_id == -1 and (
        flags != 0
        or any(value != 0.0 for value in position)
        or wait_q4 != 0
        or duration_q4 != 0
    ):
        raise ValueError("empty effect group contains active metadata")
    return EffectGroup(
        effect_id=(
            EFFECT_LINK_NONE if raw_effect_id == -1 else raw_effect_id
        ),
        flags=flags,
        position=position,
        wait_q4=wait_q4,
        duration_q4=duration_q4,
    )


def read_effect_links(data: bytes) -> dict[int, EffectLink]:
    expected_size = EFFECT_LINK_RECORD.size * EFFECT_LINK_RECORD_COUNT
    if len(data) != expected_size:
        raise ValueError(
            "efflinker.dat has invalid size: "
            f"expected {expected_size}, got {len(data)}"
        )

    links: dict[int, EffectLink] = {}
    reached_empty = False
    for index in range(EFFECT_LINK_RECORD_COUNT):
        values = EFFECT_LINK_RECORD.unpack_from(
            data, index * EFFECT_LINK_RECORD.size
        )
        action_id = int(values[0])
        if action_id == 0:
            reached_empty = True
            continue
        if reached_empty:
            raise ValueError("efflinker.dat has an active record after padding")
        if action_id in links:
            raise ValueError(
                f"efflinker.dat has duplicate action ID {action_id}"
            )
        links[action_id] = EffectLink(
            groups=(
                _read_group(values, 1),
                _read_group(values, 11),
            )
        )
    return links
