"""Read PAL3's combat database from ``pal3_softstar.gdb``."""

from __future__ import annotations

import struct
from dataclasses import dataclass


GDB_HEADER_SIZE = 128
GDB_TABLE_DIRECTORY = struct.Struct("<8I")
COMBAT_ACTOR_SIZE = 852
COMBAT_SKILL_SIZE = 760
GAME_ITEM_SIZE = 800
MAX_COMBAT_ACTORS = 4096
MAX_COMBAT_SKILLS = 4096
MAX_GAME_ITEMS = 4096


@dataclass(frozen=True)
class CombatActor:
    actor_id: int
    actor_type: int
    description: str
    model_id: str
    icon_id: str
    element_attributes: tuple[int, int, int, int, int]
    name: str
    level: int
    attributes: tuple[int, ...]
    combat_state_impact_types: tuple[int, ...]
    max_round: int
    special_action_id: int
    escape_rate: float
    experience: int
    normal_attack_mode_id: int
    skill_ids: tuple[int, int, int, int]
    skill_levels: tuple[int, int, int, int]
    sp_impact_value: int
    normal_loot: int
    normal_loot_count: int
    corpse_id: int
    corpse_skill_id: int
    corpse_success_rate: int
    stealable_money_amount: int
    stealable_item_id: int
    stealable_item_count: int
    money_when_killed: int


@dataclass(frozen=True)
class CombatSkill:
    skill_id: int
    skill_type: int
    element_attributes: tuple[int, int, int, int, int]
    name: str
    description: str
    applicable_actors: tuple[int, int, int, int, int]
    target_range: int
    special_skill_id: int
    attribute_impact_types: tuple[int, ...]
    attribute_impact_values: tuple[int, ...]
    success_rate: int
    combat_state_impact_types: tuple[int, ...]
    sp_consume_impact_type: int
    mp_consume_impact_type: int
    sp_consume_value: int
    mp_consume_value: int
    special_consume_type: int
    special_consume_impact_type: int
    special_consume_value: int
    level: int
    times_before_level_up: tuple[int, int, int, int]
    required_actor_level: int
    magic_level: int
    next_level_skill_id: int
    usable_outside_combat: int
    composite_skill_ids: tuple[int, int, int]
    composite_required_skill_ids: tuple[int, int, int]
    composite_required_skill_levels: tuple[int, int, int]
    composite_required_current_skill_levels: tuple[int, int, int]
    composite_required_actor_levels: tuple[int, int, int]
    can_trigger_combo: int


@dataclass(frozen=True)
class GameItem:
    item_id: int
    name: str
    model_id: str
    icon_id: str
    description: str
    price: int
    item_type: int
    weapon_type: int
    applicable_actors: tuple[int, int, int, int, int]
    element_attributes: tuple[int, int, int, int, int]
    ancient_value: int
    special_type: int
    target_range: int
    place_of_use: int
    attribute_impact_types: tuple[int, ...]
    attribute_impact_values: tuple[int, ...]
    combat_state_impact_types: tuple[int, ...]
    combat_state_impact_values: tuple[int, ...]
    combo_count: int
    sp_saving_percentage: int
    mp_saving_percentage: int
    critical_hit_amplification_percentage: int
    special_attack_success_rate: int
    ore_id: int
    product_id: int
    product_price: int
    synthesis_material_ids: tuple[int, int]
    synthesis_product_id: int


@dataclass(frozen=True)
class CombatDatabase:
    actors: dict[int, CombatActor]
    skills: dict[int, CombatSkill]
    items: dict[int, GameItem]


def _fixed_string(data: bytes, offset: int, size: int) -> str:
    return data[offset : offset + size].split(b"\0", 1)[0].decode(
        "gbk", errors="replace"
    )


