#include "bda_sdk.h"
#include "pal3_diagnostics.h"
#include "pal3_nav.h"
#include "pal3_platform.h"
#include "pal3_sce_vm.h"

#define PAL3_SCE_TICK_BUDGET 32u
#define PAL3_DIALOG_LINE_COUNT 4u
#define PAL3_DIALOG_TEXT_WIDTH 294u
#define PAL3_DIALOG_FACE_TEXT_WIDTH 234u
#define PAL3_DIALOG_TIMED_TICKS 120u
#define PAL3_REST_PHASE_NONE 0u
#define PAL3_REST_PHASE_PROMPT 1u
#define PAL3_REST_PHASE_SELECT 2u
#define PAL3_REST_PHASE_ENOUGH_CALLBACK 3u
#define PAL3_REST_PHASE_NOT_ENOUGH_CALLBACK 4u
#define PAL3_REST_PHASE_FADE_OUT 5u
#define PAL3_REST_PHASE_FADE_IN 6u
#define PAL3_REST_PHASE_END_CALLBACK 7u
#define PAL3_ENCAMP_PHASE_SPINNING 1u
#define PAL3_ENCAMP_PHASE_RESULT 2u
#define PAL3_ENCAMP_POINTER_STEPS 16u

static const char *const pal3_world_map_region_names[
    PAL3_WORLD_MAP_REGION_COUNT
] = {
    "安宁村", "安溪", "宾化", "壁山", "冰风谷", "草海",
    "船长江", "船海", "大渡口", "德阳", "酆都", "古城镇",
    "古藤林", "鬼界外围", "海底城", "黄泉路", "剑冢",
    "九顶山", "九龙坡", "雷州", "蛮州", "神魔之井",
    "蓬莱", "蓬莱迷宫", "霹雳堂", "熔岩地狱",
    "神界天门", "神树", "蜀山", "蜀山故道", "锁妖塔",
    "唐家堡", "仙人洞", "新仙界", "星森", "雪岭镇",
    "渝州", "镇江"
};

const char *pal3_sce_vm_world_map_region_name(u32 region)
{
    if (region >= PAL3_WORLD_MAP_REGION_COUNT)
        return "";
    return pal3_world_map_region_names[region];
}

static u32 pal3_world_map_nth_region(
    const pal3_game_t *game, u32 ordinal
)
{
    u32 region;
    for (region = 0u;
         region < PAL3_WORLD_MAP_REGION_COUNT;
         ++region) {
        if (pal3_game_world_map_region_get(game, region) == 2u) {
            if (ordinal == 0u)
                return region;
            --ordinal;
        }
    }
    return PAL3_WORLD_MAP_REGION_COUNT;
}

static u32 pal3_world_map_region_ordinal(
    const pal3_game_t *game, u32 selected_region
)
{
    u32 region;
    u32 ordinal = 0u;
    for (region = 0u;
         region < PAL3_WORLD_MAP_REGION_COUNT;
         ++region) {
        if (pal3_game_world_map_region_get(game, region) != 2u)
            continue;
        if (region == selected_region)
            return ordinal;
        ++ordinal;
    }
    return 0u;
}

u32 pal3_sce_vm_world_map_first(
    const pal3_sce_vm_t *vm, const pal3_game_t *game
)
{
    u32 count = pal3_game_world_map_selectable_count(game);
    u32 selected;
    if (!vm || count <= PAL3_SCE_WORLD_MAP_VISIBLE)
        return 0u;
    selected = pal3_world_map_region_ordinal(
        game, vm->world_map_selection
    );
    if (selected < PAL3_SCE_WORLD_MAP_VISIBLE)
        return 0u;
    if (selected + 1u >= count)
        return count - PAL3_SCE_WORLD_MAP_VISIBLE;
    return selected - PAL3_SCE_WORLD_MAP_VISIBLE + 1u;
}

u32 pal3_sce_vm_shop_item_count(
    const pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game
)
{
    u32 index;
    u32 count = 0u;
    if (!vm || !vm->shop || !vm->shop_script ||
        !assets || !game)
        return 0u;
    if (vm->shop_mode == PAL3_SCE_SHOP_BUY)
        return vm->shop->item_count;
    if (vm->shop_mode == PAL3_SCE_SHOP_TALK)
        return 0u;
    for (index = 0u; index < game->inventory_count; ++index) {
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(
                assets, game->inventory[index].item_id
            );
        if (game->inventory[index].count != 0u &&
            item && item->price > 0)
            ++count;
    }
    return count;
}

u32 pal3_sce_vm_shop_item_id(
    const pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u32 index
)
{
    u32 inventory_index;
    if (!vm || !vm->shop || !vm->shop_script ||
        !assets || !game)
        return 0u;
    if (vm->shop_mode == PAL3_SCE_SHOP_BUY) {
        if (index >= vm->shop->item_count)
            return 0u;
        return vm->shop_script->shop_items[
            vm->shop->first_item + index
        ].item_id;
    }
    for (inventory_index = 0u;
         inventory_index < game->inventory_count;
         ++inventory_index) {
        const pal3_inventory_entry_t *entry =
            &game->inventory[inventory_index];
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(
                assets, entry->item_id
            );
        if (entry->count == 0u || !item || item->price <= 0)
            continue;
        if (index == 0u)
            return entry->item_id;
        --index;
    }
    return 0u;
}

u32 pal3_sce_vm_shop_first(
    const pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game
)
{
    u32 count = pal3_sce_vm_shop_item_count(
        vm, assets, game
    );
    if (!vm || count <= PAL3_SCE_SHOP_VISIBLE ||
        vm->shop_selection < PAL3_SCE_SHOP_VISIBLE)
        return 0u;
    if ((u32)vm->shop_selection + 1u >= count)
        return count - PAL3_SCE_SHOP_VISIBLE;
    return (u32)vm->shop_selection -
        PAL3_SCE_SHOP_VISIBLE + 1u;
}

u32 pal3_sce_vm_smelt_recipe_count(
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game
)
{
    u32 index;
    u32 count = 0u;
    if (!assets || !game)
        return 0u;
    for (index = 0u; index < game->inventory_count; ++index) {
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(
                assets, game->inventory[index].item_id
            );
        if (game->inventory[index].count != 0u && item &&
            item->item_type == 12u && item->ore_id != 0u &&
            item->product_id != 0u)
            ++count;
    }
    return count;
}

const pal3_game_item_disk_t *pal3_sce_vm_smelt_recipe(
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u32 index
)
{
    u32 inventory_index;
    if (!assets || !game)
        return 0;
    for (inventory_index = 0u;
         inventory_index < game->inventory_count;
         ++inventory_index) {
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(
                assets, game->inventory[inventory_index].item_id
            );
        if (game->inventory[inventory_index].count == 0u || !item ||
            item->item_type != 12u || item->ore_id == 0u ||
            item->product_id == 0u)
            continue;
        if (index == 0u)
            return item;
        --index;
    }
    return 0;
}

u32 pal3_sce_vm_cloth_item_count(const pal3_game_t *game)
{
    u32 item_id;
    u32 count = 0u;
    if (!game)
        return 0u;
    for (item_id = 6308u; item_id <= 6310u; ++item_id) {
        if (pal3_game_inventory_count(game, item_id) != 0u)
            ++count;
    }
    return count;
}

u32 pal3_sce_vm_cloth_item_id(
    const pal3_game_t *game, u32 index
)
{
    u32 item_id;
    if (!game)
        return 0u;
    for (item_id = 6308u; item_id <= 6310u; ++item_id) {
        if (pal3_game_inventory_count(game, item_id) == 0u)
            continue;
        if (index == 0u)
            return item_id;
        --index;
    }
    return 0u;
}

static s32 pal3_script_s32(u32 value)
{
    return (s32)value;
}

static s32 pal3_script_q16(u32 value)
{
    u32 exponent = (value >> 23) & 0xffu;
    u32 magnitude;
    s32 shift;
    if (exponent == 0u)
        return 0;
    if (exponent == 0xffu)
        return (value & 0x80000000u) != 0u
            ? (-2147483647 - 1) : 2147483647;
    magnitude = (value & 0x007fffffu) | 0x00800000u;
    shift = (s32)exponent - 134;
    if (shift >= 8)
        return (value & 0x80000000u) != 0u
            ? (-2147483647 - 1) : 2147483647;
    if (shift >= 0)
        magnitude <<= (u32)shift;
    else if (shift <= -24)
        magnitude = 0u;
    else
        magnitude >>= (u32)-shift;
    if ((value & 0x80000000u) != 0u) {
        if (magnitude >= 0x80000000u)
            return -2147483647 - 1;
        return -(s32)magnitude;
    }
    if (magnitude > 0x7fffffffu)
        return 2147483647;
    return (s32)magnitude;
}

static u32 pal3_script_ticks(u32 value)
{
    s32 q16 = pal3_script_q16(value);
    u32 magnitude;
    if (q16 <= 0)
        return 0u;
    magnitude = (u32)q16;
    return (magnitude >> 16) * 30u +
        (((magnitude & 0xffffu) * 30u + 32768u) >> 16);
}

static const char *pal3_script_string(
    const pal3_script_asset_t *script, u32 offset
)
{
    if (!script || offset >= script->constants_size)
        return "";
#ifdef H1PAL3_NATIVE
    {
        static const char original[] = "韩用：\\n知道吗？\\i使用鼠标滚轮可以旋转镜头\\r，这样就不怕人物被挡住了。";
        const char *text = (const char *)(script->constants + offset);
        u32 index=0u;
        while (original[index] && text[index]==original[index])++index;
        if (!original[index] && !text[index])
            return "韩用：\\n知道吗？\\i使用方向键可以旋转镜头\\r，这样就不怕人物被挡住了。";
    }
#endif
    return (const char *)(script->constants + offset);
}

static int pal3_caption_asset_name(
    char *destination, const char *source
)
{
    u32 index = 0u;
    if (!destination || !source)
        return -1;
    destination[index++] = 'C';
    destination[index++] = 'A';
    destination[index++] = 'P';
    while (*source != '\0') {
        char value = *source++;
        if (index + 1u >= PAL3_PORTRAIT_NAME_CAPACITY ||
            !((value >= '0' && value <= '9') ||
              (value >= 'A' && value <= 'Z') ||
              (value >= 'a' && value <= 'z')))
            return -1;
        destination[index++] = value;
    }
    if (index == 3u)
        return -1;
    destination[index] = '\0';
    return 0;
}

static u32 pal3_read_u32_le(const u8 *data)
{
    return (u32)data[0] |
        ((u32)data[1] << 8) |
        ((u32)data[2] << 16) |
        ((u32)data[3] << 24);
}

static const char *pal3_dialog_next_page(
    const pal3_sce_vm_t *vm,
    const pal3_font_asset_t *font,
    const char *text
)
{
    const char *cursor = text;
    u32 line = 0u;
    u32 width = 0u;
    u32 text_width =
        vm && vm->dialog_face
            ? PAL3_DIALOG_FACE_TEXT_WIDTH
            : PAL3_DIALOG_TEXT_WIDTH;
    u32 glyph_width =
        font && font->info ? font->info->glyph_width : 14u;
    while (cursor && *cursor) {
        const char *character = cursor;
        u32 advance;
        if (cursor[0] == '\\' &&
            (cursor[1] == 'i' || cursor[1] == 'r')) {
            cursor += 2;
            continue;
        }
        if (cursor[0] == '\\' && cursor[1] == 'n') {
            cursor += 2;
            width = 0u;
            ++line;
            if (line >= PAL3_DIALOG_LINE_COUNT && *cursor)
                return cursor;
            continue;
        }
        if (*cursor == '\r' || *cursor == '\n') {
            if (*cursor == '\r' && cursor[1] == '\n')
                ++cursor;
            ++cursor;
            width = 0u;
            ++line;
            if (line >= PAL3_DIALOG_LINE_COUNT && *cursor)
                return cursor;
            continue;
        }
        if ((u8)cursor[0] < 0x80u) {
            advance = 6u;
            ++cursor;
        } else if (((u8)cursor[0] & 0xe0u) == 0xc0u) {
            advance = glyph_width;
            cursor += 2;
        } else if (((u8)cursor[0] & 0xf0u) == 0xe0u) {
            advance = glyph_width;
            cursor += 3;
        } else if (((u8)cursor[0] & 0xf8u) == 0xf0u) {
            advance = glyph_width;
            cursor += 4;
        } else {
            advance = glyph_width;
            ++cursor;
        }
        if (width + advance > text_width) {
            width = 0u;
            ++line;
            if (line >= PAL3_DIALOG_LINE_COUNT)
                return character;
        }
        width += advance;
    }
    return 0;
}

static void pal3_dialog_prepare_page(
    pal3_sce_vm_t *vm,
    const pal3_font_asset_t *font,
    const char *text
)
{
    if (!vm)
        return;
    vm->dialog_page = text;
    vm->dialog_page_more =
        pal3_dialog_next_page(vm, font, text) ? 1u : 0u;
}

static void pal3_dialog_clear(pal3_sce_vm_t *vm)
{
    if (!vm)
        return;
    vm->dialog_text = 0;
    vm->dialog_page = 0;
    vm->dialog_face = 0;
    vm->dialog_script = 0;
    vm->dialog_kind = 0u;
    vm->dialog_page_index = 0u;
    vm->dialog_page_more = 0u;
    vm->dialog_face_pending = 0u;
    vm->dialog_timeout_ticks = 0u;
}

static void pal3_rest_clear(pal3_sce_vm_t *vm)
{
    if (!vm)
        return;
    vm->rest_script = 0;
    vm->rest = 0;
    vm->rest_enough_procedure_id = 0u;
    vm->rest_not_enough_procedure_id = 0u;
    vm->rest_end_procedure_id = 0u;
    vm->rest_base_depth = 0u;
    vm->rest_phase = PAL3_REST_PHASE_NONE;
    vm->rest_accept_text[0] = '\0';
    vm->dialog_option_offset = 0u;
    vm->dialog_option_count = 0u;
    vm->dialog_selection_index = 0u;
    vm->dialog_selection_result = 0u;
}

static void pal3_rest_format_accept(
    pal3_sce_vm_t *vm, u32 price
)
{
    static const u8 prefix[] = {
        0xe4u, 0xbdu, 0x8fu, 0xe5u, 0xaeu, 0xbfu, 0x20u
    };
    static const u8 suffix[] = {
        0x20u, 0xe6u, 0x96u, 0x87u
    };
    char digits[10];
    u32 digit_count = 0u;
    u32 offset = 0u;
    u32 index;
    if (!vm)
        return;
    for (index = 0u; index < sizeof(prefix); ++index)
        vm->rest_accept_text[offset++] = (char)prefix[index];
    do {
        digits[digit_count++] = (char)('0' + price % 10u);
        price /= 10u;
    } while (price != 0u && digit_count < sizeof(digits));
    while (digit_count != 0u)
        vm->rest_accept_text[offset++] = digits[--digit_count];
    for (index = 0u; index < sizeof(suffix); ++index)
        vm->rest_accept_text[offset++] = (char)suffix[index];
    vm->rest_accept_text[offset] = '\0';
}

static const pal3_script_procedure_disk_t *pal3_find_procedure(
    const pal3_script_asset_t *script, u32 procedure_id
)
{
    u32 index;
    if (!script)
        return 0;
    for (index = 0u; index < script->procedure_count; ++index) {
        if (script->procedures[index].procedure_id == procedure_id)
            return &script->procedures[index];
    }
    return 0;
}

static int pal3_vm_push_frame(
    pal3_sce_vm_t *vm,
    const pal3_script_asset_t *script,
    const pal3_script_procedure_disk_t *procedure
);

static int pal3_course_scene_is(
    const pal3_asset_bundle_t *assets,
    char second_digit,
    char third_digit,
    char subscene
)
{
    char first;
    if (!assets)
        return 0;
    first = assets->current_scene[0];
    if (first >= 'a' && first <= 'z')
        first = (char)(first - ('a' - 'A'));
    return first == 'M' &&
        assets->current_scene[1] == second_digit &&
        assets->current_scene[2] == third_digit &&
        assets->current_scene[3] == '\0' &&
        assets->current_subscene[0] == subscene &&
        assets->current_subscene[1] == '\0';
}

static int pal3_sailing_continue(
    pal3_sce_vm_t *vm,
    pal3_asset_bundle_t *assets,
    pal3_game_t *game
)
{
    const pal3_script_procedure_disk_t *procedure;
    u32 procedure_id = 0u;
    int final_segment = 0;
    if (!vm || !assets || !game ||
        !vm->sailing_active || !game->sailing_active ||
        !game->sailing_reached_exit)
        return -1;
    if (pal3_course_scene_is(assets, '0', '4', '1')) {
        procedure_id = 101u;
    } else if (pal3_course_scene_is(
                   assets, '0', '4', '2'
               )) {
        procedure_id = vm->sailing_callback_procedure_id;
        final_segment = 1;
    } else if (pal3_course_scene_is(
                   assets, '0', '5', '1'
               )) {
        procedure_id = 101u;
    } else if (pal3_course_scene_is(
                   assets, '0', '5', '2'
               )) {
        procedure_id = 102u;
    } else if (pal3_course_scene_is(
                   assets, '0', '5', '3'
               )) {
        procedure_id = vm->sailing_callback_procedure_id;
        final_segment = 1;
    } else if (pal3_course_scene_is(
                   assets, '2', '2', '6'
               )) {
        procedure_id = vm->sailing_callback_procedure_id;
        final_segment = 1;
    } else {
        return -2;
    }
    procedure = pal3_find_procedure(vm->script, procedure_id);
    if (!procedure ||
        pal3_vm_push_frame(vm, vm->script, procedure) != 0)
        return -3;
    game->sailing_reached_exit = 0u;
    if (final_segment) {
        vm->sailing_active = 0u;
        vm->sailing_transitioning = 0u;
        game->sailing_active = 0u;
        pal3_log_text(PAL3_LOG_SCE "SAILING=FINISH");
    } else {
        vm->sailing_transitioning = 1u;
        pal3_log_text(PAL3_LOG_SCE "SAILING=NEXT_SUBSCENE");
    }
    vm->state = PAL3_SCE_VM_RUNNING;
    pal3_log_u32(PAL3_LOG_SCE "SAILING_PROC=", procedure_id);
    return 0;
}

static void pal3_vm_error(
    pal3_sce_vm_t *vm,
    const pal3_script_procedure_disk_t *procedure,
    const pal3_script_instruction_disk_t *instruction
)
{
    if (!vm)
        return;
    vm->state = PAL3_SCE_VM_ERROR;
    if (procedure)
        vm->last_procedure_id = procedure->procedure_id;
    if (instruction) {
        vm->last_source_pc = instruction->source_pc;
        vm->last_opcode = instruction->opcode;
    }
    pal3_log_text(PAL3_LOG_SCE "VM=ERROR");
    pal3_log_u32(PAL3_LOG_SCE_ERROR "PROC=", vm->last_procedure_id);
    pal3_log_u32(PAL3_LOG_SCE_ERROR "PC=", vm->last_source_pc);
    pal3_log_u32(PAL3_LOG_SCE_ERROR "OPCODE=", vm->last_opcode);
    pal3_log_flush();
}

static void pal3_vm_movie_name_set(
    pal3_sce_vm_t *vm, const char *name
)
{
    u32 index = 0u;
    if (!vm)
        return;
    while (name && name[index] != '\0' &&
           index + 1u < sizeof(vm->caption_name)) {
        char value = name[index];
        vm->caption_name[index] =
            value >= 32 && value <= 126 ? value : '?';
        ++index;
    }
    if (index == 0u)
        vm->caption_name[index++] = '?';
    vm->caption_name[index] = '\0';
}

static void pal3_vm_movie_degrade_set(
    pal3_sce_vm_t *vm,
    pal3_sce_movie_degrade_reason_t reason,
    int result
)
{
    u32 code;
    const char *label;
    if (!vm)
        return;
    vm->movie_degrade_reason = (u8)reason;
    switch (reason) {
    case PAL3_SCE_MOVIE_DEGRADE_VIDEO_OPEN:
        label = PAL3_LOG_SCE PAL3_LOG_MOVIE
            "DEGRADED=VIDEO_OPEN";
        break;
    case PAL3_SCE_MOVIE_DEGRADE_AUDIO_OPEN:
        label = PAL3_LOG_SCE PAL3_LOG_MOVIE
            "DEGRADED=AUDIO_OPEN";
        break;
    default:
        label = PAL3_LOG_SCE PAL3_LOG_MOVIE
            "DEGRADED=VIDEO_DECODE";
        break;
    }
    code = result < 0
        ? (u32)(-(result + 1)) + 1u : (u32)result;
    pal3_log_text(label);
    pal3_log_text(vm->caption_name);
    pal3_log_u32(PAL3_LOG_SCE PAL3_LOG_MOVIE "ERROR_CODE=", code);
    pal3_log_u32(
        PAL3_LOG_SCE PAL3_LOG_MOVIE "PROC=",
        vm->last_procedure_id
    );
    pal3_log_u32(
        PAL3_LOG_SCE PAL3_LOG_MOVIE "PC=", vm->last_source_pc
    );
    pal3_log_flush();
}

static int pal3_vm_movie_begin(
    pal3_sce_vm_t *vm, pal3_audio_t *audio, const char *name
)
{
    int movie_result;
    int audio_result;
    if (!vm)
        return -1;
    pal3_vm_movie_name_set(vm, name);
    pal3_movie_close(&vm->movie);
    movie_result = pal3_movie_open(&vm->movie, name);
    vm->movie_touch_latched = 1u;
    vm->state = PAL3_SCE_VM_WAIT_MOVIE;
    if (movie_result != 0) {
        pal3_movie_close(&vm->movie);
        pal3_vm_movie_degrade_set(
            vm,
            PAL3_SCE_MOVIE_DEGRADE_VIDEO_OPEN,
            movie_result
        );
        return 1;
    }
    audio_result = audio
        ? pal3_audio_play_movie(audio, name) : -1;
    if (audio_result != 0) {
        pal3_vm_movie_degrade_set(
            vm,
            PAL3_SCE_MOVIE_DEGRADE_AUDIO_OPEN,
            audio_result
        );
    } else {
        vm->movie_degrade_reason =
            PAL3_SCE_MOVIE_DEGRADE_NONE;
    }
    pal3_log_text(PAL3_LOG_SCE "MOVIE=PLAY");
    pal3_log_text(vm->caption_name);
    return 1;
}

