"""Read enemy skill loadouts from PAL3's runtime ``monster.attrib``.

The binary GDB actor record carries skill slots 1, 2 and B, plus the three
normal-skill levels, but its third normal-skill ID is zero.  The licensed
``monster.attrib`` export supplies that missing ID.  Keep the GDB parser
literal and merge the runtime loadout explicitly instead of pretending the
zero in the GDB is a parser field.
"""

from __future__ import annotations

from dataclasses import dataclass, replace

from pal3_gdb import CombatActor


@dataclass(frozen=True)
class MonsterSkillLoadout:
    actor_id: int
    skill_ids: tuple[int, int, int, int]
    skill_levels: tuple[int, int, int, int]


def _attrib_integer(
    fields: dict[str, str], name: str, maximum: int
) -> int:
    value = fields.get(name)
    if value is None:
        raise ValueError(f"monster.attrib record has no {name}")
    if value == "Null":
        return 0
    try:
        result = int(value, 10)
    except ValueError as exc:
        raise ValueError(
            f"monster.attrib {name} is not an integer: {value!r}"
        ) from exc
    if result < 0 or result > maximum:
        raise ValueError(
            f"monster.attrib {name} is out of range: {result}"
        )
    return result


def read_monster_skill_loadouts(
    data: bytes,
) -> dict[int, MonsterSkillLoadout]:
    """Parse the four enemy-skill IDs and three levels from licensed data."""

    text = data.decode("gbk")
    loadouts: dict[int, MonsterSkillLoadout] = {}
    for block in text.split("#End_Current"):
        fields: dict[str, str] = {}
        for line in block.splitlines():
            name, separator, value = line.partition(":")
            if separator:
                fields[name.strip()] = value.strip()
        if "RoleID" not in fields:
            continue
        actor_id = _attrib_integer(fields, "RoleID", 0xffffffff)
        if actor_id == 0:
            raise ValueError("monster.attrib contains actor ID zero")
        if actor_id in loadouts:
            raise ValueError(
                f"monster.attrib duplicates actor ID {actor_id}"
            )
        skill_ids = tuple(
            _attrib_integer(fields, f"TheurgyID_{index}", 0xffffffff)
            for index in range(1, 4)
        ) + (_attrib_integer(fields, "TheurgyID_B", 0xffffffff),)
        skill_levels = tuple(
            _attrib_integer(fields, f"TheurgyLv_{index}", 0xff)
            for index in range(1, 4)
        ) + (0,)
        loadouts[actor_id] = MonsterSkillLoadout(
            actor_id=actor_id,
            skill_ids=skill_ids,
            skill_levels=skill_levels,
        )
    if not loadouts:
        raise ValueError("monster.attrib contains no actor records")
    return loadouts


def merge_monster_skill_loadouts(
    actors: dict[int, CombatActor],
    loadouts: dict[int, MonsterSkillLoadout],
) -> dict[int, CombatActor]:
    """Fill GDB slot 3 while rejecting disagreement in shared fields."""

    merged = dict(actors)
    for actor_id, loadout in loadouts.items():
        actor = actors.get(actor_id)
        if actor is None:
            raise ValueError(
                f"monster.attrib actor {actor_id} is absent from GDB"
            )
        for index in (0, 1, 3):
            if actor.skill_ids[index] != loadout.skill_ids[index]:
                raise ValueError(
                    f"monster.attrib/GDB skill {index + 1} mismatch "
                    f"for actor {actor_id}"
                )
        if actor.skill_ids[2] != 0:
            raise ValueError(
                f"GDB actor {actor_id} unexpectedly has skill slot 3"
            )
        if actor.skill_levels != loadout.skill_levels:
            raise ValueError(
                f"monster.attrib/GDB skill-level mismatch for actor "
                f"{actor_id}"
            )
        merged[actor_id] = replace(
            actor,
            skill_ids=loadout.skill_ids,
            skill_levels=loadout.skill_levels,
        )
    return merged