def _read_combat_actor(data: bytes, offset: int) -> CombatActor:
    if offset < 0 or offset + COMBAT_ACTOR_SIZE > len(data):
        raise ValueError("PAL3 GDB combat actor is out of bounds")
    start = offset

    actor_id = struct.unpack_from("<I", data, offset)[0]
    offset += 4
    actor_type = struct.unpack_from("<H", data, offset)[0]
    offset += 2
    description = _fixed_string(data, offset, 512)
    offset += 512
    model_id = _fixed_string(data, offset, 30)
    offset += 30
    icon_id = _fixed_string(data, offset, 32)
    offset += 32
    element_attributes = struct.unpack_from("<5i", data, offset)
    offset += 20
    name = _fixed_string(data, offset, 32)
    offset += 32
    level = struct.unpack_from("<i", data, offset)[0]
    offset += 4
    attributes = struct.unpack_from("<12i", data, offset)
    offset += 48
    combat_state_impact_types = struct.unpack_from(
        "<31B", data, offset
    )
    offset += 32  # 31 combat-state impacts plus alignment.
    max_round, special_action_id = struct.unpack_from("<2i", data, offset)
    offset += 8
    escape_rate = struct.unpack_from("<f", data, offset)[0]
    offset += 4
    offset += 12  # Main-actor favor values.
    experience = struct.unpack_from("<i", data, offset)[0]
    offset += 4
    offset += 4  # Saved money plus alignment.
    normal_attack_mode_id = struct.unpack_from("<I", data, offset)[0]
    offset += 4
    offset += 8  # Movement/range levels plus alignment.
    skill_ids = struct.unpack_from("<4I", data, offset)
    offset += 16
    skill_levels = struct.unpack_from("<4B", data, offset)
    offset += 4
    sp_impact_value = struct.unpack_from("<i", data, offset)[0]
    offset += 4
    offset += 40  # Sound/material properties.
    normal_loot = struct.unpack_from("<I", data, offset)[0]
    offset += 4
    normal_loot_count = struct.unpack_from("<h", data, offset)[0]
    offset += 4
    corpse_id, corpse_skill_id = struct.unpack_from("<2I", data, offset)
    offset += 8
    corpse_success_rate, stealable_money_amount = struct.unpack_from(
        "<2h", data, offset
    )
    offset += 4
    stealable_item_id = struct.unpack_from("<I", data, offset)[0]
    offset += 4
    stealable_item_count, money_when_killed = struct.unpack_from(
        "<2h", data, offset
    )
    offset += 4
    if offset - start != COMBAT_ACTOR_SIZE:
        raise AssertionError("PAL3 GDB combat actor layout drifted")

    return CombatActor(
        actor_id=actor_id,
        actor_type=actor_type,
        description=description,
        model_id=model_id,
        icon_id=icon_id,
        element_attributes=element_attributes,
        name=name,
        level=level,
        attributes=attributes,
        combat_state_impact_types=combat_state_impact_types,
        max_round=max_round,
        special_action_id=special_action_id,
        escape_rate=escape_rate,
        experience=experience,
        normal_attack_mode_id=normal_attack_mode_id,
        skill_ids=skill_ids,
        skill_levels=skill_levels,
        sp_impact_value=sp_impact_value,
        normal_loot=normal_loot,
        normal_loot_count=normal_loot_count,
        corpse_id=corpse_id,
        corpse_skill_id=corpse_skill_id,
        corpse_success_rate=corpse_success_rate,
        stealable_money_amount=stealable_money_amount,
        stealable_item_id=stealable_item_id,
        stealable_item_count=stealable_item_count,
        money_when_killed=money_when_killed,
    )


