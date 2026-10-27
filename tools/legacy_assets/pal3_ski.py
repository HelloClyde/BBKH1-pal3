"""Validated readers for PAL3's licensed skiing mini-game data."""

from __future__ import annotations

import math
import re


_VERTEX = re.compile(
    rb"\*MESH_VERTEX\s+\d+\s+"
    rb"([-+0-9.eE]+)\s+([-+0-9.eE]+)\s+([-+0-9.eE]+)"
)

SKI_EVENT_OBSTACLE_FIRST = 1
SKI_EVENT_TREASURE_FIRST = 0x10
SKI_EVENT_BALL_START = 0x20


def parse_ski_path_ase(data: bytes) -> tuple[tuple[int, int, int], ...]:
    """Return ASE path points in PAL3 world X/Y/Z coordinates."""
    points = []
    for match in _VERTEX.finditer(data):
        ase_x, ase_y, ase_z = (
            float(value.decode("ascii")) for value in match.groups()
        )
        point = (
            round(ase_x),
            round(ase_z),
            round(-ase_y),
        )
        if any(value < -32768 or value > 32767 for value in point):
            raise ValueError("ski path coordinate does not fit s16")
        points.append(point)
    if len(points) < 2:
        raise ValueError("ski path ASE has fewer than two vertices")
    if len(points) > 0xFFFF:
        raise ValueError("ski path has too many vertices")
    return tuple(points)


def resample_ski_path(
    points: tuple[tuple[int, int, int], ...],
    spacing: float = 10.0,
) -> tuple[tuple[int, int, int], ...]:
    """Resample the curved course at constant three-dimensional distance.

    The target advances by whole samples, so doing this once on the host keeps
    skiing speed independent of the irregular vertex spacing in Skee_path.ASE
    and avoids square roots in the 30 Hz device loop.
    """
    if len(points) < 2:
        raise ValueError("ski path has fewer than two points")
    if not math.isfinite(spacing) or spacing < 1.0:
        raise ValueError("ski path spacing must be at least one unit")

    sampled = [tuple(int(value) for value in points[0])]
    distance_to_sample = spacing
    for first, second in zip(points, points[1:]):
        delta = tuple(
            float(second[axis] - first[axis]) for axis in range(3)
        )
        segment_length = math.sqrt(sum(value * value for value in delta))
        if segment_length == 0.0:
            continue
        while distance_to_sample <= segment_length + 1.0e-7:
            ratio = min(distance_to_sample / segment_length, 1.0)
            point = tuple(
                round(first[axis] + delta[axis] * ratio)
                for axis in range(3)
            )
            if point != sampled[-1]:
                sampled.append(point)
            distance_to_sample += spacing
        distance_to_sample -= segment_length

    endpoint = tuple(int(value) for value in points[-1])
    if endpoint != sampled[-1]:
        sampled.append(endpoint)
    if len(sampled) > 0xFFFF:
        raise ValueError("resampled ski path has too many points")
    return tuple(sampled)


def ski_course_events(point_count: int) -> dict[int, int]:
    """Return compact course events for the six rocks and eight air slots."""
    if point_count < 100:
        return {}
    events = {
        point_count * (12 + index * 15) // 100:
            SKI_EVENT_OBSTACLE_FIRST + index
        for index in range(6)
    }
    events.update({
        point_count * (18 + slot * 10) // 100:
            SKI_EVENT_TREASURE_FIRST + slot
        for slot in range(8)
    })
    ball_index = point_count * 55 // 100
    if ball_index in events or len(events) != 14:
        raise ValueError("ski course events overlap")
    events[ball_index] = SKI_EVENT_BALL_START
    return events


def parse_ski_rewards(data: bytes) -> tuple[int, int, int]:
    """Read the three original antique IDs from skee_sav.sv."""
    try:
        lines = data.decode("ascii").splitlines()
        rewards = tuple(int(line.strip(), 10) for line in lines if line.strip())
    except (UnicodeDecodeError, ValueError) as error:
        raise ValueError("ski reward file is not ASCII item IDs") from error
    if len(rewards) != 3:
        raise ValueError("ski reward file must contain three item IDs")
    if any(item_id <= 0 or item_id > 0xFFFF for item_id in rewards):
        raise ValueError("ski reward item ID does not fit u16")
    return rewards
