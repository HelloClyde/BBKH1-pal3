#include "bda_sdk.h"
#include "pal3_diagnostics.h"
#include "pal3_game.h"
#include "pal3_menu.h"
#include "pal3_sword_menu.h"
#include "pal3_chest_menu.h"

#define PAL3_MENU_TOUCH_LEFT 55u
#define PAL3_MENU_TOUCH_RIGHT 265u
#define PAL3_MENU_TOUCH_TOP 31u
#define PAL3_MENU_TOUCH_ROW_HEIGHT 17u
#define PAL3_MENU_SKILL_TOP 50u
#define PAL3_MENU_SKILL_ROW_HEIGHT 23u
#define PAL3_MENU_SKILL_VISIBLE_COUNT 6u
#define PAL3_MENU_SKILL_TARGET_ROW_HEIGHT 28u
#define PAL3_MENU_EQUIPMENT_TOP 50u
#define PAL3_MENU_EQUIPMENT_SLOT_ROW_HEIGHT 24u
#define PAL3_MENU_EQUIPMENT_ITEM_ROW_HEIGHT 21u
#define PAL3_MENU_EQUIPMENT_VISIBLE_COUNT 7u
#define PAL3_MENU_ITEM_TOP 50u
#define PAL3_MENU_ITEM_ROW_HEIGHT 21u
#define PAL3_MENU_ITEM_VISIBLE_COUNT 7u
#define PAL3_CUTSCENE_TOUCH_LEFT 80u
#define PAL3_CUTSCENE_TOUCH_RIGHT 240u
#define PAL3_CUTSCENE_RESUME_TOP 84u
#define PAL3_CUTSCENE_EXIT_TOP 136u
#define PAL3_CUTSCENE_TOUCH_HEIGHT 36u

static pal3_menu_command_t pal3_menu_selected_command(
    const pal3_menu_t *menu
)
{
    if (!menu || menu->selected >= PAL3_MENU_ITEM_COUNT)
        return PAL3_MENU_COMMAND_NONE;
    if (menu->selected == 5u)
        return PAL3_MENU_COMMAND_ITEMS;
    if (menu->selected == 9u)
        return PAL3_MENU_COMMAND_EDGE_AA;
    if (menu->selected == 10u)
        return PAL3_MENU_COMMAND_BILINEAR;
    return (pal3_menu_command_t)(menu->selected + 1u);
}

int pal3_menu_formation_rect(
    u8 slot, s32 *x, s32 *y, s32 *width, s32 *height
)
{
    static const s16 left[PAL3_FORMATION_POSITION_COUNT] = {
        115, 215, 205, 15, 15, 115
    };
    static const s16 top[PAL3_FORMATION_POSITION_COUNT] = {
        35, 78, 158, 158, 78, 112
    };
    static const s16 widths[PAL3_FORMATION_POSITION_COUNT] = {
        90, 90, 100, 100, 90, 90
    };
    if (slot >= PAL3_FORMATION_POSITION_COUNT ||
        !x || !y || !width || !height)
        return 0;
    *x = left[slot];
    *y = top[slot];
    *width = widths[slot];
    *height = 34;
    return 1;
}

static void pal3_menu_enter_formation(pal3_menu_t *menu)
{
    if (!menu)
        return;
    menu->mode = PAL3_MENU_MODE_FORMATION;
    menu->formation_selected = 0u;
    menu->formation_first = PAL3_MENU_FORMATION_NONE;
    pal3_menu_set_status(menu, "SELECT POSITION");
    pal3_log_text("MENU=FORMATION");
}

static u16 pal3_menu_justice_find(
    const pal3_game_t *game, u16 current, int direction
)
{
    u32 count;
    u32 index = current;
    if (!game)
        return PAL3_MENU_JUSTICE_NONE;
    for (count = 0u;
         count < PAL3_JUSTICE_BOOK_ENTRY_CAPACITY;
         ++count) {
        if (direction < 0)
            index = index == 0u ||
                index >= PAL3_JUSTICE_BOOK_ENTRY_CAPACITY
                ? PAL3_JUSTICE_BOOK_ENTRY_CAPACITY - 1u
                : index - 1u;
        else
            index = index + 1u >=
                PAL3_JUSTICE_BOOK_ENTRY_CAPACITY
                ? 0u : index + 1u;
        if ((game->justice_book_entries[index / 16u] &
             (u16)(1u << (index % 16u))) != 0u)
            return (u16)index;
    }
    return PAL3_MENU_JUSTICE_NONE;
}

static void pal3_menu_enter_justice(
    pal3_menu_t *menu, const pal3_game_t *game
)
{
    if (!menu || !game)
        return;
    if (!game->justice_book_enabled) {
        pal3_menu_set_status(menu, "LOCKED");
        return;
    }
    menu->mode = PAL3_MENU_MODE_JUSTICE_BOOK;
    menu->justice_selected = pal3_menu_justice_find(
        game, PAL3_MENU_JUSTICE_NONE, 1
    );
    pal3_menu_set_status(menu, "");
}

static u8 __attribute__((optimize("Oz"))) pal3_menu_party_find(
    const pal3_game_t *game, u8 current, int direction
)
{
    u32 count;
    u32 index = current;
    if (!game)
        return PAL3_MENU_PARTY_NONE;
    for (count = 0u;
         count < PAL3_PARTY_MEMBER_CAPACITY;
         ++count) {
        if (direction < 0)
            index = index == 0u ||
                index >= PAL3_PARTY_MEMBER_CAPACITY
                ? PAL3_PARTY_MEMBER_CAPACITY - 1u
                : index - 1u;
        else
            index = index + 1u >= PAL3_PARTY_MEMBER_CAPACITY
                ? 0u : index + 1u;
        if (pal3_game_actor_in_team(
                game, game->party_members[index].actor_id
            ))
            return (u8)index;
    }
    return PAL3_MENU_PARTY_NONE;
}