def _read_combat_skill(data: bytes, offset: int) -> CombatSkill:
    if offset < 0 or offset + COMBAT_SKILL_SIZE > len(data):
        raise ValueError("PAL3 GDB combat skill is out of bounds")
    start = offset
    skill_id = struct.unpack_from("<I", data, offset)[0]
    offset += 4
    skill_type = data[offset]
    offset += 4
    element_attributes = struct.unpack_from("<5i", data, offset)
    offset += 20
    name = _fixed_string(data, offset, 32)
    offset += 32
    description = _fixed_string(data, offset, 512)
    offset += 512
    applicable_actors = struct.unpack_from("<5B", data, offset)
    offset += 5
    target_range, special_skill_id = struct.unpack_from(
        "<2B", data, offset
    )
    offset += 2
    attribute_impact_types = struct.unpack_from(
        "<12B", data, offset
    )
    offset += 13
    attribute_impact_values = struct.unpack_from(
        "<12h", data, offset
    )
    offset += 24
    success_rate = data[offset]
    offset += 2
    combat_state_impact_types = struct.unpack_from(
        "<31h", data, offset
    )
    offset += 62
    (
        sp_consume_impact_type,
        mp_consume_impact_type,
        sp_consume_value,
        mp_consume_value,
        special_consume_type,
    ) = struct.unpack_from("<5i", data, offset)
    offset += 20
    special_consume_impact_type = data[offset]
    offset += 4
    special_consume_value = struct.unpack_from("<i", data, offset)[0]
    offset += 4
    level = data[offset]
    offset += 1
    times_before_level_up = struct.unpack_from("<4B", data, offset)
    offset += 4
    required_actor_level, magic_level = struct.unpack_from(
        "<2B", data, offset
    )
    offset += 3
    next_level_skill_id = struct.unpack_from("<I", data, offset)[0]
    offset += 4
    usable_outside_combat = data[offset]
    offset += 4
    composite_skill_ids = struct.unpack_from("<3I", data, offset)
    offset += 12
    composite_required_skill_ids = struct.unpack_from(
        "<3I", data, offset
    )
    offset += 12
    composite_required_skill_levels = struct.unpack_from(
        "<3B", data, offset
    )
    offset += 3
    composite_required_current_skill_levels = struct.unpack_from(
        "<3B", data, offset
    )
    offset += 3
    composite_required_actor_levels = struct.unpack_from(
        "<3B", data, offset
    )
    offset += 3
    can_trigger_combo = data[offset]
    offset += 3
    if offset - start != COMBAT_SKILL_SIZE:
        raise AssertionError("PAL3 GDB combat skill layout drifted")
    return CombatSkill(
        skill_id=skill_id,
        skill_type=skill_type,
        element_attributes=element_attributes,
        name=name,
        description=description,
        applicable_actors=applicable_actors,
        target_range=target_range,
        special_skill_id=special_skill_id,
        attribute_impact_types=attribute_impact_types,
        attribute_impact_values=attribute_impact_values,
        success_rate=success_rate,
        combat_state_impact_types=combat_state_impact_types,
        sp_consume_impact_type=sp_consume_impact_type,
        mp_consume_impact_type=mp_consume_impact_type,
        sp_consume_value=sp_consume_value,
        mp_consume_value=mp_consume_value,
        special_consume_type=special_consume_type,
        special_consume_impact_type=special_consume_impact_type,
        special_consume_value=special_consume_value,
        level=level,
        times_before_level_up=times_before_level_up,
        required_actor_level=required_actor_level,
        magic_level=magic_level,
        next_level_skill_id=next_level_skill_id,
        usable_outside_combat=usable_outside_combat,
        composite_skill_ids=composite_skill_ids,
        composite_required_skill_ids=composite_required_skill_ids,
        composite_required_skill_levels=(
            composite_required_skill_levels
        ),
        composite_required_current_skill_levels=(
            composite_required_current_skill_levels
        ),
        composite_required_actor_levels=(
            composite_required_actor_levels
        ),
        can_trigger_combo=can_trigger_combo,
    )


def _read_game_item(data: bytes, offset: int) -> GameItem:
    if offset < 0 or offset + GAME_ITEM_SIZE > len(data):
        raise ValueError("PAL3 GDB item is out of bounds")
    start = offset
    item_id = struct.unpack_from("<I", data, offset)[0]
    offset += 4
    name = _fixed_string(data, offset, 32)
    offset += 32
    model_id = _fixed_string(data, offset, 30)
    offset += 30
    icon_id = _fixed_string(data, offset, 30)
    offset += 30
    description = _fixed_string(data, offset, 512)
    offset += 512
    price = struct.unpack_from("<i", data, offset)[0]
    offset += 4
    item_type, weapon_type = struct.unpack_from("<2B", data, offset)
    offset += 2
    applicable_actors = struct.unpack_from("<5B", data, offset)
    offset += 5
    element_attributes = struct.unpack_from("<5B", data, offset)
    offset += 5
    ancient_value = struct.unpack_from("<i", data, offset)[0]
    offset += 4
    special_type, target_range, place_of_use = struct.unpack_from(
        "<3B", data, offset
    )
    offset += 3
    attribute_impact_types = struct.unpack_from(
        "<12B", data, offset
    )
    offset += 13
    attribute_impact_values = struct.unpack_from(
        "<12h", data, offset
    )
    offset += 24
    combat_state_impact_types = struct.unpack_from(
        "<31B", data, offset
    )
    offset += 32
    combat_state_impact_values = struct.unpack_from(
        "<31h", data, offset
    )
    offset += 64
    combo_count = struct.unpack_from("<i", data, offset)[0]
    offset += 4
    (
        sp_saving_percentage,
        mp_saving_percentage,
        critical_hit_amplification_percentage,
        special_attack_success_rate,
    ) = struct.unpack_from("<4h", data, offset)
    offset += 8
    ore_id, product_id = struct.unpack_from("<2I", data, offset)
    offset += 8
    product_price = struct.unpack_from("<i", data, offset)[0]
    offset += 4
    synthesis_material_ids = struct.unpack_from("<2I", data, offset)
    offset += 8
    synthesis_product_id = struct.unpack_from("<I", data, offset)[0]
    offset += 4
    if offset - start != GAME_ITEM_SIZE:
        raise AssertionError("PAL3 GDB item layout drifted")
    return GameItem(
        item_id=item_id,
        name=name,
        model_id=model_id,
        icon_id=icon_id,
        description=description,
        price=price,
        item_type=item_type,
        weapon_type=weapon_type,
        applicable_actors=applicable_actors,
        element_attributes=element_attributes,
        ancient_value=ancient_value,
        special_type=special_type,
        target_range=target_range,
        place_of_use=place_of_use,
        attribute_impact_types=attribute_impact_types,
        attribute_impact_values=attribute_impact_values,
        combat_state_impact_types=combat_state_impact_types,
        combat_state_impact_values=combat_state_impact_values,
        combo_count=combo_count,
        sp_saving_percentage=sp_saving_percentage,
        mp_saving_percentage=mp_saving_percentage,
        critical_hit_amplification_percentage=(
            critical_hit_amplification_percentage
        ),
        special_attack_success_rate=special_attack_success_rate,
        ore_id=ore_id,
        product_id=product_id,
        product_price=product_price,
        synthesis_material_ids=synthesis_material_ids,
        synthesis_product_id=synthesis_product_id,
    )


