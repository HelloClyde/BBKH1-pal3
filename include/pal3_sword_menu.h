#ifndef PAL3_SWORD_MENU_H
#define PAL3_SWORD_MENU_H
#include "pal3_game.h"
#include "pal3_menu.h"
#include "pal3_sword.h"

typedef struct pal3_sword_menu_view {
    u8 stage; /* 0: region, 1: materials, 2: review */
    u8 region;
    u16 selected;
    u16 count;
    u16 return_item;
    pal3_sword_preview_t preview;
    pal3_sword_offering_t offers[PAL3_INVENTORY_CAPACITY];
} pal3_sword_menu_view_t;

const pal3_sword_menu_view_t *pal3_sword_menu_view(void);
void pal3_sword_menu_open(pal3_menu_t *menu, pal3_game_t *game,
    const pal3_asset_bundle_t *assets);
void pal3_sword_menu_update(pal3_menu_t *menu, pal3_game_t *game,
    const pal3_asset_bundle_t *assets, const pal3_input_state_t *input);
#endif