static void pal3_menu_enter_status(
    pal3_menu_t *menu, const pal3_game_t *game
)
{
    if (!menu || !game)
        return;
    menu->mode = PAL3_MENU_MODE_STATUS;
    menu->party_selected = pal3_menu_party_find(
        game, PAL3_MENU_PARTY_NONE, 1
    );
    pal3_menu_set_status(menu, "");
}

static u8 pal3_menu_skill_caster_find(
    const pal3_game_t *game, u8 current, int direction
)
{
    u32 count;
    for (count = 0u;
         count < PAL3_PARTY_MEMBER_CAPACITY;
         ++count) {
        current = pal3_menu_party_find(
            game, current, direction
        );
        if (current == PAL3_MENU_PARTY_NONE)
            return current;
        if (game->party_members[current].current_hp > 0)
            return current;
    }
    return PAL3_MENU_PARTY_NONE;
}

static void pal3_menu_enter_skills(
    pal3_menu_t *menu, const pal3_game_t *game
)
{
    if (!menu || !game)
        return;
    menu->mode = PAL3_MENU_MODE_SKILLS;
    menu->party_selected = pal3_menu_skill_caster_find(
        game, PAL3_MENU_PARTY_NONE, 1
    );
    menu->justice_selected = 0u;
    menu->formation_first = PAL3_MENU_SKILL_BROWSE;
    pal3_menu_set_status(menu, "");
}

static void pal3_menu_enter_equipment(
    pal3_menu_t *menu, const pal3_game_t *game
)
{
    if (!menu || !game)
        return;
    menu->mode = PAL3_MENU_MODE_EQUIPMENT;
    menu->party_selected = pal3_menu_party_find(
        game, PAL3_MENU_PARTY_NONE, 1
    );
    menu->formation_selected = PAL3_EQUIPMENT_WEAPON;
    menu->formation_first = PAL3_MENU_EQUIPMENT_BROWSE;
    menu->justice_selected = 0u;
    pal3_menu_set_status(menu, "");
}

static void pal3_menu_enter_items(pal3_menu_t *menu)
{
    if (!menu)
        return;
    menu->mode = PAL3_MENU_MODE_ITEMS;
    menu->justice_selected = 0u;
    menu->formation_first = PAL3_MENU_ITEM_BROWSE;
    pal3_menu_set_status(menu, "");
    pal3_log_text("MENU=ITEMS");
}

u32 pal3_menu_item_candidate_count(
    const struct pal3_game *game,
    const struct pal3_asset_bundle *assets
)
{
    u32 inventory_index;
    u32 count = 0u;
    if (!game || !assets)
        return 0u;
    for (inventory_index = 0u;
         inventory_index < game->inventory_count;
         ++inventory_index) {
        const pal3_inventory_entry_t *entry =
            &game->inventory[inventory_index];
        if (entry->count != 0u &&
            pal3_asset_find_game_item(assets, entry->item_id))
            ++count;
    }
    return count;
}

u32 pal3_menu_item_candidate_item_id(
    const struct pal3_game *game,
    const struct pal3_asset_bundle *assets,
    u32 ordinal
)
{
    u32 inventory_index;
    if (!game || !assets)
        return 0u;
    for (inventory_index = 0u;
         inventory_index < game->inventory_count;
         ++inventory_index) {
        const pal3_inventory_entry_t *entry =
            &game->inventory[inventory_index];
        if (entry->count == 0u ||
            !pal3_asset_find_game_item(assets, entry->item_id))
            continue;
        if (ordinal == 0u)
            return entry->item_id;
        --ordinal;
    }
    return 0u;
}

static pal3_menu_command_t pal3_menu_activate_item(
    pal3_menu_t *menu,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets
)
{
    u32 item_id = pal3_menu_item_candidate_item_id(
        game, assets, menu ? menu->justice_selected : 0u
    );
    const pal3_game_item_disk_t *item =
        pal3_asset_find_game_item(assets, item_id);
    if (!menu || !item)
        return PAL3_MENU_COMMAND_NONE;
    if (item_id == PAL3_SWORD_STONE_ID) {
        pal3_sword_menu_open(menu, game, assets);
        return PAL3_MENU_COMMAND_NONE;
    }
    if ((item_id == 6401u || item_id == 6427u) && item->special_type == 3u &&
        item->place_of_use == 2u)
        return PAL3_MENU_COMMAND_USE_ITEM;
    if (item->place_of_use != 2u && item->place_of_use != 3u) {
        pal3_menu_set_status(menu, "NOT USABLE HERE");
        return PAL3_MENU_COMMAND_NONE;
    }
    if (item->special_type != 0u &&
        item_id != 6405u && item_id != 6407u &&
        (item->special_type < 7u || item->special_type > 15u)) {
        pal3_menu_set_status(menu, "SPECIAL ITEM");
        return PAL3_MENU_COMMAND_NONE;
    }
    if (item->target_range == 1u &&
        menu->formation_first == PAL3_MENU_ITEM_BROWSE) {
        menu->formation_selected = pal3_menu_party_find(
            game, PAL3_MENU_PARTY_NONE, 1
        );
        if (menu->formation_selected == PAL3_MENU_PARTY_NONE) {
            pal3_menu_set_status(menu, "NO TARGET");
            return PAL3_MENU_COMMAND_NONE;
        }
        menu->formation_first = 0u;
        pal3_menu_set_status(menu, "SELECT TARGET");
        return PAL3_MENU_COMMAND_NONE;
    }
    {
        static const char *const messages[] = {
            "ITEM USED", "UNAVAILABLE", "NOT USABLE HERE", "NOT OWNED",
            "INVALID TARGET", "NO EFFECT", "SPECIAL ITEM"
        };
        pal3_outside_item_result_t result = pal3_game_item_use_outside(
            game, assets, item_id, menu->formation_selected
        );
        pal3_menu_set_status(menu, messages[(u32)result <= 6u ? result : 1u]);
        if(item_id==6407u && result==PAL3_OUTSIDE_ITEM_NO_EFFECT)
            pal3_menu_set_status(menu,"这里没有隐藏宝物");
        if (result == PAL3_OUTSIDE_ITEM_OK) {
            menu->formation_first = PAL3_MENU_ITEM_BROWSE;
            if(item_id==6407u)pal3_menu_close(menu);
        }
    }
    return PAL3_MENU_COMMAND_NONE;
}