def _read_directory(data: bytes) -> tuple[int, ...]:
    if len(data) < GDB_HEADER_SIZE + GDB_TABLE_DIRECTORY.size:
        raise ValueError("PAL3 GDB header is truncated")
    return GDB_TABLE_DIRECTORY.unpack_from(data, GDB_HEADER_SIZE)


def _read_table(
    data: bytes,
    offset: int,
    count: int,
    stride: int,
    maximum: int,
    table_name: str,
    read_record: object,
    id_attribute: str,
) -> dict[int, object]:
    if (
        count > maximum
        or offset > len(data)
        or count * stride > len(data) - offset
    ):
        raise ValueError(f"PAL3 GDB {table_name} table is invalid")
    records: dict[int, object] = {}
    for index in range(count):
        record = read_record(data, offset + index * stride)
        record_id = getattr(record, id_attribute)
        if record_id == 0:
            raise ValueError(f"PAL3 GDB {table_name} ID is zero")
        if record_id in records:
            raise ValueError(
                f"duplicate PAL3 {table_name} ID {record_id}"
            )
        records[record_id] = record
    return records


def read_combat_actors(data: bytes) -> dict[int, CombatActor]:
    (
        actor_offset,
        actor_count,
        _skill_offset,
        _skill_count,
        _item_offset,
        _item_count,
        _combo_offset,
        _combo_count,
    ) = _read_directory(data)
    return _read_table(
        data,
        actor_offset,
        actor_count,
        COMBAT_ACTOR_SIZE,
        MAX_COMBAT_ACTORS,
        "combat actor",
        _read_combat_actor,
        "actor_id",
    )


def read_combat_skills(data: bytes) -> dict[int, CombatSkill]:
    (
        _actor_offset,
        _actor_count,
        skill_offset,
        skill_count,
        _item_offset,
        _item_count,
        _combo_offset,
        _combo_count,
    ) = _read_directory(data)
    return _read_table(
        data,
        skill_offset,
        skill_count,
        COMBAT_SKILL_SIZE,
        MAX_COMBAT_SKILLS,
        "combat skill",
        _read_combat_skill,
        "skill_id",
    )


def read_game_items(data: bytes) -> dict[int, GameItem]:
    (
        _actor_offset,
        _actor_count,
        _skill_offset,
        _skill_count,
        item_offset,
        item_count,
        _combo_offset,
        _combo_count,
    ) = _read_directory(data)
    return _read_table(
        data,
        item_offset,
        item_count,
        GAME_ITEM_SIZE,
        MAX_GAME_ITEMS,
        "item",
        _read_game_item,
        "item_id",
    )


def read_combat_database(data: bytes) -> CombatDatabase:
    return CombatDatabase(
        actors=read_combat_actors(data),
        skills=read_combat_skills(data),
        items=read_game_items(data),
    )