static int pal3_vm_movie_wait_update(
    pal3_sce_vm_t *vm,
    pal3_audio_t *audio,
    const pal3_input_state_t *input
)
{
    int skip = 0;
    int movie_result;
    if (!vm)
        return 1;
    if (input) {
        if (!input->pointer_down)
            vm->movie_touch_latched = 0u;
        if (input->pointer_down && !vm->movie_touch_latched) {
            vm->movie_touch_latched = 1u;
            skip = 1;
            pal3_log_text(
                PAL3_LOG_SCE PAL3_LOG_MOVIE PAL3_LOG_INPUT
                "TOUCH_SKIP"
            );
        } else if (
            input->pressed &
            (PAL3_ACTION_CONFIRM | PAL3_ACTION_CANCEL)
        ) {
            skip = 1;
            pal3_log_text(
                (input->pressed & PAL3_ACTION_CONFIRM)
                    ? PAL3_LOG_SCE PAL3_LOG_MOVIE PAL3_LOG_INPUT
                        "PHYSICAL_CONFIRM_SKIP"
                    : PAL3_LOG_SCE PAL3_LOG_MOVIE PAL3_LOG_INPUT
                        "PHYSICAL_CANCEL_SKIP"
            );
        }
    }
    if (!vm->movie.active &&
        (vm->movie_degrade_reason ==
             PAL3_SCE_MOVIE_DEGRADE_NONE ||
         vm->movie_degrade_reason ==
             PAL3_SCE_MOVIE_DEGRADE_AUDIO_OPEN)) {
        if (audio)
            pal3_audio_stop_movie(audio);
        pal3_vm_movie_degrade_set(
            vm,
            PAL3_SCE_MOVIE_DEGRADE_VIDEO_DECODE,
            -3
        );
    }
    if (!vm->movie.active &&
        vm->movie_degrade_reason !=
            PAL3_SCE_MOVIE_DEGRADE_AUDIO_OPEN) {
        if (!skip)
            return 0;
        vm->movie_degrade_reason = PAL3_SCE_MOVIE_DEGRADE_NONE;
        vm->caption_name[0] = '\0';
        vm->state = PAL3_SCE_VM_RUNNING;
        pal3_log_text(
            PAL3_LOG_SCE PAL3_LOG_MOVIE "DEGRADED=ACKNOWLEDGED"
        );
        return 1;
    }
    movie_result = pal3_movie_update(&vm->movie, skip);
    if (movie_result < 0) {
        if (audio)
            pal3_audio_stop_movie(audio);
        vm->movie_touch_latched = 1u;
        pal3_vm_movie_degrade_set(
            vm,
            PAL3_SCE_MOVIE_DEGRADE_VIDEO_DECODE,
            movie_result
        );
        return 0;
    }
    if (movie_result == 0)
        return 0;
    if (audio)
        pal3_audio_stop_movie(audio);
    vm->movie_degrade_reason = PAL3_SCE_MOVIE_DEGRADE_NONE;
    vm->caption_name[0] = '\0';
    vm->state = PAL3_SCE_VM_RUNNING;
    pal3_log_text(
        skip
            ? PAL3_LOG_SCE "MOVIE=SKIPPED"
            : PAL3_LOG_SCE "MOVIE=COMPLETE"
    );
    return 1;
}

static s32 pal3_vm_get_global(
    const pal3_sce_vm_t *vm, s16 id
)
{
    u32 index;
    for (index = 0u; vm && index < vm->global_count; ++index) {
        if (vm->globals[index].used && vm->globals[index].id == id)
            return vm->globals[index].value;
    }
    return 0;
}

static int pal3_vm_store_global(
    pal3_sce_vm_t *vm, s16 id, s32 value
)
{
    u32 index;
    if (!vm)
        return -1;
    for (index = 0u; index < vm->global_count; ++index) {
        if (vm->globals[index].used && vm->globals[index].id == id) {
            vm->globals[index].value = value;
            return 0;
        }
    }
    if (vm->global_count >= PAL3_SCE_GLOBAL_CAPACITY)
        return -2;
    vm->globals[vm->global_count].id = id;
    vm->globals[vm->global_count].used = 1u;
    vm->globals[vm->global_count].value = value;
    ++vm->global_count;
    return 0;
}

static s32 pal3_vm_get_variable(
    const pal3_sce_vm_t *vm,
    const pal3_sce_frame_t *frame,
    s16 id
)
{
    if (id < 0)
        return pal3_vm_get_global(vm, id);
    if (!frame || (u32)id >= frame->local_count)
        return 0;
    return frame->locals[(u32)id];
}

static int pal3_vm_set_variable(
    pal3_sce_vm_t *vm,
    pal3_sce_frame_t *frame,
    s16 id,
    s32 value
)
{
    if (id < 0)
        return pal3_vm_store_global(vm, id, value);
    if (!frame || (u32)id >= frame->local_count)
        return -1;
    frame->locals[(u32)id] = value;
    return 0;
}

static void pal3_vm_fop_push(pal3_sce_vm_t *vm, int value)
{
    u8 normalized = value ? 1u : 0u;
    if (!vm->fop_has_value) {
        vm->fop_value = normalized;
        vm->fop_has_value = 1u;
    } else if (vm->fop_mode == 1u) {
        vm->fop_value =
            (u8)(vm->fop_value && normalized);
    } else if (vm->fop_mode == 2u) {
        vm->fop_value =
            (u8)(vm->fop_value || normalized);
    } else {
        vm->fop_value = normalized;
    }
}

static u32 pal3_vm_random_u32(pal3_sce_vm_t *vm)
{
    u32 value;
    if (!vm)
        return 0u;
    value = vm->rng_state;
    if (value == 0u)
        value = 0x6d2b79f5u;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    vm->rng_state = value;
    return value;
}

static void pal3_shop_set_status(
    pal3_sce_vm_t *vm, const char *status
)
{
    u32 index = 0u;
    if (!vm)
        return;
    while (status && status[index] &&
           index + 1u < sizeof(vm->shop_status)) {
        vm->shop_status[index] = status[index];
        ++index;
    }
    vm->shop_status[index] = '\0';
    while (++index < sizeof(vm->shop_status))
        vm->shop_status[index] = '\0';
    vm->shop_status_ticks = status && status[0] ? 90u : 0u;
}

static void pal3_shop_set_mode(
    pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u8 mode
)
{
    if (!vm)
        return;
    vm->shop_mode = mode <= PAL3_SCE_SHOP_TALK
        ? mode : PAL3_SCE_SHOP_BUY;
    vm->shop_selection = 0u;
    vm->shop_first = 0u;
    if (vm->shop_mode == PAL3_SCE_SHOP_SELL &&
        pal3_sce_vm_shop_item_count(vm, assets, game) == 0u)
        pal3_shop_set_status(vm, "没有可卖物品");
    else
        pal3_shop_set_status(vm, "");
}

static void pal3_shop_close(pal3_sce_vm_t *vm)
{
    if (!vm)
        return;
    pal3_log_text(PAL3_LOG_SCE "SHOP=COMPLETE");
    vm->shop = 0;
    vm->shop_script = 0;
    vm->shop_status_ticks = 0u;
    vm->shop_status[0] = '\0';
    vm->state = PAL3_SCE_VM_RUNNING;
}

static int pal3_shop_talk(pal3_sce_vm_t *vm)
{
    const pal3_script_asset_t *script;
    const pal3_script_procedure_disk_t *procedure;
    u32 procedure_id;
    if (!vm || !vm->shop || !vm->shop_script)
        return -1;
    script = vm->shop_script;
    procedure_id = vm->shop->merchant_id;
    procedure = pal3_find_procedure(script, procedure_id);
    if (!procedure) {
        pal3_log_u32(
            PAL3_LOG_SCE_SHOP "BAD_CHAT_PROC=", procedure_id
        );
        return -2;
    }
    pal3_log_u32(
        PAL3_LOG_SCE_SHOP "CHAT_PROC=", procedure_id
    );
    pal3_shop_close(vm);
    if (pal3_vm_push_frame(vm, script, procedure) != 0)
        return -3;
    return 0;
}

static void pal3_shop_move_selection(
    pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    int forward
)
{
    u32 count = pal3_sce_vm_shop_item_count(
        vm, assets, game
    );
    if (!vm || count == 0u)
        return;
    if (forward) {
        vm->shop_selection = (u8)(
            ((u32)vm->shop_selection + 1u) % count
        );
    } else {
        vm->shop_selection = vm->shop_selection == 0u
            ? (u8)(count - 1u)
            : (u8)(vm->shop_selection - 1u);
    }
}

static int pal3_shop_transact(
    pal3_sce_vm_t *vm,
    pal3_asset_bundle_t *assets,
    pal3_game_t *game
)
{
    u32 item_id;
    const pal3_game_item_disk_t *item;
    u32 price;
    int result;
    if (!vm || !assets || !game)
        return -1;
    item_id = pal3_sce_vm_shop_item_id(
        vm, assets, game, vm->shop_selection
    );
    item = pal3_asset_find_game_item(assets, item_id);
    if (!item || item->price <= 0)
        return 0;
    if (vm->shop_mode == PAL3_SCE_SHOP_BUY) {
        price = (u32)item->price;
        if (game->money < price) {
            pal3_shop_set_status(vm, "金钱不足");
            pal3_log_u32(PAL3_LOG_SCE_SHOP "NO_MONEY_ITEM=", item_id);
            return 0;
        }
        result = pal3_game_inventory_add(game, item_id, 1u);
        if (result < 0) {
            pal3_shop_set_status(vm, "背包已满");
            return 0;
        }
        if (pal3_game_money_add(game, -(s32)price) != 0) {
            (void)pal3_game_inventory_remove(
                game, item_id, 1u
            );
            return -2;
        }
        pal3_shop_set_status(vm, "购买成功");
        pal3_log_u32(PAL3_LOG_SCE_SHOP "BUY_ITEM=", item_id);
        pal3_log_u32(PAL3_LOG_SCE_SHOP "BUY_PRICE=", price);
    } else {
        price = (u32)item->price / 2u;
        if (price == 0u)
            price = 1u;
        if (pal3_game_inventory_remove(
                game, item_id, 1u
            ) != 0)
            return -3;
        if (pal3_game_money_add(game, (s32)price) != 0) {
            (void)pal3_game_inventory_add(game, item_id, 1u);
            return -4;
        }
        pal3_shop_set_status(vm, "出售成功");
        pal3_log_u32(PAL3_LOG_SCE_SHOP "SELL_ITEM=", item_id);
        pal3_log_u32(PAL3_LOG_SCE_SHOP "SELL_PRICE=", price);
        {
            u32 count = pal3_sce_vm_shop_item_count(
                vm, assets, game
            );
            if (count == 0u)
                vm->shop_selection = 0u;
            else if (vm->shop_selection >= count)
                vm->shop_selection = (u8)(count - 1u);
        }
    }
    pal3_log_u32(PAL3_LOG_SCE_SHOP "MONEY=", game->money);
    return 1;
}

static u8 pal3_encamp_recovery_percent(u32 pointer_step)
{
    static const u8 recovery[PAL3_ENCAMP_POINTER_STEPS] = {
        10u, 20u, 30u, 40u, 50u, 60u, 75u, 100u,
        75u, 60u, 50u, 40u, 30u, 20u, 10u, 5u
    };
    return recovery[pointer_step % PAL3_ENCAMP_POINTER_STEPS];
}

static u32 pal3_encamp_active_roles(
    const pal3_game_t *game, u8 roles[5]
)
{
    u32 role_id;
    u32 count = 0u;
    for (role_id = 0u; role_id < 5u; ++role_id) {
        if (pal3_game_team_member_in_team(game, role_id))
            roles[count++] = (u8)role_id;
    }
    return count;
}

static int pal3_encamp_refresh_head(
    pal3_sce_vm_t *vm,
    const pal3_game_t *game,
    u32 slot
)
{
    u8 roles[5];
    u32 count;
    if (!vm || slot >= 4u)
        return -1;
    count = pal3_encamp_active_roles(game, roles);
    if (count == 0u)
        return -2;
    vm->encamp_heads[slot] = roles[
        pal3_vm_random_u32(vm) % count
    ];
    return 0;
}

static int pal3_kill_fly_spawn(pal3_sce_vm_t *vm)
{
    pal3_sce_kill_fly_target_t *target = 0;
    u32 index;
    u32 random;
    for (index = 0u;
         index < PAL3_SCE_KILL_FLY_TARGET_CAPACITY;
         ++index) {
        if (vm->kill_fly_targets[index].kind == 0u) {
            target = &vm->kill_fly_targets[index];
            break;
        }
    }
    if (!target)
        return 0;
    random = pal3_vm_random_u32(vm);
    target->x = (s16)(8u + random % 280u);
    target->y = (s16)(
        PAL3_SCE_KILL_FLY_PLAY_TOP +
        (pal3_vm_random_u32(vm) % 112u)
    );
    target->velocity_x = (s16)(
        (s32)(pal3_vm_random_u32(vm) % 5u) - 2
    );
    target->velocity_y = (s16)(
        (s32)(pal3_vm_random_u32(vm) % 5u) - 2
    );
    if (target->velocity_x == 0)
        target->velocity_x = (random & 1u) ? 1 : -1;
    if (target->velocity_y == 0)
        target->velocity_y = (random & 2u) ? 1 : -1;
    target->life_ticks = (u8)(
        90u + pal3_vm_random_u32(vm) % 91u
    );
    target->kind =
        (pal3_vm_random_u32(vm) & 7u) == 0u ? 2u : 1u;
    return 1;
}

static void pal3_kill_fly_begin(pal3_sce_vm_t *vm)
{
    u32 index;
    bda_memset(
        vm->kill_fly_targets,
        0,
        sizeof(vm->kill_fly_targets)
    );
    vm->kill_fly_ticks = 0u;
    vm->kill_fly_reward = 0u;
    vm->kill_fly_hits = 0u;
    vm->kill_fly_misses = 0u;
    vm->kill_fly_cursor_x = 160;
    vm->kill_fly_cursor_y = 104;
    vm->kill_fly_spawn_ticks = 15u;
    vm->kill_fly_net_ticks = 0u;
    vm->kill_fly_touch_latched = 1u;
    for (index = 0u; index < 4u; ++index)
        (void)pal3_kill_fly_spawn(vm);
}

static int pal3_kill_fly_swat(
    pal3_sce_vm_t *vm, pal3_game_t *game, int touch
)
{
    u32 index;
    u32 reward = 0u;
    vm->kill_fly_net_ticks = 4u;
    for (index = 0u;
         index < PAL3_SCE_KILL_FLY_TARGET_CAPACITY;
         ++index) {
        pal3_sce_kill_fly_target_t *target =
            &vm->kill_fly_targets[index];
        s32 difference_x;
        s32 difference_y;
        if (target->kind != 1u && target->kind != 2u)
            continue;
        difference_x =
            vm->kill_fly_cursor_x - ((s32)target->x + 16);
        difference_y =
            vm->kill_fly_cursor_y - ((s32)target->y + 16);
        if (difference_x < -18 || difference_x > 18 ||
            difference_y < -18 || difference_y > 18)
            continue;
        reward = target->kind == 2u ? 10u : 1u;
        target->kind = 3u;
        target->life_ticks = 8u;
        ++vm->kill_fly_hits;
        vm->kill_fly_reward = (u16)(
            vm->kill_fly_reward + reward
        );
        if (pal3_game_money_add(game, (s32)reward) != 0)
            return -1;
        pal3_log_text(
            touch
                ? PAL3_LOG_SCE_KILL_FLY PAL3_LOG_INPUT "TOUCH_SWAT"
                : PAL3_LOG_SCE_KILL_FLY PAL3_LOG_INPUT "PHYSICAL_SWAT"
        );
        pal3_log_u32(PAL3_LOG_SCE_KILL_FLY "HIT_REWARD=", reward);
        pal3_log_u32(
            PAL3_LOG_SCE_KILL_FLY "TOTAL_REWARD=",
            vm->kill_fly_reward
        );
        return 0;
    }
    ++vm->kill_fly_misses;
    {
        pal3_party_member_state_t *jing_tian =
            pal3_game_party_member(game, 101u);
        if (jing_tian && jing_tian->current_hp > 1)
            --jing_tian->current_hp;
        pal3_log_text(
            touch
                ? PAL3_LOG_SCE_KILL_FLY PAL3_LOG_INPUT "TOUCH_MISS"
                : PAL3_LOG_SCE_KILL_FLY PAL3_LOG_INPUT "PHYSICAL_MISS"
        );
        pal3_log_u32(
            PAL3_LOG_SCE_KILL_FLY "HP=",
            jing_tian ? (u32)jing_tian->current_hp : 0u
        );
    }
    return 0;
}

static void pal3_subgame_set_status(
    pal3_sce_vm_t *vm, const char *status
)
{
    u32 index = 0u;
    if (!vm)
        return;
    while (status && status[index] &&
           index + 1u < sizeof(vm->subgame_status)) {
        vm->subgame_status[index] = status[index];
        ++index;
    }
    vm->subgame_status[index] = '\0';
    while (++index < sizeof(vm->subgame_status))
        vm->subgame_status[index] = '\0';
    vm->subgame_status_ticks = status && status[0] ? 90u : 0u;
}

static void pal3_subgame_begin(
    pal3_sce_vm_t *vm,
    u8 subgame,
    const pal3_script_asset_t *script,
    u32 callback_id,
    s16 variable_id
)
{
    if (!vm)
        return;
    vm->subgame = subgame;
    vm->subgame_selection = 0u;
    vm->subgame_first = 0u;
    vm->subgame_touch_latched = 1u;
    vm->subgame_question = 0u;
    vm->subgame_correct = 0u;
    vm->pawnshop_mode = PAL3_SCE_PAWNSHOP_MAIN;
    vm->pawnshop_stock_count = 0u;
    vm->subgame_variable_id = variable_id;
    vm->subgame_callback_procedure_id = callback_id;
    vm->subgame_script = script;
    pal3_subgame_set_status(vm, "");
    vm->state = PAL3_SCE_VM_WAIT_SUBGAME;
}

static u32 pal3_pawnshop_level(const pal3_game_t *game)
{
    u32 level;
    if (!game)
        return 0u;
    level = game->pawnshop_investment / 125000u;
    return level > 4u ? 4u : level;
}

static int pal3_pawnshop_excluded_attack_item(u32 item_id)
{
    return (item_id >= 6119u && item_id <= 6125u) ||
        item_id == 6427u;
}

static int pal3_pawnshop_excluded_antique_item(u32 item_id)
{
    return item_id >= 6409u && item_id <= 6413u;
}

static int pal3_pawnshop_item_category(
    const pal3_game_item_disk_t *item
)
{
    if (!item || item->price <= 0)
        return -1;
    if (item->item_type == 1u)
        return 0;
    if ((item->item_type == 2u || item->item_type == 3u) &&
        !pal3_pawnshop_excluded_attack_item(item->item_id))
        return 1;
    if (item->item_type == 4u &&
        !pal3_pawnshop_excluded_antique_item(item->item_id))
        return 2;
    return -1;
}

static u32 pal3_pawnshop_inventory_item_id(
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u32 index,
    int antique_only
)
{
    u32 inventory_index;
    if (!assets || !game)
        return 0u;
    for (inventory_index = 0u;
         inventory_index < game->inventory_count;
         ++inventory_index) {
        const pal3_inventory_entry_t *entry =
            &game->inventory[inventory_index];
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(assets, entry->item_id);
        if (entry->count == 0u || !item || item->price <= 0 ||
            (antique_only && item->item_type != 4u))
            continue;
        if (index == 0u)
            return item->item_id;
        --index;
    }
    return 0u;
}

static u32 pal3_pawnshop_inventory_item_count(
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    int antique_only
)
{
    u32 count = 0u;
    while (pal3_pawnshop_inventory_item_id(
               assets, game, count, antique_only
           ) != 0u)
        ++count;
    return count;
}

static u32 pal3_pawnshop_category_count(
    const pal3_asset_bundle_t *assets, u32 category
)
{
    u32 index;
    u32 count = 0u;
    if (!assets)
        return 0u;
    for (index = 0u; index < assets->combat.item_count; ++index)
        if (pal3_pawnshop_item_category(
                &assets->combat.items[index]
            ) == (int)category)
            ++count;
    return count;
}

static u32 pal3_pawnshop_category_item_id(
    const pal3_asset_bundle_t *assets,
    u32 category,
    u32 rank
)
{
    u32 index;
    if (!assets)
        return 0u;
    for (index = 0u; index < assets->combat.item_count; ++index) {
        const pal3_game_item_disk_t *item =
            &assets->combat.items[index];
        if (pal3_pawnshop_item_category(item) != (int)category)
            continue;
        if (rank == 0u)
            return item->item_id;
        --rank;
    }
    return 0u;
}

static u32 pal3_pawnshop_random(u32 *state)
{
    u32 value;
    if (!state)
        return 0u;
    value = *state;
    if (value == 0u)
        value = PAL3_PAWNSHOP_INITIAL_SEED;
    value ^= value << 13u;
    value ^= value >> 17u;
    value ^= value << 5u;
    *state = value;
    return value;
}

static int pal3_pawnshop_catalog_has(
    const u32 *catalog, u32 count, u32 item_id
)
{
    u32 index;
    if (!catalog || item_id == 0u)
        return 0;
    for (index = 0u; index < count; ++index)
        if (catalog[index] == item_id)
            return 1;
    return 0;
}

static u32 pal3_pawnshop_bought_bit(u32 manage, u32 catalog_index)
{
    return manage * PAL3_PAWNSHOP_CATALOG_CAPACITY + catalog_index;
}

