#include "bda_sdk.h"
#include "pal3_sword_menu.h"

static pal3_sword_menu_view_t view;
static const char *const result_messages[] = {
    "READY", "INVALID", "STORY LOCKED", "NO DRAGON STONE",
    "ALREADY PURIFIED", "SELECT MATERIALS", "INVALID MATERIAL",
    "NOT ENOUGH ITEMS", "SOUL LIMIT EXCEEDED"
};

const pal3_sword_menu_view_t *pal3_sword_menu_view(void) { return &view; }

static void preview(pal3_menu_t *menu, const pal3_game_t *game,
    const pal3_asset_bundle_t *assets)
{
    pal3_sword_result_t result = pal3_sword_preview(game, assets,
        view.region, view.offers, view.count, &view.preview);
    pal3_menu_set_status(menu, result_messages[(u32)result <= 8u ? result : 1u]);
}

static void rebuild_materials(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets)
{
    u32 i;
    view.count = 0u;
    view.selected = 0u;
    for (i = 0u; i < game->inventory_count && view.count < PAL3_INVENTORY_CAPACITY; ++i) {
        u32 item = game->inventory[i].item_id;
        if (pal3_sword_material_count(game, assets, item)) {
            view.offers[view.count].item_id = item;
            view.offers[view.count].count = 0u;
            view.offers[view.count].reserved = 0u;
            ++view.count;
        }
    }
}

void pal3_sword_menu_open(pal3_menu_t *menu, pal3_game_t *game,
    const pal3_asset_bundle_t *assets)
{
    if (!menu || !game || !assets) return;
    if (!game->sword_enabled) {
        pal3_menu_set_status(menu, "STORY LOCKED"); return;
    }
    bda_memset(&view, 0, sizeof(view));
    view.return_item = menu->justice_selected;
    rebuild_materials(game, assets);
    menu->mode = PAL3_MENU_MODE_SWORD;
    preview(menu, game, assets);
}

static void adjust(pal3_menu_t *menu, pal3_game_t *game,
    const pal3_asset_bundle_t *assets, int direction)
{
    pal3_sword_offering_t *offer;
    u32 owned;
    if (!view.count) return;
    offer = &view.offers[view.selected];
    owned = pal3_sword_material_count(game, assets, offer->item_id);
    if (direction < 0 && offer->count) --offer->count;
    else if (direction > 0 && offer->count < owned && offer->count < 65535u) ++offer->count;
    preview(menu, game, assets);
}

static void back(pal3_menu_t *menu)
{
    if (view.stage) { --view.stage; return; }
    menu->mode = PAL3_MENU_MODE_ITEMS;
    menu->justice_selected = view.return_item;
    menu->formation_first = PAL3_MENU_ITEM_BROWSE;
    pal3_menu_set_status(menu, "");
}

static void confirm(pal3_menu_t *menu, pal3_game_t *game,
    const pal3_asset_bundle_t *assets)
{
    if (view.stage == 0u) {
        pal3_sword_state_t current = pal3_sword_current(game);
        if (current.purified_mask & (1u << view.region)) {
            pal3_menu_set_status(menu, "ALREADY PURIFIED"); return;
        }
        view.stage = 1u;
        preview(menu, game, assets);
    } else if (view.stage == 1u) {
        preview(menu, game, assets);
        if (view.preview.status == PAL3_SWORD_OK) view.stage = 2u;
    } else {
        pal3_sword_result_t result = pal3_sword_purify(game, assets,
            view.region, view.offers, view.count, &view.preview);
        if (result == PAL3_SWORD_OK) {
            view.stage = 0u;
            rebuild_materials(game, assets);
            pal3_menu_set_status(menu, "PURIFIED");
        } else {
            pal3_menu_set_status(menu, result_messages[(u32)result <= 8u ? result : 1u]);
            view.stage = 1u;
        }
    }
}

void pal3_sword_menu_update(pal3_menu_t *menu, pal3_game_t *game,
    const pal3_asset_bundle_t *assets, const pal3_input_state_t *input)
{
    u32 keys;
    if (!menu || !game || !assets || !input) return;
    keys = input->pressed;
    if (input->pointer_down && !menu->touch_latched) {
        u16 x = input->pointer_x, y = input->pointer_y;
        menu->touch_latched = 1u;
        if (y >= 202u) {
            if (view.stage == 1u) {
                if (x < 85u) back(menu);
                else if (x < 162u) adjust(menu, game, assets, -1);
                else if (x < 239u) adjust(menu, game, assets, 1);
                else confirm(menu, game, assets);
            } else {
                if (x < 160u) back(menu);
                else confirm(menu, game, assets);
            }
        } else if (view.stage == 0u && y >= 47u && y < 177u && x >= 16u && x < 304u) {
            u8 region = (u8)(((y - 47u) / 26u) * 2u + (x >= 160u));
            if (view.region == region) confirm(menu, game, assets);
            else { view.region = region; pal3_menu_set_status(menu, "SELECT REGION"); }
        } else if (view.stage == 1u && y >= 47u && y < 187u) {
            u32 first = view.selected >= 7u ? view.selected - 6u : 0u;
            u32 index = first + (y - 47u) / 20u;
            if (index < view.count) view.selected = (u16)index;
        }
        return;
    }
    if (keys & (PAL3_ACTION_CANCEL | PAL3_ACTION_MENU)) { back(menu); return; }
    if (view.stage == 0u) {
        if (keys & PAL3_ACTION_UP) view.region = (u8)((view.region + 8u) % 10u);
        if (keys & PAL3_ACTION_DOWN) view.region = (u8)((view.region + 2u) % 10u);
        if (keys & (PAL3_ACTION_LEFT | PAL3_ACTION_RIGHT)) view.region ^= 1u;
    } else if (view.stage == 1u) {
        if (view.count && (keys & PAL3_ACTION_UP)) view.selected = (u16)((view.selected + view.count - 1u) % view.count);
        if (view.count && (keys & PAL3_ACTION_DOWN)) view.selected = (u16)((view.selected + 1u) % view.count);
        if (keys & PAL3_ACTION_LEFT) adjust(menu, game, assets, -1);
        if (keys & PAL3_ACTION_RIGHT) adjust(menu, game, assets, 1);
    }
    if (keys & PAL3_ACTION_CONFIRM) confirm(menu, game, assets);
}