u32 pal3_menu_equipment_candidate_count(
    const struct pal3_game *game,
    const struct pal3_asset_bundle *assets,
    u8 member_index,
    u8 equipment_slot
)
{
    u32 inventory_index;
    u32 count = 1u;
    if (!game || !assets ||
        member_index >= PAL3_PARTY_MEMBER_CAPACITY ||
        equipment_slot >= PAL3_EQUIPMENT_SLOT_CAPACITY)
        return 0u;
    for (inventory_index = 0u;
         inventory_index < game->inventory_count;
         ++inventory_index) {
        const pal3_inventory_entry_t *entry =
            &game->inventory[inventory_index];
        if (entry->count != 0u &&
            pal3_game_equipment_item_applicable(
                game,
                assets,
                member_index,
                equipment_slot,
                entry->item_id
            ))
            ++count;
    }
    return count;
}

u32 pal3_menu_equipment_candidate_item_id(
    const struct pal3_game *game,
    const struct pal3_asset_bundle *assets,
    u8 member_index,
    u8 equipment_slot,
    u32 ordinal
)
{
    u32 inventory_index;
    if (!game || !assets ||
        member_index >= PAL3_PARTY_MEMBER_CAPACITY ||
        equipment_slot >= PAL3_EQUIPMENT_SLOT_CAPACITY)
        return 0u;
    if (ordinal == 0u)
        return 0u;
    --ordinal;
    for (inventory_index = 0u;
         inventory_index < game->inventory_count;
         ++inventory_index) {
        const pal3_inventory_entry_t *entry =
            &game->inventory[inventory_index];
        if (entry->count == 0u ||
            !pal3_game_equipment_item_applicable(
                game,
                assets,
                member_index,
                equipment_slot,
                entry->item_id
            ))
            continue;
        if (ordinal == 0u)
            return entry->item_id;
        --ordinal;
    }
    return 0u;
}

static const pal3_combat_skill_disk_t *pal3_menu_selected_skill(
    const pal3_menu_t *menu,
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets
)
{
    const pal3_party_member_state_t *member;
    if (!menu || !game || !assets ||
        menu->party_selected >= PAL3_PARTY_MEMBER_CAPACITY)
        return 0;
    member = &game->party_members[menu->party_selected];
    if (menu->justice_selected >= member->skill_count ||
        menu->justice_selected >= PAL3_LEARNED_SKILL_CAPACITY)
        return 0;
    return pal3_asset_find_combat_skill(
        assets, member->skill_ids[menu->justice_selected]
    );
}

static void pal3_menu_outside_skill_status(
    pal3_menu_t *menu, pal3_outside_skill_result_t result
)
{
    static const char *const messages[] = {
        "SKILL USED",
        "UNAVAILABLE",
        "COMBAT ONLY",
        "NOT ENOUGH SP/MP",
        "INVALID TARGET",
        "NO EFFECT",
        "STATUS BATTLE ONLY"
    };
    u32 index = (u32)result;
    pal3_menu_set_status(
        menu,
        index < sizeof(messages) / sizeof(messages[0])
            ? messages[index] : "UNAVAILABLE"
    );
}

static void pal3_menu_activate_skill(
    pal3_menu_t *menu,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets
)
{
    const pal3_combat_skill_disk_t *skill =
        pal3_menu_selected_skill(menu, game, assets);
    pal3_outside_skill_result_t result;
    if (!skill) {
        pal3_menu_set_status(menu, "NO SKILLS");
        return;
    }
    if (!skill->usable_outside_combat) {
        pal3_menu_set_status(menu, "COMBAT ONLY");
        return;
    }
    if (skill->target_range == 1u &&
        menu->formation_first == PAL3_MENU_SKILL_BROWSE) {
        menu->formation_selected = pal3_menu_party_find(
            game, PAL3_MENU_PARTY_NONE, 1
        );
        if (menu->formation_selected == PAL3_MENU_PARTY_NONE) {
            pal3_menu_set_status(menu, "NO TARGET");
            return;
        }
        menu->formation_first = 0u;
        pal3_menu_set_status(menu, "SELECT TARGET");
        return;
    }
    result = pal3_game_skill_use_outside(
        game,
        assets,
        menu->party_selected,
        skill->skill_id,
        menu->formation_selected
    );
    pal3_menu_outside_skill_status(menu, result);
    if (result == PAL3_OUTSIDE_SKILL_OK)
        menu->formation_first = PAL3_MENU_SKILL_BROWSE;
}

