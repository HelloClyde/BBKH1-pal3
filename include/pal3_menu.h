#ifndef PAL3_MENU_H
#define PAL3_MENU_H

#include "pal3_input.h"

#define PAL3_MENU_ITEM_COUNT 11u
#define PAL3_MENU_STATUS_CAPACITY 24u
#define PAL3_MENU_FORMATION_NONE 0xffu
#define PAL3_MENU_JUSTICE_NONE 0xffffu
#define PAL3_MENU_PARTY_NONE 0xffu
#define PAL3_MENU_SKILL_BROWSE 0xffu
#define PAL3_MENU_EQUIPMENT_BROWSE 0xffu
#define PAL3_MENU_ITEM_BROWSE 0xffu

struct pal3_game;
struct pal3_asset_bundle;

typedef enum pal3_menu_command {
    PAL3_MENU_COMMAND_NONE = 0,
    PAL3_MENU_COMMAND_STATUS = 1,
    PAL3_MENU_COMMAND_FORMATION = 2,
    PAL3_MENU_COMMAND_JUSTICE_BOOK = 3,
    PAL3_MENU_COMMAND_SAVE = 4,
    PAL3_MENU_COMMAND_LOAD = 5,
    PAL3_MENU_COMMAND_ROTATE = 6,
    PAL3_MENU_COMMAND_EXIT = 7,
    PAL3_MENU_COMMAND_SKILLS = 8,
    PAL3_MENU_COMMAND_EQUIPMENT = 9,
    PAL3_MENU_COMMAND_ITEMS = 10,
    PAL3_MENU_COMMAND_USE_ITEM = 11,
    PAL3_MENU_COMMAND_EDGE_AA = 12,
    PAL3_MENU_COMMAND_BILINEAR = 13,
    PAL3_MENU_COMMAND_WORLD_MAP = 14
} pal3_menu_command_t;

typedef enum pal3_menu_mode {
    PAL3_MENU_MODE_MAIN = 0,
    PAL3_MENU_MODE_FORMATION = 1,
    PAL3_MENU_MODE_JUSTICE_BOOK = 2,
    PAL3_MENU_MODE_GAME_OVER = 3,
    PAL3_MENU_MODE_STATUS = 4,
    PAL3_MENU_MODE_SKILLS = 5,
    PAL3_MENU_MODE_EQUIPMENT = 6,
    PAL3_MENU_MODE_ITEMS = 7,
    PAL3_MENU_MODE_CUTSCENE = 8,
    PAL3_MENU_MODE_SWORD = 9,
    PAL3_MENU_MODE_CHEST = 10,
    PAL3_MENU_MODE_TITLE_LOAD = 11
} pal3_menu_mode_t;

typedef struct pal3_menu {
    u8 open;
    u8 selected;
    u8 touch_latched;
    u8 mode;
    u8 formation_selected;
    u8 formation_first;
    u16 justice_selected;
    u8 party_selected;
    char status[PAL3_MENU_STATUS_CAPACITY];
    /* Native retail menu navigation; story save serialization is independent. */
    u8 ui_active,ui_tab,ui_focus,ui_category;
    u8 ui_sort,ui_system,ui_confirm,ui_yes;
    u16 ui_index,ui_detail;
    u8 ui_slot,ui_first_slot;
} pal3_menu_t;

void pal3_menu_init(pal3_menu_t *menu);
void pal3_menu_open(
    pal3_menu_t *menu, const pal3_input_state_t *input
);
void pal3_menu_open_cutscene(
    pal3_menu_t *menu, const pal3_input_state_t *input
);
void pal3_menu_close(pal3_menu_t *menu);
void pal3_menu_set_status(
    pal3_menu_t *menu, const char *status
);
pal3_menu_command_t pal3_menu_update(
    pal3_menu_t *menu,
    struct pal3_game *game,
    const struct pal3_asset_bundle *assets,
    const pal3_input_state_t *input
);
int pal3_menu_formation_rect(
    u8 slot, s32 *x, s32 *y, s32 *width, s32 *height
);
u32 pal3_menu_equipment_candidate_count(
    const struct pal3_game *game,
    const struct pal3_asset_bundle *assets,
    u8 member_index,
    u8 equipment_slot
);
u32 pal3_menu_equipment_candidate_item_id(
    const struct pal3_game *game,
    const struct pal3_asset_bundle *assets,
    u8 member_index,
    u8 equipment_slot,
    u32 ordinal
);
u32 pal3_menu_item_candidate_count(
    const struct pal3_game *game,
    const struct pal3_asset_bundle *assets
);
u32 pal3_menu_item_candidate_item_id(
    const struct pal3_game *game,
    const struct pal3_asset_bundle *assets,
    u32 ordinal
);

#endif
