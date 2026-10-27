#include "pal3_combo.h"
#include "combo_rules.h"

const pal3_combo_definition_t *pal3_combo_find(u32 id)
{
    return id >= 501u && id <= 510u ? &combo_rules[id - 501u] : 0;
}

static int position_matches(u8 expected, u16 slot)
{
    u32 position = (u32)slot + 1u;
    if (position > 6u)
        return 0;
    if (expected == 0u)
        return 1;
    /* Retail 0x4EEB5B..0x4EEBAA. */
    if (expected == 7u)
        return position == 2u || position == 3u || position == 4u;
    if (expected == 8u)
        return position == 1u || position == 2u || position == 5u;
    return expected == position;
}

static int state_matches(const pal3_combatant_t *actor, signed char state)
{
    if (state < 0)
        return 1;
    if (state == PAL3_COMBAT_STATE_DYING)
        return actor->alive && actor->hp > 0 && actor->max_hp > 0 &&
            actor->hp <= actor->max_hp / 10;
    if (state == PAL3_COMBAT_STATE_DEATH)
        return !actor->alive || actor->hp <= 0;
    if (state == PAL3_COMBAT_STATE_POISON_ANY)
        return (actor->status_mask & PAL3_PERSISTENT_STATUS_MASK) != 0u;
    return (u32)state < PAL3_COMBAT_STATE_COUNT &&
        (actor->status_mask & PAL3_COMBAT_STATE_BIT(state)) != 0u;
}

static u8 weapon_type(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u32 actor_id)
{
    u32 i;
    for (i = 0; i < PAL3_PARTY_MEMBER_CAPACITY; ++i) {
        const pal3_party_member_state_t *member = &game->party_members[i];
        const pal3_game_item_disk_t *item;
        if (member->actor_id != actor_id)
            continue;
        item = pal3_asset_find_game_item(assets,
            member->equipment_item_ids[PAL3_EQUIPMENT_WEAPON]);
        return item && item->item_type == 11u ? item->weapon_type : 0u;
    }
    return 0u;
}

const pal3_combo_definition_t *pal3_combo_match(
    const pal3_game_t *game, const pal3_asset_bundle_t *assets,
    u8 caster_index, u32 trigger_skill, u8 *participants)
{
    const pal3_combat_t *combat;
    u32 row, role;
    if (participants)
        *participants = 0u;
    if (!game || !assets || !participants)
        return 0;
    combat = &game->combat;
    if (!combat->active || caster_index >= combat->ally_count ||
        combat->ally_count > PAL3_COMBAT_ALLY_CAPACITY ||
        !combat->allies[caster_index].alive ||
        combat->allies[caster_index].escaped)
        return 0;
    for (row = 0; row < 10u; ++row) {
        const pal3_combo_definition_t *rule = &combo_rules[row];
        u8 mask = 0u;
        if (rule->trigger_skill != trigger_skill ||
            rule->actors[0] != combat->allies[caster_index].actor_id)
            continue;
        for (role = 0; role < 4u && rule->actors[role]; ++role) {
            u32 index;
            for (index = 0; index < combat->ally_count; ++index)
                if (combat->allies[index].actor_id == rule->actors[role])
                    break;
            if (index == combat->ally_count || combat->allies[index].escaped ||
                (mask & (1u << index)) != 0u ||
                !position_matches(rule->positions[role], combat->allies[index].slot) ||
                weapon_type(game, assets, rule->actors[role]) != rule->weapons[role] ||
                (role && !state_matches(&combat->allies[index], rule->states[role])))
                break;
            mask |= (u8)(1u << index);
        }
        if (role == 4u || rule->actors[role] == 0u) {
            *participants = mask;
            return rule;
        }
    }
    return 0;
}

u8 pal3_combo_targets(const pal3_combat_t *combat,
    const pal3_combo_definition_t *combo, u8 selected_enemy)
{
    u32 i, count;
    u8 mask = 0u;
    const pal3_combatant_t *side;
    if (!combat || !combo)
        return 0u;
    side = combo->range == 1u ? combat->allies : combat->enemies;
    count = combo->range == 1u ? combat->ally_count : combat->enemy_count;
    if (count > (combo->range == 1u ? PAL3_COMBAT_ALLY_CAPACITY : PAL3_COMBAT_ENEMY_CAPACITY))
        return 0u;
    if (combo->range == 2u && selected_enemy < count &&
        side[selected_enemy].alive && !side[selected_enemy].escaped)
        return (u8)(1u << selected_enemy);
    for (i = 0; i < count; ++i) {
        if ((combo->range != 1u && !side[i].alive) || side[i].escaped)
            continue;
        mask |= (u8)(1u << i);
        if (combo->range == 2u)
            break;
    }
    return mask;
}

static u32 random15(pal3_combat_t *combat)
{
    combat->rng_state = combat->rng_state * 214013u + 2531011u;
    return (combat->rng_state >> 16) & 32767u;
}

s32 pal3_combo_scale(pal3_combat_t *combat, s32 signed_sum, s16 effect_sign)
{
    s32 value, spread, remainder, amount;
    if (!combat || !effect_sign)
        return 0;
    /* Saturate adversarial inputs before the retail signed double. */
    if (signed_sum > 536870911) signed_sum = 536870911;
    if (signed_sum < -536870911) signed_sum = -536870911;
    value = signed_sum * 2;
    /* 0x4F2861: nearest-even round of 10% (0x56A624=0.1f). */
    amount = value < 0 ? -value : value;
    spread = amount / 10;
    remainder = amount % 10;
    if (remainder > 5 || (remainder == 5 && (spread & 1)))
        ++spread;
    if (spread) {
        u32 offset = random15(combat) % (u32)spread;
        if ((random15(combat) & 1023u) >= 512u) value += (s32)offset;
        else value -= (s32)offset;
    }
    amount = value < 0 ? -value : value;
    return effect_sign < 0 ? -amount : amount;
}