static void pal3_menu_activate_equipment(
    pal3_menu_t *menu,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets
)
{
    static const char *const messages[] = {
        "EQUIPPED",
        "INVALID",
        "WRONG SLOT",
        "WRONG ACTOR",
        "NOT OWNED",
        "INVENTORY FULL"
    };
    pal3_equipment_result_t result;
    u32 item_id;
    if (!menu || !game || !assets ||
        menu->formation_selected >=
            PAL3_EQUIPMENT_SLOT_CAPACITY)
        return;
    item_id = pal3_menu_equipment_candidate_item_id(
        game,
        assets,
        menu->party_selected,
        menu->formation_selected,
        menu->justice_selected
    );
    result = pal3_game_equipment_set(
        game,
        assets,
        menu->party_selected,
        menu->formation_selected,
        item_id
    );
    pal3_menu_set_status(
        menu,
        (u32)result < sizeof(messages) / sizeof(messages[0])
            ? messages[result] : "INVALID"
    );
    if (result == PAL3_EQUIPMENT_OK)
        menu->formation_first = PAL3_MENU_EQUIPMENT_BROWSE;
}

static pal3_menu_command_t pal3_menu_activate_main(
    pal3_menu_t *menu, const pal3_game_t *game
)
{
    pal3_menu_command_t command =
        pal3_menu_selected_command(menu);
    if (menu->mode == PAL3_MENU_MODE_GAME_OVER &&
        command != PAL3_MENU_COMMAND_LOAD &&
        command != PAL3_MENU_COMMAND_EXIT)
        return PAL3_MENU_COMMAND_NONE;
    if (command == PAL3_MENU_COMMAND_STATUS) {
        pal3_menu_enter_status(menu, game);
        return PAL3_MENU_COMMAND_NONE;
    }
    if (command == PAL3_MENU_COMMAND_FORMATION) {
        pal3_menu_enter_formation(menu);
        return PAL3_MENU_COMMAND_NONE;
    }
    if (command == PAL3_MENU_COMMAND_JUSTICE_BOOK) {
        pal3_menu_enter_justice(menu, game);
        return PAL3_MENU_COMMAND_NONE;
    }
    if (command == PAL3_MENU_COMMAND_SKILLS) {
        pal3_menu_enter_skills(menu, game);
        return PAL3_MENU_COMMAND_NONE;
    }
    if (command == PAL3_MENU_COMMAND_EQUIPMENT) {
        pal3_menu_enter_equipment(menu, game);
        return PAL3_MENU_COMMAND_NONE;
    }
    if (command == PAL3_MENU_COMMAND_ITEMS) {
        pal3_menu_enter_items(menu);
        return PAL3_MENU_COMMAND_NONE;
    }
    return command;
}

static void pal3_menu_activate_formation(
    pal3_menu_t *menu, pal3_game_t *game
)
{
    int result;
    if (!menu || !game)
        return;
    if (menu->formation_first == PAL3_MENU_FORMATION_NONE) {
        menu->formation_first = menu->formation_selected;
        pal3_menu_set_status(menu, "SELECT DESTINATION");
        pal3_log_u32(
            PAL3_LOG_FORMATION "FIRST=", menu->formation_first
        );
        return;
    }
    result = pal3_game_formation_swap(
        game,
        menu->formation_first,
        menu->formation_selected
    );
    pal3_log_u32(
        PAL3_LOG_FORMATION "SECOND=", menu->formation_selected
    );
    pal3_log_u32(
        PAL3_LOG_FORMATION "SWAP_RESULT=",
        (u32)(result < 0 ? -result : result)
    );
    menu->formation_first = PAL3_MENU_FORMATION_NONE;
    pal3_menu_set_status(
        menu,
        result > 0 ? "FORMATION UPDATED" :
        result == 0 ? "NO ACTIVE ACTOR" :
        "FORMATION FAILED"
    );
}

static int pal3_menu_formation_touch_slot(
    const pal3_input_state_t *input, u8 *slot
)
{
    u8 index;
    if (!input || !slot)
        return 0;
    for (index = 0u;
         index < PAL3_FORMATION_POSITION_COUNT;
         ++index) {
        s32 x;
        s32 y;
        s32 width;
        s32 height;
        if (!pal3_menu_formation_rect(
                index, &x, &y, &width, &height
            ))
            continue;
        if ((s32)input->pointer_x >= x &&
            (s32)input->pointer_x < x + width &&
            (s32)input->pointer_y >= y &&
            (s32)input->pointer_y < y + height) {
            *slot = index;
            return 1;
        }
    }
    return 0;
}

void pal3_menu_init(pal3_menu_t *menu)
{
    if (!menu)
        return;
    bda_memset(menu, 0, sizeof(*menu));
}

void pal3_menu_open(
    pal3_menu_t *menu, const pal3_input_state_t *input
)
{
    if (!menu)
        return;
    menu->open = 1u;
    menu->mode = PAL3_MENU_MODE_MAIN;
    menu->formation_first = PAL3_MENU_FORMATION_NONE;
    menu->justice_selected = PAL3_MENU_JUSTICE_NONE;
    menu->touch_latched =
        input && input->pointer_down ? 1u : 0u;
}

void pal3_menu_open_cutscene(
    pal3_menu_t *menu, const pal3_input_state_t *input
)
{
    if (!menu)
        return;
    pal3_menu_open(menu, input);
    menu->mode = PAL3_MENU_MODE_CUTSCENE;
    menu->selected = 0u;
    pal3_menu_set_status(menu, "");
}

void pal3_menu_close(pal3_menu_t *menu)
{
    if (!menu)
        return;
    menu->open = 0u;
    menu->mode = PAL3_MENU_MODE_MAIN;
    menu->touch_latched = 0u;
    menu->formation_first = PAL3_MENU_FORMATION_NONE;
    menu->justice_selected = PAL3_MENU_JUSTICE_NONE;
}

void pal3_menu_set_status(
    pal3_menu_t *menu, const char *status
)
{
    u32 index = 0u;
    if (!menu)
        return;
    while (status && status[index] != '\0' &&
           index + 1u < PAL3_MENU_STATUS_CAPACITY) {
        menu->status[index] = status[index];
        ++index;
    }
    menu->status[index] = '\0';
    while (++index < PAL3_MENU_STATUS_CAPACITY)
        menu->status[index] = '\0';
}

