#ifndef PAL3_COMBO_H
#define PAL3_COMBO_H

#include "pal3_game.h"

typedef struct pal3_combo_definition {
    u32 id;
    u32 trigger_skill; /* 0 means ordinary attack. */
    const char *name;
    u32 actors[4];
    u8 weapons[4];
    u8 positions[4]; /* Retail one-based elemental positions, 6=center. */
    signed char states[4];
    u8 range; /* 1=all allies, 2=one enemy, 3=all enemies. */
    s16 hp_effect; /* Only its sign is used by the original executable. */
} pal3_combo_definition_t;

const pal3_combo_definition_t *pal3_combo_find(u32 id);
const pal3_combo_definition_t *pal3_combo_match(
    const pal3_game_t *game, const pal3_asset_bundle_t *assets,
    u8 caster_index, u32 trigger_skill, u8 *participants);
/* Target mask is in the corresponding ally/enemy array, selected by range. */
u8 pal3_combo_targets(const pal3_combat_t *combat,
    const pal3_combo_definition_t *combo, u8 selected_enemy);
/* Signed sum of retail ordinary-attack results, then doubled and randomized. */
s32 pal3_combo_scale(pal3_combat_t *combat, s32 signed_sum, s16 effect_sign);
/* Called after feedback snapshot, before executing the ordinary action. */
u32 pal3_game_combat_try_combo(pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u8 caster_index,
    u32 trigger_skill, u8 selected_enemy);

#endif
