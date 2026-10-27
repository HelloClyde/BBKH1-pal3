#include "pal3_chest_menu.h"

static pal3_chest_menu_view_t view;
const pal3_chest_menu_view_t *pal3_chest_menu_view(void) { return &view; }

static int available(const pal3_game_t *game, u8 member)
{
    return member < PAL3_PARTY_MEMBER_CAPACITY &&
        pal3_game_actor_in_team(game, game->party_members[member].actor_id) &&
        game->party_members[member].current_hp > 0;
}

static u8 select_member(const pal3_game_t *game, u8 previous, int direction)
{
    u32 i;
    s32 candidate = previous < PAL3_PARTY_MEMBER_CAPACITY ? previous :
        direction > 0 ? -1 : 0;
    for (i=0; i<PAL3_PARTY_MEMBER_CAPACITY; ++i) {
        candidate = (candidate + direction + PAL3_PARTY_MEMBER_CAPACITY) % PAL3_PARTY_MEMBER_CAPACITY;
        if (available(game, (u8)candidate)) return (u8)candidate;
    }
    return PAL3_MENU_PARTY_NONE;
}

void pal3_chest_menu_open(pal3_menu_t *menu, pal3_game_t *game,
    const pal3_input_state_t *input)
{
    if (!menu || !game || !game->pending_chest) return;
    view.object_id = (u16)(game->pending_chest - 1u);
    view.member = select_member(game, PAL3_MENU_PARTY_NONE, 1);
    view.stage = 0u; view.result = 0;
    pal3_menu_open(menu, input);menu->mode = PAL3_MENU_MODE_CHEST;
    pal3_menu_set_status(menu, "");
}

static void close(pal3_menu_t *menu, pal3_game_t *game)
{ game->pending_chest=0u;pal3_menu_close(menu); }

static void confirm(pal3_menu_t *menu, pal3_game_t *game,
    const pal3_asset_bundle_t *assets)
{
    if (view.stage) {
        if (view.result < 0 && view.result != -8) { view.stage=0; return; }
        close(menu, game);return;
    }
    if (!available(game, view.member)) {
        view.member=select_member(game, PAL3_MENU_PARTY_NONE, 1);
        if (view.member==PAL3_MENU_PARTY_NONE) return;
    }
    view.result=(s16)pal3_game_pickup_as(game, assets, view.object_id, view.member);
    view.stage=1;
}

void pal3_chest_menu_update(pal3_menu_t *menu, pal3_game_t *game,
    const pal3_asset_bundle_t *assets, const pal3_input_state_t *input)
{
    if (!menu || !game || !assets || !input) return;
    if (input->pointer_down && !menu->touch_latched) {
        menu->touch_latched=1;
        if (input->pointer_y>=202u) {
            if (input->pointer_x<160u) close(menu,game);
            else confirm(menu,game,assets);
        } else if (!view.stage && input->pointer_y>=52u && input->pointer_y<192u) {
            u8 member=(u8)((input->pointer_y-52u)/28u);
            if (available(game,member)) view.member=member;
        }
        return;
    }
    if (input->pressed & (PAL3_ACTION_CANCEL|PAL3_ACTION_MENU)) { close(menu,game); return; }
    if (!view.stage) {
        if (input->pressed & (PAL3_ACTION_UP|PAL3_ACTION_LEFT)) view.member=select_member(game,view.member,-1);
        if (input->pressed & (PAL3_ACTION_DOWN|PAL3_ACTION_RIGHT)) view.member=select_member(game,view.member,1);
    }
    if (input->pressed & PAL3_ACTION_CONFIRM) confirm(menu,game,assets);
}