static int pal3_pawnshop_catalog_item_bought(
    const pal3_game_t *game, u32 manage, u32 catalog_index
)
{
    u32 bit;
    if (!game || manage >= PAL3_PAWNSHOP_MANAGE_COUNT ||
        catalog_index >= PAL3_PAWNSHOP_CATALOG_CAPACITY)
        return 0;
    bit = pal3_pawnshop_bought_bit(manage, catalog_index);
    return (game->pawnshop_stock_bought_words[bit / 32u] &
            (1u << (bit % 32u))) != 0u;
}

static void pal3_pawnshop_sync_legacy_stock(pal3_game_t *game)
{
    u32 index;
    u32 manage;
    u16 mask = 0u;
    if (!game)
        return;
    manage = game->pawnshop_manage_type & 3u;
    for (index = 0u; index < 10u; ++index)
        if (pal3_pawnshop_catalog_item_bought(game, manage, index))
            mask = (u16)(mask | (1u << index));
    game->pawnshop_stock_epoch = game->pawnshop_stock_level;
    game->pawnshop_stock_bought_mask = mask;
}

static void pal3_pawnshop_mark_catalog_item_bought(
    pal3_game_t *game, u32 manage, u32 catalog_index
)
{
    u32 bit;
    if (!game || manage >= PAL3_PAWNSHOP_MANAGE_COUNT ||
        catalog_index >= PAL3_PAWNSHOP_CATALOG_CAPACITY)
        return;
    bit = pal3_pawnshop_bought_bit(manage, catalog_index);
    game->pawnshop_stock_bought_words[bit / 32u] |=
        1u << (bit % 32u);
    pal3_pawnshop_sync_legacy_stock(game);
}

static void pal3_pawnshop_build_stock(
    pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    pal3_game_t *game,
    u32 story_progress
)
{
    static const u8 catalog_counts[5] = {0u, 10u, 20u, 30u, 40u};
    static const u8 display_minimums[5] = {0u, 2u, 3u, 5u, 6u};
    static const u8 display_maximums[5] = {0u, 4u, 6u, 7u, 10u};
    static const u8 proportions[5][4][3] = {
        {{0u, 0u, 0u}, {0u, 0u, 0u}, {0u, 0u, 0u}, {0u, 0u, 0u}},
        {{88u, 10u, 2u}, {88u, 10u, 2u},
         {58u, 40u, 2u}, {78u, 10u, 12u}},
        {{76u, 20u, 4u}, {96u, 0u, 4u},
         {46u, 50u, 4u}, {61u, 20u, 19u}},
        {{64u, 30u, 6u}, {94u, 0u, 6u},
         {34u, 60u, 6u}, {44u, 30u, 26u}},
        {{52u, 40u, 8u}, {92u, 0u, 8u},
         {22u, 70u, 8u}, {27u, 40u, 33u}},
    };
    u32 catalog[PAL3_PAWNSHOP_CATALOG_CAPACITY];
    u32 selected_words[2] = {0u, 0u};
    u32 category_counts[3];
    u32 catalog_count = 0u;
    u32 available_count = 0u;
    u32 display_count;
    u32 level;
    u32 manage;
    u32 seed;
    u32 slot;
    if (!vm || !assets || !game)
        return;
    level = pal3_pawnshop_level(game);
    manage = game->pawnshop_manage_type & 3u;
    if (game->pawnshop_stock_seed == 0u)
        game->pawnshop_stock_seed = PAL3_PAWNSHOP_INITIAL_SEED;
    if (game->pawnshop_stock_level != (u8)level) {
        bda_memset(
            game->pawnshop_stock_bought_words,
            0,
            sizeof(game->pawnshop_stock_bought_words)
        );
        game->pawnshop_stock_level = (u8)level;
        game->pawnshop_stock_visit = 0u;
        game->pawnshop_stock_seed ^=
            0x9e3779b9u + level * 0x85ebca6bu;
    }
    pal3_pawnshop_sync_legacy_stock(game);
    vm->pawnshop_story_progress = story_progress;
    vm->pawnshop_stock_count = 0u;
    for (slot = 0u; slot < PAL3_SCE_PAWNSHOP_STOCK_CAPACITY; ++slot) {
        vm->pawnshop_stock_ids[slot] = 0u;
        vm->pawnshop_stock_catalog_indices[slot] = 0xffu;
    }
    for (slot = 0u; slot < 3u; ++slot)
        category_counts[slot] = pal3_pawnshop_category_count(
            assets, slot
        );
    seed = game->pawnshop_stock_seed ^
        (level * 0x27d4eb2du) ^ (manage * 0x165667b1u);
    while (catalog_count < catalog_counts[level]) {
        u32 roll = pal3_pawnshop_random(&seed) % 100u;
        u32 category = roll < proportions[level][manage][0]
            ? 0u : roll < (u32)proportions[level][manage][0] +
                proportions[level][manage][1] ? 1u : 2u;
        u32 category_attempt;
        u32 item_id = 0u;
        for (category_attempt = 0u;
             category_attempt < 3u;
             ++category_attempt) {
            u32 candidate_category =
                (category + category_attempt) % 3u;
            u32 candidate_count = category_counts[candidate_category];
            u32 probe;
            u32 rank;
            if (candidate_count == 0u)
                continue;
            rank = pal3_pawnshop_random(&seed) % candidate_count;
            for (probe = 0u; probe < candidate_count; ++probe) {
                item_id = pal3_pawnshop_category_item_id(
                    assets,
                    candidate_category,
                    (rank + probe) % candidate_count
                );
                if (!pal3_pawnshop_catalog_has(
                        catalog, catalog_count, item_id
                    ))
                    break;
                item_id = 0u;
            }
            if (item_id != 0u)
                break;
        }
        if (item_id == 0u)
            break;
        catalog[catalog_count++] = item_id;
    }
    for (slot = 0u; slot < catalog_count; ++slot)
        if (!pal3_pawnshop_catalog_item_bought(game, manage, slot))
            ++available_count;
    if (available_count == 0u)
        return;
    seed ^= (u32)game->pawnshop_stock_visit++ * 0x9e3779b9u;
    display_count = display_minimums[level] +
        pal3_pawnshop_random(&seed) %
        ((u32)display_maximums[level] - display_minimums[level] + 1u);
    if (display_count > available_count)
        display_count = available_count;
    while (vm->pawnshop_stock_count < display_count) {
        u32 start = pal3_pawnshop_random(&seed) % catalog_count;
        u32 probe;
        for (probe = 0u; probe < catalog_count; ++probe) {
            u32 index = (start + probe) % catalog_count;
            u32 selected = selected_words[index / 32u] &
                (1u << (index % 32u));
            if (selected || pal3_pawnshop_catalog_item_bought(
                    game, manage, index
                ))
                continue;
            selected_words[index / 32u] |= 1u << (index % 32u);
            slot = vm->pawnshop_stock_count++;
            vm->pawnshop_stock_ids[slot] = catalog[index];
            vm->pawnshop_stock_catalog_indices[slot] = (u8)index;
            break;
        }
        if (probe == catalog_count)
            break;
    }
}

int pal3_sce_vm_pawnshop_item_bought(
    const pal3_sce_vm_t *vm,
    const pal3_game_t *game,
    u32 index
)
{
    if (!vm || !game ||
        vm->subgame != PAL3_SCE_SUBGAME_PAWNSHOP ||
        vm->pawnshop_mode != PAL3_SCE_PAWNSHOP_BUY ||
        index >= vm->pawnshop_stock_count)
        return 0;
    return pal3_pawnshop_catalog_item_bought(
        game,
        game->pawnshop_manage_type & 3u,
        vm->pawnshop_stock_catalog_indices[index]
    );
}

u32 pal3_sce_vm_pawnshop_item_id(
    const pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u32 index
)
{
    if (!vm || vm->subgame != PAL3_SCE_SUBGAME_PAWNSHOP)
        return 0u;
    if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_SELL)
        return pal3_pawnshop_inventory_item_id(
            assets, game, index, 0
        );
    if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_BUY)
        return index < vm->pawnshop_stock_count
            ? vm->pawnshop_stock_ids[index] : 0u;
    if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_EXHIBIT)
        return pal3_pawnshop_inventory_item_id(
            assets, game, index, 1
        );
    return 0u;
}

u32 pal3_sce_vm_pawnshop_item_price(
    const pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u32 index
)
{
    const pal3_game_item_disk_t *item = pal3_asset_find_game_item(
        assets,
        pal3_sce_vm_pawnshop_item_id(vm, assets, game, index)
    );
    if (!vm || !item || item->price <= 0)
        return 0u;
    if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_SELL)
        return (u32)item->price / 2u != 0u
            ? (u32)item->price / 2u : 1u;
    if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_BUY) {
        static const u8 discounts[5] = {100u, 100u, 90u, 80u, 70u};
        u32 price = (u32)item->price *
            discounts[pal3_pawnshop_level(game)] / 100u;
        return price != 0u ? price : 1u;
    }
    return 0u;
}

static u32 pal3_subgame_count(
    const pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game
)
{
    if (!vm)
        return 0u;
    if (vm->subgame == PAL3_SCE_SUBGAME_PAWNSHOP) {
        if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_MAIN)
            return 8u;
        if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_SETTINGS)
            return 4u;
        if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_SELL)
            return pal3_pawnshop_inventory_item_count(
                assets, game, 0
            );
        if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_BUY)
            return vm->pawnshop_stock_count;
        if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_EXHIBIT)
            return pal3_pawnshop_inventory_item_count(
                assets, game, 1
            );
    }
    if (vm->subgame == PAL3_SCE_SUBGAME_APPRAISE)
        return 2u;
    if (vm->subgame == PAL3_SCE_SUBGAME_CLOTH)
        return pal3_sce_vm_cloth_item_count(game);
    if (vm->subgame == PAL3_SCE_SUBGAME_SMELT)
        return pal3_sce_vm_smelt_recipe_count(assets, game);
    return 0u;
}

static void pal3_subgame_move_selection(
    pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    int forward
)
{
    u32 count = pal3_subgame_count(vm, assets, game);
    if (!vm || count == 0u)
        return;
    if (forward)
        vm->subgame_selection = (u8)(
            ((u32)vm->subgame_selection + 1u) % count
        );
    else
        vm->subgame_selection = vm->subgame_selection == 0u
            ? (u8)(count - 1u)
            : (u8)(vm->subgame_selection - 1u);
}

static int pal3_subgame_finish(
    pal3_sce_vm_t *vm, int write_result, s32 result
)
{
    const pal3_script_procedure_disk_t *callback = 0;
    const pal3_script_asset_t *script;
    u32 callback_id;
    if (!vm || vm->stack_depth == 0u)
        return -1;
    script = vm->subgame_script;
    callback_id = vm->subgame_callback_procedure_id;
    if (write_result && pal3_vm_set_variable(
            vm,
            &vm->stack[vm->stack_depth - 1u],
            vm->subgame_variable_id,
            result
        ) != 0)
        return -1;
    if (callback_id != 0u) {
        callback = pal3_find_procedure(script, callback_id);
        if (!callback)
            return -1;
    }
    vm->subgame = PAL3_SCE_SUBGAME_NONE;
    vm->subgame_selection = 0u;
    vm->subgame_first = 0u;
    vm->subgame_question = 0u;
    vm->subgame_correct = 0u;
    vm->pawnshop_mode = PAL3_SCE_PAWNSHOP_MAIN;
    vm->pawnshop_stock_count = 0u;
    vm->subgame_status_ticks = 0u;
    vm->subgame_status[0] = '\0';
    vm->subgame_script = 0;
    vm->subgame_callback_procedure_id = 0u;
    vm->state = PAL3_SCE_VM_RUNNING;
    if (callback && pal3_vm_push_frame(vm, script, callback) != 0)
        return -1;
    return 0;
}

static void pal3_pawnshop_set_mode(
    pal3_sce_vm_t *vm, u8 mode
)
{
    if (!vm)
        return;
    vm->pawnshop_mode = mode;
    vm->subgame_selection = 0u;
    vm->subgame_first = 0u;
    pal3_subgame_set_status(vm, "");
}

static int pal3_pawnshop_back(pal3_sce_vm_t *vm)
{
    if (!vm)
        return -1;
    if (vm->pawnshop_mode != PAL3_SCE_PAWNSHOP_MAIN) {
        pal3_pawnshop_set_mode(vm, PAL3_SCE_PAWNSHOP_MAIN);
        return 0;
    }
    return pal3_subgame_finish(vm, 0, 0);
}

static s32 pal3_pawnshop_dividend_percent(
    const pal3_game_t *game
)
{
    s32 result;
    s32 magnitude;
    s32 half;
    u32 level = pal3_pawnshop_level(game);
    u32 manage;
    u32 period;
    u32 accrual;
    u32 unhock;
    if (!game || level == 0u)
        return 0;
    manage = game->pawnshop_manage_type & 3u;
    period = game->pawnshop_period_type < 3u
        ? game->pawnshop_period_type : 0u;
    accrual = game->pawnshop_accrual_type < 3u
        ? game->pawnshop_accrual_type : 0u;
    unhock = game->pawnshop_unhock_type < 3u
        ? game->pawnshop_unhock_type : 0u;
    magnitude = level == 1u ? 10 :
        level == 2u ? 15 : level == 3u ? 20 : 25;
    half = magnitude - 5;
    result = level == 4u ? 25 : 20;
    if (manage == 1u) {
        result += period == 1u ? half : period == 2u ? magnitude : 0;
        result += unhock == 0u ? -magnitude :
            unhock == 2u ? magnitude : 0;
    } else if (manage == 2u) {
        result += period == 1u ? -half :
            period == 2u ? -magnitude : 0;
        if (accrual != 1u)
            result -= half;
    } else if (manage == 3u) {
        result += period == 1u ? -half :
            period == 2u ? -magnitude : 0;
        result += accrual == 0u ? -magnitude :
            accrual == 1u ? -half : 0;
        result += unhock == 0u ? -magnitude :
            unhock == 2u ? magnitude : 0;
    } else {
        if (period != 1u)
            result -= half;
        if (accrual != 1u)
            result -= magnitude;
        if (unhock != 1u)
            result -= half;
    }
    return result < 0 ? 0 : result > 100 ? 100 : result;
}

static int pal3_pawnshop_claim_dividend(
    pal3_sce_vm_t *vm, pal3_game_t *game
)
{
    /*
     * Retail exposes four profit periods.  The licensed scene scripts write
     * these exact global values after, respectively, the first completed
     * sword-flight sequence, the day/night generals, Luo Rulie's final
     * two-stage fight and the Dijiang divine beast.  Profit not collected at
     * an earlier visit accumulates into the next collection.
     */
    static const u32 progress_thresholds[4] = {
        31400u, 121200u, 131001u, 140500u
    };
    u32 available_mask = 0u;
    u32 period_count = 0u;
    u32 amount_per_period;
    u32 amount;
    u32 slot;
    if (!vm || !game)
        return -1;
    for (slot = 0u; slot < 4u; ++slot) {
        if (vm->pawnshop_story_progress < progress_thresholds[slot] ||
            (game->pawnshop_dividend_mask & (1u << slot)) != 0u)
            continue;
        available_mask |= 1u << slot;
        ++period_count;
    }
    if (period_count == 0u) {
        pal3_subgame_set_status(vm, "当前没有可领分红");
        return 0;
    }
    amount_per_period = game->pawnshop_investment *
        (u32)pal3_pawnshop_dividend_percent(game) / 100u;
    amount = amount_per_period * period_count;
    if (amount > 0x7fffffffu ||
        pal3_game_money_add(game, (s32)amount) != 0)
        return -1;
    game->pawnshop_dividend_mask = (u8)(
        game->pawnshop_dividend_mask | available_mask
    );
    pal3_subgame_set_status(
        vm,
        period_count > 1u ? "累计分红已领取" : "分红已领取"
    );
    pal3_log_u32(PAL3_LOG_SCE "PAWNSHOP_DIVIDEND_PERIODS=", period_count);
    pal3_log_u32(PAL3_LOG_SCE "PAWNSHOP_DIVIDEND=", amount);
    return 0;
}

static int pal3_pawnshop_transact(
    pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    pal3_game_t *game
)
{
    u32 item_id;
    u32 price;
    if (!vm || !assets || !game)
        return -1;
    item_id = pal3_sce_vm_pawnshop_item_id(
        vm, assets, game, vm->subgame_selection
    );
    price = pal3_sce_vm_pawnshop_item_price(
        vm, assets, game, vm->subgame_selection
    );
    if (item_id == 0u || price == 0u)
        return 0;
    if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_SELL) {
        if (pal3_game_inventory_remove(game, item_id, 1u) != 0)
            return -1;
        if (pal3_game_money_add(game, (s32)price) != 0) {
            (void)pal3_game_inventory_add(game, item_id, 1u);
            return -1;
        }
        pal3_subgame_set_status(vm, "出售成功");
        if (vm->subgame_selection >= pal3_pawnshop_inventory_item_count(
                assets, game, 0
            ))
            vm->subgame_selection = 0u;
        return 0;
    }
    if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_BUY) {
        u32 catalog_index = vm->pawnshop_stock_catalog_indices[
            vm->subgame_selection
        ];
        u32 manage = game->pawnshop_manage_type & 3u;
        if (pal3_pawnshop_catalog_item_bought(
                game, manage, catalog_index
            )) {
            pal3_subgame_set_status(vm, "此死当物已经购得");
            return 0;
        }
        if (game->money < price) {
            pal3_subgame_set_status(vm, "金钱不足");
            return 0;
        }
        if (pal3_game_inventory_add(game, item_id, 1u) != 0) {
            pal3_subgame_set_status(vm, "背包已满");
            return 0;
        }
        if (pal3_game_money_add(game, -(s32)price) != 0) {
            (void)pal3_game_inventory_remove(game, item_id, 1u);
            return -1;
        }
        pal3_pawnshop_mark_catalog_item_bought(
            game, manage, catalog_index
        );
        pal3_subgame_set_status(vm, "购得死当物");
        return 0;
    }
    return 0;
}

static int pal3_pawnshop_activate(
    pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    pal3_game_t *game,
    int direction
)
{
    u8 *option = 0;
    u32 range = 3u;
    u32 level;
    u32 value;
    if (!vm || !assets || !game)
        return -1;
    level = pal3_pawnshop_level(game);
    if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_SELL ||
        vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_BUY)
        return pal3_pawnshop_transact(vm, assets, game);
    if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_EXHIBIT) {
        pal3_subgame_set_status(vm, "古董陈列中");
        return 0;
    }
    if (vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_SETTINGS) {
        if (vm->subgame_selection == 0u) {
            option = &game->pawnshop_manage_type;
            range = 4u;
        } else if (vm->subgame_selection == 1u) {
            option = &game->pawnshop_period_type;
        } else if (vm->subgame_selection == 2u) {
            option = &game->pawnshop_accrual_type;
        } else if (vm->subgame_selection == 3u) {
            option = &game->pawnshop_unhock_type;
        }
        if (!option)
            return -1;
        value = *option;
        value = direction < 0
            ? (value == 0u ? range - 1u : value - 1u)
            : (value + 1u) % range;
        *option = (u8)value;
        pal3_subgame_set_status(vm, "经营设定已更新");
        return 0;
    }
    if (vm->subgame_selection == 0u) {
        if (pal3_pawnshop_inventory_item_count(assets, game, 0) == 0u) {
            pal3_subgame_set_status(vm, "没有可卖物品");
            return 0;
        }
        pal3_pawnshop_set_mode(vm, PAL3_SCE_PAWNSHOP_SELL);
        return 0;
    }
    if (vm->subgame_selection == 1u) {
        if (level < 1u) {
            pal3_subgame_set_status(vm, "丁级后开放死当物");
            return 0;
        }
        pal3_pawnshop_build_stock(
            vm, assets, game, vm->pawnshop_story_progress
        );
        if (vm->pawnshop_stock_count == 0u) {
            pal3_subgame_set_status(vm, "当前方向没有未购死当物");
            return 0;
        }
        pal3_pawnshop_set_mode(vm, PAL3_SCE_PAWNSHOP_BUY);
        return 0;
    }
    if (vm->subgame_selection == 2u) {
        if (level < 1u) {
            pal3_subgame_set_status(vm, "丁级后才有分红");
            return 0;
        }
        return pal3_pawnshop_claim_dividend(vm, game);
    }
    if (vm->subgame_selection == 3u) {
        if (level < 2u) {
            pal3_subgame_set_status(vm, "丙级后可调整经营");
            return 0;
        }
        pal3_pawnshop_set_mode(vm, PAL3_SCE_PAWNSHOP_SETTINGS);
        return 0;
    }
    if (vm->subgame_selection == 4u) {
        if (game->pawnshop_investment >= 500000u) {
            pal3_subgame_set_status(vm, "已是甲级当铺");
            return 0;
        }
        if (game->money < 125000u) {
            pal3_subgame_set_status(vm, "投资需要十二万五千文");
            return 0;
        }
        if (pal3_game_money_add(game, -125000) != 0)
            return -1;
        game->pawnshop_investment += 125000u;
        pal3_pawnshop_build_stock(
            vm, assets, game, vm->pawnshop_story_progress
        );
        pal3_subgame_set_status(vm, "投资成功");
        pal3_log_u32(
            PAL3_LOG_SCE "PAWNSHOP_INVESTMENT=",
            game->pawnshop_investment
        );
        return 0;
    }
    if (vm->subgame_selection == 5u) {
        if (level < 3u) {
            pal3_subgame_set_status(vm, "乙级后开放休息");
            return 0;
        }
        if (pal3_game_full_team_attributes(game, assets) < 0)
            return -1;
        pal3_subgame_set_status(vm, "全队已经休息恢复");
        return 0;
    }
    if (vm->subgame_selection == 6u) {
        if (level < 1u) {
            pal3_subgame_set_status(vm, "丁级后开放陈列");
            return 0;
        }
        if (pal3_pawnshop_inventory_item_count(assets, game, 1) == 0u) {
            pal3_subgame_set_status(vm, "没有可陈列古董");
            return 0;
        }
        pal3_pawnshop_set_mode(vm, PAL3_SCE_PAWNSHOP_EXHIBIT);
        return 0;
    }
    if (vm->subgame_selection == 7u)
        return pal3_pawnshop_back(vm);
    return -1;
}

