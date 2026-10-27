"""Encode PAL3 combat metadata into a compact device pack."""

from __future__ import annotations

import struct
from collections.abc import Iterable, Mapping

from pal3_combat_config import CombatFormation
from pal3_gdb import CombatActor, CombatSkill, GameItem
from pal3_effect_linker import EffectLink
from pal3_flex_effect import EffectGroupTiming
from pal3_effect_visual import EffectVisualBuild
from pal3_pack import (
    MAGIC_COMBAT,
    SectionPayload,
    SectionType,
    build_pack,
)


COMBAT_INFO = struct.Struct("<4I")
COMBAT_ACTOR = struct.Struct(
    "<5I8i5i3i2I4I4BB3xI2i2I31BxiIi"
)
COMBAT_SKILL = struct.Struct(
    "<2I5i5B3B12B12h6B2x31Bx7iI4B3I3I3B3B3B3x"
)
GAME_ITEM = struct.Struct(
    "<IIiIIi2II2B5B5B3B12Bx12h31Bx31h2xi4h4x"
)
COMBAT_FORMATION = struct.Struct("<28iB3x")
COMBAT_LEVEL_EXPERIENCE = struct.Struct("<I")
COMBAT_EFFECT = struct.Struct("<I2H2B2B2B")
COMBAT_EFFECT_SFX = struct.Struct("<2I")
COMBAT_EFFECT_GROUP = struct.Struct("<IHBB")
COMBAT_EFFECT_VISUAL_GROUP = struct.Struct("<IHH")
COMBAT_EFFECT_VISUAL_OBJECT = struct.Struct("<H3hHHBBHBB")
COMBAT_EFFECT_VISUAL_TASK = struct.Struct("<HH4h")
COMBAT_EFFECT_VISUAL_TEXTURE = struct.Struct("<4H2I")


def _require_array(
    record_name: str, field_name: str, value: tuple[int, ...], size: int
) -> None:
    if len(value) != size:
        raise ValueError(
            f"{record_name} has invalid {field_name}: "
            f"expected {size}, got {len(value)}"
        )


