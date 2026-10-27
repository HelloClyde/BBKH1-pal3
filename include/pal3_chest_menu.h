#ifndef PAL3_CHEST_MENU_H
#define PAL3_CHEST_MENU_H
#include "pal3_game.h"
#include "pal3_menu.h"

typedef struct pal3_chest_menu_view {
    u16 object_id;
    u8 member;
    u8 stage; /* 0: choose opener, 1: result */
    s16 result;
} pal3_chest_menu_view_t;

const pal3_chest_menu_view_t *pal3_chest_menu_view(void);
void pal3_chest_menu_open(pal3_menu_t *menu, pal3_game_t *game,
    const pal3_input_state_t *input);
void pal3_chest_menu_update(pal3_menu_t *menu, pal3_game_t *game,
    const pal3_asset_bundle_t *assets, const pal3_input_state_t *input);
#endif
