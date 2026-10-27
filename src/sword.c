#include "pal3_sword.h"
#include "pal3_game.h"
#include "pal3_platform.h"

#include "sword_rules.h"

void pal3_sword_reset(pal3_game_t *game)
{
    if (!game) return;
    bda_memset(&game->sword, 0, sizeof(game->sword));
    game->sword.attack = 35u;
    game->sword.sync_rate = 10u;
    game->sword.skill_id = 2224u;
}

pal3_sword_state_t pal3_sword_current(const pal3_game_t *game)
{
    pal3_sword_state_t state;
    bda_memset(&state, 0, sizeof(state));
    if (game) state = game->sword;
    /* Legacy saves have no sword growth record. */
    if (state.attack == 0u) state.attack = 35u;
    if (state.sync_rate == 0u) state.sync_rate = 10u;
    if (state.skill_id == 0u) state.skill_id = 2224u;
    return state;
}

u32 pal3_sword_purification_count(const pal3_sword_state_t *state)
{
    u32 count = 0u, mask = state ? state->purified_mask & 0x3ffu : 0u;
    while (mask) { count += mask & 1u; mask >>= 1; }
    return count;
}

static int sword_equipped(const pal3_game_t *game, u32 actor_id)
{
    u32 i;
    if (!game || actor_id != 101u) return 0;
    for (i = 0u; i < PAL3_PARTY_MEMBER_CAPACITY; ++i)
        if (game->party_members[i].actor_id == actor_id)
            return game->party_members[i].equipment_item_ids[PAL3_EQUIPMENT_WEAPON]
                == PAL3_SWORD_ITEM_ID;
    return 0;
}

int pal3_sword_ready(const pal3_game_t *game, u32 actor_id)
{
    return sword_equipped(game, actor_id) && game->sword_skill_enabled &&
        game->sword.charge >= PAL3_SWORD_CHARGE_MAX;
}

int pal3_sword_charge_attack(pal3_game_t *game, u32 actor_id)
{
    u32 charge;
    if (!sword_equipped(game, actor_id)) return 0;
    /* Retail 0x50E9A1..0x50EA58: before resolving Jing Tian's normal hit,
     * add synchronization to energy and cap at 200. A miss still charges. */
    charge = game->sword.charge + pal3_sword_current(game).sync_rate;
    game->sword.charge = (u16)(charge > PAL3_SWORD_CHARGE_MAX
        ? PAL3_SWORD_CHARGE_MAX : charge);
    return pal3_sword_ready(game, actor_id);
}

int pal3_sword_build_skill(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets, pal3_combat_skill_disk_t *skill)
{
    pal3_sword_state_t state;
    const pal3_combat_skill_disk_t *source;
    u32 count;
    if (!game || !assets || !skill) return -1;
    state = pal3_sword_current(game);
    source = pal3_asset_find_combat_skill(assets, state.skill_id);
    if (!source || source->skill_type != 4u) return -1;
    *skill = *source;
    if (state.skill_id == 2224u) {
        /* 0x4AAA22 caps the retail purification counter at nine;
         * 0x4EF14D scales residual sword by 1 + 0.5 * that counter. */
        count = pal3_sword_purification_count(&state);
        if (count > 9u) count = 9u;
        skill->attribute_impact_values[0] = (s16)(-100 - (s32)count * 50);
    }
    return 0;
}

u32 pal3_sword_ancient_value(u32 item_id)
{
    u32 first = 0u, end = sizeof(sword_ancient) / sizeof(sword_ancient[0]);
    while (first < end) {
        u32 middle = first + (end - first) / 2u;
        if (sword_ancient[middle].id < item_id) first = middle + 1u;
        else end = middle;
    }
    return first < sizeof(sword_ancient) / sizeof(sword_ancient[0]) &&
        sword_ancient[first].id == item_id ? sword_ancient[first].ancient : 0u;
}

u32 pal3_sword_material_count(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u32 item_id)
{
    const pal3_game_item_disk_t *item;
    if (!game || !assets || pal3_sword_ancient_value(item_id) == 0u)
        return 0u;
    item = pal3_asset_find_game_item(assets, item_id);
    if (!item || item->item_type < 7u || item->item_type > 11u)
        return 0u;
    return pal3_game_inventory_count(game, item_id);
}

/* Integer arithmetic reproduces PAL3's nearest-even conversion, without
 * relying on the host/ARM floating-point rounding mode. All inputs >= 0. */
static u32 sword_round_even(u32 numerator, u32 denominator)
{
    u32 value = numerator / denominator, remainder = numerator % denominator;
    if (remainder * 2u > denominator ||
        (remainder * 2u == denominator && (value & 1u))) ++value;
    return value;
}

static u32 sword_average(s32 sum, u32 count)
{
    return count && sum > 0 ? (u32)sum / count : 0u;
}