static int pal3_smelt_transact(
    pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    pal3_game_t *game
)
{
    const pal3_game_item_disk_t *recipe;
    if (!vm || !assets || !game)
        return -1;
    recipe = pal3_sce_vm_smelt_recipe(
        assets, game, vm->subgame_selection
    );
    if (!recipe)
        return 0;
    if (pal3_game_inventory_count(game, recipe->ore_id) == 0u) {
        pal3_subgame_set_status(vm, "缺少所需矿石");
        return 0;
    }
    if (!pal3_asset_find_game_item(assets, recipe->product_id))
        return -1;
    if (pal3_game_inventory_remove(game, recipe->item_id, 1u) != 0)
        return -1;
    if (pal3_game_inventory_remove(game, recipe->ore_id, 1u) != 0) {
        (void)pal3_game_inventory_add(game, recipe->item_id, 1u);
        return -1;
    }
    if (pal3_game_inventory_add(game, recipe->product_id, 1u) != 0) {
        (void)pal3_game_inventory_add(game, recipe->item_id, 1u);
        (void)pal3_game_inventory_add(game, recipe->ore_id, 1u);
        pal3_subgame_set_status(vm, "背包已满");
        return 0;
    }
    pal3_subgame_set_status(vm, "冶炼成功");
    if (vm->subgame_selection >=
        pal3_sce_vm_smelt_recipe_count(assets, game))
        vm->subgame_selection = 0u;
    return 0;
}

static int pal3_subgame_activate(
    pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    pal3_game_t *game
)
{
    if (!vm || !game)
        return -1;
    if (vm->subgame == PAL3_SCE_SUBGAME_PAWNSHOP)
        return pal3_pawnshop_activate(vm, assets, game, 1);
    if (vm->subgame == PAL3_SCE_SUBGAME_APPRAISE) {
        u32 correct = vm->subgame_correct +
            (vm->subgame_selection ==
                (vm->subgame_question & 1u) ? 1u : 0u);
        ++vm->subgame_question;
        vm->subgame_correct = (u8)correct;
        vm->subgame_selection = 0u;
        if (vm->subgame_question >= 5u) {
            vm->appraise_result = correct == 5u ? 1u : 0u;
            pal3_log_u32(
                PAL3_LOG_SCE "APPRAISE_RESULT=",
                vm->appraise_result
            );
            return pal3_subgame_finish(vm, 0, 0);
        }
        return 0;
    }
    if (vm->subgame == PAL3_SCE_SUBGAME_CLOTH) {
        u32 item_id = pal3_sce_vm_cloth_item_id(
            game, vm->subgame_selection
        );
        if (item_id < 6308u || item_id > 6310u ||
            pal3_game_inventory_remove(game, item_id, 1u) != 0)
            return -1;
        pal3_log_u32(PAL3_LOG_SCE "CLOTH_ITEM=", item_id);
        return pal3_subgame_finish(
            vm, 1, (s32)(item_id - 6308u)
        );
    }
    if (vm->subgame == PAL3_SCE_SUBGAME_SMELT)
        return pal3_smelt_transact(vm, assets, game);
    return -1;
}

static int pal3_subgame_handle_input(
    pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    pal3_game_t *game,
    const pal3_input_state_t *input
)
{
    u32 count;
    int activate = 0;
    int close = 0;
    if (!vm || !game || !input)
        return 0;
    count = pal3_subgame_count(vm, assets, game);
    if (!input->pointer_down)
        vm->subgame_touch_latched = 0u;
    if (input->pressed & PAL3_ACTION_CANCEL) {
        if (vm->subgame == PAL3_SCE_SUBGAME_CLOTH)
            pal3_subgame_set_status(vm, "请选择要赠送的衣服");
        else
            close = 1;
    } else if (input->pressed & PAL3_ACTION_UP) {
        pal3_subgame_move_selection(vm, assets, game, 0);
    } else if (input->pressed & PAL3_ACTION_DOWN) {
        pal3_subgame_move_selection(vm, assets, game, 1);
    } else if (input->pressed & PAL3_ACTION_LEFT) {
        if (vm->subgame == PAL3_SCE_SUBGAME_PAWNSHOP &&
            vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_SETTINGS)
            return pal3_pawnshop_activate(vm, assets, game, -1);
        pal3_subgame_move_selection(vm, assets, game, 0);
    } else if (input->pressed & PAL3_ACTION_RIGHT) {
        if (vm->subgame == PAL3_SCE_SUBGAME_PAWNSHOP &&
            vm->pawnshop_mode == PAL3_SCE_PAWNSHOP_SETTINGS)
            return pal3_pawnshop_activate(vm, assets, game, 1);
        pal3_subgame_move_selection(vm, assets, game, 1);
    } else if (input->pressed & PAL3_ACTION_CONFIRM) {
        activate = 1;
    } else if (input->pointer_down &&
               !vm->subgame_touch_latched) {
        vm->subgame_touch_latched = 1u;
        if (vm->subgame == PAL3_SCE_SUBGAME_APPRAISE &&
            input->pointer_x >= 28u &&
            input->pointer_x < 292u &&
            input->pointer_y >= 102u &&
            input->pointer_y < 174u) {
            vm->subgame_selection =
                input->pointer_y < 138u ? 0u : 1u;
            activate = 1;
        } else if (
            input->pointer_y >= PAL3_SCE_SUBGAME_ROW_TOP &&
            input->pointer_y < PAL3_SCE_SUBGAME_ROW_TOP +
                PAL3_SCE_SUBGAME_VISIBLE *
                PAL3_SCE_SUBGAME_ROW_HEIGHT
        ) {
            u32 first = count <= PAL3_SCE_SUBGAME_VISIBLE ||
                vm->subgame_selection < PAL3_SCE_SUBGAME_VISIBLE
                ? 0u
                : vm->subgame_selection + 1u >= count
                ? count - PAL3_SCE_SUBGAME_VISIBLE
                : (u32)vm->subgame_selection -
                    PAL3_SCE_SUBGAME_VISIBLE + 1u;
            u32 row = (
                input->pointer_y - PAL3_SCE_SUBGAME_ROW_TOP
            ) / PAL3_SCE_SUBGAME_ROW_HEIGHT;
            if (first + row < count)
                vm->subgame_selection = (u8)(first + row);
        } else if (input->pointer_y >= 198u) {
            if (input->pointer_x < 160u)
                activate = 1;
            else if (vm->subgame != PAL3_SCE_SUBGAME_CLOTH)
                close = 1;
            else
                pal3_subgame_set_status(
                    vm, "请选择要赠送的衣服"
                );
        }
    }
    if (close) {
        if (vm->subgame == PAL3_SCE_SUBGAME_APPRAISE)
            vm->appraise_result = 0u;
        return vm->subgame == PAL3_SCE_SUBGAME_PAWNSHOP
            ? pal3_pawnshop_back(vm)
            : pal3_subgame_finish(vm, 0, 0);
    }
    return activate
        ? pal3_subgame_activate(vm, assets, game)
        : 0;
}

void pal3_sce_vm_appraise_begin(pal3_sce_vm_t *vm)
{
    if (!vm) return;
    pal3_sce_vm_init(vm, 0);
    /* Subgame completion only needs a parent frame for its result callback.
     * It is never executed; this trial has no callback or variable write. */
    vm->stack_depth = 1u;
    pal3_subgame_begin(vm, PAL3_SCE_SUBGAME_APPRAISE, 0, 0u, 0);
}

int pal3_sce_vm_appraise_step(pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets, pal3_game_t *game,
    const pal3_input_state_t *input)
{
    if (!vm || vm->subgame != PAL3_SCE_SUBGAME_APPRAISE)
        return 0;
    if (vm->subgame_status_ticks) --vm->subgame_status_ticks;
    if (pal3_subgame_handle_input(vm, assets, game, input) < 0)
        return -1;
    if (vm->subgame != PAL3_SCE_SUBGAME_APPRAISE) {
        vm->stack_depth = 0u;
        vm->state = PAL3_SCE_VM_IDLE;
        return 0;
    }
    return 1;
}

static void pal3_kill_fly_move_targets(pal3_sce_vm_t *vm)
{
    u32 index;
    for (index = 0u;
         index < PAL3_SCE_KILL_FLY_TARGET_CAPACITY;
         ++index) {
        pal3_sce_kill_fly_target_t *target =
            &vm->kill_fly_targets[index];
        if (target->kind == 0u)
            continue;
        if (target->life_ticks != 0u)
            --target->life_ticks;
        if (target->life_ticks == 0u) {
            target->kind = 0u;
            continue;
        }
        if (target->kind == 3u)
            continue;
        target->x = (s16)(target->x + target->velocity_x);
        target->y = (s16)(target->y + target->velocity_y);
        if (target->x <= 0) {
            target->x = 0;
            if (target->velocity_x < 0)
                target->velocity_x =
                    (s16)-target->velocity_x;
        } else if (target->x >= 288) {
            target->x = 288;
            if (target->velocity_x > 0)
                target->velocity_x =
                    (s16)-target->velocity_x;
        }
        if (target->y <= PAL3_SCE_KILL_FLY_PLAY_TOP) {
            target->y = PAL3_SCE_KILL_FLY_PLAY_TOP;
            if (target->velocity_y < 0)
                target->velocity_y =
                    (s16)-target->velocity_y;
        } else if (
            target->y >= PAL3_SCE_KILL_FLY_PLAY_BOTTOM - 32
        ) {
            target->y =
                PAL3_SCE_KILL_FLY_PLAY_BOTTOM - 32;
            if (target->velocity_y > 0)
                target->velocity_y =
                    (s16)-target->velocity_y;
        }
    }
}

static void pal3_kill_fly_complete(
    pal3_sce_vm_t *vm, const pal3_game_t *game, int cancelled
)
{
    pal3_log_text(
        cancelled
            ? PAL3_LOG_SCE "KILL_FLY=EARLY_COMPLETE"
            : PAL3_LOG_SCE "KILL_FLY=COMPLETE"
    );
    pal3_log_u32(
        PAL3_LOG_SCE_KILL_FLY "REWARD=", vm->kill_fly_reward
    );
    pal3_log_u32(PAL3_LOG_SCE_KILL_FLY "HITS=", vm->kill_fly_hits);
    pal3_log_u32(
        PAL3_LOG_SCE_KILL_FLY "MISSES=", vm->kill_fly_misses
    );
    pal3_log_u32(PAL3_LOG_SCE_KILL_FLY "MONEY=", game->money);
    vm->state = PAL3_SCE_VM_RUNNING;
}

static int pal3_vm_push_frame(
    pal3_sce_vm_t *vm,
    const pal3_script_asset_t *script,
    const pal3_script_procedure_disk_t *procedure
)
{
    pal3_sce_frame_t *frame;
    u32 index;
    if (!vm || !script || !procedure ||
        vm->stack_depth >= PAL3_SCE_STACK_DEPTH ||
        procedure->local_count > PAL3_SCE_FRAME_LOCALS)
        return -1;
    frame = &vm->stack[vm->stack_depth++];
    bda_memset(frame, 0, sizeof(*frame));
    frame->script = script;
    frame->procedure = procedure;
    frame->local_count = procedure->local_count;
    for (index = 0u; index < procedure->local_count; ++index) {
        const pal3_script_local_disk_t *local =
            &script->locals[procedure->first_local + index];
        if (local->payload_size >= 4u) {
            const u8 *payload =
                script->constants + local->payload_offset;
            frame->locals[index] = (s32)(
                (u32)payload[0] |
                ((u32)payload[1] << 8) |
                ((u32)payload[2] << 16) |
                ((u32)payload[3] << 24)
            );
        }
    }
    pal3_log_u32(PAL3_LOG_SCE "PROC_START=", procedure->procedure_id);
    return 0;
}

static int pal3_rest_select(
    pal3_sce_vm_t *vm,
    pal3_game_t *game,
    u32 selection
)
{
    const pal3_script_procedure_disk_t *procedure;
    u32 procedure_id;
    int direct_text;
    int enough_money;
    if (!vm || !game || !vm->rest || !vm->rest_script ||
        vm->rest_phase != PAL3_REST_PHASE_SELECT)
        return -1;
    vm->dialog_option_count = 0u;
    vm->dialog_option_offset = 0u;
    if (selection != 0u) {
        pal3_rest_clear(vm);
        vm->state = PAL3_SCE_VM_RUNNING;
        return 0;
    }
    pal3_log_text(PAL3_LOG_SCE_REST "SELECTION=ACCEPT");
    direct_text = vm->rest_enough_procedure_id == 0u;
    enough_money = game->money >= vm->rest->price;
    if (!enough_money) {
        procedure_id = vm->rest_not_enough_procedure_id;
    } else {
        procedure_id = vm->rest_enough_procedure_id;
    }
    procedure = direct_text ? 0 : pal3_find_procedure(
        vm->rest_script, procedure_id
    );
    if (!direct_text &&
        (!procedure || vm->stack_depth >= PAL3_SCE_STACK_DEPTH))
        return -1;
    if (!enough_money) {
        vm->rest_phase = PAL3_REST_PHASE_NOT_ENOUGH_CALLBACK;
        pal3_log_text(
            PAL3_LOG_SCE_REST PAL3_LOG_RESULT "NOT_ENOUGH"
        );
    } else {
        if (vm->rest->price > 0x7fffffffu ||
            pal3_game_money_add(
                game, -(s32)vm->rest->price
            ) != 0)
            return -1;
        vm->rest_phase = PAL3_REST_PHASE_ENOUGH_CALLBACK;
        pal3_log_text(PAL3_LOG_SCE_REST PAL3_LOG_RESULT "PAID");
        pal3_log_u32(PAL3_LOG_SCE_REST "MONEY=", game->money);
    }
    if (direct_text) {
        vm->dialog_text = pal3_script_string(
            vm->rest_script,
            enough_money
                ? vm->rest->enough_offset
                : vm->rest->not_enough_offset
        );
        vm->dialog_script = vm->rest_script;
        vm->dialog_actor_id = (s32)vm->rest->npc_id;
        vm->dialog_kind = 1u;
        vm->dialog_page_index = 0u;
        vm->dialog_timeout_ticks = 0u;
        vm->dialog_timed_result = 0u;
        pal3_dialog_prepare_page(vm, 0, vm->dialog_text);
        vm->state = PAL3_SCE_VM_WAIT_CONFIRM;
        return 0;
    }
    if (pal3_vm_push_frame(
            vm, vm->rest_script, procedure
        ) != 0)
        return -1;
    vm->state = PAL3_SCE_VM_RUNNING;
    return 0;
}

static int pal3_vm_compare(
    u16 opcode, s32 left, s32 right
)
{
    switch (opcode) {
        case 6u: return left > right;
        case 7u: return left < right;
        case 8u: return left == right;
        case 9u: return left != right;
        case 10u: return left >= right;
        case 11u: return left <= right;
        default: return 0;
    }
}