pal3_menu_command_t __attribute__((optimize("Oz"))) pal3_menu_update(
    pal3_menu_t *menu,
    struct pal3_game *game,
    const struct pal3_asset_bundle *assets,
    const pal3_input_state_t *input
)
{
    if (!menu || !menu->open || !input)
        return PAL3_MENU_COMMAND_NONE;
    if (!input->pointer_down)
        menu->touch_latched = 0u;
    if (menu->mode == PAL3_MENU_MODE_CHEST) {
        pal3_chest_menu_update(menu, game, assets, input);
        return PAL3_MENU_COMMAND_NONE;
    }
    if (menu->mode == PAL3_MENU_MODE_SWORD) {
        pal3_sword_menu_update(menu, game, assets, input);
        return PAL3_MENU_COMMAND_NONE;
    }
    if (menu->mode == PAL3_MENU_MODE_CUTSCENE) {
        if (input->pointer_down && !menu->touch_latched) {
            menu->touch_latched = 1u;
            if (input->pointer_x >= PAL3_CUTSCENE_TOUCH_LEFT &&
                input->pointer_x < PAL3_CUTSCENE_TOUCH_RIGHT) {
                if (input->pointer_y >= PAL3_CUTSCENE_RESUME_TOP &&
                    input->pointer_y < PAL3_CUTSCENE_RESUME_TOP +
                        PAL3_CUTSCENE_TOUCH_HEIGHT) {
                    pal3_menu_close(menu);
                    return PAL3_MENU_COMMAND_NONE;
                }
                if (input->pointer_y >= PAL3_CUTSCENE_EXIT_TOP &&
                    input->pointer_y < PAL3_CUTSCENE_EXIT_TOP +
                        PAL3_CUTSCENE_TOUCH_HEIGHT)
                    return PAL3_MENU_COMMAND_EXIT;
            }
            return PAL3_MENU_COMMAND_NONE;
        }
        if (input->pressed &
            (PAL3_ACTION_CANCEL | PAL3_ACTION_MENU)) {
            pal3_menu_close(menu);
            return PAL3_MENU_COMMAND_NONE;
        }
        if (input->pressed & (
                PAL3_ACTION_UP | PAL3_ACTION_DOWN |
                PAL3_ACTION_LEFT | PAL3_ACTION_RIGHT
            ))
            menu->selected = menu->selected == 0u ? 1u : 0u;
        if (input->pressed & PAL3_ACTION_CONFIRM) {
            if (menu->selected != 0u)
                return PAL3_MENU_COMMAND_EXIT;
            pal3_menu_close(menu);
        }
        return PAL3_MENU_COMMAND_NONE;
    }
    if (menu->mode == PAL3_MENU_MODE_ITEMS) {
        u32 count = pal3_menu_item_candidate_count(game, assets);
        if (count != 0u && menu->justice_selected >= count)
            menu->justice_selected = (u16)(count - 1u);
        if (menu->formation_first != PAL3_MENU_ITEM_BROWSE) {
            int direction = 0;
            if (input->pointer_down && !menu->touch_latched) {
                menu->touch_latched = 1u;
                if (input->pointer_y >= 204u) {
                    menu->formation_first = PAL3_MENU_ITEM_BROWSE;
                    pal3_menu_set_status(menu, "");
                } else if (input->pointer_y >= PAL3_MENU_SKILL_TOP &&
                    input->pointer_y < PAL3_MENU_SKILL_TOP +
                        PAL3_PARTY_MEMBER_CAPACITY * PAL3_MENU_SKILL_TARGET_ROW_HEIGHT) {
                    u8 target = (u8)((input->pointer_y - PAL3_MENU_SKILL_TOP) /
                        PAL3_MENU_SKILL_TARGET_ROW_HEIGHT);
                    if (pal3_game_actor_in_team(game, game->party_members[target].actor_id)) {
                        menu->formation_selected = target;
                        return pal3_menu_activate_item(menu, game, assets);
                    }
                }
                return PAL3_MENU_COMMAND_NONE;
            }
            if (input->pressed & (PAL3_ACTION_CANCEL | PAL3_ACTION_MENU)) {
                menu->formation_first = PAL3_MENU_ITEM_BROWSE;
                pal3_menu_set_status(menu, "");
                return PAL3_MENU_COMMAND_NONE;
            }
            if (input->pressed & (PAL3_ACTION_UP | PAL3_ACTION_LEFT)) direction = -1;
            if (input->pressed & (PAL3_ACTION_DOWN | PAL3_ACTION_RIGHT)) direction = 1;
            if (direction)
                menu->formation_selected = pal3_menu_party_find(
                    game, menu->formation_selected, direction
                );
            if (input->pressed & PAL3_ACTION_CONFIRM)
                return pal3_menu_activate_item(menu, game, assets);
            return PAL3_MENU_COMMAND_NONE;
        }
        if (input->pointer_down && !menu->touch_latched) {
            menu->touch_latched = 1u;
            if (input->pointer_y >= 204u) {
                menu->mode = PAL3_MENU_MODE_MAIN;
                pal3_menu_set_status(menu, "");
                return PAL3_MENU_COMMAND_NONE;
            }
            if (input->pointer_y >= PAL3_MENU_ITEM_TOP &&
                input->pointer_y < PAL3_MENU_ITEM_TOP +
                    PAL3_MENU_ITEM_VISIBLE_COUNT *
                    PAL3_MENU_ITEM_ROW_HEIGHT) {
                u32 first = menu->justice_selected >=
                    PAL3_MENU_ITEM_VISIBLE_COUNT
                    ? menu->justice_selected -
                        (PAL3_MENU_ITEM_VISIBLE_COUNT - 1u)
                    : 0u;
                u32 selected = first +
                    (input->pointer_y - PAL3_MENU_ITEM_TOP) /
                    PAL3_MENU_ITEM_ROW_HEIGHT;
                if (selected < count) {
                    menu->justice_selected = (u16)selected;
                    return pal3_menu_activate_item(
                        menu, game, assets
                    );
                }
            }
            return PAL3_MENU_COMMAND_NONE;
        }
        if (input->pressed &
            (PAL3_ACTION_CANCEL | PAL3_ACTION_MENU)) {
            menu->mode = PAL3_MENU_MODE_MAIN;
            pal3_menu_set_status(menu, "");
            return PAL3_MENU_COMMAND_NONE;
        }
        if (count != 0u && (input->pressed & PAL3_ACTION_UP))
            menu->justice_selected = menu->justice_selected == 0u
                ? (u16)(count - 1u)
                : menu->justice_selected - 1u;
        else if (count != 0u &&
                 (input->pressed & PAL3_ACTION_DOWN))
            menu->justice_selected = (u16)(
                (menu->justice_selected + 1u) % count
            );
        if (input->pressed & PAL3_ACTION_CONFIRM)
            return pal3_menu_activate_item(menu, game, assets);
        return PAL3_MENU_COMMAND_NONE;
    }
    if (menu->mode == PAL3_MENU_MODE_EQUIPMENT) {
        u32 candidate_count =
            pal3_menu_equipment_candidate_count(
                game,
                assets,
                menu->party_selected,
                menu->formation_selected
            );
        int direction = 0;
        if (input->pointer_down && !menu->touch_latched) {
            menu->touch_latched = 1u;
            if (input->pointer_y >= 204u) {
                if (input->pointer_x >= 90u &&
                    input->pointer_x < 230u) {
                    if (menu->formation_first !=
                        PAL3_MENU_EQUIPMENT_BROWSE)
                        menu->formation_first =
                            PAL3_MENU_EQUIPMENT_BROWSE;
                    else
                        menu->mode = PAL3_MENU_MODE_MAIN;
                    pal3_menu_set_status(menu, "");
                    return PAL3_MENU_COMMAND_NONE;
                }
                direction = input->pointer_x < 90u ? -1 : 1;
            } else if (menu->formation_first ==
                       PAL3_MENU_EQUIPMENT_BROWSE) {
                if (input->pointer_y >= PAL3_MENU_EQUIPMENT_TOP &&
                    input->pointer_y < PAL3_MENU_EQUIPMENT_TOP +
                        PAL3_EQUIPMENT_SLOT_CAPACITY *
                        PAL3_MENU_EQUIPMENT_SLOT_ROW_HEIGHT) {
                    menu->formation_selected = (u8)(
                        (input->pointer_y -
                         PAL3_MENU_EQUIPMENT_TOP) /
                        PAL3_MENU_EQUIPMENT_SLOT_ROW_HEIGHT
                    );
                    menu->formation_first = 0u;
                    menu->justice_selected = 0u;
                    pal3_menu_set_status(menu, "SELECT ITEM");
                }
                return PAL3_MENU_COMMAND_NONE;
            } else if (
                input->pointer_y >= PAL3_MENU_EQUIPMENT_TOP &&
                input->pointer_y < PAL3_MENU_EQUIPMENT_TOP +
                    PAL3_MENU_EQUIPMENT_VISIBLE_COUNT *
                    PAL3_MENU_EQUIPMENT_ITEM_ROW_HEIGHT
            ) {
                u32 first = menu->justice_selected >=
                    PAL3_MENU_EQUIPMENT_VISIBLE_COUNT
                    ? menu->justice_selected -
                        (PAL3_MENU_EQUIPMENT_VISIBLE_COUNT - 1u)
                    : 0u;
                u32 selected = first +
                    (input->pointer_y -
                     PAL3_MENU_EQUIPMENT_TOP) /
                    PAL3_MENU_EQUIPMENT_ITEM_ROW_HEIGHT;
                if (selected < candidate_count) {
                    menu->justice_selected = (u16)selected;
                    pal3_menu_activate_equipment(
                        menu, game, assets
                    );
                }
                return PAL3_MENU_COMMAND_NONE;
            }
        }
        if (input->pressed &
            (PAL3_ACTION_CANCEL | PAL3_ACTION_MENU)) {
            if (menu->formation_first !=
                    PAL3_MENU_EQUIPMENT_BROWSE)
                menu->formation_first =
                    PAL3_MENU_EQUIPMENT_BROWSE;
            else
                menu->mode = PAL3_MENU_MODE_MAIN;
            pal3_menu_set_status(menu, "");
            return PAL3_MENU_COMMAND_NONE;
        }
        if (menu->formation_first !=
                PAL3_MENU_EQUIPMENT_BROWSE) {
            if (candidate_count != 0u &&
                (input->pressed & PAL3_ACTION_UP))
                menu->justice_selected =
                    menu->justice_selected == 0u
                    ? (u16)(candidate_count - 1u)
                    : menu->justice_selected - 1u;
            else if (candidate_count != 0u &&
                     (input->pressed & PAL3_ACTION_DOWN))
                menu->justice_selected = (u16)(
                    (menu->justice_selected + 1u) % candidate_count
                );
            if (input->pressed & PAL3_ACTION_CONFIRM)
                pal3_menu_activate_equipment(menu, game, assets);
            return PAL3_MENU_COMMAND_NONE;
        }
        if (input->pressed & PAL3_ACTION_LEFT)
            direction = -1;
        else if (input->pressed & PAL3_ACTION_RIGHT)
            direction = 1;
        if (direction != 0) {
            menu->party_selected = pal3_menu_party_find(
                game, menu->party_selected, direction
            );
            pal3_menu_set_status(menu, "");
        } else if (input->pressed & PAL3_ACTION_UP) {
            menu->formation_selected =
                menu->formation_selected == 0u
                ? PAL3_EQUIPMENT_SLOT_CAPACITY - 1u
                : menu->formation_selected - 1u;
        } else if (input->pressed & PAL3_ACTION_DOWN) {
            menu->formation_selected = (u8)(
                (menu->formation_selected + 1u) %
                PAL3_EQUIPMENT_SLOT_CAPACITY
            );
        }
        if (input->pressed & PAL3_ACTION_CONFIRM) {
            menu->formation_first = 0u;
            menu->justice_selected = 0u;
            pal3_menu_set_status(menu, "SELECT ITEM");
        }
        return PAL3_MENU_COMMAND_NONE;
    }
    if (menu->mode == PAL3_MENU_MODE_SKILLS) {
        const pal3_party_member_state_t *member =
            menu->party_selected < PAL3_PARTY_MEMBER_CAPACITY
            ? &game->party_members[menu->party_selected] : 0;
        u32 skill_count = member ? member->skill_count : 0u;
        int direction = 0;
        if (skill_count > PAL3_LEARNED_SKILL_CAPACITY)
            skill_count = PAL3_LEARNED_SKILL_CAPACITY;
        if (input->pointer_down && !menu->touch_latched) {
            menu->touch_latched = 1u;
            if (input->pointer_y >= 204u) {
                if (input->pointer_x >= 90u &&
                    input->pointer_x < 230u) {
                    if (menu->formation_first !=
                        PAL3_MENU_SKILL_BROWSE)
                        menu->formation_first =
                            PAL3_MENU_SKILL_BROWSE;
                    else
                        menu->mode = PAL3_MENU_MODE_MAIN;
                } else {
                    direction = input->pointer_x < 90u ? -1 : 1;
                }
            } else if (menu->formation_first !=
                       PAL3_MENU_SKILL_BROWSE) {
                if (input->pointer_y >= PAL3_MENU_SKILL_TOP &&
                    input->pointer_y < PAL3_MENU_SKILL_TOP +
                        PAL3_PARTY_MEMBER_CAPACITY *
                        PAL3_MENU_SKILL_TARGET_ROW_HEIGHT) {
                    u8 target = (u8)(
                        (input->pointer_y - PAL3_MENU_SKILL_TOP) /
                        PAL3_MENU_SKILL_TARGET_ROW_HEIGHT
                    );
                    if (pal3_game_actor_in_team(
                            game,
                            game->party_members[target].actor_id
                        )) {
                        menu->formation_selected = target;
                        pal3_menu_activate_skill(menu, game, assets);
                    }
                }
                return PAL3_MENU_COMMAND_NONE;
            } else if (member &&
                       input->pointer_y >= PAL3_MENU_SKILL_TOP &&
                       input->pointer_y < PAL3_MENU_SKILL_TOP +
                           PAL3_MENU_SKILL_VISIBLE_COUNT *
                           PAL3_MENU_SKILL_ROW_HEIGHT) {
                u8 first = menu->justice_selected >=
                    PAL3_MENU_SKILL_VISIBLE_COUNT
                    ? menu->justice_selected -
                        (PAL3_MENU_SKILL_VISIBLE_COUNT - 1u)
                    : 0u;
                u8 selected = (u8)(
                    first +
                    (input->pointer_y - PAL3_MENU_SKILL_TOP) /
                    PAL3_MENU_SKILL_ROW_HEIGHT
                );
                if (selected < skill_count) {
                    menu->justice_selected = selected;
                    pal3_menu_activate_skill(menu, game, assets);
                }
                return PAL3_MENU_COMMAND_NONE;
            }
        }
        if (input->pressed &
            (PAL3_ACTION_CANCEL | PAL3_ACTION_MENU)) {
            if (menu->formation_first != PAL3_MENU_SKILL_BROWSE)
                menu->formation_first = PAL3_MENU_SKILL_BROWSE;
            else
                menu->mode = PAL3_MENU_MODE_MAIN;
            pal3_menu_set_status(menu, "");
            return PAL3_MENU_COMMAND_NONE;
        }
        if (menu->formation_first != PAL3_MENU_SKILL_BROWSE) {
            if (input->pressed &
                (PAL3_ACTION_UP | PAL3_ACTION_LEFT))
                direction = -1;
            else if (input->pressed &
                     (PAL3_ACTION_DOWN | PAL3_ACTION_RIGHT))
                direction = 1;
            if (direction != 0)
                menu->formation_selected = pal3_menu_party_find(
                    game, menu->formation_selected, direction
                );
            if (input->pressed & PAL3_ACTION_CONFIRM)
                pal3_menu_activate_skill(menu, game, assets);
            return PAL3_MENU_COMMAND_NONE;
        }
        if (input->pressed & PAL3_ACTION_LEFT)
            direction = -1;
        else if (input->pressed & PAL3_ACTION_RIGHT)
            direction = 1;
        if (direction != 0) {
            menu->party_selected = pal3_menu_skill_caster_find(
                game, menu->party_selected, direction
            );
            menu->justice_selected = 0u;
            pal3_menu_set_status(menu, "");
        } else if (skill_count != 0u &&
                   (input->pressed & PAL3_ACTION_UP)) {
            menu->justice_selected = menu->justice_selected == 0u
                ? (u8)(skill_count - 1u)
                : menu->justice_selected - 1u;
        } else if (skill_count != 0u &&
                   (input->pressed & PAL3_ACTION_DOWN)) {
            menu->justice_selected = (u16)(
                (menu->justice_selected + 1u) % skill_count
            );
        }
        if (input->pressed & PAL3_ACTION_CONFIRM)
            pal3_menu_activate_skill(menu, game, assets);
        return PAL3_MENU_COMMAND_NONE;
    }
    if (menu->mode == PAL3_MENU_MODE_STATUS ||
        menu->mode == PAL3_MENU_MODE_JUSTICE_BOOK) {
        int direction = 0;
        if (input->pointer_down && !menu->touch_latched) {
            menu->touch_latched = 1u;
            if (input->pointer_y >= 195u) {
                if (input->pointer_x < 100u)
                    direction = -1;
                else if (input->pointer_x >= 220u)
                    direction = 1;
                else
                    menu->mode = PAL3_MENU_MODE_MAIN;
            }
        }
        if (input->pressed &
            (PAL3_ACTION_CANCEL | PAL3_ACTION_MENU))
            menu->mode = PAL3_MENU_MODE_MAIN;
        else if (input->pressed &
                 (PAL3_ACTION_UP | PAL3_ACTION_LEFT))
            direction = -1;
        else if (input->pressed &
                 (PAL3_ACTION_DOWN | PAL3_ACTION_RIGHT |
                  PAL3_ACTION_CONFIRM))
            direction = 1;
        if (direction != 0 &&
            menu->mode == PAL3_MENU_MODE_JUSTICE_BOOK) {
            menu->justice_selected = pal3_menu_justice_find(
                game, menu->justice_selected, direction
            );
        } else if (direction != 0)
            menu->party_selected = pal3_menu_party_find(
                game, menu->party_selected, direction
            );
        return PAL3_MENU_COMMAND_NONE;
    }
    if (menu->mode == PAL3_MENU_MODE_FORMATION) {
        if (input->pointer_down && !menu->touch_latched) {
            u8 slot;
            menu->touch_latched = 1u;
            if (pal3_menu_formation_touch_slot(input, &slot)) {
                menu->formation_selected = slot;
                pal3_menu_activate_formation(menu, game);
            }
        }
        if (input->pressed &
            (PAL3_ACTION_CANCEL | PAL3_ACTION_MENU)) {
            if (menu->formation_first !=
                    PAL3_MENU_FORMATION_NONE) {
                menu->formation_first =
                    PAL3_MENU_FORMATION_NONE;
                pal3_menu_set_status(
                    menu, "SELECT POSITION"
                );
            } else {
                menu->mode = PAL3_MENU_MODE_MAIN;
                pal3_menu_set_status(menu, "");
                pal3_log_text("FORMATION=BACK");
            }
            return PAL3_MENU_COMMAND_NONE;
        }
        if (input->pressed &
            (PAL3_ACTION_UP | PAL3_ACTION_LEFT)) {
            menu->formation_selected =
                menu->formation_selected == 0u
                ? PAL3_FORMATION_POSITION_COUNT - 1u
                : menu->formation_selected - 1u;
        } else if (input->pressed &
                   (PAL3_ACTION_DOWN | PAL3_ACTION_RIGHT)) {
            menu->formation_selected = (u8)(
                (menu->formation_selected + 1u) %
                PAL3_FORMATION_POSITION_COUNT
            );
        }
        if (input->pressed & PAL3_ACTION_CONFIRM)
            pal3_menu_activate_formation(menu, game);
        return PAL3_MENU_COMMAND_NONE;
    }
    if (input->pointer_down && !menu->touch_latched) {
        menu->touch_latched = 1u;
        if (input->pointer_y < PAL3_MENU_TOUCH_TOP &&
            input->pointer_x >= 190u)
            return PAL3_MENU_COMMAND_ROTATE;
        if (input->pointer_x >= PAL3_MENU_TOUCH_LEFT &&
            input->pointer_x < PAL3_MENU_TOUCH_RIGHT &&
            input->pointer_y >= PAL3_MENU_TOUCH_TOP &&
            input->pointer_y < PAL3_MENU_TOUCH_TOP +
                PAL3_MENU_ITEM_COUNT *
                PAL3_MENU_TOUCH_ROW_HEIGHT) {
            menu->selected = (u8)(
                (input->pointer_y - PAL3_MENU_TOUCH_TOP) /
                PAL3_MENU_TOUCH_ROW_HEIGHT
            );
            return pal3_menu_activate_main(menu, game);
        }
    }
    if (input->pressed & (PAL3_ACTION_LEFT | PAL3_ACTION_RIGHT))
        return PAL3_MENU_COMMAND_ROTATE;
    if (input->pressed &
        (PAL3_ACTION_CANCEL | PAL3_ACTION_MENU)) {
        if (menu->mode == PAL3_MENU_MODE_GAME_OVER)
            return PAL3_MENU_COMMAND_EXIT;
        pal3_menu_close(menu);
        return PAL3_MENU_COMMAND_NONE;
    }
    if (menu->mode == PAL3_MENU_MODE_GAME_OVER &&
        (input->pressed & (PAL3_ACTION_UP | PAL3_ACTION_DOWN))) {
        menu->selected = menu->selected == 4u ? 6u : 4u;
    } else if (input->pressed & PAL3_ACTION_UP) {
        menu->selected = menu->selected == 0u
            ? PAL3_MENU_ITEM_COUNT - 1u
            : menu->selected - 1u;
    } else if (input->pressed & PAL3_ACTION_DOWN) {
        menu->selected = (u8)(
            (menu->selected + 1u) % PAL3_MENU_ITEM_COUNT
        );
    }
    if (input->pressed & PAL3_ACTION_CONFIRM)
        return pal3_menu_activate_main(menu, game);
    return PAL3_MENU_COMMAND_NONE;
}