pal3_sword_result_t pal3_sword_preview(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u8 region,
    const pal3_sword_offering_t *offerings, u32 count,
    pal3_sword_preview_t *preview)
{
    /* Retail empirical data: Xianling Feixu, "magic sword system", sections
     * 2.1/2.2 and the input/output experiments in chapter 3. See CORE_AUDIT. */
    static const u16 attack_min[10] = {60,70,90,90,95,110,120,140,150,150};
    static const u16 attack_max[10] = {90,110,120,130,145,160,185,200,220,220};
    static const u8 element[5] = {0,1,3,2,4};
    u32 i, weapons = 0u, clothes = 0u, ornaments = 0u, soul = 0u;
    u32 stage, attributes, attack, elements = 0u;
    s32 weapon_attack = 0, cloth_defense = 0;
    s32 ornament_attack = 0, ornament_defense = 0, sync;
    pal3_sword_result_t result = PAL3_SWORD_INVALID;
    if (!preview) return result;
    bda_memset(preview, 0, sizeof(*preview));
    preview->soul_limit = PAL3_SWORD_SOUL_LIMIT;
    preview->state = pal3_sword_current(game);
    if (!game || !assets || region >= PAL3_SWORD_REGION_COUNT ||
        count > PAL3_INVENTORY_CAPACITY || (count && !offerings)) goto done;
    if (!game->sword_enabled) { result = PAL3_SWORD_LOCKED; goto done; }
    if (preview->state.purified_mask & (1u << region)) {
        result = PAL3_SWORD_ALREADY_PURIFIED; goto done;
    }
    if (!pal3_game_inventory_count(game, PAL3_SWORD_STONE_ID)) {
        result = PAL3_SWORD_NO_STONE; goto done;
    }
    for (i = 0u; i < count; ++i) {
        const pal3_sword_offering_t *offer = &offerings[i];
        const pal3_game_item_disk_t *item;
        u32 ancient, n = offer->count, j;
        if (!n) continue;
        ancient = pal3_sword_ancient_value(offer->item_id);
        item = pal3_asset_find_game_item(assets, offer->item_id);
        if (!ancient || !item || offer->reserved ||
            item->item_type < 7u || item->item_type > 11u) {
            result = PAL3_SWORD_BAD_MATERIAL; goto done;
        }
        for (j = 0u; j < i; ++j)
            if (offerings[j].count && offerings[j].item_id == offer->item_id) {
                result = PAL3_SWORD_BAD_MATERIAL; goto done;
            }
        if (pal3_sword_material_count(game, assets, offer->item_id) < n) {
            result = PAL3_SWORD_NOT_OWNED; goto done;
        }
        if (n > (PAL3_SWORD_SOUL_LIMIT - soul) / ancient) {
            preview->soul_used = soul + n * ancient;
            result = PAL3_SWORD_SOUL_OVERFLOW; goto done;
        }
        soul += n * ancient;
        if (item->item_type == 11u) {
            weapons += n;
            weapon_attack += item->attribute_impact_values[3] * (s32)n;
        } else if (item->item_type == 10u) {
            ornaments += n;
            ornament_attack += item->attribute_impact_values[3] * (s32)n;
            ornament_defense += item->attribute_impact_values[4] * (s32)n;
        } else {
            clothes += n;
            cloth_defense += item->attribute_impact_values[4] * (s32)n;
        }
    }
    if (!soul) { result = PAL3_SWORD_NO_MATERIAL; goto done; }
    stage = pal3_sword_purification_count(&preview->state);
    if (stage >= 10u) { result = PAL3_SWORD_ALREADY_PURIFIED; goto done; }
    attributes = sword_average(weapon_attack, weapons) +
        sword_round_even(sword_average(cloth_defense, clothes) *
            (180u + 2u * clothes), 1000u) +
        sword_average(ornament_attack, ornaments) +
        sword_average(ornament_defense, ornaments);
    attack = sword_round_even(attributes * (102u + 2u * (stage < 9u ? stage : 8u)), 100u);
    if (attack < attack_min[stage]) attack = attack_min[stage];
    if (attack > attack_max[stage]) attack = attack_max[stage];
    sync = preview->state.sync_rate + (s32)((clothes + ornaments) / 5u) - (s32)(weapons / 2u);
    if (sync < 1) sync = 1;
    if (sync > 20) sync = 20;
    preview->state.purified_mask |= (u16)(1u << region);
    preview->state.attack = (u16)attack;
    preview->state.sync_rate = (u8)sync;
    preview->state.element = element[region / 2u];
    for (i = 0u; i < 5u; ++i)
        if ((preview->state.purified_mask & (3u << (i * 2u))) == (3u << (i * 2u)))
            elements |= 1u << element[i];
    preview->state.skill_id = sword_skill_by_elements[elements];
    result = PAL3_SWORD_OK;
done:
    if (result != PAL3_SWORD_SOUL_OVERFLOW) preview->soul_used = soul;
    preview->status = result;
    return result;
}

pal3_sword_result_t pal3_sword_purify(pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u8 region,
    const pal3_sword_offering_t *offerings, u32 count,
    pal3_sword_preview_t *preview)
{
    pal3_sword_preview_t calculated;
    pal3_sword_result_t result;
    u32 i;
    result = pal3_sword_preview(game, assets, region, offerings, count, &calculated);
    if (preview) *preview = calculated;
    if (result != PAL3_SWORD_OK) return result;
    /* Full validation precedes every mutation. IDs are unique and all
     * counts fit; inventory removal has no allocating/fallible side effect. */
    for (i = 0u; i < count; ++i)
        if (offerings[i].count)
            (void)pal3_game_inventory_remove(game, offerings[i].item_id, offerings[i].count);
    (void)pal3_game_inventory_remove(game, PAL3_SWORD_STONE_ID, 1u);
    game->sword = calculated.state;
    return PAL3_SWORD_OK;
}