static int __attribute__((optimize("Os", "no-inline-functions")))
pal3_vm_execute(
    pal3_sce_vm_t *vm,
    pal3_sce_frame_t *frame,
    const pal3_script_instruction_disk_t *instruction,
    pal3_asset_bundle_t *assets,
    pal3_game_t *game,
    pal3_audio_t *audio
)
{
    const pal3_script_procedure_disk_t *procedure =
        frame->procedure;
    s32 role_id;
    s32 variable_id;
    s32 value;
    /*
     * Retail PAL3 uses GetRoleAtt only once (Q16/124).  Keep it outside the
     * already size-tuned opcode switch: filling its only low-range hole makes
     * GCC choose a larger dispatch table on the 9588 target.
     */
    if (instruction->opcode == 53u) {
        if (pal3_script_s32(instruction->operands[0]) != 0 ||
            pal3_script_s32(instruction->operands[1]) != 5) {
            pal3_vm_error(vm, procedure, instruction);
            return -1;
        }
        value = pal3_game_favorite_get(game);
        if (value < 1 ||
            pal3_vm_set_variable(
                vm,
                frame,
                (s16)pal3_script_s32(instruction->operands[2]),
                value
            ) != 0) {
            pal3_vm_error(vm, procedure, instruction);
            return -1;
        }
        return 0;
    }
    switch (instruction->opcode) {
        case 1u: {
            vm->wait_ticks = pal3_script_ticks(
                instruction->operands[0]
            );
            if (vm->wait_ticks == 0u)
                vm->wait_ticks = 1u;
            vm->state = PAL3_SCE_VM_WAIT_TICKS;
            return 1;
        }
        case 2u:
            vm->run_mode = (u16)instruction->operands[0];
            return 0;
        case 3u:
            frame->instruction_index = instruction->operands[0];
            return 0;
        case 5u:
            value = pal3_script_s32(instruction->operands[0]);
            if (value == 0) {
                vm->fop_has_value = 0u;
                vm->fop_value = 0u;
                vm->fop_mode = 0u;
            } else if (value == 1 || value == 2) {
                vm->fop_mode = (u8)value;
            } else {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 6u:
        case 7u:
        case 8u:
        case 9u:
        case 10u:
        case 11u:
            variable_id =
                pal3_script_s32(instruction->operands[0]);
            if (instruction->opcode == 10u &&
                instruction->access_mask == 3u) {
                value = pal3_vm_get_variable(
                    vm,
                    frame,
                    (s16)pal3_script_s32(
                        instruction->operands[1]
                    )
                );
            } else {
                value =
                    pal3_script_s32(instruction->operands[1]);
            }
            pal3_vm_fop_push(
                vm,
                pal3_vm_compare(
                    instruction->opcode,
                    pal3_vm_get_variable(
                        vm, frame, (s16)variable_id
                    ),
                    value
                )
            );
            return 0;
        case 12u:
            if (!vm->fop_has_value || !vm->fop_value)
                frame->instruction_index = instruction->operands[0];
            return 0;
        case 13u:
            if (pal3_vm_set_variable(
                    vm,
                    frame,
                    (s16)pal3_script_s32(
                        instruction->operands[0]
                    ),
                    pal3_script_s32(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 14u:
        case 130u: {
            s32 result;
            variable_id =
                pal3_script_s32(instruction->operands[0]);
            value = pal3_vm_get_variable(
                vm, frame, (s16)variable_id
            );
            if (instruction->opcode == 14u) {
                result = (s32)(
                    (u32)value +
                    (u32)pal3_script_s32(
                        instruction->operands[1]
                    )
                );
            } else {
                result = (s32)(
                    (u32)value -
                    (u32)pal3_vm_get_variable(
                        vm,
                        frame,
                        (s16)pal3_script_s32(
                            instruction->operands[1]
                        )
                    )
                );
                if (result < 0)
                    result = (s32)(0u - (u32)result);
            }
            if (pal3_vm_set_variable(
                    vm,
                    frame,
                    (s16)variable_id,
                    result
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        }
        case 16u: {
            const pal3_script_asset_t *target_script =
                vm->script ? vm->script : frame->script;
            const pal3_script_procedure_disk_t *target =
                pal3_find_procedure(
                    target_script, instruction->operands[0]
                );
            if (pal3_vm_push_frame(
                    vm, target_script, target
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        }
        case 17u: {
            s32 maximum =
                pal3_script_s32(instruction->operands[1]);
            u32 random_value;
            if (maximum <= 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            random_value =
                pal3_vm_random_u32(vm) % (u32)maximum;
            if (pal3_vm_set_variable(
                    vm,
                    frame,
                    (s16)pal3_script_s32(instruction->operands[0]),
                    (s32)random_value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        }
        case 19u: {
            s32 minimum =
                pal3_script_s32(instruction->operands[1]);
            s32 maximum =
                pal3_script_s32(instruction->operands[2]);
            variable_id =
                pal3_script_s32(instruction->operands[0]);
            value = pal3_vm_get_variable(
                vm, frame, (s16)variable_id
            );
            if (minimum > maximum) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_vm_fop_push(
                vm, value >= minimum && value <= maximum
            );
            return 0;
        }
        case 20u: {
            int move_result;
            pal3_game_role_path_cancel(game);
            vm->move_out = 0u;
            vm->move_role_id =
                pal3_script_s32(instruction->operands[0]);
            vm->move_nav_x =
                pal3_script_s32(instruction->operands[1]);
            vm->move_nav_z =
                pal3_script_s32(instruction->operands[2]);
            vm->move_mode =
                pal3_script_s32(instruction->operands[3]);
            if (pal3_game_role_movement_begin(
                    game, assets, vm->move_role_id, vm->move_mode
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            move_result = pal3_game_role_path_step(
                game,
                assets,
                vm->move_role_id,
                vm->move_nav_x,
                vm->move_nav_z,
                vm->move_mode
            );
            if (move_result < 0) {
                pal3_log_u32(
                    PAL3_LOG_SCE_ROLE "PATH_RESULT=", (u32)-move_result
                );
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            if (move_result == 0) {
                vm->state = PAL3_SCE_VM_WAIT_ROLE_MOVE;
                return 1;
            }
            return 0;
        }
        case 21u:
            role_id = pal3_script_s32(instruction->operands[0]);
            if (pal3_game_role_set_nav_position(
                    game,
                    assets,
                    role_id,
                    pal3_script_s32(instruction->operands[1]),
                    pal3_script_s32(instruction->operands[2])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 22u: {
            int duration = pal3_game_role_action_start(
                game,
                assets,
                pal3_script_s32(instruction->operands[0]),
                pal3_script_string(
                    frame->script, instruction->operands[1]
                ),
                pal3_script_s32(instruction->operands[2])
            );
            if (duration < 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            if (duration > 0) {
                vm->action_role_id =
                    pal3_script_s32(instruction->operands[0]);
                vm->wait_ticks = (u32)duration;
                vm->state = PAL3_SCE_VM_WAIT_ROLE_ACTION;
                return 1;
            }
            return 0;
        }
        case 23u:
        case 210u:
            role_id = pal3_script_s32(instruction->operands[0]);
            value = pal3_script_s32(instruction->operands[1]);
            if (pal3_game_role_set_face_direction(
                    game, role_id, value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 24u:
            if (pal3_game_role_turn_face(
                    game,
                    pal3_script_s32(instruction->operands[0]),
                    pal3_script_s32(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 25u:
            value = pal3_game_team_open(game, assets);
            if (value != 0) {
                pal3_log_u32(
                    PAL3_LOG_SCE "TEAM_OPEN_RESULT=", (u32)-value
                );
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 26u:
            pal3_game_team_close(game);
            return 0;
        case 27u:
            vm->input_enabled =
                instruction->operands[0] != 0u ? 1u : 0u;
            return 0;
        case 28u:
            if (pal3_game_role_set_active(
                    game,
                    assets,
                    pal3_script_s32(instruction->operands[0]),
                    pal3_script_s32(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE_ROLE "ACTIVE=",
                instruction->operands[0]
            );
            pal3_log_u32(
                PAL3_LOG_SCE_ROLE "ACTIVE_STATE=",
                pal3_script_s32(instruction->operands[1]) != 0
            );
            return 0;
        case 29u:
            if (pal3_game_role_set_script(
                    game,
                    pal3_script_s32(instruction->operands[0]),
                    instruction->operands[1]
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 30u:
            role_id = pal3_script_s32(instruction->operands[0]);
            if (pal3_game_camera_focus_role(game, role_id) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 32u:
            if (pal3_game_camera_push_to_distance(
                    game,
                    pal3_script_q16(instruction->operands[0]),
                    pal3_script_ticks(instruction->operands[1]),
                    pal3_script_s32(instruction->operands[2])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            if (pal3_game_camera_animation_active(game)) {
                vm->state = PAL3_SCE_VM_WAIT_CAMERA;
                return 1;
            }
            return 0;
        case 33u:
            if (pal3_game_camera_rotate(
                    game,
                    pal3_script_q16(instruction->operands[0]),
                    pal3_script_q16(instruction->operands[1]),
                    pal3_script_ticks(instruction->operands[2]),
                    pal3_script_s32(instruction->operands[3])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            if (pal3_game_camera_animation_active(game)) {
                vm->state = PAL3_SCE_VM_WAIT_CAMERA;
                return 1;
            }
            return 0;
        case 34u:
            if (pal3_game_camera_move(
                    game,
                    pal3_script_q16(instruction->operands[0]),
                    pal3_script_q16(instruction->operands[1]),
                    pal3_script_q16(instruction->operands[2]),
                    pal3_script_ticks(instruction->operands[3]),
                    pal3_script_s32(instruction->operands[4])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            if (pal3_game_camera_animation_active(game)) {
                vm->state = PAL3_SCE_VM_WAIT_CAMERA;
                return 1;
            }
            return 0;
        case 35u:
            if (pal3_game_camera_orbit(
                    game,
                    pal3_script_q16(instruction->operands[0]),
                    pal3_script_q16(instruction->operands[1]),
                    pal3_script_ticks(instruction->operands[2]),
                    pal3_script_s32(instruction->operands[3])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            if (pal3_game_camera_animation_active(game)) {
                vm->state = PAL3_SCE_VM_WAIT_CAMERA;
                return 1;
            }
            return 0;
        case 37u:
            pal3_game_camera_default(game);
            return 0;
        case 38u:
            if (pal3_game_camera_push(game) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 39u:
            if (pal3_game_camera_pop(game) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 41u:
            if (pal3_game_set_role_attribute(
                    game,
                    assets,
                    pal3_script_s32(instruction->operands[0]),
                    pal3_script_s32(instruction->operands[1]),
                    pal3_script_s32(instruction->operands[2])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 42u:
            value = pal3_script_s32(instruction->operands[0]);
            if (pal3_game_longkui_set_ghost(
                    game, assets, value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 43u:
            role_id = pal3_script_s32(instruction->operands[0]);
            value = pal3_script_s32(instruction->operands[1]);
            if (role_id <= 0 ||
                pal3_game_favor_add(
                    game, (u32)role_id, value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(PAL3_LOG_SCE "FAVOR_ROLE=", (u32)role_id);
            pal3_log_u32(
                PAL3_LOG_SCE "FAVOR_VALUE=",
                (u32)pal3_game_favor_get(game, (u32)role_id)
            );
            return 0;
        case 46u: {
            s32 item_id =
                pal3_script_s32(instruction->operands[0]);
            s32 count =
                pal3_script_s32(instruction->operands[1]);
            if (item_id <= 0 || count <= 0 ||
                pal3_game_inventory_add(
                    game, (u32)item_id, (u32)count
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        }
        case 47u: {
            s32 item_id =
                pal3_script_s32(instruction->operands[0]);
            if (item_id <= 0 ||
                pal3_game_inventory_remove(
                    game, (u32)item_id, 1u
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        }
        case 48u:
            value = pal3_script_s32(instruction->operands[0]);
            if (pal3_game_money_add(game, value) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 49u:
            value = game->money > 0x7fffffffu
                ? 0x7fffffff : (s32)game->money;
            if (pal3_vm_set_variable(
                    vm,
                    frame,
                    (s16)pal3_script_s32(
                        instruction->operands[0]
                    ),
                    value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 50u:
            role_id = pal3_script_s32(instruction->operands[1]);
            value = pal3_game_favor_get(game, (u32)role_id);
            if (role_id <= 0 ||
                pal3_vm_set_variable(
                    vm,
                    frame,
                    (s16)pal3_script_s32(
                        instruction->operands[0]
                    ),
                    value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 52u:
            value = pal3_game_favorite_get(game);
            if (value < 1 ||
                pal3_vm_set_variable(
                    vm,
                    frame,
                    (s16)pal3_script_s32(
                        instruction->operands[0]
                    ),
                    value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 51u: {
            s32 actor_id =
                pal3_script_s32(instruction->operands[0]);
            s32 skill_id =
                pal3_script_s32(instruction->operands[1]);
            int add_result;
            if (actor_id <= 0 || skill_id <= 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            add_result = pal3_game_skill_add(
                game,
                assets,
                (u32)actor_id,
                (u32)skill_id
            );
            if (add_result < 0) {
                pal3_log_u32(
                    PAL3_LOG_SCE PAL3_LOG_SKILL "ADD_RESULT=",
                    (u32)(-add_result)
                );
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        }
        case 54u:
            value = pal3_game_full_role_attribute(
                game,
                assets,
                pal3_script_s32(instruction->operands[0]),
                pal3_script_s32(instruction->operands[1])
            );
            if (value < 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 36u:
            pal3_game_camera_set(
                game,
                pal3_script_q16(instruction->operands[0]),
                pal3_script_q16(instruction->operands[1]),
                pal3_script_q16(instruction->operands[2]),
                pal3_script_q16(instruction->operands[3]),
                pal3_script_q16(instruction->operands[4]),
                pal3_script_q16(instruction->operands[5])
            );
            return 0;
        case 67u: {
            pal3_asset_result_t portrait_result;
            const char *face;
            u32 portrait_start;
            u32 portrait_cache_hit;
            vm->dialog_actor_id =
                pal3_script_s32(instruction->operands[0]);
            face = pal3_script_string(
                frame->script, instruction->operands[1]
            );
            /*
             * T01/T02 contain two retail TJ15 face references, but no TJ15
             * image exists in any licensed archive.  The PC engine treats
             * this stale reference as faceless dialogue; keep that exact
             * compatibility without weakening normal asset validation.
             */
            if (face[0] == 'T' && face[1] == 'J' &&
                face[2] == '1' && face[3] == '5' && face[4] == '\0') {
                vm->dialog_face = 0;
                vm->dialog_face_pending = 0u;
                pal3_log_text(
                    PAL3_LOG_SCE_DIALOG "FACE_RETAIL_NOOP=TJ15"
                );
                return 0;
            }
            vm->dialog_face = face;
            pal3_log_text(PAL3_LOG_SCE_DIALOG "FACE=");
            pal3_log_text(face);
            portrait_cache_hit =
                pal3_asset_find_portrait(assets, face) ? 1u : 0u;
            portrait_start = pal3_platform_time_ms();
            portrait_result = pal3_asset_bundle_load_portrait(
                assets, vm->dialog_face
            );
            pal3_log_u32(
                PAL3_LOG_SCE_DIALOG "FACE_CACHE_HIT=",
                portrait_cache_hit
            );
            pal3_log_u32(
                PAL3_LOG_SCE_DIALOG "FACE_LOAD_MS=",
                pal3_platform_time_ms() - portrait_start
            );
            if (portrait_result != PAL3_ASSET_OK) {
                pal3_log_text(PAL3_LOG_SCE_DIALOG "FACE_FAILED=");
                pal3_log_text(vm->dialog_face);
                pal3_log_u32(
                    PAL3_LOG_SCE_DIALOG "FACE_RESULT=",
                    (u32)portrait_result
                );
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            vm->dialog_script = frame->script;
            vm->dialog_face_right =
                pal3_script_s32(instruction->operands[2]) != 0
                    ? 1u : 0u;
            vm->dialog_face_pending = 1u;
            return 0;
        }
        case 69u:
        case 70u:
        case 81u:
        case 91u:
            pal3_game_fade_start(
                game,
                instruction->opcode == 70u ||
                    instruction->opcode == 91u,
                instruction->opcode == 81u ||
                    instruction->opcode == 91u
            );
            vm->state = PAL3_SCE_VM_WAIT_FADE;
            pal3_log_text(
                instruction->opcode == 70u
                    ? PAL3_LOG_SCE "FADE=IN" : PAL3_LOG_SCE "FADE=OUT"
            );
            return 1;
        case 71u:
            if (pal3_game_role_stop(
                    game, assets,
                    pal3_script_s32(instruction->operands[0])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE_ROLE "STOP=", instruction->operands[0]
            );
            return 0;
        case 72u:
            if (pal3_game_role_emote(
                    game,
                    pal3_script_s32(instruction->operands[0]),
                    (u16)pal3_script_s32(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 74u:
            if (pal3_game_climb_start(
                    game,
                    assets,
                    (u16)pal3_script_s32(
                        instruction->operands[0]
                    ),
                    pal3_script_s32(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE "CLIMB_OBJECT=", instruction->operands[0]
            );
            pal3_log_u32(
                PAL3_LOG_SCE "CLIMB_UP=", instruction->operands[1]
            );
            vm->state = PAL3_SCE_VM_WAIT_CLIMB;
            return 1;
        case 79u:
            if (!audio || pal3_audio_play_sfx(
                    audio,
                    pal3_script_string(
                        frame->script, instruction->operands[0]
                    ),
                    pal3_script_s32(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 80u: {
            u32 monster_ids[6];
            u32 monster_index;
            for (monster_index = 0u;
                 monster_index < 6u;
                 ++monster_index)
                monster_ids[monster_index] =
                    instruction->operands[monster_index];
            /* Retail CombatBoss fights set FightInfo::no-flee. */
            game->combat_flee_disabled = 1u;
            pal3_game_combat_request(
                game, monster_ids
            );
            pal3_log_text(PAL3_LOG_SCE_COMBAT "BOSS=REQUESTED");
            vm->state = PAL3_SCE_VM_WAIT_COMBAT;
            pal3_log_flush();
            return 1;
        }
        case 82u:
            value = pal3_script_s32(instruction->operands[0]);
            if (value <= 0 ||
                pal3_game_combat_set_max_round(
                    game, value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE_COMBAT "MAX_ROUND=", (u32)value
            );
            return 0;
        case 83u:
            pal3_game_combat_set_unbeatable(game, 1);
            return 0;
        case 85u:
            if (pal3_game_object_set_active(
                    game,
                    (u16)pal3_script_s32(instruction->operands[0]),
                    pal3_script_s32(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE "OBJECT_ACTIVE=",
                instruction->operands[0]
            );
            pal3_log_u32(
                PAL3_LOG_SCE "OBJECT_ACTIVE_STATE=",
                pal3_script_s32(instruction->operands[1]) != 0
            );
            return 0;
        case 86u: {
            const char *caption = pal3_script_string(
                frame->script, instruction->operands[0]
            );
            s32 seconds =
                pal3_script_s32(instruction->operands[1]);
            if (seconds <= 0 || seconds > 120 ||
                pal3_caption_asset_name(
                    vm->caption_name, caption
                ) != 0 ||
                pal3_asset_bundle_load_portrait(
                    assets, vm->caption_name
                ) != PAL3_ASSET_OK) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            vm->caption_ticks = (u32)seconds * 30u;
            vm->caption_touch_latched = 0u;
            vm->state = PAL3_SCE_VM_WAIT_CAPTION;
            return 1;
        }
        case 87u:
            if (pal3_game_object_open_door(
                    game,
                    assets,
                    (u16)pal3_script_s32(instruction->operands[0])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 88u:
            if (pal3_game_hua_ying_set_mode(
                    game,
                    assets,
                    pal3_script_s32(instruction->operands[0])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 89u: {
            int fly_result;
            if (pal3_game_role_set_active(
                    game, assets, 5, 1
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            vm->move_role_id = 5;
            vm->fly_x_q16 =
                pal3_script_q16(instruction->operands[0]);
            vm->fly_y_q16 =
                pal3_script_q16(instruction->operands[1]);
            vm->fly_z_q16 =
                pal3_script_q16(instruction->operands[2]);
            fly_result = pal3_game_role_fly_step(
                game,
                vm->move_role_id,
                vm->fly_x_q16,
                vm->fly_y_q16,
                vm->fly_z_q16
            );
            if (fly_result < 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            if (fly_result == 0) {
                vm->state = PAL3_SCE_VM_WAIT_ROLE_FLY;
                return 1;
            }
            return 0;
        }
        case 90u:
            if (pal3_game_object_move(
                    game,
                    (u16)pal3_script_s32(
                        instruction->operands[0]
                    ),
                    pal3_script_q16(instruction->operands[1]),
                    pal3_script_q16(instruction->operands[2]),
                    pal3_script_q16(instruction->operands[3]),
                    pal3_script_ticks(instruction->operands[4])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 100u: {
            const char *path = pal3_script_string(
                frame->script, instruction->operands[0]
            );
            const pal3_script_shop_disk_t *shop =
                pal3_asset_find_script_shop(frame->script, path);
            u32 item_index;
            if (!shop || shop->item_count == 0u) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            for (item_index = 0u;
                 item_index < shop->item_count;
                 ++item_index) {
                u32 item_id = frame->script->shop_items[
                    shop->first_item + item_index
                ].item_id;
                const pal3_game_item_disk_t *item =
                    pal3_asset_find_game_item(assets, item_id);
                if (!item || item->price <= 0) {
                    pal3_log_u32(
                        PAL3_LOG_SCE_SHOP "BAD_ITEM=", item_id
                    );
                    pal3_vm_error(vm, procedure, instruction);
                    return -1;
                }
            }
            vm->shop = shop;
            vm->shop_script = frame->script;
            vm->shop_mode = PAL3_SCE_SHOP_BUY;
            vm->shop_selection = 0u;
            vm->shop_first = 0u;
            vm->shop_touch_latched = 1u;
            vm->shop_touch_quiet = 0u;
            vm->shop_input_guard_ticks = 40u;
            pal3_shop_set_status(vm, "");
            vm->state = PAL3_SCE_VM_WAIT_SHOP;
            return 1;
        }
        case 101u:
        case 120u:
        case 121u:
        case 122u:
        case 123u:
            value = instruction->opcode == 101u
                ? (s32)pal3_pawnshop_level(game)
                : instruction->opcode == 120u
                ? (s32)game->pawnshop_manage_type
                : instruction->opcode == 121u
                ? (s32)game->pawnshop_period_type
                : instruction->opcode == 122u
                ? (s32)game->pawnshop_accrual_type
                : (s32)game->pawnshop_unhock_type;
            if (pal3_vm_set_variable(
                    vm,
                    frame,
                    (s16)pal3_script_s32(
                        instruction->operands[0]
                    ),
                    value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 102u:
            value = pal3_script_s32(instruction->operands[0]);
            if (value == 0) {
                vm->world_map_script = 0;
                return 0;
            }
            if (value == 13) {
                pal3_asset_result_t script_result;
                pal3_asset_result_t image_result;
                script_result = pal3_asset_bundle_load_script(
                    assets, "BIGMAP", &vm->world_map_script
                );
                image_result = pal3_asset_bundle_load_portrait(
                    assets, "BIGMAP"
                );
                if (script_result != PAL3_ASSET_OK ||
                    image_result != PAL3_ASSET_OK) {
                    pal3_log_u32(
                        PAL3_LOG_SCE_WORLD_MAP "SCRIPT_RESULT=",
                        (u32)script_result
                    );
                    pal3_log_u32(
                        PAL3_LOG_SCE_WORLD_MAP "IMAGE_RESULT=",
                        (u32)image_result
                    );
                    pal3_vm_error(vm, procedure, instruction);
                    return -1;
                }
                value = (s32)pal3_world_map_nth_region(game, 0u);
                vm->world_map_selection =
                    value < (s32)PAL3_WORLD_MAP_REGION_COUNT
                        ? (u8)value : 0xffu;
                vm->world_map_touch_latched = 1u;
                vm->state = PAL3_SCE_VM_WAIT_WORLD_MAP;
                pal3_log_u32(
                    PAL3_LOG_SCE_WORLD_MAP "REGIONS=",
                    pal3_game_world_map_selectable_count(game)
                );
                pal3_log_text(PAL3_LOG_SCE "RENDER_STATE=WORLD_MAP");
                return 1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE "RENDER_STATE_UNSUPPORTED=", (u32)value
            );
            pal3_vm_error(vm, procedure, instruction);
            return -1;
        case 103u:
            value = pal3_script_s32(instruction->operands[0]);
            if (value <= 0 || !pal3_find_procedure(
                    frame->script, (u32)value
                )) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_subgame_begin(
                vm,
                PAL3_SCE_SUBGAME_PAWNSHOP,
                frame->script,
                (u32)value,
                0
            );
            value = pal3_vm_get_global(vm, (s16)-32768);
            pal3_pawnshop_build_stock(
                vm,
                assets,
                game,
                value > 0 ? (u32)value : 0u
            );
            pal3_log_text(PAL3_LOG_SCE "PAWNSHOP=START");
            return 1;
        case 104u:
            if (pal3_asset_bundle_load_portrait(
                    assets, "APPRAISE"
                ) != PAL3_ASSET_OK) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            vm->appraise_result = 0u;
            pal3_subgame_begin(
                vm,
                PAL3_SCE_SUBGAME_APPRAISE,
                frame->script,
                0u,
                0
            );
            pal3_log_text(PAL3_LOG_SCE "APPRAISE=START");
            return 1;
        case 105u:
            if (pal3_asset_bundle_load_portrait(
                    assets, "KILLFLY"
                ) != PAL3_ASSET_OK) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_kill_fly_begin(vm);
            vm->state = PAL3_SCE_VM_WAIT_KILL_FLY;
            pal3_log_text(PAL3_LOG_SCE "KILL_FLY=START");
            pal3_log_u32(
                PAL3_LOG_SCE_KILL_FLY "DURATION_TICKS=",
                PAL3_SCE_KILL_FLY_DURATION_TICKS
            );
            return 1;
        case 106u: {
            pal3_asset_result_t background_result;
            pal3_asset_result_t heads_result;
            u32 slot;
            value = pal3_script_s32(instruction->operands[0]);
            if (value < 0 || value > 3) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            background_result =
                pal3_asset_bundle_load_portrait(
                    assets, "ENCAMPBG"
                );
            heads_result = pal3_asset_bundle_load_portrait(
                assets, "ENCAMPHEADS"
            );
            if (background_result != PAL3_ASSET_OK ||
                heads_result != PAL3_ASSET_OK) {
                pal3_log_u32(
                    PAL3_LOG_SCE_ENCAMP "BACKGROUND_RESULT=",
                    (u32)background_result
                );
                pal3_log_u32(
                    PAL3_LOG_SCE_ENCAMP "HEADS_RESULT=",
                    (u32)heads_result
                );
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            vm->encamp_ticks = 0u;
            vm->encamp_direction = (u8)value;
            vm->encamp_phase = PAL3_ENCAMP_PHASE_SPINNING;
            vm->encamp_pointer_step = 0u;
            vm->encamp_recovery_percent =
                pal3_encamp_recovery_percent(0u);
            vm->encamp_match_role = 0xffu;
            vm->encamp_touch_latched = 1u;
            for (slot = 0u; slot < 4u; ++slot) {
                if (pal3_encamp_refresh_head(
                        vm, game, slot
                    ) != 0) {
                    pal3_vm_error(
                        vm, procedure, instruction
                    );
                    return -1;
                }
            }
            vm->state = PAL3_SCE_VM_WAIT_ENCAMP;
            pal3_log_text(PAL3_LOG_SCE "ENCAMP=START");
            pal3_log_u32(
                PAL3_LOG_SCE_ENCAMP "DIRECTION=",
                vm->encamp_direction
            );
            return 1;
        }
        case 108u:
            if (pal3_vm_set_variable(
                    vm,
                    frame,
                    (s16)pal3_script_s32(
                        instruction->operands[0]
                    ),
                    (s32)vm->appraise_result
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 109u:
            value = pal3_script_s32(instruction->operands[0]);
            if (pal3_game_sword_enable(game, value) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE "SWORD_ENABLED=", game->sword_enabled
            );
            return 0;
        case 110u:
            value = pal3_script_s32(instruction->operands[0]);
            if (pal3_game_justice_book_enable(game, value) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE "JUSTICE_BOOK_ENABLED=",
                game->justice_book_enabled
            );
            return 0;
        case 111u:
            value = pal3_game_compose_learn(
                game,
                (u32)pal3_script_s32(
                    instruction->operands[0]
                )
            );
            if (value < 0) {
                pal3_log_u32(
                    PAL3_LOG_SCE "COMPOSE_RESULT=", (u32)-value
                );
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE "COMPOSE_ITEM=", instruction->operands[0]
            );
            pal3_log_u32(
                PAL3_LOG_SCE "COMPOSE_COUNT=", game->compose_count
            );
            return 0;
        case 112u:
            value = (s32)(1u + (pal3_vm_random_u32(vm) & 1u));
            if (pal3_game_cave_begin(game, assets, value) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 115u:
        {
            const char *movie_name = pal3_script_string(
                frame->script, instruction->operands[0]
            );
            return pal3_vm_movie_begin(vm, audio, movie_name);
        }
        case 116u:
            if (pal3_game_role_set_texture(
                    game,
                    assets,
                    pal3_script_s32(instruction->operands[0]),
                    pal3_script_string(
                        frame->script, instruction->operands[1]
                    )
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_text(PAL3_LOG_SCE_ROLE "TEXTURE=");
            pal3_log_text(
                pal3_script_string(
                    frame->script, instruction->operands[1]
                )
            );
            return 0;
        case 117u:
        case 128u:
            if (pal3_game_world_rotate(
                    game,
                    pal3_script_s32(instruction->operands[0]),
                    pal3_script_s32(instruction->operands[1]),
                    pal3_script_s32(instruction->operands[2]),
                    instruction->opcode == 128u
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 118u:
            if (pal3_game_camera_shake(
                    game,
                    pal3_script_ticks(instruction->operands[0]),
                    pal3_script_q16(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            vm->state = PAL3_SCE_VM_WAIT_CAMERA;
            return 1;
        case 119u: {
            const char *path = pal3_script_string(
                frame->script, instruction->operands[0]
            );
            const pal3_script_rest_disk_t *rest =
                pal3_asset_find_script_rest(frame->script, path);
            u32 enough_procedure_id = instruction->operands[1];
            u32 not_enough_procedure_id =
                instruction->operands[2];
            u32 end_procedure_id = instruction->operands[3];
            int direct_text = enough_procedure_id == 0u &&
                not_enough_procedure_id == 0u &&
                end_procedure_id == 0u;
            int mixed_callbacks =
                (enough_procedure_id == 0u ||
                 not_enough_procedure_id == 0u ||
                 end_procedure_id == 0u) && !direct_text;
            if (!rest ||
                rest->price > 0x7fffffffu ||
                mixed_callbacks ||
                (!direct_text &&
                 (!pal3_find_procedure(
                     frame->script, enough_procedure_id
                 ) ||
                  !pal3_find_procedure(
                      frame->script, not_enough_procedure_id
                  ) ||
                  !pal3_find_procedure(
                      frame->script, end_procedure_id
                  )))) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_rest_clear(vm);
            vm->rest = rest;
            vm->rest_script = frame->script;
            vm->rest_enough_procedure_id =
                enough_procedure_id;
            vm->rest_not_enough_procedure_id =
                not_enough_procedure_id;
            vm->rest_end_procedure_id = end_procedure_id;
            vm->rest_base_depth = vm->stack_depth;
            vm->rest_phase = PAL3_REST_PHASE_PROMPT;
            pal3_rest_format_accept(vm, rest->price);
            vm->dialog_text = pal3_script_string(
                frame->script, rest->prompt_offset
            );
            vm->dialog_script = frame->script;
            vm->dialog_actor_id = (s32)rest->npc_id;
            vm->dialog_kind = 1u;
            vm->dialog_page_index = 0u;
            vm->dialog_timeout_ticks = 0u;
            vm->dialog_timed_result = 0u;
            pal3_dialog_prepare_page(
                vm, &assets->font, vm->dialog_text
            );
            vm->state = PAL3_SCE_VM_WAIT_CONFIRM;
            return 1;
        }
        case 124u:
            if (pal3_game_object_trigger(
                    game,
                    assets,
                    (u16)pal3_script_s32(
                        instruction->operands[0]
                    )
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE "OBJECT_TRIGGER=",
                instruction->operands[0]
            );
            pal3_log_u32(
                PAL3_LOG_SCE "OBJECT_TRIGGER_STATE=",
                game->objects[(u16)pal3_script_s32(
                    instruction->operands[0]
                )].triggered
            );
            pal3_log_u32(
                PAL3_LOG_SCE "OBJECT_TRIGGER_MOVE_TICKS=",
                game->objects[(u16)pal3_script_s32(
                    instruction->operands[0]
                )].move_duration_ticks
            );
            pal3_log_flush();
            return 0;
        case 125u:
            if (pal3_game_world_map_region_set(
                    game,
                    (u32)pal3_script_s32(
                        instruction->operands[0]
                    ),
                    pal3_script_s32(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE_WORLD_MAP "REGION=", instruction->operands[0]
            );
            pal3_log_u32(
                PAL3_LOG_SCE_WORLD_MAP "ENABLEMENT=",
                instruction->operands[1]
            );
            return 0;
        case 62u:
        case 68u:
        case 76u:
        case 157u:
            if (instruction->opcode == 68u ||
                instruction->opcode == 157u) {
                vm->dialog_face = 0;
                vm->dialog_face_pending = 0u;
            } else if (!vm->dialog_face_pending) {
                vm->dialog_face = 0;
            }
            vm->dialog_text = pal3_script_string(
                frame->script, instruction->operands[0]
            );
            vm->dialog_script = frame->script;
            vm->dialog_kind = instruction->opcode == 62u
                ? 1u : instruction->opcode == 76u ? 3u : 2u;
            vm->dialog_page_index = 0u;
            vm->dialog_timeout_ticks =
                instruction->opcode == 76u
                    ? PAL3_DIALOG_TIMED_TICKS : 0u;
            vm->dialog_timed_result = 0u;
            pal3_dialog_prepare_page(
                vm, &assets->font, vm->dialog_text
            );
            vm->state = PAL3_SCE_VM_WAIT_CONFIRM;
            pal3_log_text(
                instruction->opcode == 68u ||
                instruction->opcode == 157u
                    ? PAL3_LOG_SCE "NOTE=" : instruction->opcode == 76u
                    ? PAL3_LOG_SCE_DIALOG "TIMED=" : PAL3_LOG_SCE "DIALOG="
            );
            pal3_log_text(vm->dialog_text);
            return 1;
        case 65u: {
            const u8 *list =
                frame->script->constants +
                instruction->operands[0];
            vm->dialog_script = frame->script;
            vm->dialog_option_offset = instruction->operands[0];
            vm->dialog_option_count = pal3_read_u32_le(list);
            if (vm->dialog_option_count == 0u ||
                vm->dialog_option_count > 20u) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            vm->dialog_selection_index = 0u;
            vm->dialog_touch_latched = 1u;
            vm->state = PAL3_SCE_VM_WAIT_SELECTION;
            pal3_log_u32(
                PAL3_LOG_SCE_DIALOG "OPTIONS=", vm->dialog_option_count
            );
            return 1;
        }
        case 66u:
            if (pal3_vm_set_variable(
                    vm,
                    frame,
                    (s16)pal3_script_s32(
                        instruction->operands[0]
                    ),
                    (s32)vm->dialog_selection_result
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            vm->dialog_option_offset = 0u;
            vm->dialog_option_count = 0u;
            vm->dialog_script = 0;
            return 0;
        case 77u:
            if (pal3_vm_set_variable(
                    vm,
                    frame,
                    (s16)pal3_script_s32(
                        instruction->operands[0]
                    ),
                    (s32)vm->dialog_timed_result
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 78u:
            value = pal3_script_s32(instruction->operands[0]);
            pal3_vm_fop_push(
                vm,
                value > 0 &&
                pal3_game_inventory_count(
                    game, (u32)value
                ) != 0u
            );
            pal3_log_u32(
                PAL3_LOG_SCE "HAVE_ITEM_ID=",
                value > 0 ? (u32)value : 0u
            );
            return 0;
        case 113u:
            if (pal3_game_hide_fight_begin(game) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_text(PAL3_LOG_SCE "HIDE_FIGHT=START");
            return 0;
        case 159u:
            if (pal3_game_maze_switch_set(
                    game, "M16", "4", 22u, 0
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 63u:
            vm->requested_scene = pal3_script_string(
                frame->script, instruction->operands[0]
            );
            vm->requested_subscene = pal3_script_string(
                frame->script, instruction->operands[1]
            );
            vm->state = PAL3_SCE_VM_WAIT_SCENE;
            pal3_log_text(PAL3_LOG_SCE PAL3_LOG_LOAD "SCENE=");
            pal3_log_text(vm->requested_scene);
            pal3_log_text(PAL3_LOG_SCE PAL3_LOG_LOAD "SUBSCENE=");
            pal3_log_text(vm->requested_subscene);
            return 1;
        case 126u:
            value = pal3_game_maze_switch_get(
                game,
                assets->current_scene,
                pal3_script_string(
                    frame->script, instruction->operands[0]
                ),
                (u16)pal3_script_s32(instruction->operands[1])
            );
            if (pal3_vm_set_variable(
                    vm,
                    frame,
                    (s16)pal3_script_s32(
                        instruction->operands[2]
                    ),
                    value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(PAL3_LOG_SCE "SWITCH_READ=", (u32)value);
            return 0;
        case 107u:
        case 127u:
            value = instruction->opcode == 107u
                ? 2
                : pal3_script_s32(instruction->operands[0]);
            role_id = pal3_script_s32(
                instruction->operands[
                    instruction->opcode == 107u ? 0u : 1u
                ]
            );
            if (value < 0 || value > 2 || role_id <= 0 ||
                (value == 2 &&
                 pal3_asset_bundle_load_portrait(
                     assets, "SKITIME"
                 ) != PAL3_ASSET_OK) ||
                (value < 2 &&
                 pal3_asset_bundle_load_actor_clip(
                     assets,
                     PAL3_SAILING_ACTOR_ID,
                     PAL3_SAILING_ACTOR_ACTION
                 ) != PAL3_ASSET_OK) ||
                pal3_game_sailing_begin(game, (u32)value) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            vm->sailing_active = 1u;
            vm->sailing_transitioning = 0u;
            vm->sailing_callback_procedure_id = (u32)role_id;
            vm->sailing_base_depth = vm->stack_depth;
            if (pal3_sce_vm_request_scene(
                    vm,
                    value == 2 ? "M22" :
                        value == 0 ? "M04" : "M05",
                    value == 2 ? "6" : "1"
                ) != 0) {
                vm->sailing_active = 0u;
                game->sailing_active = 0u;
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_text(
                value == 2 ? PAL3_LOG_SCE "SKI=START" :
                    PAL3_LOG_SCE "SAILING=START"
            );
            pal3_log_u32(
                PAL3_LOG_SCE "SAILING_SEGMENT=", (u32)value
            );
            pal3_log_u32(
                PAL3_LOG_SCE "SAILING_END_PROC=", (u32)role_id
            );
            return 1;
        case 131u:
            pal3_game_combat_set_no_game_over(game, 1);
            pal3_log_text(
                PAL3_LOG_SCE_COMBAT "NOT_GAME_OVER=ENABLED"
            );
            return 0;
        case 132u:
            value = vm->last_combat_result != 0u ? 1 : 0;
            if (pal3_vm_set_variable(
                    vm,
                    frame,
                    (s16)pal3_script_s32(
                        instruction->operands[0]
                    ),
                    value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE_COMBAT "RESULT_VALUE=", (u32)value
            );
            return 0;
        case 133u:
            if (!audio || pal3_audio_play_music(
                    audio,
                    pal3_script_string(
                        frame->script, instruction->operands[0]
                    ),
                    pal3_script_s32(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 134u:
            if (!audio) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_audio_stop_music(audio);
            return 0;
        case 135u:
            if (pal3_game_role_fade_out(
                    game,
                    pal3_script_s32(instruction->operands[0])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 136u:
            if (pal3_game_role_fade_in(
                    game,
                    pal3_script_s32(instruction->operands[0])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 137u:
            value = pal3_script_s32(instruction->operands[0]);
            pal3_vm_fop_push(
                vm,
                value >= 0 &&
                pal3_game_team_member_in_team(
                    game, (u32)value
                )
            );
            return 0;
        case 138u:
            value = pal3_script_s32(instruction->operands[0]);
            if (pal3_game_sword_skill_enable(game, value) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE "SWORD_SKILL_ENABLED=",
                game->sword_skill_enabled
            );
            return 0;
        case 140u:
            value = pal3_script_s32(instruction->operands[0]);
            if (value != 0 && value != 1) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            game->snow_active = (u8)value;
            return 0;
        case 141u:
            value = pal3_script_s32(instruction->operands[0]);
            if (pal3_game_screen_effect_set(
                    game, value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 142u:
            pal3_game_effect_set_position(
                game,
                pal3_script_q16(instruction->operands[0]),
                pal3_script_q16(instruction->operands[1]),
                pal3_script_q16(instruction->operands[2])
            );
            return 0;
        case 143u: {
            const char *effect_sfx;
            pal3_game_effect_play(
                game, assets, instruction->operands[0]
            );
            effect_sfx = pal3_asset_find_effect_sfx_name(
                assets, instruction->operands[0]
            );
            if (effect_sfx)
                (void)pal3_audio_play_sfx(audio, effect_sfx, 1);
            return 0;
        }
        case 144u:
            if (pal3_game_effect_attach_role(
                    game,
                    pal3_script_s32(instruction->operands[0])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 145u:
            role_id = pal3_script_s32(
                instruction->operands[0]
            );
            value = pal3_game_average_level(
                game,
                assets,
                (u32)role_id,
                pal3_script_s32(instruction->operands[1])
            );
            if (role_id < 0 || value < 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 146u:
            value = pal3_script_s32(instruction->operands[0]);
            if (value <= 0 || !pal3_find_procedure(
                    frame->script, (u32)value
                )) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_subgame_begin(
                vm,
                PAL3_SCE_SUBGAME_SMELT,
                frame->script,
                (u32)value,
                0
            );
            pal3_log_text(PAL3_LOG_SCE "SMELT=START");
            return 1;
        case 147u:
            vm->return_to_menu_requested = 1u;
            vm->stack_depth = 0u;
            vm->state = PAL3_SCE_VM_IDLE;
            pal3_log_flush();
            return 1;
        case 148u:
            return 0;
        case 149u:
            if (pal3_sce_vm_cloth_item_count(game) == 0u) {
                pal3_log_text(PAL3_LOG_SCE "CLOTH=NO_ITEM");
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_subgame_begin(
                vm,
                PAL3_SCE_SUBGAME_CLOTH,
                frame->script,
                0u,
                (s16)pal3_script_s32(
                    instruction->operands[0]
                )
            );
            pal3_log_text(PAL3_LOG_SCE "CLOTH=START");
            return 1;
        case 150u:
            /*
             * Q16/1301 is the sole retail use: prefetch Xue Jian's Z12
             * strike before the timed branch, without starting the action.
             */
            if (pal3_script_s32(instruction->operands[0]) != 1 ||
                pal3_asset_bundle_load_actor_clip(
                    assets,
                    104u,
                    pal3_script_string(
                        frame->script, instruction->operands[1]
                    )
                ) != PAL3_ASSET_OK) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 152u:
            value = pal3_script_s32(instruction->operands[0]);
            if (value != 0 && value != 1) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            game->effect_active = (u8)value;
            if (value != 0) {
                game->effect_group_id = 152u;
                game->effect_ticks = 1u;
                game->effect_duration_ticks = 1u;
            }
            return 0;
        case 153u:
            value = pal3_game_full_team_attributes(game, assets);
            if (value < 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE "FULL_TEAM_ATTRIBUTES=", (u32)value
            );
            return 0;
        case 154u:
            if (pal3_asset_bundle_load_portrait(
                    assets, "NAVBEE"
                ) != PAL3_ASSET_OK) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            if (pal3_game_navigation_hint(
                    game,
                    assets,
                    (u32)pal3_script_s32(
                        instruction->operands[0]
                    ),
                    (u32)pal3_script_s32(
                        instruction->operands[1]
                    ),
                    (u32)pal3_script_s32(
                        instruction->operands[2]
                    )
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 155u:
            pal3_game_camera_yaw(
                game,
                pal3_script_q16(instruction->operands[0])
            );
            return 0;
        case 156u:
            if (pal3_game_xuejian_picture_show(game) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 158u:
            value = pal3_script_s32(instruction->operands[0]);
            if (value < 0 ||
                value >= (s32)PAL3_MAX_SCENE_OBJECTS ||
                pal3_game_object_not_load_next(
                    game, (u16)value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 201u: {
            int move_result;
            pal3_game_role_path_cancel(game);
            vm->move_role_id =
                pal3_script_s32(instruction->operands[0]);
            vm->move_nav_x =
                pal3_script_s32(instruction->operands[1]);
            vm->move_nav_z =
                pal3_script_s32(instruction->operands[2]);
            vm->move_mode =
                pal3_script_s32(instruction->operands[3]);
            vm->move_out = 1u;
            if (pal3_game_role_movement_begin(
                    game, assets, vm->move_role_id, vm->move_mode
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            move_result = pal3_game_role_path_out_step(
                game,
                assets,
                vm->move_role_id,
                vm->move_nav_x,
                vm->move_nav_z,
                vm->move_mode
            );
            if (move_result < 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            if (move_result == 0) {
                vm->state = PAL3_SCE_VM_WAIT_ROLE_MOVE;
                return 1;
            }
            vm->move_out = 0u;
            pal3_log_text(PAL3_LOG_SCE_ROLE "PATH_OUT=COMPLETE");
            return 0;
        }
        case 202u:
            if (pal3_game_team_set_member(
                    game,
                    instruction->operands[0],
                    pal3_script_s32(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 203u:
            role_id = pal3_script_s32(instruction->operands[0]);
            value = pal3_script_s32(instruction->operands[1]);
            if (pal3_game_role_set_nav_layer(
                    game, assets, role_id, value
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 204u:
            pal3_game_control_role(
                game,
                pal3_script_s32(instruction->operands[0])
            );
            return 0;
        case 205u:
            if (pal3_game_role_set_overlap(
                    game,
                    pal3_script_s32(instruction->operands[0]),
                    pal3_script_s32(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 206u:
            if (pal3_game_role_scale(
                    game,
                    pal3_script_s32(instruction->operands[0]),
                    pal3_script_q16(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 207u:
            if (pal3_game_role_auto_stand(
                    game,
                    pal3_script_s32(instruction->operands[0]),
                    pal3_script_s32(instruction->operands[1])
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 208u: {
            int move_result;
            vm->move_role_id =
                pal3_script_s32(instruction->operands[0]);
            if (pal3_game_role_move_back_target(
                    game,
                    vm->move_role_id,
                    pal3_script_q16(instruction->operands[1]),
                    &vm->move_world_x_q16,
                    &vm->move_world_z_q16
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            if (pal3_game_role_movement_begin(
                    game, assets, vm->move_role_id, 2
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            move_result = pal3_game_role_move_back_step(
                game,
                assets,
                vm->move_role_id,
                vm->move_world_x_q16,
                vm->move_world_z_q16
            );
            if (move_result < 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE_ROLE "MOVE_BACK_PROC=",
                procedure->procedure_id
            );
            if (move_result == 0) {
                vm->state = PAL3_SCE_VM_WAIT_ROLE_BACK;
                return 1;
            }
            pal3_log_text(PAL3_LOG_SCE_ROLE "MOVE_BACK=COMPLETE");
            return 0;
        }
        case 209u:
            (void)pal3_game_role_face_role(
                game,
                pal3_script_s32(instruction->operands[0]),
                pal3_script_s32(instruction->operands[1])
            );
            return 0;
        case 211u:
            value = pal3_game_team_open(game, assets);
            if (value != 0) {
                pal3_log_u32(
                    PAL3_LOG_SCE "TEAM_OPEN_A_RESULT=", (u32)-value
                );
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 212u:
            pal3_game_team_close(game);
            return 0;
        case 214u:
            value = pal3_game_role_move_to_start(
                game,
                assets,
                pal3_script_s32(instruction->operands[0]),
                pal3_script_s32(instruction->operands[1]),
                pal3_script_s32(instruction->operands[2]),
                pal3_script_s32(instruction->operands[3])
            );
            if (value < 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE_ROLE "MOVE_TO_ROLE=",
                instruction->operands[0]
            );
            pal3_log_u32(
                PAL3_LOG_SCE_ROLE "MOVE_TO_RESULT=", (u32)value
            );
            return 0;
        case 221u:
            if (pal3_game_role_action_stop(
                    game, assets,
                    pal3_script_s32(instruction->operands[0]),
                    0
                ) != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            return 0;
        case 250u:
            pal3_game_camera_follow(
                game,
                pal3_script_s32(instruction->operands[0])
            );
            return 0;
        case 251u:
            value = pal3_game_camera_focus_object(
                game,
                assets,
                (u16)pal3_script_s32(
                    instruction->operands[0]
                )
            );
            if (value != 0) {
                pal3_vm_error(vm, procedure, instruction);
                return -1;
            }
            pal3_log_u32(
                PAL3_LOG_SCE "CAMERA_FOCUS_OBJECT=",
                instruction->operands[0]
            );
            return 0;
        default:
            pal3_vm_error(vm, procedure, instruction);
            return -1;
    }
}

void pal3_sce_vm_init(
    pal3_sce_vm_t *vm, const pal3_script_asset_t *script
)
{
    if (!vm)
        return;
    bda_memset(vm, 0, sizeof(*vm));
    vm->script = script;
    vm->state = PAL3_SCE_VM_IDLE;
    vm->input_enabled = 1u;
    vm->rng_state = 0x50414c33u;
    pal3_movie_init(&vm->movie);
}

void pal3_sce_vm_shutdown(pal3_sce_vm_t *vm)
{
    if (!vm)
        return;
    pal3_movie_close(&vm->movie);
}

int pal3_sce_vm_set_script(
    pal3_sce_vm_t *vm, const pal3_script_asset_t *script
)
{
    if (!vm || !script)
        return -1;
    if (vm->stack_depth != 0u &&
        vm->state != PAL3_SCE_VM_WAIT_SCENE)
        return -2;
    vm->script = script;
    return 0;
}

int pal3_sce_vm_request_scene(
    pal3_sce_vm_t *vm,
    const char *scene_name,
    const char *subscene_name
)
{
    if (!vm || !scene_name || !subscene_name ||
        scene_name[0] == '\0' || subscene_name[0] == '\0' ||
        vm->state != PAL3_SCE_VM_RUNNING ||
        vm->stack_depth == 0u)
        return -1;
    vm->requested_scene = scene_name;
    vm->requested_subscene = subscene_name;
    vm->state = PAL3_SCE_VM_WAIT_SCENE;
    pal3_log_text(PAL3_LOG_SCE PAL3_LOG_LOAD "SCENE=");
    pal3_log_text(scene_name);
    pal3_log_text(PAL3_LOG_SCE PAL3_LOG_LOAD "SUBSCENE=");
    pal3_log_text(subscene_name);
    return 0;
}

int pal3_sce_vm_uses_script(
    const pal3_sce_vm_t *vm,
    const pal3_script_asset_t *script
)
{
    u32 index;
    if (!vm || !script)
        return 0;
    if (vm->dialog_script == script ||
        vm->rest_script == script ||
        vm->world_map_script == script ||
        vm->shop_script == script ||
        vm->subgame_script == script)
        return 1;
    for (index = 0u; index < vm->stack_depth; ++index) {
        if (vm->stack[index].script == script)
            return 1;
    }
    return 0;
}

int pal3_sce_vm_set_global(
    pal3_sce_vm_t *vm, s16 id, s32 value
)
{
    if (!vm || vm->stack_depth != 0u ||
        vm->state == PAL3_SCE_VM_RUNNING ||
        vm->state == PAL3_SCE_VM_WAIT_TICKS ||
        vm->state == PAL3_SCE_VM_WAIT_CONFIRM ||
        vm->state == PAL3_SCE_VM_WAIT_SCENE ||
        vm->state == PAL3_SCE_VM_WAIT_ROLE_MOVE ||
        vm->state == PAL3_SCE_VM_WAIT_ROLE_BACK ||
        vm->state == PAL3_SCE_VM_WAIT_ROLE_FLY ||
        vm->state == PAL3_SCE_VM_WAIT_ROLE_ACTION ||
        vm->state == PAL3_SCE_VM_WAIT_SELECTION ||
        vm->state == PAL3_SCE_VM_WAIT_FADE ||
        vm->state == PAL3_SCE_VM_WAIT_CAMERA ||
        vm->state == PAL3_SCE_VM_WAIT_CLIMB ||
        vm->state == PAL3_SCE_VM_WAIT_COMBAT ||
        vm->state == PAL3_SCE_VM_WAIT_WORLD_MAP ||
        vm->state == PAL3_SCE_VM_WAIT_SAILING ||
        vm->state == PAL3_SCE_VM_WAIT_ENCAMP ||
        vm->state == PAL3_SCE_VM_WAIT_SHOP ||
        vm->state == PAL3_SCE_VM_WAIT_MOVIE ||
        vm->state == PAL3_SCE_VM_WAIT_CAPTION ||
        vm->state == PAL3_SCE_VM_WAIT_KILL_FLY ||
        vm->state == PAL3_SCE_VM_WAIT_SUBGAME)
        return -1;
    return pal3_vm_store_global(vm, id, value);
}

s32 pal3_sce_vm_global_value(
    const pal3_sce_vm_t *vm, s16 id
)
{
    return pal3_vm_get_global(vm, id);
}

int pal3_sce_vm_start(pal3_sce_vm_t *vm, u32 procedure_id)
{
    const pal3_script_procedure_disk_t *procedure;
    if (!vm || !vm->script ||
        vm->state == PAL3_SCE_VM_ERROR ||
        vm->state == PAL3_SCE_VM_WAIT_SCENE ||
        vm->stack_depth != 0u)
        return -1;
    procedure = pal3_find_procedure(vm->script, procedure_id);
    if (!procedure)
        return -2;
    pal3_dialog_clear(vm);
    pal3_rest_clear(vm);
    vm->shop = 0;
    vm->shop_script = 0;
    vm->shop_status_ticks = 0u;
    vm->shop_status[0] = '\0';
    vm->subgame = PAL3_SCE_SUBGAME_NONE;
    vm->subgame_script = 0;
    vm->subgame_callback_procedure_id = 0u;
    vm->subgame_status_ticks = 0u;
    vm->subgame_status[0] = '\0';
    vm->caption_ticks = 0u;
    vm->caption_name[0] = '\0';
    vm->return_to_menu_requested = 0u;
    vm->requested_scene = 0;
    vm->requested_subscene = 0;
    vm->state = PAL3_SCE_VM_RUNNING;
    if (pal3_vm_push_frame(vm, vm->script, procedure) != 0) {
        pal3_vm_error(vm, procedure, 0);
        return -3;
    }
    return 0;
}

int pal3_sce_vm_play_movie(
    pal3_sce_vm_t *vm, pal3_audio_t *audio, const char *name
)
{
    if (!vm || !name || name[0] == '\0' ||
        vm->state != PAL3_SCE_VM_IDLE || vm->stack_depth != 0u)
        return -1;
    return pal3_vm_movie_begin(vm, audio, name);
}

void __attribute__((optimize("Os", "no-inline-functions")))
pal3_sce_vm_update(
    pal3_sce_vm_t *vm,
    pal3_asset_bundle_t *assets,
    pal3_game_t *game,
    pal3_audio_t *audio,
    const pal3_input_state_t *input
)
{
    u32 budget = PAL3_SCE_TICK_BUDGET;
    if (!vm || !assets || !game)
        return;
    if (vm->state == PAL3_SCE_VM_ERROR ||
        vm->state == PAL3_SCE_VM_WAIT_SCENE ||
        vm->state == PAL3_SCE_VM_WAIT_COMBAT ||
        vm->state == PAL3_SCE_VM_IDLE)
        return;
    if (vm->state == PAL3_SCE_VM_WAIT_TICKS) {
        if (vm->wait_ticks != 0u)
            --vm->wait_ticks;
        if (vm->wait_ticks != 0u)
            return;
        vm->state = PAL3_SCE_VM_RUNNING;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_CAPTION) {
        int skip = 0;
        if (input) {
            if (!input->pointer_down)
                vm->caption_touch_latched = 0u;
            if (input->pointer_down &&
                !vm->caption_touch_latched) {
                vm->caption_touch_latched = 1u;
                skip = 1;
            } else if (
                input->pressed &
                (PAL3_ACTION_CONFIRM | PAL3_ACTION_CANCEL)
            ) {
                skip = 1;
            }
        }
        if (!skip && vm->caption_ticks != 0u)
            --vm->caption_ticks;
        if (!skip && vm->caption_ticks != 0u)
            return;
        vm->caption_name[0] = '\0';
        vm->state = PAL3_SCE_VM_RUNNING;
        pal3_log_text(
            skip
                ? PAL3_LOG_SCE "CAPTION=SKIPPED"
                : PAL3_LOG_SCE "CAPTION=COMPLETE"
        );
    }
    if (vm->state == PAL3_SCE_VM_WAIT_MOVIE) {
        if (!pal3_vm_movie_wait_update(vm, audio, input))
            return;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_FADE) {
        const pal3_script_procedure_disk_t *procedure;
        int restored;
        if (pal3_game_fade_active(game))
            return;
        pal3_log_text(PAL3_LOG_SCE "FADE=COMPLETE");
        if (vm->rest_phase == PAL3_REST_PHASE_FADE_OUT) {
            restored = pal3_game_full_team_attributes(game, assets);
            if (restored < 0) {
                pal3_vm_error(vm, 0, 0);
                return;
            }
            pal3_log_u32(
                PAL3_LOG_SCE_REST "RESTORED=", (u32)restored
            );
            pal3_game_fade_start(game, 1, 0);
            vm->rest_phase = PAL3_REST_PHASE_FADE_IN;
            pal3_log_text(PAL3_LOG_SCE_REST "FADE=IN");
            return;
        }
        if (vm->rest_phase == PAL3_REST_PHASE_FADE_IN) {
            if (vm->rest_end_procedure_id == 0u) {
                vm->rest_phase = PAL3_REST_PHASE_END_CALLBACK;
                vm->dialog_text = pal3_script_string(
                    vm->rest_script, vm->rest->end_offset
                );
                vm->dialog_script = vm->rest_script;
                vm->dialog_actor_id = (s32)vm->rest->npc_id;
                vm->dialog_kind = 1u;
                vm->dialog_page_index = 0u;
                vm->dialog_timeout_ticks = 0u;
                vm->dialog_timed_result = 0u;
                pal3_dialog_prepare_page(
                    vm, &assets->font, vm->dialog_text
                );
                vm->state = PAL3_SCE_VM_WAIT_CONFIRM;
                return;
            }
            procedure = pal3_find_procedure(
                vm->rest_script, vm->rest_end_procedure_id
            );
            if (!procedure ||
                pal3_vm_push_frame(
                    vm, vm->rest_script, procedure
                ) != 0) {
                pal3_vm_error(vm, procedure, 0);
                return;
            }
            vm->rest_phase = PAL3_REST_PHASE_END_CALLBACK;
        }
        vm->state = PAL3_SCE_VM_RUNNING;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_CAMERA) {
        if (pal3_game_camera_animation_active(game))
            return;
        vm->state = PAL3_SCE_VM_RUNNING;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_CLIMB) {
        if (pal3_game_climb_active(game))
            return;
        vm->state = PAL3_SCE_VM_RUNNING;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_ROLE_ACTION) {
        if (vm->wait_ticks != 0u)
            --vm->wait_ticks;
        if (vm->wait_ticks != 0u)
            return;
        vm->state = PAL3_SCE_VM_RUNNING;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_ROLE_MOVE) {
        int move_result = vm->move_out
            ? pal3_game_role_path_out_step(
                game,
                assets,
                vm->move_role_id,
                vm->move_nav_x,
                vm->move_nav_z,
                vm->move_mode
            )
            : pal3_game_role_path_step(
                game,
                assets,
                vm->move_role_id,
                vm->move_nav_x,
                vm->move_nav_z,
                vm->move_mode
            );
        if (move_result < 0) {
            const pal3_sce_frame_t *frame =
                vm->stack_depth != 0u
                    ? &vm->stack[vm->stack_depth - 1u] : 0;
            pal3_vm_error(
                vm, frame ? frame->procedure : 0, 0
            );
            return;
        }
        if (move_result == 0)
            return;
        pal3_log_text(
            vm->move_out
                ? PAL3_LOG_SCE_ROLE "PATH_OUT=COMPLETE"
                : PAL3_LOG_SCE_ROLE "PATH=COMPLETE"
        );
        vm->move_out = 0u;
        vm->state = PAL3_SCE_VM_RUNNING;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_ROLE_BACK) {
        int move_result = pal3_game_role_move_back_step(
            game,
            assets,
            vm->move_role_id,
            vm->move_world_x_q16,
            vm->move_world_z_q16
        );
        if (move_result < 0) {
            const pal3_sce_frame_t *frame =
                vm->stack_depth != 0u
                    ? &vm->stack[vm->stack_depth - 1u] : 0;
            pal3_vm_error(
                vm, frame ? frame->procedure : 0, 0
            );
            return;
        }
        if (move_result == 0)
            return;
        pal3_log_text(PAL3_LOG_SCE_ROLE "MOVE_BACK=COMPLETE");
        vm->state = PAL3_SCE_VM_RUNNING;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_ROLE_FLY) {
        int fly_result = pal3_game_role_fly_step(
            game,
            vm->move_role_id,
            vm->fly_x_q16,
            vm->fly_y_q16,
            vm->fly_z_q16
        );
        if (fly_result < 0) {
            const pal3_sce_frame_t *frame =
                vm->stack_depth != 0u
                    ? &vm->stack[vm->stack_depth - 1u] : 0;
            pal3_vm_error(
                vm, frame ? frame->procedure : 0, 0
            );
            return;
        }
        if (fly_result == 0)
            return;
        pal3_log_text(PAL3_LOG_SCE "HY_FLY=COMPLETE");
        vm->state = PAL3_SCE_VM_RUNNING;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_SAILING) {
        if (!game->sailing_reached_exit)
            return;
        if (pal3_sailing_continue(vm, assets, game) != 0) {
            pal3_vm_error(vm, 0, 0);
            return;
        }
    }
    if (vm->state == PAL3_SCE_VM_WAIT_ENCAMP) {
        int activate = 0;
        int touch_activate = 0;
        if (vm->encamp_phase == PAL3_ENCAMP_PHASE_SPINNING) {
            u32 slot;
            ++vm->encamp_ticks;
            vm->encamp_pointer_step = (u8)(
                (vm->encamp_ticks / 2u) %
                PAL3_ENCAMP_POINTER_STEPS
            );
            vm->encamp_recovery_percent =
                pal3_encamp_recovery_percent(
                    vm->encamp_pointer_step
                );
            slot = vm->encamp_ticks % 4u;
            if ((vm->encamp_ticks & 1u) == 0u &&
                pal3_encamp_refresh_head(
                    vm, game, slot
                ) != 0) {
                pal3_vm_error(vm, 0, 0);
                return;
            }
        }
        if (!input)
            return;
        if (!input->pointer_down)
            vm->encamp_touch_latched = 0u;
        if (input->pointer_down &&
            !vm->encamp_touch_latched) {
            vm->encamp_touch_latched = 1u;
            activate = 1;
            touch_activate = 1;
        } else if (input->pressed & PAL3_ACTION_CONFIRM) {
            activate = 1;
        }
        if (activate &&
            vm->encamp_phase ==
                PAL3_ENCAMP_PHASE_SPINNING) {
            s32 match_role =
                vm->encamp_heads[0] ==
                        vm->encamp_heads[1] &&
                    vm->encamp_heads[0] ==
                        vm->encamp_heads[2] &&
                    vm->encamp_heads[0] ==
                        vm->encamp_heads[3]
                    ? (s32)vm->encamp_heads[0] : -1;
            int restored = pal3_game_encamp_apply(
                game,
                assets,
                vm->encamp_recovery_percent,
                match_role
            );
            if (restored < 0) {
                pal3_log_u32(
                    PAL3_LOG_SCE_ENCAMP "APPLY_RESULT=",
                    (u32)-restored
                );
                pal3_vm_error(vm, 0, 0);
                return;
            }
            vm->encamp_match_role = match_role >= 0
                ? (u8)match_role : 0xffu;
            vm->encamp_phase = PAL3_ENCAMP_PHASE_RESULT;
            pal3_log_text(
                touch_activate
                    ? PAL3_LOG_SCE_ENCAMP PAL3_LOG_INPUT "TOUCH_STOP"
                    : PAL3_LOG_SCE_ENCAMP PAL3_LOG_INPUT "PHYSICAL_STOP"
            );
            pal3_log_text(PAL3_LOG_SCE "ENCAMP=STOP");
            pal3_log_u32(
                PAL3_LOG_SCE_ENCAMP "RECOVERY_PERCENT=",
                vm->encamp_recovery_percent
            );
            pal3_log_u32(
                PAL3_LOG_SCE_ENCAMP "RESTORED=", (u32)restored
            );
            pal3_log_u32(
                PAL3_LOG_SCE_ENCAMP "MATCH_ROLE=",
                vm->encamp_match_role
            );
            if (match_role == 0 || match_role == 4)
                pal3_log_text(
                    PAL3_LOG_SCE_ENCAMP "SPECIAL=FULL_ATTRIBUTES"
                );
            else if (match_role > 0)
                pal3_log_text(
                    PAL3_LOG_SCE_ENCAMP "SPECIAL=FAVOR"
                );
            else
                pal3_log_text(PAL3_LOG_SCE_ENCAMP "SPECIAL=NONE");
        } else if (activate &&
                   vm->encamp_phase ==
                       PAL3_ENCAMP_PHASE_RESULT) {
            pal3_log_text(
                touch_activate
                    ? PAL3_LOG_SCE_ENCAMP PAL3_LOG_INPUT "TOUCH_RETURN"
                    : PAL3_LOG_SCE_ENCAMP PAL3_LOG_INPUT "PHYSICAL_RETURN"
            );
            pal3_log_text(PAL3_LOG_SCE "ENCAMP=COMPLETE");
            vm->encamp_phase = 0u;
            vm->state = PAL3_SCE_VM_RUNNING;
        }
        if (vm->state == PAL3_SCE_VM_WAIT_ENCAMP)
            return;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_KILL_FLY) {
        int swatted = 0;
        pal3_kill_fly_move_targets(vm);
        if (vm->kill_fly_net_ticks != 0u)
            --vm->kill_fly_net_ticks;
        if (vm->kill_fly_spawn_ticks != 0u)
            --vm->kill_fly_spawn_ticks;
        if (vm->kill_fly_spawn_ticks == 0u) {
            (void)pal3_kill_fly_spawn(vm);
            vm->kill_fly_spawn_ticks = (u8)(
                12u + pal3_vm_random_u32(vm) % 19u
            );
        }
        ++vm->kill_fly_ticks;
        if (input && (
                input->pressed &
                (PAL3_ACTION_CANCEL | PAL3_ACTION_MENU)
            )) {
            pal3_log_text(
                input->pointer_down
                    ? PAL3_LOG_SCE_KILL_FLY PAL3_LOG_INPUT "TOUCH_END"
                    : PAL3_LOG_SCE_KILL_FLY PAL3_LOG_INPUT "PHYSICAL_END"
            );
            pal3_kill_fly_complete(vm, game, 1);
        } else if (
            vm->kill_fly_ticks >=
                PAL3_SCE_KILL_FLY_DURATION_TICKS
        ) {
            pal3_kill_fly_complete(vm, game, 0);
        } else if (input) {
            if (
                !input->pointer_down ||
                input->pointer_y >= 176u
            ) {
                if (input->held & PAL3_ACTION_LEFT)
                    vm->kill_fly_cursor_x -= 3;
                if (input->held & PAL3_ACTION_RIGHT)
                    vm->kill_fly_cursor_x += 3;
                if (input->held & PAL3_ACTION_UP)
                    vm->kill_fly_cursor_y -= 3;
                if (input->held & PAL3_ACTION_DOWN)
                    vm->kill_fly_cursor_y += 3;
            }
            if (vm->kill_fly_cursor_x < 0)
                vm->kill_fly_cursor_x = 0;
            else if (vm->kill_fly_cursor_x > 319)
                vm->kill_fly_cursor_x = 319;
            if (
                vm->kill_fly_cursor_y <
                PAL3_SCE_KILL_FLY_PLAY_TOP
            )
                vm->kill_fly_cursor_y =
                    PAL3_SCE_KILL_FLY_PLAY_TOP;
            else if (
                vm->kill_fly_cursor_y >=
                PAL3_SCE_KILL_FLY_PLAY_BOTTOM
            )
                vm->kill_fly_cursor_y =
                    PAL3_SCE_KILL_FLY_PLAY_BOTTOM - 1;
            if (!input->pointer_down)
                vm->kill_fly_touch_latched = 0u;
            if (
                input->pointer_down &&
                !vm->kill_fly_touch_latched &&
                input->pointer_y < 176u &&
                !(input->held & (
                    PAL3_ACTION_CONFIRM |
                    PAL3_ACTION_CANCEL |
                    PAL3_ACTION_MENU
                ))
            ) {
                vm->kill_fly_touch_latched = 1u;
                vm->kill_fly_cursor_x =
                    (s16)input->pointer_x;
                vm->kill_fly_cursor_y =
                    (s16)input->pointer_y;
                if (pal3_kill_fly_swat(
                        vm, game, 1
                    ) != 0) {
                    pal3_vm_error(vm, 0, 0);
                    return;
                }
                swatted = 1;
            } else if (input->pointer_down) {
                vm->kill_fly_touch_latched = 1u;
            }
            if (!swatted &&
                (input->pressed & PAL3_ACTION_CONFIRM) &&
                pal3_kill_fly_swat(
                    vm, game, input->pointer_down != 0u
                ) != 0) {
                pal3_vm_error(vm, 0, 0);
                return;
            }
        }
        if (vm->state == PAL3_SCE_VM_WAIT_KILL_FLY)
            return;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_SHOP) {
        u32 count = pal3_sce_vm_shop_item_count(
            vm, assets, game
        );
        int activate = 0;
        if (vm->shop_status_ticks != 0u) {
            --vm->shop_status_ticks;
            if (vm->shop_status_ticks == 0u)
                vm->shop_status[0] = '\0';
        }
        if (!input)
            return;
        if (vm->shop_input_guard_ticks != 0u) {
            --vm->shop_input_guard_ticks;
            return;
        }
        if (!input->pointer_down) {
            if (vm->shop_touch_quiet < 4u)
                ++vm->shop_touch_quiet;
            if (vm->shop_touch_quiet >= 4u)
                vm->shop_touch_latched = 0u;
        } else {
            vm->shop_touch_quiet = 0u;
        }
        if (input->pointer_down) {
            if (!vm->shop_touch_latched) {
                vm->shop_touch_latched = 1u;
                if (input->pointer_y >= 36u &&
                    input->pointer_y < 64u) {
                    if (input->pointer_x < 105u) {
                        pal3_shop_set_mode(
                            vm, assets, game, PAL3_SCE_SHOP_BUY
                        );
                        pal3_log_text(
                            PAL3_LOG_SCE_SHOP PAL3_LOG_INPUT
                                "TOUCH_BUY_TAB"
                        );
                    } else if (input->pointer_x < 210u) {
                        pal3_shop_set_mode(
                            vm, assets, game, PAL3_SCE_SHOP_SELL
                        );
                        pal3_log_text(
                            PAL3_LOG_SCE_SHOP PAL3_LOG_INPUT
                                "TOUCH_SELL_TAB"
                        );
                    } else {
                        pal3_shop_set_mode(
                            vm, assets, game, PAL3_SCE_SHOP_TALK
                        );
                        pal3_log_text(
                            PAL3_LOG_SCE_SHOP PAL3_LOG_INPUT
                                "TOUCH_CHAT_TAB"
                        );
                    }
                } else if (input->pointer_x < 270u &&
                           input->pointer_y >=
                               PAL3_SCE_SHOP_ROW_TOP &&
                           input->pointer_y <
                               PAL3_SCE_SHOP_ROW_TOP +
                               PAL3_SCE_SHOP_VISIBLE *
                               PAL3_SCE_SHOP_ROW_HEIGHT) {
                    u32 first = pal3_sce_vm_shop_first(
                        vm, assets, game
                    );
                    u32 row = (
                        input->pointer_y -
                        PAL3_SCE_SHOP_ROW_TOP
                    ) / PAL3_SCE_SHOP_ROW_HEIGHT;
                    if (first + row < count)
                        vm->shop_selection =
                            (u8)(first + row);
                } else if (input->pointer_x >= 274u &&
                           input->pointer_y >= 68u &&
                           input->pointer_y < 106u) {
                    pal3_shop_move_selection(
                        vm, assets, game, 0
                    );
                } else if (input->pointer_x >= 274u &&
                           input->pointer_y >= 150u &&
                           input->pointer_y < 190u) {
                    pal3_shop_move_selection(
                        vm, assets, game, 1
                    );
                } else if (input->pointer_y >= 198u &&
                           input->pointer_x < 164u) {
                    activate = 1;
                    pal3_log_text(
                        vm->shop_mode == PAL3_SCE_SHOP_TALK
                            ? PAL3_LOG_SCE_SHOP PAL3_LOG_INPUT
                                "TOUCH_CHAT"
                            : PAL3_LOG_SCE_SHOP PAL3_LOG_INPUT
                                "TOUCH_TRANSACTION"
                    );
                } else if (input->pointer_y >= 198u &&
                           input->pointer_x >= 168u) {
                    pal3_log_text(
                        PAL3_LOG_SCE_SHOP PAL3_LOG_INPUT "TOUCH_CLOSE"
                    );
                    pal3_shop_close(vm);
                }
            }
        } else if (input->pressed & PAL3_ACTION_CANCEL) {
            pal3_log_text(
                PAL3_LOG_SCE_SHOP PAL3_LOG_INPUT "PHYSICAL_CLOSE"
            );
            pal3_shop_close(vm);
        } else if (input->pressed & PAL3_ACTION_LEFT) {
            pal3_shop_set_mode(
                vm, assets, game,
                vm->shop_mode == PAL3_SCE_SHOP_BUY
                    ? PAL3_SCE_SHOP_TALK
                    : (u8)(vm->shop_mode - 1u)
            );
            pal3_log_u32(
                PAL3_LOG_SCE_SHOP "MODE=", vm->shop_mode
            );
        } else if (input->pressed & PAL3_ACTION_RIGHT) {
            pal3_shop_set_mode(
                vm, assets, game,
                (u8)((vm->shop_mode + 1u) % 3u)
            );
            pal3_log_u32(
                PAL3_LOG_SCE_SHOP "MODE=", vm->shop_mode
            );
        } else if (input->pressed & PAL3_ACTION_UP) {
            pal3_shop_move_selection(
                vm, assets, game, 0
            );
        } else if (input->pressed & PAL3_ACTION_DOWN) {
            pal3_shop_move_selection(
                vm, assets, game, 1
            );
        } else if (input->pressed & PAL3_ACTION_CONFIRM) {
            activate = 1;
            pal3_log_text(
                vm->shop_mode == PAL3_SCE_SHOP_TALK
                    ? PAL3_LOG_SCE_SHOP PAL3_LOG_INPUT
                        "PHYSICAL_CHAT"
                    : input->pointer_down
                        ? PAL3_LOG_SCE_SHOP PAL3_LOG_INPUT "TOUCH_ACTION"
                        : PAL3_LOG_SCE_SHOP PAL3_LOG_INPUT
                            "PHYSICAL_TRANSACTION"
            );
        }
        if (activate && vm->state == PAL3_SCE_VM_WAIT_SHOP) {
            int result = vm->shop_mode == PAL3_SCE_SHOP_TALK
                ? pal3_shop_talk(vm)
                : pal3_shop_transact(vm, assets, game);
            if (result < 0) {
                pal3_vm_error(vm, 0, 0);
                return;
            }
        }
        if (vm->state == PAL3_SCE_VM_WAIT_SHOP)
            return;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_SUBGAME) {
        if (vm->subgame_status_ticks != 0u) {
            --vm->subgame_status_ticks;
            if (vm->subgame_status_ticks == 0u)
                vm->subgame_status[0] = '\0';
        }
        if (pal3_subgame_handle_input(
                vm, assets, game, input
            ) != 0) {
            pal3_vm_error(vm, 0, 0);
            return;
        }
        if (vm->state == PAL3_SCE_VM_WAIT_SUBGAME)
            return;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_WORLD_MAP) {
        u32 count = pal3_game_world_map_selectable_count(game);
        int activate = 0;
        int touch_activate = 0;
        if (!input)
            return;
        if (!input->pointer_down)
            vm->world_map_touch_latched = 0u;
        if (input->pressed & PAL3_ACTION_CANCEL) {
            vm->world_map_touch_latched = 1u;
            vm->world_map_script = 0;
            vm->state = PAL3_SCE_VM_RUNNING;
            pal3_log_text(
                PAL3_LOG_SCE_WORLD_MAP PAL3_LOG_INPUT "PHYSICAL_CANCEL"
            );
            pal3_log_text(PAL3_LOG_SCE "WORLD_MAP=CLOSED");
        } else if (input->pointer_down &&
                   !vm->world_map_touch_latched &&
                   input->pointer_x >= 244u &&
                   input->pointer_y < 32u) {
            vm->world_map_touch_latched = 1u;
            vm->world_map_script = 0;
            vm->state = PAL3_SCE_VM_RUNNING;
            pal3_log_text(
                PAL3_LOG_SCE_WORLD_MAP PAL3_LOG_INPUT "TOUCH_CLOSE"
            );
            pal3_log_text(PAL3_LOG_SCE "WORLD_MAP=CLOSED");
        } else if (count == 0u) {
            if (input->pressed & PAL3_ACTION_CONFIRM) {
                vm->world_map_script = 0;
                vm->state = PAL3_SCE_VM_RUNNING;
                pal3_log_text(PAL3_LOG_SCE "WORLD_MAP=UNAVAILABLE");
            }
        } else if (input->pressed &
                   (PAL3_ACTION_UP | PAL3_ACTION_LEFT)) {
            u32 ordinal = pal3_world_map_region_ordinal(
                game, vm->world_map_selection
            );
            ordinal = ordinal == 0u ? count - 1u : ordinal - 1u;
            vm->world_map_selection = (u8)
                pal3_world_map_nth_region(game, ordinal);
        } else if (input->pressed &
                   (PAL3_ACTION_DOWN | PAL3_ACTION_RIGHT)) {
            u32 ordinal = pal3_world_map_region_ordinal(
                game, vm->world_map_selection
            );
            ordinal = (ordinal + 1u) % count;
            vm->world_map_selection = (u8)
                pal3_world_map_nth_region(game, ordinal);
        } else if (input->pointer_down &&
                   !vm->world_map_touch_latched &&
                   input->pointer_x >=
                       PAL3_SCE_WORLD_MAP_PANEL_LEFT &&
                   input->pointer_y >=
                       PAL3_SCE_WORLD_MAP_ROW_TOP &&
                   input->pointer_y <
                       PAL3_SCE_WORLD_MAP_ROW_TOP +
                       PAL3_SCE_WORLD_MAP_VISIBLE *
                       PAL3_SCE_WORLD_MAP_ROW_HEIGHT) {
            u32 first = pal3_sce_vm_world_map_first(vm, game);
            u32 row = (
                input->pointer_y - PAL3_SCE_WORLD_MAP_ROW_TOP
            ) / PAL3_SCE_WORLD_MAP_ROW_HEIGHT;
            u32 region = pal3_world_map_nth_region(
                game, first + row
            );
            vm->world_map_touch_latched = 1u;
            if (region < PAL3_WORLD_MAP_REGION_COUNT) {
                vm->world_map_selection = (u8)region;
                activate = 1;
                touch_activate = 1;
            }
        } else if (input->pressed & PAL3_ACTION_CONFIRM) {
            activate = 1;
        }
        if (activate) {
            const pal3_script_procedure_disk_t *destination =
                pal3_find_procedure(
                    vm->world_map_script,
                    100u + vm->world_map_selection
                );
            if (!destination ||
                pal3_vm_push_frame(
                    vm, vm->world_map_script, destination
                ) != 0) {
                pal3_vm_error(vm, destination, 0);
                return;
            }
            if (audio)
                pal3_audio_stop_music(audio);
            pal3_log_text(
                touch_activate
                    ? PAL3_LOG_SCE_WORLD_MAP PAL3_LOG_INPUT "TOUCH_SELECT"
                    : PAL3_LOG_SCE_WORLD_MAP PAL3_LOG_INPUT
                        "PHYSICAL_CONFIRM"
            );
            pal3_log_u32(
                PAL3_LOG_SCE_WORLD_MAP "SELECTION=",
                vm->world_map_selection
            );
            vm->world_map_script = 0;
            vm->state = PAL3_SCE_VM_RUNNING;
        }
        if (vm->state == PAL3_SCE_VM_WAIT_WORLD_MAP)
            return;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_SELECTION) {
        u32 first = pal3_sce_vm_selection_first(vm);
        if (!input)
            return;
        if (!input->pointer_down)
            vm->dialog_touch_latched = 0u;
        if (input->pointer_down && !vm->dialog_touch_latched &&
            input->pointer_x >= PAL3_SCE_SELECTION_LEFT &&
            input->pointer_x < PAL3_SCE_SELECTION_RIGHT &&
            input->pointer_y >= PAL3_SCE_SELECTION_TOP &&
            input->pointer_y < PAL3_SCE_SELECTION_TOP +
                PAL3_SCE_SELECTION_VISIBLE *
                PAL3_SCE_SELECTION_ROW_HEIGHT) {
            u32 selected = first +
                (input->pointer_y - PAL3_SCE_SELECTION_TOP) /
                PAL3_SCE_SELECTION_ROW_HEIGHT;
            vm->dialog_touch_latched = 1u;
            if (selected < vm->dialog_option_count) {
                vm->dialog_selection_index = (u8)selected;
                vm->dialog_selection_result = (u8)selected;
                pal3_log_u32(
                    PAL3_LOG_SCE_DIALOG "SELECTION=", selected
                );
                if (vm->rest_phase ==
                    PAL3_REST_PHASE_SELECT) {
                    if (pal3_rest_select(
                            vm, game, selected
                        ) != 0) {
                        pal3_vm_error(vm, 0, 0);
                        return;
                    }
                } else {
                    vm->state = PAL3_SCE_VM_RUNNING;
                }
            }
        } else if (input->pressed & PAL3_ACTION_UP) {
            vm->dialog_selection_index =
                vm->dialog_selection_index == 0u
                    ? (u8)(vm->dialog_option_count - 1u)
                    : (u8)(vm->dialog_selection_index - 1u);
        } else if (input->pressed & PAL3_ACTION_DOWN) {
            vm->dialog_selection_index = (u8)(
                (vm->dialog_selection_index + 1u) %
                vm->dialog_option_count
            );
        } else if (input->pressed & PAL3_ACTION_CONFIRM) {
            vm->dialog_selection_result =
                vm->dialog_selection_index;
            pal3_log_u32(
                PAL3_LOG_SCE_DIALOG "SELECTION=",
                vm->dialog_selection_result
            );
            if (vm->rest_phase == PAL3_REST_PHASE_SELECT) {
                if (pal3_rest_select(
                        vm,
                        game,
                        vm->dialog_selection_result
                    ) != 0) {
                    pal3_vm_error(vm, 0, 0);
                    return;
                }
            } else {
                vm->state = PAL3_SCE_VM_RUNNING;
            }
        } else if (
            (input->pressed & PAL3_ACTION_CANCEL) &&
            vm->rest_phase == PAL3_REST_PHASE_SELECT
        ) {
            vm->dialog_selection_result = 1u;
            pal3_log_u32(PAL3_LOG_SCE_DIALOG "SELECTION=", 1u);
            if (pal3_rest_select(vm, game, 1u) != 0) {
                pal3_vm_error(vm, 0, 0);
                return;
            }
        }
        if (vm->state == PAL3_SCE_VM_WAIT_SELECTION)
            return;
    }
    if (vm->state == PAL3_SCE_VM_WAIT_CONFIRM) {
        int confirmed = input &&
            (input->pressed & PAL3_ACTION_CONFIRM) != 0u;
        if (vm->dialog_kind == 3u &&
            vm->dialog_timeout_ticks != 0u)
            --vm->dialog_timeout_ticks;
        if (!confirmed &&
            !(vm->dialog_kind == 3u &&
              vm->dialog_timeout_ticks == 0u))
            return;
        if (confirmed) {
            const char *next = pal3_dialog_next_page(
                vm, &assets->font, vm->dialog_page
            );
            vm->dialog_timed_result = 1u;
            if (next) {
                ++vm->dialog_page_index;
                pal3_dialog_prepare_page(
                    vm, &assets->font, next
                );
                pal3_log_u32(
                    PAL3_LOG_SCE_DIALOG "PAGE=", vm->dialog_page_index
                );
                return;
            }
        }
        pal3_dialog_clear(vm);
        if (vm->rest_phase == PAL3_REST_PHASE_PROMPT) {
            vm->dialog_option_count = 2u;
            vm->dialog_selection_index = 0u;
            vm->dialog_selection_result = 0u;
            vm->dialog_touch_latched = 1u;
            vm->rest_phase = PAL3_REST_PHASE_SELECT;
            vm->state = PAL3_SCE_VM_WAIT_SELECTION;
            return;
        }
        if (vm->rest_enough_procedure_id == 0u) {
            if (vm->rest_phase ==
                PAL3_REST_PHASE_NOT_ENOUGH_CALLBACK) {
                pal3_log_text(
                    PAL3_LOG_SCE_REST "NOT_ENOUGH=COMPLETE"
                );
                pal3_rest_clear(vm);
                vm->state = PAL3_SCE_VM_RUNNING;
                return;
            }
            if (vm->rest_phase ==
                PAL3_REST_PHASE_ENOUGH_CALLBACK) {
                pal3_game_fade_start(game, 0, 0);
                vm->rest_phase = PAL3_REST_PHASE_FADE_OUT;
                vm->state = PAL3_SCE_VM_WAIT_FADE;
                pal3_log_text(PAL3_LOG_SCE_REST "FADE=OUT");
                return;
            }
            if (vm->rest_phase == PAL3_REST_PHASE_END_CALLBACK) {
                pal3_log_text(PAL3_LOG_SCE_REST "END=COMPLETE");
                pal3_rest_clear(vm);
                vm->state = PAL3_SCE_VM_RUNNING;
                return;
            }
        }
        vm->state = PAL3_SCE_VM_RUNNING;
    }
    while (budget-- != 0u &&
           vm->state == PAL3_SCE_VM_RUNNING) {
        pal3_sce_frame_t *frame;
        const pal3_script_instruction_disk_t *instruction;
        if (vm->stack_depth == 0u) {
            pal3_dialog_clear(vm);
            vm->state = PAL3_SCE_VM_IDLE;
            return;
        }
        frame = &vm->stack[vm->stack_depth - 1u];
        if (frame->instruction_index >=
            frame->procedure->instruction_count) {
            vm->last_procedure_id =
                frame->procedure->procedure_id;
            pal3_log_u32(
                PAL3_LOG_SCE "PROC_COMPLETE=", vm->last_procedure_id
            );
            ++vm->completed_procedures;
            --vm->stack_depth;
            if (vm->stack_depth == vm->rest_base_depth) {
                if (vm->rest_phase ==
                    PAL3_REST_PHASE_NOT_ENOUGH_CALLBACK) {
                    pal3_log_text(
                        PAL3_LOG_SCE_REST "NOT_ENOUGH=COMPLETE"
                    );
                    pal3_rest_clear(vm);
                } else if (vm->rest_phase ==
                           PAL3_REST_PHASE_ENOUGH_CALLBACK) {
                    pal3_game_fade_start(game, 0, 0);
                    vm->rest_phase =
                        PAL3_REST_PHASE_FADE_OUT;
                    vm->state = PAL3_SCE_VM_WAIT_FADE;
                    pal3_log_text(PAL3_LOG_SCE_REST "FADE=OUT");
                    return;
                } else if (vm->rest_phase ==
                           PAL3_REST_PHASE_END_CALLBACK) {
                    pal3_log_text(PAL3_LOG_SCE_REST "END=COMPLETE");
                    pal3_rest_clear(vm);
                }
            }
            if (vm->sailing_active &&
                vm->sailing_transitioning &&
                vm->stack_depth == vm->sailing_base_depth) {
                vm->sailing_transitioning = 0u;
                vm->state = PAL3_SCE_VM_WAIT_SAILING;
                pal3_log_text(PAL3_LOG_SCE "SAILING=SUBSCENE_READY");
                return;
            }
            continue;
        }
        instruction = &frame->script->instructions[
            frame->procedure->first_instruction +
            frame->instruction_index
        ];
        ++frame->instruction_index;
        vm->last_procedure_id = frame->procedure->procedure_id;
        vm->last_source_pc = instruction->source_pc;
        vm->last_opcode = instruction->opcode;
        ++vm->executed_instructions;
        if (pal3_vm_execute(
                vm, frame, instruction, assets, game, audio
            ) != 0)
            return;
    }
}

int pal3_sce_vm_blocks_gameplay(const pal3_sce_vm_t *vm)
{
    return vm &&
        vm->state != PAL3_SCE_VM_IDLE &&
        vm->state != PAL3_SCE_VM_WAIT_SAILING;
}

int pal3_sce_vm_has_scene_request(const pal3_sce_vm_t *vm)
{
    return vm && vm->state == PAL3_SCE_VM_WAIT_SCENE &&
        vm->requested_scene && vm->requested_subscene;
}

int pal3_sce_vm_has_menu_request(const pal3_sce_vm_t *vm)
{
    return vm && vm->return_to_menu_requested;
}

int pal3_sce_vm_resume_after_scene(
    pal3_sce_vm_t *vm, u32 initializer_procedure_id
)
{
    const pal3_script_procedure_disk_t *initializer;
    if (!vm || vm->state != PAL3_SCE_VM_WAIT_SCENE)
        return -1;
    vm->requested_scene = 0;
    vm->requested_subscene = 0;
    vm->state = PAL3_SCE_VM_RUNNING;
    if (initializer_procedure_id == 0u) {
        if (vm->sailing_active &&
            !vm->sailing_transitioning) {
            vm->state = PAL3_SCE_VM_WAIT_SAILING;
        }
        return 0;
    }
    initializer = pal3_find_procedure(
        vm->script, initializer_procedure_id
    );
    if (!initializer ||
        pal3_vm_push_frame(
            vm, vm->script, initializer
        ) != 0) {
        pal3_vm_error(vm, initializer, 0);
        return -2;
    }
    pal3_log_u32(
        PAL3_LOG_SCE_SCENE "INITIALIZER=", initializer_procedure_id
    );
    if (vm->sailing_active)
        vm->sailing_transitioning = 1u;
    return 0;
}

int pal3_sce_vm_resume_after_combat(
    pal3_sce_vm_t *vm, pal3_combat_result_t result
)
{
    if (!vm || vm->state != PAL3_SCE_VM_WAIT_COMBAT ||
        result == PAL3_COMBAT_RESULT_NONE)
        return -1;
    pal3_log_u32(
        PAL3_LOG_SCE_COMBAT PAL3_LOG_RESULT, (u32)result
    );
    vm->last_combat_result =
        result == PAL3_COMBAT_RESULT_WIN ? 1u : 0u;
    pal3_log_u32(
        PAL3_LOG_SCE_COMBAT "RESULT_VALUE=",
        vm->last_combat_result
    );
    vm->state = PAL3_SCE_VM_RUNNING;
    return 0;
}

void pal3_sce_vm_fail_scene(pal3_sce_vm_t *vm)
{
    if (!vm || vm->state != PAL3_SCE_VM_WAIT_SCENE)
        return;
    vm->state = PAL3_SCE_VM_ERROR;
    pal3_log_text(PAL3_LOG_SCE "VM=SCENE_LOAD_ERROR");
    pal3_log_u32(PAL3_LOG_SCE_ERROR "PROC=", vm->last_procedure_id);
    pal3_log_u32(PAL3_LOG_SCE_ERROR "PC=", vm->last_source_pc);
    pal3_log_u32(PAL3_LOG_SCE_ERROR "OPCODE=", vm->last_opcode);
}

u32 pal3_sce_vm_selection_first(const pal3_sce_vm_t *vm)
{
    u32 selected;
    if (!vm || vm->dialog_option_count <=
        PAL3_SCE_SELECTION_VISIBLE)
        return 0u;
    selected = vm->dialog_selection_index;
    if (selected + 1u < PAL3_SCE_SELECTION_VISIBLE)
        return 0u;
    if (selected + PAL3_SCE_SELECTION_VISIBLE >
        vm->dialog_option_count)
        return vm->dialog_option_count -
            PAL3_SCE_SELECTION_VISIBLE;
    return selected + 1u - PAL3_SCE_SELECTION_VISIBLE;
}

const char *pal3_sce_vm_selection_text(
    const pal3_sce_vm_t *vm,
    u32 index
)
{
    const u8 *list;
    u32 text_offset;
    if (vm && vm->rest_phase == PAL3_REST_PHASE_SELECT &&
        vm->rest) {
        if (index == 0u)
            return vm->rest_accept_text;
        if (index == 1u)
            return "\xe7\xa6\xbb\xe5\xbc\x80";
        return "";
    }
    if (!vm || !vm->dialog_script ||
        index >= vm->dialog_option_count ||
        vm->dialog_option_offset >=
            vm->dialog_script->constants_size)
        return "";
    list = vm->dialog_script->constants +
        vm->dialog_option_offset;
    text_offset = pal3_read_u32_le(
        list + 4u + index * 8u + 4u
    );
    return pal3_script_string(vm->dialog_script, text_offset);
}