def encode_combat_pack(
    actors: Iterable[CombatActor],
    source_sha256: bytes,
    *,
    formation: CombatFormation,
    scene_element: int,
    level_experience: tuple[int, ...],
    skills: Iterable[CombatSkill] = (),
    items: Iterable[GameItem] = (),
    effect_links: Mapping[int, EffectLink] | None = None,
    effect_sfx_names: Mapping[int, str] | None = None,
    effect_group_timings: Mapping[int, EffectGroupTiming] | None = None,
    effect_visuals: EffectVisualBuild | None = None,
) -> bytes:
    formation.validate()
    if scene_element < 0 or scene_element >= 5:
        raise ValueError(
            "combat scene element must be water/fire/wind/"
            "thunder/earth"
        )
    if len(level_experience) != 99:
        raise ValueError(
            "combat level experience must contain levels 1..99"
        )
    previous_experience = -1
    for level_index, experience in enumerate(level_experience):
        if (
            experience < 0
            or experience > 0xFFFFFFFF
            or (level_index == 0 and experience != 0)
            or (level_index != 0 and experience <= previous_experience)
        ):
            raise ValueError(
                "combat level experience must start at zero and "
                "increase within u32"
            )
        previous_experience = experience
    strings = bytearray(b"\0")
    string_offsets = {"": 0}
    if effect_links is None:
        effect_links = {}
    if effect_sfx_names is None:
        effect_sfx_names = {}
    if effect_group_timings is None:
        effect_group_timings = {}
    if effect_visuals is None:
        effect_visuals = EffectVisualBuild((), (), ())

    def add_string(value: str) -> int:
        cached = string_offsets.get(value)
        if cached is not None:
            return cached
        encoded = value.encode("utf-8")
        offset = len(strings)
        strings.extend(encoded)
        strings.append(0)
        string_offsets[value] = offset
        return offset

    actor_records = bytearray()
    actor_list = sorted(actors, key=lambda actor: actor.actor_id)
    if not actor_list:
        raise ValueError("combat pack has no actors")
    previous_id = -1
    for actor in actor_list:
        if actor.actor_id <= previous_id:
            raise ValueError("combat actor IDs are not unique and sorted")
        previous_id = actor.actor_id
        if len(actor.attributes) != 12:
            raise ValueError(
                f"combat actor {actor.actor_id} has invalid attributes"
            )
        if (
            len(actor.element_attributes) != 5
            or len(actor.skill_ids) != 4
            or len(actor.skill_levels) != 4
            or len(actor.combat_state_impact_types) != 31
        ):
            raise ValueError(
                f"combat actor {actor.actor_id} has invalid arrays"
            )
        if (
            actor.stealable_money_amount < 0
            or actor.stealable_item_count < 0
        ):
            raise ValueError(
                f"combat actor {actor.actor_id} has negative "
                "stealable payload"
            )
        if (
            actor.escape_rate < 0.0
            or actor.escape_rate > 100.0
            or not actor.escape_rate.is_integer()
        ):
            raise ValueError(
                f"combat actor {actor.actor_id} has non-integral "
                "escape rate"
            )
        actor_records.extend(
            COMBAT_ACTOR.pack(
                actor.actor_id,
                actor.actor_type,
                add_string(actor.model_id),
                add_string(actor.name),
                add_string(actor.icon_id),
                actor.level,
                *actor.attributes[:7],
                *actor.element_attributes,
                actor.experience,
                actor.max_round,
                actor.special_action_id,
                actor.normal_attack_mode_id,
                actor.normal_loot,
                *actor.skill_ids,
                *actor.skill_levels,
                int(actor.escape_rate),
                max(0, actor.money_when_killed),
                actor.normal_loot_count,
                actor.corpse_success_rate,
                actor.corpse_id,
                actor.corpse_skill_id,
                *(value & 0xff
                  for value in actor.combat_state_impact_types),
                actor.stealable_money_amount,
                actor.stealable_item_id,
                actor.stealable_item_count,
            )
        )
    skill_records = bytearray()
    skill_list = sorted(skills, key=lambda skill: skill.skill_id)
    previous_id = -1
    for skill in skill_list:
        record_name = f"combat skill {skill.skill_id}"
        if skill.skill_id <= previous_id:
            raise ValueError("combat skill IDs are not unique and sorted")
        previous_id = skill.skill_id
        _require_array(
            record_name,
            "element attributes",
            skill.element_attributes,
            5,
        )
        _require_array(
            record_name,
            "applicable actors",
            skill.applicable_actors,
            5,
        )
        _require_array(
            record_name,
            "attribute impact types",
            skill.attribute_impact_types,
            12,
        )
        _require_array(
            record_name,
            "attribute impact values",
            skill.attribute_impact_values,
            12,
        )
        _require_array(
            record_name,
            "combat-state impact types",
            skill.combat_state_impact_types,
            31,
        )
        _require_array(
            record_name,
            "times before level up",
            skill.times_before_level_up,
            4,
        )
        _require_array(
            record_name,
            "composite skill IDs",
            skill.composite_skill_ids,
            3,
        )
        _require_array(
            record_name,
            "composite required skill IDs",
            skill.composite_required_skill_ids,
            3,
        )
        _require_array(
            record_name,
            "composite required skill levels",
            skill.composite_required_skill_levels,
            3,
        )
        _require_array(
            record_name,
            "composite current skill levels",
            skill.composite_required_current_skill_levels,
            3,
        )
        _require_array(
            record_name,
            "composite actor levels",
            skill.composite_required_actor_levels,
            3,
        )
        skill_records.extend(
            COMBAT_SKILL.pack(
                skill.skill_id,
                add_string(skill.name),
                *skill.element_attributes,
                *skill.applicable_actors,
                skill.skill_type,
                skill.target_range,
                skill.special_skill_id,
                *skill.attribute_impact_types,
                *skill.attribute_impact_values,
                skill.success_rate,
                skill.level,
                skill.required_actor_level,
                skill.magic_level,
                skill.usable_outside_combat,
                skill.can_trigger_combo,
                *(value & 0xff
                  for value in skill.combat_state_impact_types),
                skill.sp_consume_impact_type,
                skill.mp_consume_impact_type,
                skill.sp_consume_value,
                skill.mp_consume_value,
                skill.special_consume_type,
                skill.special_consume_impact_type,
                skill.special_consume_value,
                skill.next_level_skill_id,
                *skill.times_before_level_up,
                *skill.composite_skill_ids,
                *skill.composite_required_skill_ids,
                *skill.composite_required_skill_levels,
                *skill.composite_required_current_skill_levels,
                *skill.composite_required_actor_levels,
            )
        )
    item_records = bytearray()
    item_list = sorted(items, key=lambda item: item.item_id)
    previous_id = -1
    for item in item_list:
        record_name = f"game item {item.item_id}"
        if item.item_id <= previous_id:
            raise ValueError("game item IDs are not unique and sorted")
        previous_id = item.item_id
        _require_array(
            record_name,
            "applicable actors",
            item.applicable_actors,
            5,
        )
        _require_array(
            record_name,
            "element attributes",
            item.element_attributes,
            5,
        )
        _require_array(
            record_name,
            "attribute impact types",
            item.attribute_impact_types,
            12,
        )
        _require_array(
            record_name,
            "attribute impact values",
            item.attribute_impact_values,
            12,
        )
        _require_array(
            record_name,
            "combat-state impact types",
            item.combat_state_impact_types,
            31,
        )
        _require_array(
            record_name,
            "combat-state impact values",
            item.combat_state_impact_values,
            31,
        )
        _require_array(
            record_name,
            "synthesis material IDs",
            item.synthesis_material_ids,
            2,
        )
        item_records.extend(
            GAME_ITEM.pack(
                item.item_id,
                add_string(item.name),
                item.price,
                item.ore_id,
                item.product_id,
                item.product_price,
                *item.synthesis_material_ids,
                item.synthesis_product_id,
                item.item_type,
                item.weapon_type,
                *item.applicable_actors,
                *item.element_attributes,
                item.special_type,
                item.target_range,
                item.place_of_use,
                *item.attribute_impact_types,
                *item.attribute_impact_values,
                *item.combat_state_impact_types,
                *item.combat_state_impact_values,
                item.combo_count,
                item.sp_saving_percentage,
                item.mp_saving_percentage,
                item.critical_hit_amplification_percentage,
                item.special_attack_success_rate,
            )
        )
    effect_records = bytearray()
    previous_id = -1
    for action_id, link in sorted(effect_links.items()):
        if action_id <= previous_id or action_id <= 0 or action_id > 0xFFFFFFFF:
            raise ValueError("effect action IDs are invalid or duplicated")
        previous_id = action_id
        if len(link.groups) != 2:
            raise ValueError(f"effect link {action_id} does not have two groups")
        for group in link.groups:
            if (
                group.effect_id < 0
                or group.effect_id > 0xFFFF
                or group.flags < 0
                or group.flags > 0x0F
                or group.wait_q4 < 0
                or group.wait_q4 > 0xFF
                or group.duration_q4 < 0
                or group.duration_q4 > 0xFF
                or len(group.position) != 3
                or any(value != 0.0 for value in group.position)
            ):
                raise ValueError(
                    f"effect link {action_id} is outside device range"
                )
        effect_records.extend(COMBAT_EFFECT.pack(
            action_id,
            *(group.effect_id for group in link.groups),
            *(group.flags for group in link.groups),
            *(group.wait_q4 for group in link.groups),
            *(group.duration_q4 for group in link.groups),
        ))
    effect_sfx_records = bytearray()
    previous_id = -1
    for group_id, name in sorted(effect_sfx_names.items()):
        if (
            group_id <= previous_id
            or group_id < 0
            or group_id > 0xFFFFFFFF
            or not name
            or not name.isascii()
            or not name.isalnum()
        ):
            raise ValueError("effect-group SFX entries are invalid")
        previous_id = group_id
        effect_sfx_records.extend(
            COMBAT_EFFECT_SFX.pack(group_id, add_string(name))
        )
    effect_group_records = bytearray()
    previous_id = -1
    for group_id, timing in sorted(effect_group_timings.items()):
        if (
            group_id != timing.group_id
            or group_id <= previous_id
            or group_id < 0
            or group_id > 0xFFFFFFFF
            or timing.duration_ticks <= 0
            or timing.duration_ticks > 0xFFFF
            or timing.object_count <= 0
            or timing.object_count > 16
            or timing.task_count <= 0
            or timing.task_count > 0xFF
        ):
            raise ValueError("effect-group timing entries are invalid")
        previous_id = group_id
        effect_group_records.extend(COMBAT_EFFECT_GROUP.pack(
            group_id,
            timing.duration_ticks,
            timing.object_count,
            timing.task_count,
        ))
    visual_group_records = bytearray()
    visual_object_records = bytearray()
    visual_task_records = bytearray()
    previous_id = -1
    object_count = 0
    task_count = 0
    for group in sorted(effect_visuals.groups, key=lambda value: value.group_id):
        if (
            group.group_id <= previous_id
            or group.group_id < 0
            or group.group_id > 0xFFFFFFFF
            or not group.objects
            or object_count > 0xFFFF
            or len(group.objects) > 0xFFFF - object_count
        ):
            raise ValueError("effect visual groups are invalid")
        previous_id = group.group_id
        visual_group_records.extend(COMBAT_EFFECT_VISUAL_GROUP.pack(
            group.group_id, object_count, len(group.objects)
        ))
        for effect_object in group.objects:
            if (
                effect_object.texture_index < 0
                or effect_object.texture_index >= len(effect_visuals.textures)
                or len(effect_object.position) != 3
                or any(value < -32768 or value > 32767 for value in effect_object.position)
                or effect_object.size <= 0
                or effect_object.size > 0xFFFF
                or effect_object.color_rgb565 < 0
                or effect_object.color_rgb565 > 0xFFFF
                or effect_object.initial_alpha < 0
                or effect_object.initial_alpha > 0xFF
                or effect_object.flags != 0x01
                or not effect_object.tasks
                or len(effect_object.tasks) > 0xFF
                or task_count > 0xFFFF
                or len(effect_object.tasks) > 0xFFFF - task_count
            ):
                raise ValueError("effect visual objects are invalid")
            visual_object_records.extend(COMBAT_EFFECT_VISUAL_OBJECT.pack(
                effect_object.texture_index,
                *effect_object.position,
                effect_object.size,
                effect_object.color_rgb565,
                effect_object.initial_alpha,
                effect_object.flags,
                task_count,
                len(effect_object.tasks),
                0,
            ))
            for task in effect_object.tasks:
                if (
                    task.start_ticks < 0
                    or task.start_ticks > 0xFFFF
                    or task.duration_ticks <= 0
                    or task.duration_ticks > 0xFFFF
                    or any(value < -32768 or value > 32767 for value in (
                        task.speed_x, task.speed_y,
                        task.speed_z, task.speed_alpha,
                    ))
                ):
                    raise ValueError("effect visual tasks are invalid")
                visual_task_records.extend(COMBAT_EFFECT_VISUAL_TASK.pack(
                    task.start_ticks,
                    task.duration_ticks,
                    task.speed_x,
                    task.speed_y,
                    task.speed_z,
                    task.speed_alpha,
                ))
            task_count += len(effect_object.tasks)
            object_count += 1
    visual_texture_records = bytearray()
    visual_pixels = bytearray()
    visual_alpha = bytearray()
    for texture in effect_visuals.textures:
        pixel_count = texture.width * texture.height
        if (
            texture.width <= 0
            or texture.width > 64
            or texture.height <= 0
            or texture.height > 64
            or len(texture.pixels) != pixel_count * 2
            or len(texture.alpha) != pixel_count
            or len(visual_pixels) // 2 > 0xFFFFFFFF - pixel_count
            or len(visual_alpha) > 0xFFFFFFFF - pixel_count
        ):
            raise ValueError("effect visual textures are invalid")
        visual_texture_records.extend(COMBAT_EFFECT_VISUAL_TEXTURE.pack(
            texture.width,
            texture.height,
            texture.width,
            0,
            len(visual_pixels) // 2,
            len(visual_alpha),
        ))
        visual_pixels.extend(texture.pixels)
        visual_alpha.extend(texture.alpha)
    info = COMBAT_INFO.pack(
        len(actor_list),
        len(strings),
        COMBAT_ACTOR.size,
        0,
    )
    formation_record = COMBAT_FORMATION.pack(
        *(
            coordinate
            for position in formation.ally_positions_q16
            for coordinate in position
        ),
        *(
            coordinate
            for position in formation.enemy_positions_q16
            for coordinate in position
        ),
        formation.ally_radius_q16,
        formation.ally_roll_q16,
        formation.enemy_radius_q16,
        formation.enemy_roll_q16,
        scene_element,
    )
    level_records = b"".join(
        COMBAT_LEVEL_EXPERIENCE.pack(experience)
        for experience in level_experience
    )
    return build_pack(
        MAGIC_COMBAT,
        [
            SectionPayload(
                SectionType.COMBAT_INFO,
                info,
                count=1,
                stride=COMBAT_INFO.size,
            ),
            SectionPayload(
                SectionType.COMBAT_ACTORS,
                bytes(actor_records),
                count=len(actor_list),
                stride=COMBAT_ACTOR.size,
            ),
            SectionPayload(
                SectionType.COMBAT_STRINGS,
                bytes(strings),
                count=len(strings),
                stride=1,
            ),
            SectionPayload(
                SectionType.COMBAT_SKILLS,
                bytes(skill_records),
                count=len(skill_list),
                stride=COMBAT_SKILL.size,
            ),
            SectionPayload(
                SectionType.COMBAT_ITEMS,
                bytes(item_records),
                count=len(item_list),
                stride=GAME_ITEM.size,
            ),
            SectionPayload(
                SectionType.COMBAT_FORMATION,
                formation_record,
                count=1,
                stride=COMBAT_FORMATION.size,
            ),
            SectionPayload(
                SectionType.COMBAT_LEVEL_EXPERIENCE,
                level_records,
                count=len(level_experience),
                stride=COMBAT_LEVEL_EXPERIENCE.size,
            ),
            SectionPayload(
                SectionType.COMBAT_EFFECTS,
                bytes(effect_records),
                count=len(effect_links),
                stride=COMBAT_EFFECT.size,
            ),
            SectionPayload(
                SectionType.COMBAT_EFFECT_SFX,
                bytes(effect_sfx_records),
                count=len(effect_sfx_names),
                stride=COMBAT_EFFECT_SFX.size,
            ),
            SectionPayload(
                SectionType.COMBAT_EFFECT_GROUPS,
                bytes(effect_group_records),
                count=len(effect_group_timings),
                stride=COMBAT_EFFECT_GROUP.size,
            ),
            SectionPayload(
                SectionType.COMBAT_EFFECT_VISUAL_GROUPS,
                bytes(visual_group_records),
                count=len(effect_visuals.groups),
                stride=COMBAT_EFFECT_VISUAL_GROUP.size,
            ),
            SectionPayload(
                SectionType.COMBAT_EFFECT_VISUAL_OBJECTS,
                bytes(visual_object_records),
                count=object_count,
                stride=COMBAT_EFFECT_VISUAL_OBJECT.size,
            ),
            SectionPayload(
                SectionType.COMBAT_EFFECT_VISUAL_TASKS,
                bytes(visual_task_records),
                count=task_count,
                stride=COMBAT_EFFECT_VISUAL_TASK.size,
            ),
            SectionPayload(
                SectionType.COMBAT_EFFECT_VISUAL_TEXTURES,
                bytes(visual_texture_records),
                count=len(effect_visuals.textures),
                stride=COMBAT_EFFECT_VISUAL_TEXTURE.size,
            ),
            SectionPayload(
                SectionType.COMBAT_EFFECT_VISUAL_PIXELS,
                bytes(visual_pixels),
                count=len(visual_pixels) // 2,
                stride=2,
            ),
            SectionPayload(
                SectionType.COMBAT_EFFECT_VISUAL_ALPHA,
                bytes(visual_alpha),
                count=len(visual_alpha),
                stride=1,
            ),
        ],
        source_sha256,
    )
