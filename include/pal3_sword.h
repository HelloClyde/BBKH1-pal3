#ifndef PAL3_SWORD_H
#define PAL3_SWORD_H

#include "pal3_asset.h"

#define PAL3_SWORD_ITEM_ID 6603u
#define PAL3_SWORD_STONE_ID 6408u
#define PAL3_SWORD_REGION_COUNT 10u
#define PAL3_SWORD_SOUL_LIMIT 300u
#define PAL3_SWORD_CHARGE_MAX 200u

struct pal3_game;

/* Regions: water yin/yang, fire yin/yang, thunder yin/yang,
 * wind yin/yang, earth yin/yang. element uses GDB water/fire/wind/thunder/earth. */
typedef struct pal3_sword_state {
    u16 purified_mask;
    u16 attack;
    u16 skill_id;
    u8 sync_rate;
    u8 element;
    u16 charge; /* Energy, +sync per normal attack, capped at 200. */
    u16 reserved;
} pal3_sword_state_t;

typedef struct pal3_sword_offering {
    u32 item_id;
    u16 count;
    u16 reserved;
} pal3_sword_offering_t;

typedef enum pal3_sword_result {
    PAL3_SWORD_OK = 0,
    PAL3_SWORD_INVALID = 1,
    PAL3_SWORD_LOCKED = 2,
    PAL3_SWORD_NO_STONE = 3,
    PAL3_SWORD_ALREADY_PURIFIED = 4,
    PAL3_SWORD_NO_MATERIAL = 5,
    PAL3_SWORD_BAD_MATERIAL = 6,
    PAL3_SWORD_NOT_OWNED = 7,
    PAL3_SWORD_SOUL_OVERFLOW = 8
} pal3_sword_result_t;

typedef struct pal3_sword_preview {
    pal3_sword_state_t state;
    u32 soul_used;
    u32 soul_limit;
    pal3_sword_result_t status;
} pal3_sword_preview_t;

void pal3_sword_reset(struct pal3_game *game);
pal3_sword_state_t pal3_sword_current(const struct pal3_game *game);
u32 pal3_sword_purification_count(const pal3_sword_state_t *state);
u32 pal3_sword_ancient_value(u32 item_id);
/* Charging precedes hit resolution. Ready energy is retained until the
 * player executes the separate sword command; it is not an auto cast. */
int pal3_sword_charge_attack(struct pal3_game *game, u32 actor_id);
int pal3_sword_ready(const struct pal3_game *game, u32 actor_id);
int pal3_sword_build_skill(const struct pal3_game *game,
    const pal3_asset_bundle_t *assets, pal3_combat_skill_disk_t *skill);
/* Inventory contains unequipped copies; equipping removes one copy. */
u32 pal3_sword_material_count(const struct pal3_game *game,
    const pal3_asset_bundle_t *assets, u32 item_id);
pal3_sword_result_t pal3_sword_preview(const struct pal3_game *game,
    const pal3_asset_bundle_t *assets, u8 region,
    const pal3_sword_offering_t *offerings, u32 count,
    pal3_sword_preview_t *preview);
pal3_sword_result_t pal3_sword_purify(struct pal3_game *game,
    const pal3_asset_bundle_t *assets, u8 region,
    const pal3_sword_offering_t *offerings, u32 count,
    pal3_sword_preview_t *preview);

#endif
