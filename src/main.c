#include "bda_sdk.h"
#include "pal3_asset.h"
#include "pal3_audio.h"
#include "pal3_config.h"
#include "pal3_frontend.h"
#include "pal3_game_ui.h"
#include "pal3_diagnostics.h"
#include "pal3_game.h"
#include "pal3_input.h"
#include "pal3_memory.h"
#include "pal3_menu.h"
#include "pal3_chest_menu.h"
#include "pal3_movie.h"
#include "pal3_performance.h"
#include "pal3_platform.h"
#include "pal3_renderer.h"
#include "pal3_save.h"
#include "pal3_sce_vm.h"
#ifdef H1PAL3_NATIVE
#include "h1_platform.h"
#include "pal3_clock_control.h"
#define PAL3_PLATFORM_CLOSING() h1pal3_is_closing()
#else
#define PAL3_PLATFORM_CLOSING() 0
#endif

#define PAL3_AUTOTEST_PATH "A:\\PAL3\\AUTOTEST.P3T"
#if PAL3_ACTOR_LOD
static void pal3_lod_audio_pump(void *context)
{pal3_audio_pump((pal3_audio_t *)context);}
#endif
#define PAL3_AUTOTEST_MAGIC 0x31543350u
#define PAL3_AUTOTEST_VERSION 3u
#define PAL3_AUTOTEST_V2_VERSION 2u
#define PAL3_AUTOTEST_V2_SIZE 176u
#define PAL3_AUTOTEST_V1_VERSION 1u
#define PAL3_AUTOTEST_V1_SIZE 160u
#define PAL3_GAMEPLAY_RELEASE_GUARD_MS 2000u
#define PAL3_GAMEPLAY_RELEASE_QUIET_POLLS 20u
#define PAL3_GAMEPLAY_CONFIRM_COOLDOWN_STEPS 90u
#define PAL3_RUN_LOAD_FAILED 50
#define PAL3_RUN_RETURN_TITLE 51
#define PAL3_PERF_WINDOW_MS 2000u

typedef enum pal3_start_mode {
    PAL3_START_AUTOTEST = 0,
    PAL3_START_NEW_GAME = 1,
    PAL3_START_LOAD_GAME = 2
} pal3_start_mode_t;

typedef enum pal3_title_choice {
    PAL3_TITLE_NEW_GAME = 0,
    PAL3_TITLE_LOAD_GAME = 1,
    PAL3_TITLE_EXIT = 4
} pal3_title_choice_t;

typedef enum pal3_new_game_phase {
    PAL3_NEW_GAME_NONE = 0,
    PAL3_NEW_GAME_OPENING = 1,
    PAL3_NEW_GAME_INITIALIZER = 2
} pal3_new_game_phase_t;

typedef struct pal3_autotest_config {
    u32 procedure_id;
    s16 global_id;
    s32 global_value;
    u8 has_global;
    u8 auto_confirm;
    u8 bgm_test;
    u8 has_scene;
    u8 has_party_mask;
    u8 party_mask;
    u8 has_item;
    u8 item_count;
    u8 has_monster_override;
    u8 has_skill;
    u8 skill_level;
    u8 has_hp;
    u8 has_sp;
    u8 has_formation;
    u8 formation_slot;
    u8 has_status;
    u8 has_skill_growth_seed;
    u8 skill_usage_count;
    u8 skill_actor_level;
    u8 has_combat_policy;
    u8 combat_unbeatable;
    u8 combat_no_game_over;
    u8 has_combat_ally_hp;
    u8 has_mp;
    u8 has_combat_party_mask;
    u8 combat_party_mask;
    u8 has_money;
    u8 has_world_map_region;
    u8 world_map_region;
    u8 has_source_pc;
    u8 source_once;
    u16 combat_max_round;
    u16 effect_group_id;
    s32 combat_ally_hp;
    u32 mp_actor_id;
    s32 mp_value;
    u32 followup_procedure_id;
    u32 item_id;
    u32 skill_actor_id;
    u32 skill_id;
    u32 hp_actor_id;
    s32 hp_value;
    u32 sp_actor_id;
    s32 sp_value;
    u32 formation_actor_id;
    u32 status_actor_id;
    u32 status_mask;
    u32 money;
    u32 source_pc;
    u32 monster_ids[PAL3_COMBAT_ENEMY_CAPACITY];
    char scene[8];
    char subscene[8];
    u8 has_player_transform;
    u8 player_nav_layer;
    s16 player_reserved;
    s32 player_x;
    s32 player_z;
    s16 player_facing_x_q15;
    s16 player_facing_z_q15;
    u8 has_rotation;
    u8 rotation;
    u16 rotation_reserved;
} pal3_autotest_config_t;

typedef struct pal3_perf_window {
    u32 start_ms;
    u32 sequence;
    u32 frames;
    u32 logic_ticks_start;
    u32 map_sum;
    u32 map_max;
    u32 actor_sum;
    u32 actor_max;
    u32 ui_sum;
    u32 ui_max;
    u32 dialog_frames;
    u32 dialog_sum;
    u32 dialog_max;
    u32 aa_frames;
    u32 aa_sum;
    u32 aa_max;
    u32 render_sum;
    u32 render_max;
    u32 present_sum;
    u32 present_max;
    u32 total_sum;
    u32 total_max;
    u32 triangle_sum;
    u32 triangle_max;
    u32 sector_sum;
    u32 sector_max;
} pal3_perf_window_t;

static void pal3_log_flush_with_audio(pal3_audio_t *audio)
{
    pal3_audio_pump(audio);
    pal3_log_flush();
    pal3_audio_pump(audio);
}

static void pal3_perf_accumulate(
    pal3_perf_window_t *window,
    const pal3_render_metrics_t *metrics
)
{
    if (!window || !metrics)
        return;
    ++window->frames;
    window->map_sum += metrics->map_ms;
    window->actor_sum += metrics->actor_ms;
    window->ui_sum += metrics->ui_ms;
    window->render_sum += metrics->render_ms;
    window->present_sum += metrics->present_ms;
    window->total_sum += metrics->total_ms;
    window->triangle_sum += metrics->visible_triangles;
    window->sector_sum += metrics->visible_sectors;
    if (metrics->map_ms > window->map_max)
        window->map_max = metrics->map_ms;
    if (metrics->actor_ms > window->actor_max)
        window->actor_max = metrics->actor_ms;
    if (metrics->ui_ms > window->ui_max)
        window->ui_max = metrics->ui_ms;
    if (metrics->dialog_active) {
        ++window->dialog_frames;
        window->dialog_sum += metrics->dialog_ms;
        if (metrics->dialog_ms > window->dialog_max)
            window->dialog_max = metrics->dialog_ms;
    }
    if (metrics->aa_active) {
        ++window->aa_frames;
        window->aa_sum += metrics->aa_ms;
        if (metrics->aa_ms > window->aa_max)
            window->aa_max = metrics->aa_ms;
    }
    if (metrics->render_ms > window->render_max)
        window->render_max = metrics->render_ms;
    if (metrics->present_ms > window->present_max)
        window->present_max = metrics->present_ms;
    if (metrics->total_ms > window->total_max)
        window->total_max = metrics->total_ms;
    if (metrics->visible_triangles > window->triangle_max)
        window->triangle_max = metrics->visible_triangles;
    if (metrics->visible_sectors > window->sector_max)
        window->sector_max = metrics->visible_sectors;
}

static void pal3_perf_emit(
    pal3_perf_window_t *window,
    u32 now,
    const pal3_game_t *game,
    const pal3_sce_vm_t *vm,
    const pal3_menu_t *menu,
    pal3_audio_t *audio
)
{
    u32 elapsed;
    u32 frames;
    u32 next_sequence;
    if (!window || !game || !vm || !menu || !audio ||
        window->frames == 0u)
        return;
    elapsed = now - window->start_ms;
    if (elapsed < PAL3_PERF_WINDOW_MS)
        return;
    frames = window->frames;
    pal3_log_u32("PERF_BEGIN=", window->sequence);
    pal3_log_u32("PERF_WINDOW_MS=", elapsed);
    pal3_log_u32("PERF_LOGIC_TICK_END=", game->logic_ticks);
    pal3_log_u32("PERF_FRAMES=", frames);
    pal3_log_u32(
        "PERF_FPS_X100=", frames * 100000u / elapsed
    );
    pal3_log_u32("PERF_MAP_AVG_MS=", window->map_sum / frames);
    pal3_log_u32("PERF_MAP_MAX_MS=", window->map_max);
    pal3_log_u32("PERF_ROLE_AVG_MS=", window->actor_sum / frames);
    pal3_log_u32("PERF_ROLE_MAX_MS=", window->actor_max);
    pal3_log_u32("PERF_UI_AVG_MS=", window->ui_sum / frames);
    pal3_log_u32("PERF_UI_MAX_MS=", window->ui_max);
    pal3_log_u32("PERF_DIALOG_FRAMES=", window->dialog_frames);
    pal3_log_u32(
        "PERF_DIALOG_AVG_MS=",
        window->dialog_frames != 0u
            ? window->dialog_sum / window->dialog_frames : 0u
    );
    pal3_log_u32("PERF_DIALOG_MAX_MS=", window->dialog_max);
    pal3_log_u32(
        "PERF_AA_ENABLED=", window->aa_frames != 0u ? 1u : 0u
    );
    pal3_log_u32(
        "PERF_AA_AVG_MS=",
        window->aa_frames != 0u
            ? window->aa_sum / window->aa_frames : 0u
    );
    pal3_log_u32("PERF_AA_MAX_MS=", window->aa_max);
    pal3_log_u32(
        "PERF_RENDER_AVG_MS=", window->render_sum / frames
    );
    pal3_log_u32("PERF_RENDER_MAX_MS=", window->render_max);
    pal3_log_u32(
        "PERF_PRESENT_AVG_MS=", window->present_sum / frames
    );
    pal3_log_u32("PERF_PRESENT_MAX_MS=", window->present_max);
    pal3_log_u32(
        "PERF_TOTAL_AVG_MS=", window->total_sum / frames
    );
    pal3_log_u32("PERF_TOTAL_MAX_MS=", window->total_max);
    pal3_log_u32(
        "PERF_TRIANGLES_AVG=", window->triangle_sum / frames
    );
    pal3_log_u32("PERF_TRIANGLES_MAX=", window->triangle_max);
    pal3_log_u32(
        "PERF_SECTORS_AVG=", window->sector_sum / frames
    );
    pal3_log_u32("PERF_SECTORS_MAX=", window->sector_max);
    pal3_log_u32(
        "PERF_LOGIC_TICKS=",
        game->logic_ticks - window->logic_ticks_start
    );
    pal3_log_u32("PERF_SCE_STATE=", vm->state);
    pal3_log_u32("PERF_SCE_PROC=", vm->last_procedure_id);
    pal3_log_u32("PERF_DIALOG_KIND=", vm->dialog_kind);
    pal3_log_u32("PERF_MENU_MODE=", menu->open ? menu->mode : 0u);
    pal3_log_u32("PERF_COMBAT=", game->combat.active);
    pal3_log_u32("PERF_MEM_CURRENT=", pal3_memory_current());
    pal3_log_u32(
        "PERF_MEM_HIGH_WATER=", pal3_memory_high_water()
    );
    pal3_audio_log_perf(audio);
    pal3_log_u32("PERF_END=", window->sequence);
#if !defined(PAL3_DEFER_PERF_LOG) || !PAL3_DEFER_PERF_LOG
    pal3_log_flush_with_audio(audio);
#endif
    next_sequence = window->sequence + 1u;
    bda_memset(window, 0, sizeof(*window));
    window->start_ms = now;
    window->sequence = next_sequence;
    window->logic_ticks_start = game->logic_ticks;
}

static int pal3_play_combat_event_sound(
    pal3_audio_t *audio,
    const pal3_asset_bundle_t *assets,
    const pal3_combat_t *combat
)
{
    const char *name = 0;
    const pal3_combat_effect_disk_t *effect;
    u32 index;
    if (!audio || !assets || !combat)
        return 0;
    if (combat->combo_pending == 1u) {
        if (combat->event_effect_age == 0u) {
            char mixed_name[6] = "cb000";
            mixed_name[2] = (char)('0' + combat->event_id / 100u);
            mixed_name[3] = (char)('0' + combat->event_id / 10u % 10u);
            mixed_name[4] = (char)('0' + combat->event_id % 10u);
            return pal3_audio_play_combo(audio, mixed_name);
        }
        return 0;
    }
    if (combat->event_kind == PAL3_COMBAT_EVENT_ALLY_COMBO &&
        pal3_performance_duration(assets,(u16)combat->event_id))
        return 0;
    effect = pal3_asset_find_combat_effect(assets, combat->event_id);
    if (effect && combat->event_effect_ticks != 0u) {
        for (index = 0u; index < 2u; ++index) {
            u32 wait_ticks =
                ((u32)effect->wait_q4[index] * 30u + 8u) / 16u;
            if (combat->event_effect_age != wait_ticks)
                continue;
            name = pal3_asset_find_effect_sfx_name(
                assets, effect->effect_ids[index]
            );
            if (name)
                break;
        }
    }
    if (!name &&
        combat->event_ticks == PAL3_COMBAT_FEEDBACK_DURATION) {
        if (combat->event_sound == PAL3_COMBAT_RESULT_SOUND_HP)
            name = "wd001";
        else if (combat->event_sound == PAL3_COMBAT_RESULT_SOUND_MP)
            name = "wd002";
        else if (combat->event_sound == PAL3_COMBAT_RESULT_SOUND_HP_MP)
            name = "wd003";
    }
    if (name)
        (void)pal3_audio_play_sfx(audio, name, 1);
    return 0;
}

static void pal3_prepare_combat_result_presentation(
    pal3_audio_t *audio,
    pal3_asset_bundle_t *assets,
    u8 previous_phase,
    u8 previous_page,
    const pal3_combat_t *combat
)
{
    pal3_asset_result_t result;
    if (!audio || !assets || !combat)
        return;
    if (combat->phase != PAL3_COMBAT_PHASE_VICTORY &&
        combat->phase != PAL3_COMBAT_PHASE_DEFEAT)
        return;
    if (previous_phase != combat->phase &&
        !pal3_asset_find_portrait(assets, "RESULTUI")) {
        result = pal3_asset_bundle_load_portrait(
            assets, "RESULTUI"
        );
        pal3_log_u32(
            PAL3_LOG_COMBAT "RESULT_UI=", result
        );
    }
    if (previous_phase != PAL3_COMBAT_PHASE_VICTORY)
        return;
    if (combat->phase == PAL3_COMBAT_PHASE_VICTORY &&
        combat->result_page != previous_page) {
        (void)pal3_audio_play_sfx(
            audio,
            combat->result_page > previous_page
                ? "wa001" : "wa002",
            1
        );
    } else if (combat->result == PAL3_COMBAT_RESULT_WIN) {
        (void)pal3_audio_play_sfx(audio, "wa001", 1);
    }
}

static void pal3_prepare_combat_command_presentation(
    pal3_asset_bundle_t *assets,
    u8 previous_phase,
    const pal3_combat_t *combat
)
{
    pal3_asset_result_t result;
    if (!assets || !combat ||
        combat->phase != PAL3_COMBAT_PHASE_COMMAND ||
        previous_phase == PAL3_COMBAT_PHASE_COMMAND ||
        pal3_asset_find_portrait(assets, "COMBATUI")) {
        return;
    }
    result = pal3_asset_bundle_load_portrait(
        assets, "COMBATUI"
    );
    pal3_log_u32(PAL3_LOG_COMBAT "COMMAND_UI=", result);
}

static void pal3_prepare_combat_list_presentation(
    pal3_asset_bundle_t *assets,
    u8 previous_phase,
    const pal3_combat_t *combat
)
{
    pal3_asset_result_t result;
    int uses_list_art;
    if (!assets || !combat || previous_phase == combat->phase)
        return;
    uses_list_art =
        combat->phase == PAL3_COMBAT_PHASE_ATTACK_TARGET ||
        combat->phase == PAL3_COMBAT_PHASE_SKILL_SELECT ||
        combat->phase == PAL3_COMBAT_PHASE_SKILL_TARGET ||
        combat->phase == PAL3_COMBAT_PHASE_ITEM_SELECT ||
        combat->phase == PAL3_COMBAT_PHASE_ITEM_TARGET;
    if (combat->phase == PAL3_COMBAT_PHASE_AI_CONFIG &&
        !pal3_asset_find_portrait(assets, "COMBATAIUI")) {
        result = pal3_asset_bundle_load_portrait(
            assets, "COMBATAIUI"
        );
        pal3_log_u32(PAL3_LOG_COMBAT "AI_UI=", result);
        return;
    }
    if (!uses_list_art ||
        pal3_asset_find_portrait(assets, "COMBATLISTUI")) {
        return;
    }
    result = pal3_asset_bundle_load_portrait(
        assets, "COMBATLISTUI"
    );
    pal3_log_u32(PAL3_LOG_COMBAT "LIST_UI=", result);
}

#if 0
static int pal3_parse_autotest_named_u32(
    const char *buffer,
    u32 count,
    const char *name,
    u32 *value
)
{
    u32 offset;
    u32 name_length = 0u;
    if (!buffer || !name || !value)
        return 0;
    while (name[name_length] != '\0')
        ++name_length;
    for (offset = 0u;
         offset + name_length < count;
         ++offset) {
        u32 name_index;
        u32 cursor;
        u32 parsed = 0u;
        for (name_index = 0u;
             name_index < name_length;
             ++name_index) {
            if (buffer[offset + name_index] != name[name_index])
                break;
        }
        if (name_index != name_length)
            continue;
        cursor = offset + name_length;
        if (cursor >= count ||
            buffer[cursor] < '0' || buffer[cursor] > '9')
            return 0;
        while (cursor < count &&
               buffer[cursor] >= '0' &&
               buffer[cursor] <= '9') {
            u32 digit = (u32)(buffer[cursor] - '0');
            if (parsed > (0xffffffffu - digit) / 10u)
                return 0;
            parsed = parsed * 10u + digit;
            ++cursor;
        }
        *value = parsed;
        return 1;
    }
    return 0;
}

static int pal3_parse_autotest_s32(
    const char *buffer,
    u32 count,
    u32 *index,
    s32 *value
)
{
    u32 magnitude = 0u;
    int negative = 0;
    int have_digit = 0;
    while (*index < count &&
           (buffer[*index] == ' ' ||
            buffer[*index] == '\t' ||
            buffer[*index] == '\r' ||
            buffer[*index] == '\n'))
        ++*index;
    if (*index < count && buffer[*index] == '-') {
        negative = 1;
        ++*index;
    } else if (*index < count && buffer[*index] == '+') {
        ++*index;
    }
    while (*index < count) {
        char digit = buffer[*index];
        u32 limit = negative ? 0x80000000u : 0x7fffffffu;
        u32 component;
        if (digit < '0' || digit > '9')
            break;
        component = (u32)(digit - '0');
        if (magnitude > (limit - component) / 10u)
            return 0;
        magnitude = magnitude * 10u + component;
        have_digit = 1;
        ++*index;
    }
    if (!have_digit)
        return 0;
    if (negative) {
        *value = magnitude == 0x80000000u
            ? (s32)0x80000000u : -(s32)magnitude;
    } else {
        *value = (s32)magnitude;
    }
    return 1;
}

static int pal3_parse_autotest_name(
    const char *buffer,
    u32 count,
    u32 *index,
    char destination[8]
)
{
    u32 length = 0u;
    while (*index < count &&
           (buffer[*index] == ' ' ||
            buffer[*index] == '\t' ||
            buffer[*index] == '\r' ||
            buffer[*index] == '\n'))
        ++*index;
    while (*index < count) {
        char value = buffer[*index];
        if (value == ' ' || value == '\t' ||
            value == '\r' || value == '\n')
            break;
        if (length >= 7u ||
            !((value >= 'A' && value <= 'Z') ||
              (value >= 'a' && value <= 'z') ||
              (value >= '0' && value <= '9')))
            return 0;
        destination[length++] = value;
        ++*index;
    }
    destination[length] = '\0';
    return length != 0u;
}

static int pal3_read_autotest_config(
    pal3_autotest_config_t *config
)
{
    char buffer[256];
    u32 index = 0u;
    u32 monster_index;
    s32 procedure_id;
    s32 global_id;
    s32 global_value;
    s32 auto_confirm;
    s32 bgm_test;
    s32 followup_procedure_id;
    s32 party_mask;
    s32 item_id;
    s32 item_count;
    s32 skill_actor_id;
    s32 skill_id;
    s32 skill_level;
    s32 hp_actor_id;
    s32 hp_value;
    s32 sp_actor_id;
    s32 sp_value;
    s32 formation_actor_id;
    s32 formation_slot;
    s32 status_actor_id;
    s32 status_mask;
    s32 skill_usage_count;
    s32 skill_actor_level;
    s32 combat_max_round;
    s32 combat_unbeatable;
    s32 combat_no_game_over;
    s32 combat_ally_hp;
    s32 mp_actor_id;
    s32 mp_value;
    s32 combat_party_mask;
    int file = pal3_asset_open_file(PAL3_AUTOTEST_PATH);
    int count;
    if (!config)
        return 0;
    bda_memset(config, 0, sizeof(*config));
    if (!bda_fs_file_is_valid(file))
        return 0;
    count = bda_fs_read_raw(file, buffer, sizeof(buffer));
    (void)bda_fs_close_raw(file);
    if (count <= 0 ||
        !pal3_parse_autotest_s32(
            buffer, (u32)count, &index, &procedure_id
        ) ||
        procedure_id < 0)
        return 0;
    config->procedure_id = (u32)procedure_id;
    if (pal3_parse_autotest_s32(
            buffer, (u32)count, &index, &global_id
        )) {
        if (global_id < -32768 || global_id > -1 ||
            !pal3_parse_autotest_s32(
                buffer, (u32)count, &index, &global_value
            ))
            return 0;
        config->global_id = (s16)global_id;
        config->global_value = global_value;
        config->has_global = 1u;
    }
    if (pal3_parse_autotest_s32(
            buffer, (u32)count, &index, &auto_confirm
        )) {
        if (auto_confirm < 0 || auto_confirm > 2)
            return 0;
        config->auto_confirm = (u8)auto_confirm;
    }
    if (pal3_parse_autotest_s32(
            buffer, (u32)count, &index, &bgm_test
        ))
        config->bgm_test = bgm_test != 0 ? 1u : 0u;
    if (pal3_parse_autotest_s32(
            buffer,
            (u32)count,
            &index,
            &followup_procedure_id
        )) {
        if (followup_procedure_id < 0)
            return 0;
        config->followup_procedure_id =
            (u32)followup_procedure_id;
    }
    if (pal3_parse_autotest_name(
            buffer, (u32)count, &index, config->scene
        )) {
        if (!pal3_parse_autotest_name(
                buffer,
                (u32)count,
                &index,
                config->subscene
            ))
            return 0;
        config->has_scene = 1u;
    }
    if (pal3_parse_autotest_s32(
            buffer, (u32)count, &index, &party_mask
        )) {
        if (party_mask < 0 || party_mask > 0x3f)
            return 0;
        config->party_mask = (u8)party_mask;
        config->has_party_mask = 1u;
    }
    if (pal3_parse_autotest_s32(
            buffer, (u32)count, &index, &item_id
        )) {
        if (item_id < 0 ||
            !pal3_parse_autotest_s32(
                buffer, (u32)count, &index, &item_count
            ))
            return 0;
        if (item_id == 0) {
            if (item_count != 0)
                return 0;
        } else {
            if (item_count <= 0 || item_count > 255)
                return 0;
            config->item_id = (u32)item_id;
            config->item_count = (u8)item_count;
            config->has_item = 1u;
        }
    }
    for (monster_index = 0u;
         monster_index < PAL3_COMBAT_ENEMY_CAPACITY;
         ++monster_index) {
        s32 monster_id;
        if (!pal3_parse_autotest_s32(
                buffer, (u32)count, &index, &monster_id
            )) {
            if (monster_index != 0u)
                return 0;
            break;
        }
        if (monster_id < 0)
            return 0;
        config->monster_ids[monster_index] = (u32)monster_id;
        config->has_monster_override = 1u;
    }
    if (config->has_monster_override &&
        monster_index != PAL3_COMBAT_ENEMY_CAPACITY)
        return 0;
    if (pal3_parse_autotest_s32(
            buffer, (u32)count, &index, &skill_actor_id
        )) {
        if (skill_actor_id <= 0 ||
            !pal3_parse_autotest_s32(
                buffer, (u32)count, &index, &skill_id
            ) ||
            !pal3_parse_autotest_s32(
                buffer, (u32)count, &index, &skill_level
            ) ||
            skill_id <= 0 ||
            skill_level < 1 || skill_level > 4)
            return 0;
        config->skill_actor_id = (u32)skill_actor_id;
        config->skill_id = (u32)skill_id;
        config->skill_level = (u8)skill_level;
        config->has_skill = 1u;
    }
    if (pal3_parse_autotest_s32(
            buffer, (u32)count, &index, &hp_actor_id
        )) {
        if (hp_actor_id <= 0 ||
            !pal3_parse_autotest_s32(
                buffer, (u32)count, &index, &hp_value
            ) ||
            hp_value < 0)
            return 0;
        config->hp_actor_id = (u32)hp_actor_id;
        config->hp_value = hp_value;
        config->has_hp = 1u;
    }
    if (pal3_parse_autotest_s32(
            buffer, (u32)count, &index, &sp_actor_id
        )) {
        if (sp_actor_id <= 0 ||
            !pal3_parse_autotest_s32(
                buffer, (u32)count, &index, &sp_value
            ) ||
            sp_value < 0)
            return 0;
        config->sp_actor_id = (u32)sp_actor_id;
        config->sp_value = sp_value;
        config->has_sp = 1u;
    }
    if (pal3_parse_autotest_s32(
            buffer,
            (u32)count,
            &index,
            &formation_actor_id
        )) {
        if (formation_actor_id <= 0 ||
            !pal3_parse_autotest_s32(
                buffer,
                (u32)count,
                &index,
                &formation_slot
            ) ||
            formation_slot < 0 ||
            formation_slot >=
                (s32)PAL3_FORMATION_POSITION_COUNT)
            return 0;
        config->formation_actor_id =
            (u32)formation_actor_id;
        config->formation_slot = (u8)formation_slot;
        config->has_formation = 1u;
    }
    if (pal3_parse_autotest_s32(
            buffer,
            (u32)count,
            &index,
            &status_actor_id
        )) {
        if (status_actor_id <= 0 ||
            !pal3_parse_autotest_s32(
                buffer,
                (u32)count,
                &index,
                &status_mask
            ) ||
            status_mask < 0 ||
            ((u32)status_mask &
             ~PAL3_PERSISTENT_STATUS_MASK) != 0u)
            return 0;
        config->status_actor_id = (u32)status_actor_id;
        config->status_mask = (u32)status_mask;
        config->has_status = 1u;
    }
    if (pal3_parse_autotest_s32(
            buffer,
            (u32)count,
            &index,
            &skill_usage_count
        )) {
        if (!config->has_skill ||
            skill_usage_count < 0 ||
            skill_usage_count > 255 ||
            !pal3_parse_autotest_s32(
                buffer,
                (u32)count,
                &index,
                &skill_actor_level
            ) ||
            skill_actor_level < 1 ||
            skill_actor_level > 255)
            return 0;
        config->skill_usage_count = (u8)skill_usage_count;
        config->skill_actor_level = (u8)skill_actor_level;
        config->has_skill_growth_seed = 1u;
    }
    if (pal3_parse_autotest_s32(
            buffer,
            (u32)count,
            &index,
            &combat_max_round
        )) {
        if (combat_max_round < 0 ||
            combat_max_round > 0xffff ||
            !pal3_parse_autotest_s32(
                buffer,
                (u32)count,
                &index,
                &combat_unbeatable
            ) ||
            !pal3_parse_autotest_s32(
                buffer,
                (u32)count,
                &index,
                &combat_no_game_over
            ) ||
            combat_unbeatable < 0 ||
            combat_unbeatable > 1 ||
            combat_no_game_over < 0 ||
            combat_no_game_over > 1)
            return 0;
        config->combat_max_round = (u16)combat_max_round;
        config->combat_unbeatable =
            (u8)combat_unbeatable;
        config->combat_no_game_over =
            (u8)combat_no_game_over;
        config->has_combat_policy = 1u;
        if (pal3_parse_autotest_s32(
                buffer,
                (u32)count,
                &index,
                &combat_ally_hp
            )) {
            if (combat_ally_hp < 0)
                return 0;
            config->combat_ally_hp = combat_ally_hp;
            config->has_combat_ally_hp = 1u;
            if (pal3_parse_autotest_s32(
                    buffer,
                    (u32)count,
                    &index,
                    &mp_actor_id
                )) {
                if (mp_actor_id <= 0 ||
                    !pal3_parse_autotest_s32(
                        buffer,
                        (u32)count,
                        &index,
                        &mp_value
                    ) ||
                    mp_value < 0)
                    return 0;
                config->mp_actor_id = (u32)mp_actor_id;
                config->mp_value = mp_value;
                config->has_mp = 1u;
                if (pal3_parse_autotest_s32(
                        buffer,
                        (u32)count,
                        &index,
                        &combat_party_mask
                    )) {
                    if (combat_party_mask < 0 ||
                        combat_party_mask > 0x3f)
                        return 0;
                    config->combat_party_mask =
                        (u8)combat_party_mask;
                    config->has_combat_party_mask = 1u;
                }
            }
        }
    }
    if (pal3_parse_autotest_named_u32(
            buffer, (u32)count, "MONEY=", &config->money
        ))
        config->has_money = 1u;
    {
        u32 region;
        if (pal3_parse_autotest_named_u32(
                buffer, (u32)count, "WORLDMAP=", &region
            )) {
            if (region >= PAL3_WORLD_MAP_REGION_COUNT)
                return 0;
            config->world_map_region = (u8)region;
            config->has_world_map_region = 1u;
        }
    }
    if (pal3_parse_autotest_named_u32(
            buffer,
            (u32)count,
            "SOURCE_PC=",
            &config->source_pc
        ))
        config->has_source_pc = 1u;
    {
        u32 source_once;
        if (pal3_parse_autotest_named_u32(
                buffer,
                (u32)count,
                "SOURCE_ONCE=",
                &source_once
            )) {
            if (source_once > 1u)
                return 0;
            config->source_once = (u8)source_once;
        }
    }
    return config->procedure_id != 0u ||
        config->has_scene ||
        config->has_status ||
        config->effect_group_id != 0u;
}
#endif

typedef struct pal3_autotest_disk {
    u32 magic;
    u16 version;
    u16 size;
    pal3_autotest_config_t config;
} pal3_autotest_disk_t;

_Static_assert(sizeof(pal3_autotest_disk_t) == 180u,
               "PAL3 autotest disk layout changed");

static int pal3_read_autotest_config(
    pal3_autotest_config_t *config
)
{
    pal3_autotest_disk_t disk;
    int file;
    int count;
    if (!config)
        return 0;
    bda_memset(config, 0, sizeof(*config));
    bda_memset(&disk, 0, sizeof(disk));
    file = pal3_asset_open_file(PAL3_AUTOTEST_PATH);
    if (!bda_fs_file_is_valid(file))
        return 0;
    count = bda_fs_read_raw(file, &disk, sizeof(disk));
    (void)bda_fs_close_raw(file);
    if (disk.magic != PAL3_AUTOTEST_MAGIC ||
        !((count == (int)sizeof(disk) &&
           disk.version == PAL3_AUTOTEST_VERSION &&
           disk.size == sizeof(disk)) ||
          (count == (int)PAL3_AUTOTEST_V2_SIZE &&
           disk.version == PAL3_AUTOTEST_V2_VERSION &&
           disk.size == PAL3_AUTOTEST_V2_SIZE) ||
          (count == (int)PAL3_AUTOTEST_V1_SIZE &&
           disk.version == PAL3_AUTOTEST_V1_VERSION &&
           disk.size == PAL3_AUTOTEST_V1_SIZE)))
        return 0;
    if (disk.config.has_rotation > 1u ||
        (disk.config.has_rotation && disk.config.rotation > 1u) ||
        disk.config.rotation_reserved != 0u)
        return 0;
    *config = disk.config;
    return config->procedure_id != 0u ||
        config->has_scene || config->has_status ||
        config->effect_group_id != 0u;
}

static int pal3_autotest_seek_source_pc(
    pal3_sce_vm_t *vm,
    u32 source_pc,
    int source_once,
    pal3_script_procedure_disk_t *single_procedure
)
{
    pal3_sce_frame_t *frame;
    u32 index;
    if (!vm || vm->state != PAL3_SCE_VM_RUNNING ||
        vm->stack_depth != 1u)
        return -1;
    frame = &vm->stack[0];
    if (!frame->script || !frame->procedure)
        return -2;
    for (index = 0u;
         index < frame->procedure->instruction_count;
         ++index) {
        const pal3_script_instruction_disk_t *instruction =
            &frame->script->instructions[
                frame->procedure->first_instruction + index
            ];
        if (instruction->source_pc == source_pc) {
            if (source_once) {
                if (!single_procedure)
                    return -4;
                *single_procedure = *frame->procedure;
                single_procedure->first_instruction += index;
                single_procedure->instruction_count = 1u;
                frame->procedure = single_procedure;
                frame->instruction_index = 0u;
            } else {
                frame->instruction_index = index;
            }
            return 0;
        }
    }
    return -3;
}

static int pal3_apply_autotest_skill(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 actor_id,
    u32 skill_id,
    u8 level
)
{
    pal3_party_member_state_t *member;
    u32 index;
    if (!game || !assets || level < 1u || level > 4u ||
        !pal3_asset_find_combat_skill(assets, skill_id))
        return -1;
    member = pal3_game_party_member(game, actor_id);
    if (!member)
        return -2;
    for (index = 0u;
         index < member->skill_count &&
         index < PAL3_LEARNED_SKILL_CAPACITY;
         ++index) {
        if (member->skill_ids[index] == skill_id) {
            member->skill_levels[index] = level;
            return 0;
        }
    }
    if (member->skill_count >= PAL3_LEARNED_SKILL_CAPACITY)
        return -3;
    index = member->skill_count++;
    member->skill_ids[index] = skill_id;
    member->skill_levels[index] = level;
    member->skill_usage_counts[index] = 0u;
    return 0;
}

static void pal3_log_assets(const pal3_asset_bundle_t *assets)
{
    u32 actor_catalog_count = 0u;
    u32 index;
    for (index = 0u;
         index < assets->manifest.entry_count;
         ++index) {
        if (assets->manifest.entries[index].kind ==
            PAL3_MANIFEST_ENTRY_ACTOR)
            ++actor_catalog_count;
    }
    pal3_log_text("ASSET_LOAD=OK");
#ifdef H1PAL3_NATIVE
    pal3_log_text(pal3_asset_resource_drive() == 'B'
        ? "ASSET_DRIVE=B" : "ASSET_DRIVE=A");
#endif
    pal3_log_u32("ACTOR_CATALOG=", actor_catalog_count);
    pal3_log_u32(
        "MAP_TRIANGLES=", assets->scene.info->triangle_count
    );
    pal3_log_u32(
        "MAP_TEXTURES=", assets->scene.info->texture_count
    );
    pal3_log_u32(
        "ALPHA_TRIANGLES=",
        assets->scene.light_info->alpha_triangle_count
    );
    pal3_log_u32(
        PAL3_LOG_ROLE "FRAMES=", assets->actor.info->frame_count
    );
    pal3_log_u32(
        PAL3_LOG_ROLE "VERTICES=", assets->actor.info->vertex_count
    );
    pal3_log_u32(
        PAL3_LOG_ROLE "TRIANGLES=", assets->actor.info->triangle_count
    );
    pal3_log_u32(
        PAL3_LOG_SCE "PROCEDURES=", assets->script->procedure_count
    );
    pal3_log_u32(
        PAL3_LOG_SCE "INSTRUCTIONS=", assets->script->instruction_count
    );
}

static int pal3_run_error(
    pal3_platform_t *platform,
    pal3_asset_result_t asset_result
)
{
    pal3_renderer_t renderer;
    pal3_input_state_t input;
    pal3_rotation_t rotation = PAL3_ROTATE_CW;
    u32 frame_count = 0u;
    if (pal3_renderer_init(&renderer, 1u) != 0)
        return 20;
    pal3_input_init(&input);
    for (;;) {
        pal3_input_poll(&input, rotation);
        pal3_input_use_navigation(&input);
        if (PAL3_PLATFORM_CLOSING()) break;
        if (input.pressed & (PAL3_ACTION_CANCEL | PAL3_ACTION_MENU))
            break;
        if (input.pressed & PAL3_ACTION_CONFIRM) {
            rotation = rotation == PAL3_ROTATE_CW
                ? PAL3_ROTATE_CCW : PAL3_ROTATE_CW;
        }
        pal3_renderer_error(
            &renderer,
            pal3_asset_result_text(asset_result),
            pal3_asset_last_path(),
            &input
        );
        (void)pal3_platform_present(
            platform, pal3_renderer_pixels(&renderer), rotation
        );
        ++frame_count;
    }
    pal3_renderer_shutdown(&renderer);
    return (int)asset_result;
}

static pal3_title_choice_t pal3_run_title(
    pal3_platform_t *platform, pal3_asset_bundle_t *assets,
    const char *status
)
{
    return (pal3_title_choice_t)pal3_frontend_run(platform, assets, status);
}

static int pal3_start_scene_initializer(
    pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets
)
{
    u32 procedure_id = pal3_asset_scene_initializer(assets);
    pal3_log_u32(PAL3_LOG_SCE_SCENE "INIT_PROC=", procedure_id);
    if (procedure_id == 0u)
        return 0;
    return pal3_sce_vm_start(vm, procedure_id);
}

static int pal3_vm_narrative_menu_available(
    const pal3_sce_vm_t *vm
)
{
    if (!vm)
        return 0;
    switch (vm->state) {
        case PAL3_SCE_VM_RUNNING:
        case PAL3_SCE_VM_WAIT_TICKS:
        case PAL3_SCE_VM_WAIT_CONFIRM:
        case PAL3_SCE_VM_WAIT_ROLE_MOVE:
        case PAL3_SCE_VM_WAIT_ROLE_ACTION:
        case PAL3_SCE_VM_WAIT_SELECTION:
        case PAL3_SCE_VM_WAIT_FADE:
        case PAL3_SCE_VM_WAIT_CAMERA:
        case PAL3_SCE_VM_WAIT_CLIMB:
        case PAL3_SCE_VM_WAIT_ROLE_FLY:
        case PAL3_SCE_VM_WAIT_ROLE_BACK:
        case PAL3_SCE_VM_WAIT_CAPTION:
        case PAL3_SCE_VM_ERROR:
            return 1;
        default:
            return 0;
    }
}

static int pal3_enter_new_game_scene(
    pal3_asset_bundle_t *assets,
    pal3_game_t *game,
    pal3_sce_vm_t *vm
)
{
    pal3_asset_result_t scene_result =
        pal3_asset_bundle_switch_scene(assets, "Q01", "yn09a");
    int script_result;
    pal3_log_u32(
        PAL3_LOG_SCE_SCENE "NEW_GAME_SWITCH_RESULT=", scene_result
    );
    if (scene_result != PAL3_ASSET_OK)
        return -1;
    script_result = pal3_sce_vm_set_script(vm, assets->script);
    pal3_log_u32(
        PAL3_LOG_SCE "NEW_GAME_SCRIPT_RESULT=",
        (u32)(script_result < 0 ? -script_result : script_result)
    );
    if (script_result != 0)
        return -2;
    pal3_game_scene_changed(game, assets);
    pal3_asset_bundle_collect_scripts(assets, vm);
    pal3_log_text("NEW_GAME_SCENE=Q01/yn09a");
    return 0;
}

static int __attribute__((optimize("Oz", "no-inline-functions")))
pal3_run_game(
    pal3_platform_t *platform,
    pal3_asset_bundle_t *assets,
    pal3_start_mode_t start_mode
)
{
    pal3_renderer_t renderer;
    pal3_input_state_t input;
    pal3_render_metrics_t metrics;
    pal3_game_t game;
    pal3_sce_vm_t vm;
    static pal3_audio_t audio;
    pal3_autotest_config_t autotest;
    pal3_script_procedure_disk_t autotest_single_procedure;
    pal3_config_t config;
    pal3_menu_t menu;
    pal3_perf_window_t perf_window;
    pal3_rotation_t rotation = PAL3_ROTATE_CW;
    u32 last_logic_time;
    u32 startup_input_release_time;
    u32 fps_window_start;
    u32 fps_window_frames = 0u;
    u32 last_log_frame = 0u;
    u32 logged_trigger_count = 0u;
    u32 pending_logic_pressed = 0u;
    u32 pending_logic_released = 0u;
    u32 vm_trigger_count = 0u;
    u32 released_vm_completion_count = 0u;
    u32 observed_input_completion_count = 0u;
    u32 gameplay_release_accept_time = 0u;
    u32 pending_autotest_proc = 0u;
    u32 pending_autotest_followup = 0u;
    u32 post_scene_autotest_proc = 0u;
    u32 autotest_effect_frames = 0u;
    u32 autotest_effect_render_sum = 0u;
    u32 autotest_effect_total_sum = 0u;
    u32 autotest_effect_render_max = 0u;
    u32 autotest_effect_total_max = 0u;
    u32 autotest_baseline_frames = 0u;
#if defined(PAL3_AUTOTEST_TIMEOUT_MS) && PAL3_AUTOTEST_TIMEOUT_MS > 0
    u32 autotest_wall_start=0u;
#endif
    u32 autotest_baseline_render_sum = 0u;
    u32 autotest_baseline_total_sum = 0u;
    u8 pending_autotest_scene = 0u;
    u8 pending_autotest_player_transform = 0u;
    u8 autotest_effect_metrics_logged = 0u;
    u8 autotest_global_final_logged = 0u;
    u8 previous_raw_touch_down = 0u;
    u8 gameplay_release_quiet_polls = 0u;
    u8 gameplay_confirm_cooldown_steps = 0u;
    u8 new_game_phase = PAL3_NEW_GAME_NONE;
    int autotest_enabled;
    int startup_input_pending = 1;
    int gameplay_release_pending = 0;
    int menu_exit_pending = 0;
    int return_to_title = 0;
    int running = 1;

    pal3_config_init(&config);
    pal3_log_u32(
        PAL3_LOG_CONFIG PAL3_LOG_LOAD PAL3_LOG_RESULT,
        pal3_config_load(&config)
    );
    rotation = config.rotation;
    pal3_log_text(
        rotation == PAL3_ROTATE_CW
            ? PAL3_LOG_CONFIG "ROTATION=CW"
            : PAL3_LOG_CONFIG "ROTATION=CCW"
    );
    pal3_log_u32(PAL3_LOG_CONFIG "EDGE_AA=", config.edge_aa);
    pal3_log_u32(
        PAL3_LOG_CONFIG "BILINEAR=", config.bilinear_filter
    );
    pal3_log_text(
        config.bilinear_filter
            ? "TEXTURE_FILTER=BILINEAR_Q2"
            : "TEXTURE_FILTER=NEAREST"
    );
    if (pal3_renderer_init(
            &renderer, pal3_asset_max_actor_vertices(assets)
        ) != 0)
        return 30;
    /* After returning home, assets may still describe a different city.
     * New-game/slot-load will install their own scene; do not require the
     * M01 spawn to be walkable in the previously played map. */
    if ((start_mode == PAL3_START_AUTOTEST
            ? pal3_game_init(&game, assets)
            : pal3_game_init_menu_trial(&game, assets)) != 0) {
        pal3_renderer_shutdown(&renderer);
        return 31;
    }
    pal3_audio_init(&audio);
    pal3_audio_set_volumes(&audio,config.music_volume,config.sfx_volume);
    /* Pay the firmware PCM startup cost behind the scene transition instead
       of stalling the first audible SFX inside a measured gameplay frame. */
    pal3_audio_prepare(&audio);
    pal3_menu_init(&menu);
    pal3_log_u32("ACTIVE_NPCS=", game.npc_count);
    pal3_sce_vm_init(&vm, assets->script);
    pal3_movie_bind_framebuffer(
        renderer.pixels,
        PAL3_LOGICAL_WIDTH * PAL3_LOGICAL_HEIGHT
    );
    pal3_log_text("MOVIE_BUFFER=FRAMEBUFFER_STREAMING");
    pal3_log_text(PAL3_LOG_SCE "VM=READY");
    bda_memset(&autotest, 0, sizeof(autotest));
    autotest_enabled = start_mode == PAL3_START_AUTOTEST &&
        pal3_read_autotest_config(&autotest);
    if (start_mode == PAL3_START_LOAD_GAME) {
        pal3_renderer_release_map_cache(&renderer);
        pal3_save_result_t load_result =
            pal3_save_read_slot(pal3_frontend_load_slot(),assets,&game,&vm,&audio);
        pal3_log_u32(
            "TITLE_LOAD_RESULT=", (u32)load_result
        );
        if(load_result==PAL3_SAVE_OK)pal3_log_u32("TITLE_LOAD_MONEY=",game.money);
        if (load_result != PAL3_SAVE_OK) {
            pal3_sce_vm_shutdown(&vm);
            pal3_audio_shutdown(&audio);
            pal3_renderer_shutdown(&renderer);
            return PAL3_RUN_LOAD_FAILED;
        }
    }
    if (autotest_enabled && autotest.has_rotation) {
        rotation = (pal3_rotation_t)autotest.rotation;
        pal3_log_text(
            rotation == PAL3_ROTATE_CW
                ? PAL3_LOG_AUTOTEST "ROTATION=CW"
                : PAL3_LOG_AUTOTEST "ROTATION=CCW"
        );
    }
    if (autotest_enabled && autotest.has_party_mask) {
        int party_result = pal3_game_team_set_mask(
            &game, autotest.party_mask
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "PARTY_MASK=", autotest.party_mask
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "PARTY_RESULT=",
            (u32)(party_result < 0 ? -party_result : party_result)
        );
    }
    if (autotest_enabled && autotest.has_global) {
        int seed_result = pal3_sce_vm_set_global(
            &vm, autotest.global_id, autotest.global_value
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "GLOBAL_ID_ABS=",
            (u32)(autotest.global_id < 0
                ? -autotest.global_id : autotest.global_id)
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "GLOBAL_VALUE=", (u32)autotest.global_value
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "GLOBAL_RESULT=",
            (u32)(seed_result < 0 ? -seed_result : seed_result)
        );
    }
    if (autotest_enabled && autotest.has_world_map_region) {
        int map_result = pal3_game_world_map_region_set(
            &game, autotest.world_map_region, 2
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "WORLD_MAP_REGION=",
            autotest.world_map_region
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "WORLD_MAP_RESULT=",
            (u32)(map_result < 0 ? -map_result : map_result)
        );
    }
    if (autotest_enabled && autotest.has_item) {
        int item_result = pal3_game_inventory_add(
            &game, autotest.item_id, autotest.item_count
        );
        pal3_log_u32(PAL3_LOG_AUTOTEST "ITEM_ID=", autotest.item_id);
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "ITEM_COUNT=", autotest.item_count
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "ITEM_RESULT=",
            (u32)(item_result < 0 ? -item_result : item_result)
        );
    }
    if (autotest_enabled && autotest.has_money) {
        game.money = autotest.money;
        pal3_log_u32(PAL3_LOG_AUTOTEST "MONEY=", game.money);
    }
    if (autotest_enabled && autotest.has_skill) {
        int skill_result = pal3_apply_autotest_skill(
            &game,
            assets,
            autotest.skill_actor_id,
            autotest.skill_id,
            autotest.skill_level
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST_SKILL "ACTOR=", autotest.skill_actor_id
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST_SKILL "ID=", autotest.skill_id
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST_SKILL "LEVEL=", autotest.skill_level
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST_SKILL PAL3_LOG_RESULT,
            (u32)(skill_result < 0
                ? -skill_result : skill_result)
        );
        if (skill_result == 0 &&
            autotest.has_skill_growth_seed) {
            pal3_party_member_state_t *member =
                pal3_game_party_member(
                    &game, autotest.skill_actor_id
                );
            u32 skill_index;
            int growth_result = -1;
            if (member) {
                member->level = autotest.skill_actor_level;
                for (skill_index = 0u;
                     skill_index < member->skill_count;
                     ++skill_index) {
                    if (member->skill_ids[skill_index] ==
                        autotest.skill_id) {
                        member->skill_usage_counts[skill_index] =
                            autotest.skill_usage_count;
                        growth_result = 0;
                        break;
                    }
                }
            }
            pal3_log_u32(
                PAL3_LOG_AUTOTEST_SKILL "USE_COUNT=",
                autotest.skill_usage_count
            );
            pal3_log_u32(
                PAL3_LOG_AUTOTEST_SKILL "ACTOR_LEVEL=",
                autotest.skill_actor_level
            );
            pal3_log_u32(
                PAL3_LOG_AUTOTEST_SKILL "GROWTH_RESULT=",
                (u32)(growth_result < 0
                    ? -growth_result : growth_result)
            );
        }
    }
    if (autotest_enabled && autotest.has_hp) {
        pal3_party_member_state_t *member =
            pal3_game_party_member(
                &game, autotest.hp_actor_id
            );
        int hp_result = -1;
        if (member &&
            autotest.hp_value <= member->attributes[0]) {
            member->current_hp = autotest.hp_value;
            hp_result = 0;
        }
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "HP_ACTOR=", autotest.hp_actor_id
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "HP_VALUE=", (u32)autotest.hp_value
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "HP_RESULT=",
            (u32)(hp_result < 0 ? -hp_result : hp_result)
        );
    }
    if (autotest_enabled && autotest.has_sp) {
        pal3_party_member_state_t *member =
            pal3_game_party_member(
                &game, autotest.sp_actor_id
            );
        int sp_result = -1;
        if (member) {
            if (autotest.sp_value > member->attributes[1])
                member->attributes[1] = autotest.sp_value;
            member->current_sp = autotest.sp_value;
            sp_result = 0;
        }
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "SP_ACTOR=", autotest.sp_actor_id
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "SP_VALUE=", (u32)autotest.sp_value
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "SP_RESULT=",
            (u32)(sp_result < 0 ? -sp_result : sp_result)
        );
    }
    if (autotest_enabled && autotest.has_mp) {
        pal3_party_member_state_t *member =
            pal3_game_party_member(
                &game, autotest.mp_actor_id
            );
        int mp_result = -1;
        if (member &&
            autotest.mp_value <= member->attributes[2]) {
            member->current_mp = autotest.mp_value;
            mp_result = 0;
        }
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "MP_ACTOR=", autotest.mp_actor_id
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "MP_VALUE=", (u32)autotest.mp_value
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "MP_RESULT=",
            (u32)(mp_result < 0 ? -mp_result : mp_result)
        );
    }
    if (autotest_enabled && autotest.has_formation) {
        pal3_party_member_state_t *member =
            pal3_game_party_member(
                &game, autotest.formation_actor_id
            );
        int formation_result = -1;
        if (member &&
            pal3_game_actor_in_team(
                &game, autotest.formation_actor_id
            )) {
            formation_result = pal3_game_formation_swap(
                &game,
                member->formation_slot,
                autotest.formation_slot
            );
        }
        pal3_log_u32(
            PAL3_LOG_AUTOTEST PAL3_LOG_FORMATION "ACTOR=",
            autotest.formation_actor_id
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST PAL3_LOG_FORMATION "SLOT=",
            autotest.formation_slot
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST PAL3_LOG_FORMATION PAL3_LOG_RESULT,
            (u32)(
                formation_result < 0
                ? -formation_result : formation_result
            )
        );
    }
    if (autotest_enabled && autotest.has_status) {
        pal3_party_member_state_t *member =
            pal3_game_party_member(
                &game, autotest.status_actor_id
            );
        int status_result = -1;
        if (member) {
            member->persistent_status_mask =
                autotest.status_mask &
                PAL3_PERSISTENT_STATUS_MASK;
            status_result = 0;
        }
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "STATUS_ACTOR=",
            autotest.status_actor_id
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "STATUS_MASK=",
            autotest.status_mask
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "STATUS_RESULT=",
            (u32)(
                status_result < 0
                ? -status_result : status_result
            )
        );
    }
    if (autotest_enabled && autotest.has_combat_policy) {
        int policy_result = pal3_game_combat_set_max_round(
            &game, (s32)autotest.combat_max_round
        );
        pal3_game_combat_set_unbeatable(
            &game, autotest.combat_unbeatable != 0u
        );
        pal3_game_combat_set_no_game_over(
            &game, autotest.combat_no_game_over != 0u
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST_COMBAT "MAX_ROUND=",
            autotest.combat_max_round
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST_COMBAT "UNBEATABLE=",
            autotest.combat_unbeatable
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST_COMBAT "NO_GAME_OVER=",
            autotest.combat_no_game_over
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST_COMBAT "POLICY_RESULT=",
            (u32)(policy_result < 0
                ? -policy_result : policy_result)
        );
    }
    if (start_mode == PAL3_START_NEW_GAME) {
        int opening_result = pal3_sce_vm_play_movie(
            &vm, &audio, "pal3op"
        );
        pal3_log_u32(
            "NEW_GAME_OPENING_RESULT=",
            (u32)(opening_result < 0 ? -opening_result : opening_result)
        );
        if (opening_result < 0) {
            pal3_sce_vm_shutdown(&vm);
            pal3_audio_shutdown(&audio);
            pal3_renderer_shutdown(&renderer);
            return 32;
        }
        new_game_phase = PAL3_NEW_GAME_OPENING;
    } else {
        u32 scene_init_proc =
            pal3_asset_scene_initializer(assets);
        int scene_init_result =
            pal3_start_scene_initializer(&vm, assets);
        pal3_log_u32(
            PAL3_LOG_SCE_SCENE "INIT_RESULT=",
            (u32)(scene_init_result < 0
                ? -scene_init_result : scene_init_result)
        );
        if (autotest_enabled) {
            pal3_log_u32(
                PAL3_LOG_AUTOTEST "PROC=", autotest.procedure_id
            );
            pal3_log_u32(
                PAL3_LOG_AUTOTEST "AUTO_CONFIRM=", autotest.auto_confirm
            );
            pal3_log_u32(
                PAL3_LOG_AUTOTEST "FOLLOWUP_PROC=",
                autotest.followup_procedure_id
            );
            pending_autotest_followup =
                autotest.followup_procedure_id;
            pending_autotest_scene = autotest.has_scene;
            pending_autotest_player_transform =
                autotest.has_player_transform;
            if (autotest.has_scene) {
                pal3_log_text(PAL3_LOG_AUTOTEST "SCENE=");
                pal3_log_text(autotest.scene);
                pal3_log_text(PAL3_LOG_AUTOTEST "SUBSCENE=");
                pal3_log_text(autotest.subscene);
            }
            if (autotest.has_scene) {
                post_scene_autotest_proc =
                    autotest.procedure_id;
            } else if (autotest.procedure_id != 0u &&
                autotest.procedure_id != scene_init_proc) {
                pending_autotest_proc = autotest.procedure_id;
                pal3_log_text(
                    PAL3_LOG_AUTOTEST PAL3_LOG_STATE
                    "PENDING_SCENE_INIT"
                );
            } else if (autotest.procedure_id != 0u) {
                pal3_log_u32(
                    PAL3_LOG_AUTOTEST PAL3_LOG_RESULT,
                    (u32)(scene_init_result < 0
                        ? -scene_init_result : scene_init_result)
                );
            }
        }
    }
    if (autotest_enabled && autotest.bgm_test) {
        int music_result =
            pal3_audio_play_music(&audio, "PI01", 0);
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "BGM_RESULT=",
            (u32)(music_result < 0
                ? -music_result : music_result)
        );
    }
    if (autotest_enabled && autotest.effect_group_id != 0u) {
        pal3_game_effect_play(
            &game, assets, autotest.effect_group_id
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "EFFECT_GROUP=",
            autotest.effect_group_id
        );
        pal3_log_u32(
            PAL3_LOG_AUTOTEST "EFFECT_DURATION_TICKS=",
            game.effect_duration_ticks
        );
    }
    pal3_input_init(&input);
    bda_memset(&metrics, 0, sizeof(metrics));
    bda_memset(&perf_window, 0, sizeof(perf_window));
    last_logic_time = pal3_platform_time_ms();
    fps_window_start = last_logic_time;
    perf_window.start_ms = last_logic_time;
    perf_window.logic_ticks_start = game.logic_ticks;
    startup_input_release_time = last_logic_time + 1000u;
    while (running) {
        u32 now = pal3_platform_time_ms();
        u32 frame_start;
        u32 animation_frame;
        u32 present_start;
        u32 logic_steps = 0u;
        pal3_input_state_t logic_input;
        pal3_menu_command_t menu_command =
            PAL3_MENU_COMMAND_NONE;
        int cutscene_menu_was_open = menu.open &&
            menu.mode == PAL3_MENU_MODE_CUTSCENE;
        int chest_menu_was_open = menu.open &&
            menu.mode == PAL3_MENU_MODE_CHEST;
        pal3_input_poll(&input, rotation);
        if((menu.open && menu.mode!=PAL3_MENU_MODE_CHEST) || game.combat.active)
            pal3_input_use_native_navigation(&input);
        else if (menu.open || game.combat.active || vm.state != PAL3_SCE_VM_IDLE)
            pal3_input_use_navigation(&input);
        if (PAL3_PLATFORM_CLOSING()) break;
        if (input.pressed != 0u ||
            (input.raw_touch_down && !previous_raw_touch_down)) {
            pal3_log_u32("INPUT_PRESSED_ACTIONS=", input.pressed);
            pal3_log_u32("INPUT_RAW_KEYS=", input.raw_keys);
            pal3_log_u32("INPUT_TOUCH_DOWN=", input.raw_touch_down);
            pal3_log_u32("INPUT_RAW_X=", input.raw_x);
            pal3_log_u32("INPUT_RAW_Y=", input.raw_y);
            pal3_log_u32("INPUT_POINTER_X=", input.pointer_x);
            pal3_log_u32("INPUT_POINTER_Y=", input.pointer_y);
            pal3_log_u32(
                "INPUT_PLAYER_X=",
                (u32)(game.player.world_x_q16 >> 16)
            );
            pal3_log_u32(
                "INPUT_PLAYER_Z_ABS=",
                (u32)(-(game.player.world_z_q16 >> 16))
            );
            pal3_log_u32(
                "INPUT_PLAYER_NAV_LAYER=", game.player.nav_layer
            );
            /* The two-second performance flush (or final shutdown flush)
               persists these lines.  A synchronous flush on every touch or
               key edge can outlast both firmware PCM slots and underrun. */
        }
        if (input.released != 0u) {
            pal3_log_u32(
                "INPUT_RELEASE_PLAYER_X=",
                (u32)(game.player.world_x_q16 >> 16)
            );
            pal3_log_u32(
                "INPUT_RELEASE_PLAYER_Z_ABS=",
                (u32)(-(game.player.world_z_q16 >> 16))
            );
            pal3_log_u32(
                "INPUT_RELEASE_PLAYER_NAV_LAYER=",
                game.player.nav_layer
            );
        }
        previous_raw_touch_down = input.raw_touch_down;
        if (vm.completed_procedures !=
            observed_input_completion_count) {
            /* The first packet sampled after any VM frame completion can be
             * a second edge from the physical key that closed its final
             * modal.  It may not cross that VM lifecycle into world/NPC
             * interaction; directions remain available. */
            input.held &= ~PAL3_ACTION_CONFIRM;
            input.pressed &= ~PAL3_ACTION_CONFIRM;
            input.released &= ~PAL3_ACTION_CONFIRM;
            pending_logic_pressed &= ~PAL3_ACTION_CONFIRM;
            pending_logic_released &= ~PAL3_ACTION_CONFIRM;
            observed_input_completion_count =
                vm.completed_procedures;
        }
        if (gameplay_release_pending) {
            if (input.raw_keys == 0u && !input.raw_touch_down &&
                input.held == 0u && input.pressed == 0u) {
                if (gameplay_release_quiet_polls <
                    PAL3_GAMEPLAY_RELEASE_QUIET_POLLS)
                    ++gameplay_release_quiet_polls;
            } else {
                gameplay_release_quiet_polls = 0u;
            }
        } else {
            gameplay_release_quiet_polls = 0u;
        }
        pal3_audio_pump(&audio);
        if (startup_input_pending) {
            if ((s32)(now - startup_input_release_time) >= 0 &&
                !input.raw_touch_down && input.raw_keys == 0u) {
                startup_input_pending = 0;
                pal3_log_text("STARTUP_INPUT_RELEASED=1");
            }
            input.held = 0u;
            input.pressed = 0u;
            input.released = 0u;
            pending_logic_pressed = 0u;
            pending_logic_released = 0u;
        }
        pending_logic_pressed |= input.pressed;
        pending_logic_released |= input.released;
        if (!menu.open && !game.combat.active &&
            (input.pressed & PAL3_ACTION_MENU)) {
            if (vm.state == PAL3_SCE_VM_IDLE) {
                pal3_menu_open(&menu, &input);
                pal3_log_text("MENU=OPEN");
            } else if (pal3_vm_narrative_menu_available(&vm)) {
                pal3_menu_open_cutscene(&menu, &input);
                if (vm.state == PAL3_SCE_VM_ERROR)
                    menu.selected = 1u;
                pal3_log_text("MENU=CUTSCENE_OPEN");
            }
        } else if (menu.open) {
            menu_command = pal3_game_ui_update(
                &menu,&game,assets,&input,&config,&audio);
        }
        if(!menu.open && menu.ui_active) {
            pal3_game_ui_release();menu.ui_active=0u;
        }
        if (cutscene_menu_was_open && !menu.open) {
            pal3_input_require_release(&input);
            pending_logic_pressed = 0u;
            pending_logic_released = 0u;
            pal3_log_text("MENU=CUTSCENE_RESUME");
        }
        if (chest_menu_was_open && !menu.open) {
            pal3_input_require_release(&input);
            pending_logic_pressed = 0u;
            pending_logic_released = 0u;
        }
        if (menu_command == PAL3_MENU_COMMAND_SAVE) {
            pal3_save_result_t save_result =
                pal3_save_write_slot(menu.ui_slot,assets,&game,&vm,&audio);
            if(save_result==PAL3_SAVE_OK)
                pal3_log_u32("SAVE_PREVIEW=",pal3_game_ui_save_preview(menu.ui_slot,&game));
            pal3_menu_set_status(
                &menu, pal3_save_result_text(save_result)
            );
            pal3_log_u32(
                PAL3_LOG_MENU PAL3_LOG_SAVE PAL3_LOG_RESULT,
                save_result
            );
        } else if (menu_command == PAL3_MENU_COMMAND_LOAD) {
            pal3_renderer_release_map_cache(&renderer);
            pal3_save_result_t load_result =
                pal3_save_read_slot(menu.ui_slot,assets,&game,&vm,&audio);
            pal3_menu_set_status(
                &menu, pal3_save_result_text(load_result)
            );
            pal3_log_u32(
                PAL3_LOG_MENU PAL3_LOG_LOAD PAL3_LOG_RESULT,
                load_result
            );
            if (load_result == PAL3_SAVE_OK) {
                pal3_game_ui_invalidate_backdrop();
                int scene_init_result =
                    pal3_start_scene_initializer(&vm, assets);
                pal3_log_u32(
                    PAL3_LOG_LOAD "SCENE_INIT_RESULT=",
                    (u32)(scene_init_result < 0
                        ? -scene_init_result : scene_init_result)
                );
                vm_trigger_count = game.trigger_count;
                logged_trigger_count = game.trigger_count;
                if (menu.mode == PAL3_MENU_MODE_GAME_OVER &&
                    scene_init_result == 0) {
                    pal3_menu_close(&menu);
                    pending_logic_pressed = 0u;
                    pending_logic_released = 0u;
                }
            }
        } else if (menu_command == PAL3_MENU_COMMAND_USE_ITEM) {
            u32 item_id = pal3_menu_item_candidate_item_id(
                &game, assets, menu.justice_selected
            );
            u32 procedure_id = item_id == 6401u
                ? pal3_asset_scene_navigation_hint(assets)
                : item_id == 6427u
                    ? pal3_asset_scene_maze_entrance(assets) : 0u;
            u32 use_result = 0u;
            int start_result = 0;
            if ((item_id != 6401u && item_id != 6427u) ||
                pal3_game_inventory_count(&game, item_id) == 0u) {
                use_result = 1u;
                pal3_menu_set_status(&menu, "NOT OWNED");
            } else if (procedure_id == 0u) {
                use_result = 2u;
                pal3_menu_set_status(&menu, item_id == 6427u
                    ? "NO ENTRANCE HERE" : "NO ROUTE HERE");
            } else if (item_id == 6401u && pal3_game_inventory_remove(
                    &game, item_id, 1u
                ) != 0) {
                use_result = 3u;
                pal3_menu_set_status(&menu, "USE FAILED");
            } else {
                start_result = pal3_sce_vm_start(
                    &vm, procedure_id
                );
                if (start_result != 0) {
                    if (item_id == 6401u)
                        (void)pal3_game_inventory_add(
                            &game, item_id, 1u
                        );
                    use_result = 100u + (u32)(
                        start_result < 0
                            ? -start_result : start_result
                    );
                    pal3_menu_set_status(&menu, "SCRIPT FAILED");
                } else {
                    pal3_menu_close(&menu);
                    pending_logic_pressed = 0u;
                    pending_logic_released = 0u;
                }
            }
            pal3_log_u32(PAL3_LOG_MENU "ITEM_ID=", item_id);
            pal3_log_u32(
                PAL3_LOG_MENU "ITEM_PROC=", procedure_id
            );
            pal3_log_u32(
                PAL3_LOG_MENU "ITEM_COUNT=",
                pal3_game_inventory_count(&game, item_id)
            );
            pal3_log_u32(
                PAL3_LOG_MENU "ITEM_USE_RESULT=", use_result
            );
        } else if (menu_command == PAL3_MENU_COMMAND_ROTATE) {
            pal3_config_result_t config_result;
            rotation = rotation == PAL3_ROTATE_CW
                ? PAL3_ROTATE_CCW : PAL3_ROTATE_CW;
            config.rotation = rotation;
            config_result = pal3_config_save(&config);
            pal3_menu_set_status(
                &menu,
                config_result == PAL3_CONFIG_OK
                    ? rotation == PAL3_ROTATE_CW
                        ? "ROTATION CW" : "ROTATION CCW"
                    : "CONFIG FAILED"
            );
            pal3_log_u32(
                PAL3_LOG_CONFIG PAL3_LOG_SAVE PAL3_LOG_RESULT,
                config_result
            );
            pal3_log_text(
                rotation == PAL3_ROTATE_CW
                    ? PAL3_LOG_MENU "ROTATION=CW"
                    : PAL3_LOG_MENU "ROTATION=CCW"
            );
        } else if (menu_command == PAL3_MENU_COMMAND_EDGE_AA) {
            pal3_config_result_t config_result;
            config.edge_aa = config.edge_aa ? 0u : 1u;
            config_result = pal3_config_save(&config);
            pal3_menu_set_status(
                &menu,
                config_result == PAL3_CONFIG_OK
                    ? config.edge_aa
                        ? "EDGE AA ON" : "EDGE AA OFF"
                    : "CONFIG FAILED"
            );
            pal3_log_u32(
                PAL3_LOG_CONFIG PAL3_LOG_SAVE PAL3_LOG_RESULT,
                config_result
            );
            pal3_log_u32(
                PAL3_LOG_MENU "EDGE_AA=", config.edge_aa
            );
        } else if (menu_command == PAL3_MENU_COMMAND_BILINEAR) {
            pal3_config_result_t config_result;
            config.bilinear_filter =
                config.bilinear_filter ? 0u : 1u;
            config_result = pal3_config_save(&config);
            pal3_menu_set_status(
                &menu,
                config_result == PAL3_CONFIG_OK
                    ? config.bilinear_filter
                        ? "BILINEAR ON" : "BILINEAR OFF"
                    : "CONFIG FAILED"
            );
            pal3_log_u32(
                PAL3_LOG_CONFIG PAL3_LOG_SAVE PAL3_LOG_RESULT,
                config_result
            );
            pal3_log_u32(
                PAL3_LOG_MENU "BILINEAR=",
                config.bilinear_filter
            );
        } else if (menu_command == PAL3_MENU_COMMAND_EXIT) {
            if (!menu_exit_pending)
                pal3_log_text("MENU=EXIT");
            menu_exit_pending = 1;
        }
        if (menu_exit_pending &&
            !input.raw_touch_down && input.raw_keys == 0u) {
            pal3_log_text("MENU_EXIT_INPUT_RELEASED=1");
            return_to_title = 1;
            running = 0;
        }
#if PAL3_DEFER_COMBO_DATA
        if(!running)break;
#endif
        logic_input = input;
        logic_input.pressed = pending_logic_pressed;
        logic_input.released = pending_logic_released;
        while ((u32)(now - last_logic_time) >= 33u &&
               logic_steps < 4u) {
            int vm_blocked_before =
                pal3_sce_vm_blocks_gameplay(&vm);
            u32 vm_completed_before = vm.completed_procedures;
            pal3_input_state_t game_input;
            int gameplay_blocked;
            if (menu.open &&
                menu.mode == PAL3_MENU_MODE_CUTSCENE)
                goto logic_step_complete;
            if (vm_blocked_before && logic_input.pressed != 0u) {
                /* A modal confirmation belongs exclusively to the VM.  Arm
                 * the gameplay gate before the VM consumes it.  Requiring a
                 * raw-input release here would also suppress the next
                 * authored modal after a scene resume; the completion path
                 * below performs that raw release once the VM returns idle. */
                gameplay_release_pending = 1;
                gameplay_release_quiet_polls = 0u;
                if (logic_input.pressed & PAL3_ACTION_CONFIRM)
                    gameplay_confirm_cooldown_steps =
                        PAL3_GAMEPLAY_CONFIRM_COOLDOWN_STEPS;
                gameplay_release_accept_time =
                    now + PAL3_GAMEPLAY_RELEASE_GUARD_MS;
            }
            if (!vm_blocked_before &&
                vm.completed_procedures !=
                    released_vm_completion_count) {
                pal3_input_require_release(&input);
                gameplay_release_pending = 1;
                gameplay_release_quiet_polls = 0u;
                gameplay_confirm_cooldown_steps =
                    PAL3_GAMEPLAY_CONFIRM_COOLDOWN_STEPS;
                gameplay_release_accept_time =
                    now + PAL3_GAMEPLAY_RELEASE_GUARD_MS;
                released_vm_completion_count =
                    vm.completed_procedures;
                logic_input.held = 0u;
                logic_input.pressed = 0u;
                logic_input.released = 0u;
                logic_input.pointer_down = 0u;
            }
            game_input = logic_input;
            if (gameplay_confirm_cooldown_steps != 0u) {
                game_input.held &= ~PAL3_ACTION_CONFIRM;
                game_input.pressed &= ~PAL3_ACTION_CONFIRM;
                game_input.released &= ~PAL3_ACTION_CONFIRM;
                --gameplay_confirm_cooldown_steps;
            }
            if (gameplay_release_pending &&
                (s32)(now - gameplay_release_accept_time) >= 0 &&
                gameplay_release_quiet_polls >=
                    PAL3_GAMEPLAY_RELEASE_QUIET_POLLS &&
                input.accepting &&
                input.held == 0u && input.pressed == 0u &&
                input.raw_keys == 0u && !input.raw_touch_down)
                gameplay_release_pending = 0;
            /* A direction pressed after the VM has returned to IDLE is an
             * unambiguous new gameplay action: authored modal dismissal uses
             * CONFIRM, never a direction.  Let that deliberate movement end
             * the release gate even if a firmware revision keeps stale raw
             * event bits after the authoritative physical packet is clear. */
            if (gameplay_release_pending && !vm_blocked_before &&
                (game_input.held & (
                    PAL3_ACTION_LEFT | PAL3_ACTION_RIGHT |
                    PAL3_ACTION_UP | PAL3_ACTION_DOWN
                )) != 0u &&
                (game_input.held & (
                    PAL3_ACTION_CONFIRM | PAL3_ACTION_CANCEL |
                    PAL3_ACTION_MENU
                )) == 0u) {
                gameplay_release_pending = 0;
                gameplay_release_quiet_polls = 0u;
            }
            gameplay_blocked = vm_blocked_before || menu.open ||
                gameplay_release_pending;
            if (game.combat.active) {
                u8 previous_combat_phase = game.combat.phase;
                u8 previous_result_page = game.combat.result_page;
                if (autotest_enabled &&
                    autotest.auto_confirm == 1u)
                    logic_input.pressed |= PAL3_ACTION_CONFIRM;
                pal3_game_combat_update(
                    &game, assets, &logic_input
                );
                if (game.combat.presentation_error) {
                    pal3_log_text("COMBAT_PERFORMANCE=ABORT");
                    pal3_performance_release();
                    (void)bda_msgbox("PAL3 FOR H1",
                        "Invalid combo resources. Install the matching full PAL3 resource set.");
                    running = 0;
                    goto logic_step_complete;
                }
                if (pal3_play_combat_event_sound(
                    &audio, assets, &game.combat
                ) < 0) {
                    pal3_log_text("COMBAT_PERFORMANCE=AUDIO_ERROR");
                    (void)bda_msgbox("PAL3 FOR H1",
                        "Missing combo audio. Install the matching full PAL3 resource set.");
                    running = 0;
                    goto logic_step_complete;
                }
                pal3_prepare_combat_command_presentation(
                    assets,
                    previous_combat_phase,
                    &game.combat
                );
                pal3_prepare_combat_list_presentation(
                    assets,
                    previous_combat_phase,
                    &game.combat
                );
                pal3_prepare_combat_result_presentation(
                    &audio,
                    assets,
                    previous_combat_phase,
                    previous_result_page,
                    &game.combat
                );
                if (pal3_game_combat_finished(&game)) {
                    pal3_combat_result_t combat_result =
                        pal3_game_combat_result(&game);
                    int combat_no_game_over =
                        game.combat.no_game_over != 0u;
#if PAL3_DEFER_COMBO_DATA
                    pal3_renderer_release_map_cache(&renderer);
#endif
                    pal3_asset_result_t end_result =
                        pal3_game_combat_end(&game, assets);
                    int resume_result;
                    pal3_log_u32(
                        PAL3_LOG_COMBAT "END_RESULT=", end_result
                    );
                    if (end_result != PAL3_ASSET_OK) {
                        pal3_sce_vm_fail_scene(&vm);
                        running = 0;
                        goto logic_step_complete;
                    }
                    if (combat_result ==
                            PAL3_COMBAT_RESULT_LOSE &&
                        !combat_no_game_over) {
                        pal3_log_text(
                            "GAME_OVER=COMBAT_DEFEAT"
                        );
                        (void)pal3_asset_bundle_load_portrait(
                            assets, "GAMEOVER"
                        );
                        pal3_menu_open(&menu, &input);
                        menu.mode = PAL3_MENU_MODE_GAME_OVER;
                        menu.selected = 4u;
                        game.fade_alpha = 0u;
                        goto logic_step_complete;
                    }
                    if (vm.state != PAL3_SCE_VM_WAIT_COMBAT) {
                        /* Ordinary SCN encounters have no suspended SCE frame. */
                        pal3_game_fade_start(&game, 1, 0);
                        pal3_input_require_release(&input);
                        goto logic_step_complete;
                    }
                    resume_result = pal3_sce_vm_resume_after_combat(
                        &vm, combat_result
                    );
                    pal3_log_u32(
                        PAL3_LOG_SCE_COMBAT "RESUME_RESULT=",
                        (u32)(resume_result < 0
                            ? -resume_result : resume_result)
                    );
                    pal3_log_flush_with_audio(&audio);
                    if (resume_result != 0) {
                        pal3_sce_vm_fail_scene(&vm);
                        running = 0;
                        goto logic_step_complete;
                    }
                    pal3_sce_vm_update(
                        &vm,
                        assets,
                        &game,
                        &audio,
                        &logic_input
                    );
                }
                goto logic_step_complete;
            }
            pal3_game_set_triggers_enabled(
                &game, !gameplay_blocked
            );
            if (gameplay_blocked) {
                game_input.held = 0u;
                game_input.pressed = 0u;
                game_input.released = 0u;
            }
            pal3_game_update(&game, assets, &game_input);
            if (game.pending_chest && !menu.open && !game.combat.active &&
                vm.state == PAL3_SCE_VM_IDLE) {
                pal3_chest_menu_open(&menu, &game, &input);
                pending_logic_pressed = 0u;
                pending_logic_released = 0u;
                goto logic_step_complete;
            }
            if (game.trigger_count != vm_trigger_count) {
                u32 trigger_node = game.active_trigger_node;
                u32 trigger_kind = PAL3_INTERACTION_NODE;
                if (trigger_node == 0xffffu) {
                    trigger_node = game.interaction_index;
                    trigger_kind = game.interaction_kind;
                }
                pal3_log_u32(
                    PAL3_LOG_TRIGGER "COUNT=", game.trigger_count
                );
                pal3_log_u32(
                    PAL3_LOG_TRIGGER "KIND=", trigger_kind
                );
                pal3_log_u32(
                    PAL3_LOG_TRIGGER "INDEX=", trigger_node
                );
                pal3_log_u32(
                    PAL3_LOG_TRIGGER "PROC=",
                    game.last_trigger_proc_id
                );
                logged_trigger_count = game.trigger_count;
                int vm_start_result = pal3_sce_vm_start(
                    &vm, game.last_trigger_proc_id
                );
                if (vm_start_result == 0) {
                    pal3_input_require_release(&input);
                    logic_input.held = 0u;
                    logic_input.pressed = 0u;
                    logic_input.released = 0u;
                    logic_input.pointer_down = 0u;
                }
                pal3_log_u32(
                    PAL3_LOG_SCE "START_RESULT=",
                    (u32)(vm_start_result < 0
                        ? -vm_start_result : vm_start_result)
                );
                vm_trigger_count = game.trigger_count;
            }
            if (autotest_enabled && autotest.auto_confirm &&
                (vm.state == PAL3_SCE_VM_WAIT_SELECTION ||
                 (vm.state == PAL3_SCE_VM_WAIT_CONFIRM &&
                  (autotest.auto_confirm == 1u ||
                   vm.dialog_kind != 3u))))
                logic_input.pressed |= PAL3_ACTION_CONFIRM;
            pal3_sce_vm_update(
                &vm, assets, &game, &audio, &logic_input
            );
            if (new_game_phase != PAL3_NEW_GAME_NONE &&
                vm.state == PAL3_SCE_VM_IDLE) {
                int phase_result;
                if (new_game_phase == PAL3_NEW_GAME_OPENING) {
                    phase_result = pal3_enter_new_game_scene(
                        assets, &game, &vm
                    );
                    if (phase_result == 0)
                        phase_result = pal3_start_scene_initializer(
                            &vm, assets
                        );
                    pal3_log_u32(
                        "NEW_GAME_SCENE_INIT_RESULT=",
                        (u32)(phase_result < 0
                            ? -phase_result : phase_result)
                    );
                    if (phase_result == 0)
                        new_game_phase =
                            PAL3_NEW_GAME_INITIALIZER;
                } else {
                    phase_result = pal3_sce_vm_start(&vm, 1001u);
                    pal3_log_u32(
                        "NEW_GAME_FIRST_ACT_RESULT=",
                        (u32)(phase_result < 0
                            ? -phase_result : phase_result)
                    );
                    if (phase_result == 0) {
                        new_game_phase = PAL3_NEW_GAME_NONE;
                        pal3_log_text(
                            "NEW_GAME_FIRST_ACT=Q01/yn09a/1001"
                        );
                    }
                }
                if (phase_result != 0) {
                    running = 0;
                    goto logic_step_complete;
                }
            }
            if (pal3_sce_vm_has_menu_request(&vm)) {
                pal3_log_text("APPLICATION_MENU=RETURN");
                return_to_title = 1;
                running = 0;
                goto logic_step_complete;
            }
            if (game.combat_pending && !game.combat.active) {
                if (autotest_enabled &&
                    autotest.has_monster_override) {
                    u32 monster_index;
                    for (monster_index = 0u;
                         monster_index <
                            PAL3_COMBAT_ENEMY_CAPACITY;
                         ++monster_index) {
                        game.combat_monster_ids[monster_index] =
                            autotest.monster_ids[monster_index];
                        pal3_log_u32(
                            PAL3_LOG_AUTOTEST "MONSTER_ID=",
                            autotest.monster_ids[monster_index]
                        );
                    }
                }
                if (autotest_enabled &&
                    autotest.has_combat_party_mask) {
                    int party_result = pal3_game_team_set_mask(
                        &game, autotest.combat_party_mask
                    );
                    pal3_log_u32(
                        PAL3_LOG_AUTOTEST_COMBAT "PARTY_MASK=",
                        autotest.combat_party_mask
                    );
                    pal3_log_u32(
                        PAL3_LOG_AUTOTEST_COMBAT "PARTY_RESULT=",
                        (u32)(
                            party_result < 0
                                ? -party_result : party_result
                        )
                    );
                }
#if PAL3_DEFER_COMBO_DATA
                pal3_renderer_release_map_cache(&renderer);
#endif
                int combat_begin_result =
                    pal3_game_combat_begin(&game, assets);
                if (combat_begin_result == 0 &&
                    autotest_enabled &&
                    autotest.has_combat_ally_hp) {
                    u32 ally_index;
                    for (ally_index = 0u;
                         ally_index < game.combat.ally_count;
                         ++ally_index) {
                        pal3_combatant_t *ally =
                            &game.combat.allies[ally_index];
                        ally->hp = autotest.combat_ally_hp >
                                ally->max_hp
                            ? ally->max_hp
                            : autotest.combat_ally_hp;
                        ally->alive = ally->hp > 0 ? 1u : 0u;
                        pal3_log_u32(
                            PAL3_LOG_AUTOTEST_COMBAT "ALLY_HP_ACTOR=",
                            ally->actor_id
                        );
                        pal3_log_u32(
                            PAL3_LOG_AUTOTEST_COMBAT "ALLY_HP=",
                            (u32)ally->hp
                        );
                    }
                }
                pal3_log_u32(
                    PAL3_LOG_COMBAT "BEGIN_RESULT=",
                    (u32)(combat_begin_result < 0
                        ? -combat_begin_result
                        : combat_begin_result)
                );
                if (combat_begin_result != 0) {
                    pal3_sce_vm_fail_scene(&vm);
                    running = 0;
                }
                goto logic_step_complete;
            }
            if (pal3_sce_vm_has_scene_request(&vm)) {
                pal3_renderer_release_map_cache(&renderer);
                pal3_asset_result_t scene_result =
                    pal3_asset_bundle_switch_scene(
                        assets,
                        vm.requested_scene,
                        vm.requested_subscene
                    );
                pal3_log_u32(
                    PAL3_LOG_SCE_SCENE "SWITCH_RESULT=", scene_result
                );
                if (scene_result != PAL3_ASSET_OK) {
                    pal3_log_text(PAL3_LOG_SCE_SCENE "SWITCH_PATH=");
                    pal3_log_text(pal3_asset_last_path());
                    pal3_log_u32(
                        PAL3_LOG_SCE_SCENE "SWITCH_MEM_CURRENT=",
                        pal3_memory_current()
                    );
                    pal3_log_u32(
                        PAL3_LOG_SCE_SCENE "SWITCH_MEM_HIGH_WATER=",
                        pal3_memory_high_water()
                    );
                    pal3_log_u32(
                        PAL3_LOG_SCE_SCENE "SWITCH_MEM_FAILED_ALLOCS=",
                        pal3_memory_failed_allocations()
                    );
                }
                if (scene_result == PAL3_ASSET_OK) {
                    int script_result =
                        pal3_sce_vm_set_script(
                            &vm, assets->script
                        );
                    pal3_log_u32(
                        PAL3_LOG_SCE "SCRIPT_SWITCH_RESULT=",
                        (u32)(script_result < 0
                            ? -script_result : script_result)
                    );
                    if (script_result != 0) {
                        pal3_sce_vm_fail_scene(&vm);
                        running = 0;
                        break;
                    }
                    pal3_game_scene_changed(&game, assets);
                    pal3_log_u32(
                        PAL3_LOG_SCE_SCENE "TRIANGLES=",
                        assets->scene.info->triangle_count
                    );
                    pal3_log_u32(
                        PAL3_LOG_SCE_SCENE "NPCS=", game.npc_count
                    );
                    pal3_log_u32(
                        PAL3_LOG_SCE_SCENE "SCRIPT_PROCEDURES=",
                        assets->script->procedure_count
                    );
                    pal3_log_u32(
                        PAL3_LOG_SCE_SCENE "SCRIPT_INSTRUCTIONS=",
                        assets->script->instruction_count
                    );
                    {
                        u32 initializer =
                            pal3_asset_scene_initializer(assets);
                        int reinit_result =
                            pal3_sce_vm_resume_after_scene(
                                &vm, initializer
                            );
                        pal3_log_u32(
                            PAL3_LOG_SCE_SCENE "REINIT_RESULT=",
                            (u32)(reinit_result < 0
                                ? -reinit_result
                                : reinit_result)
                        );
                        if (reinit_result == 0)
                            pal3_sce_vm_update(
                                &vm,
                                assets,
                                &game,
                                &audio,
                                &logic_input
                            );
                    }
                    if (pending_autotest_player_transform) {
                        int player_result = pal3_game_restore_player(
                            &game,
                            assets,
                            autotest.player_x * 65536,
                            autotest.player_z * 65536,
                            autotest.player_nav_layer,
                            autotest.player_facing_x_q15,
                            autotest.player_facing_z_q15
                        );
                        pal3_log_u32(
                            PAL3_LOG_AUTOTEST "PLAYER_X=",
                            (u32)autotest.player_x
                        );
                        pal3_log_u32(
                            PAL3_LOG_AUTOTEST "PLAYER_Z=",
                            (u32)autotest.player_z
                        );
                        pal3_log_u32(
                            PAL3_LOG_AUTOTEST "PLAYER_NAV_LAYER=",
                            autotest.player_nav_layer
                        );
                        pal3_log_u32(
                            PAL3_LOG_AUTOTEST "PLAYER_RESULT=",
                            (u32)(player_result < 0
                                ? -player_result : player_result)
                        );
                        pending_autotest_player_transform = 0u;
                    }
                    pal3_asset_bundle_collect_scripts(
                        assets, &vm
                    );
                    if (post_scene_autotest_proc != 0u) {
                        if (autotest.has_party_mask) {
                            int team_open_result =
                                pal3_game_team_open(
                                    &game, assets
                                );
                            pal3_log_u32(
                                PAL3_LOG_AUTOTEST "TEAM_OPEN_RESULT=",
                                (u32)(team_open_result < 0
                                    ? -team_open_result
                                    : team_open_result)
                            );
                        }
                        pending_autotest_proc =
                            post_scene_autotest_proc;
                        post_scene_autotest_proc = 0u;
                        pal3_log_text(
                            PAL3_LOG_AUTOTEST PAL3_LOG_STATE
                            "PENDING_TARGET_SCENE"
                        );
                    }
                } else {
                    pal3_sce_vm_fail_scene(&vm);
                }
            }
            if (vm.state == PAL3_SCE_VM_IDLE &&
                pending_autotest_proc != 0u) {
                int autotest_result = pal3_sce_vm_start(
                    &vm, pending_autotest_proc
                );
                pal3_log_u32(
                    PAL3_LOG_AUTOTEST PAL3_LOG_RESULT,
                    (u32)(autotest_result < 0
                        ? -autotest_result : autotest_result)
                );
                if (autotest_result == 0 &&
                    autotest.has_source_pc) {
                    int seek_result =
                        pal3_autotest_seek_source_pc(
                            &vm,
                            autotest.source_pc,
                            autotest.source_once != 0u,
                            &autotest_single_procedure
                        );
                    pal3_log_u32(
                        PAL3_LOG_AUTOTEST "SOURCE_PC=",
                        autotest.source_pc
                    );
                    pal3_log_u32(
                        PAL3_LOG_AUTOTEST "SOURCE_PC_RESULT=",
                        (u32)(seek_result < 0
                            ? -seek_result : seek_result)
                    );
                    pal3_log_u32(
                        PAL3_LOG_AUTOTEST "SOURCE_ONCE=",
                        autotest.source_once
                    );
                }
                pending_autotest_proc = 0u;
            }
            if (vm.state == PAL3_SCE_VM_IDLE &&
                pending_autotest_proc == 0u &&
                post_scene_autotest_proc == 0u &&
                !pending_autotest_scene &&
                pending_autotest_followup != 0u) {
                int followup_result = pal3_sce_vm_start(
                    &vm, pending_autotest_followup
                );
                pal3_log_u32(
                    PAL3_LOG_AUTOTEST "FOLLOWUP_RESULT=",
                    (u32)(followup_result < 0
                        ? -followup_result : followup_result)
                );
                pending_autotest_followup = 0u;
            }
            if (vm.state == PAL3_SCE_VM_IDLE &&
                pending_autotest_proc == 0u &&
                pending_autotest_scene) {
                int frame_result =
                    pal3_sce_vm_start(&vm, 0u);
                int request_result = frame_result == 0
                    ? pal3_sce_vm_request_scene(
                        &vm,
                        autotest.scene,
                        autotest.subscene
                    )
                    : -1;
                pal3_log_u32(
                    PAL3_LOG_AUTOTEST "SCENE_FRAME_RESULT=",
                    (u32)(frame_result < 0
                        ? -frame_result : frame_result)
                );
                pal3_log_u32(
                    PAL3_LOG_AUTOTEST "SCENE_REQUEST_RESULT=",
                    (u32)(request_result < 0
                        ? -request_result : request_result)
                );
                pending_autotest_scene = 0u;
            }
            if (autotest_enabled && autotest.has_global &&
                !autotest_global_final_logged &&
                vm.state == PAL3_SCE_VM_IDLE &&
                pending_autotest_proc == 0u &&
                post_scene_autotest_proc == 0u &&
                !pending_autotest_scene &&
                pending_autotest_followup == 0u) {
                pal3_log_u32(
                    PAL3_LOG_AUTOTEST "GLOBAL_FINAL_VALUE=",
                    (u32)pal3_sce_vm_global_value(
                        &vm, autotest.global_id
                    )
                );
                autotest_global_final_logged = 1u;
            }
logic_step_complete:
#if PAL3_DEFER_COMBO_DATA
            /* A failed battle boundary may already have released the old
             * scene. Do not execute another logic step or draw that state. */
            if(!running)break;
#endif
            if (vm.completed_procedures != vm_completed_before)
                gameplay_confirm_cooldown_steps =
                    PAL3_GAMEPLAY_CONFIRM_COOLDOWN_STEPS;
            /* A procedure can return to IDLE in the scene-resume update
             * below the primary VM update (Q05/509 does this after its
             * second LoadScene).  Apply the release edge at the end of the
             * whole logic step so no completion path can reuse CONFIRM as a
             * nearby world interaction. */
            if (!pal3_sce_vm_blocks_gameplay(&vm) &&
                (vm_blocked_before ||
                 vm.completed_procedures != vm_completed_before)) {
                pal3_input_require_release(&input);
                gameplay_release_pending = 1;
                gameplay_release_quiet_polls = 0u;
                gameplay_confirm_cooldown_steps =
                    PAL3_GAMEPLAY_CONFIRM_COOLDOWN_STEPS;
                gameplay_release_accept_time =
                    now + PAL3_GAMEPLAY_RELEASE_GUARD_MS;
                released_vm_completion_count =
                    vm.completed_procedures;
                logic_input.held = 0u;
                logic_input.pressed = 0u;
                logic_input.released = 0u;
                logic_input.pointer_down = 0u;
            }
            pending_logic_pressed = 0u;
            pending_logic_released = 0u;
            logic_input.pressed = 0u;
            logic_input.released = 0u;
            last_logic_time += 33u;
            ++logic_steps;
        }
#if PAL3_DEFER_COMBO_DATA
        if(!running)break;
#endif
        if (game.trigger_count != logged_trigger_count) {
            u32 trigger_index = game.active_trigger_node;
            u32 trigger_kind = PAL3_INTERACTION_NODE;
            if (trigger_index == 0xffffu) {
                trigger_index = game.interaction_index;
                trigger_kind = game.interaction_kind;
            }
            pal3_log_u32(
                PAL3_LOG_TRIGGER "COUNT=", game.trigger_count
            );
            pal3_log_u32(
                PAL3_LOG_TRIGGER "KIND=", trigger_kind
            );
            pal3_log_u32(
                PAL3_LOG_TRIGGER "INDEX=", trigger_index
            );
            pal3_log_u32(
                PAL3_LOG_TRIGGER "PROC=", game.last_trigger_proc_id
            );
            logged_trigger_count = game.trigger_count;
        }
        /* Scripted SFX are coalesced across catch-up logic steps.  Commit
         * the last request before a potentially long render so superseded
         * sounds do not each pay a separate FAT open. */
        pal3_audio_pump(&audio);
#ifdef H1PAL3_NATIVE
        /* Logic, animation and camera advance in the fixed-step loop above.
           With no step or UI input there is no new image to rasterize.
           Keep polling and servicing PCM instead of redrawing the same 3-D
           scene between ticks; a key/touch/menu change still draws at once. */
        if (metrics.frame_count != 0u && logic_steps == 0u &&
            input.pressed == 0u && input.released == 0u &&
            !input.raw_touch_down && menu_command == PAL3_MENU_COMMAND_NONE)
            continue;
#endif
        frame_start = now;
#if PAL3_ACTOR_LOD
        pal3_asset_actor_lod_pump(pal3_lod_audio_pump,&audio);
        pal3_renderer_update_actor_lod(assets,&game,menu.open || !vm.input_enabled ||
            vm.state==PAL3_SCE_VM_WAIT_CONFIRM || vm.state==PAL3_SCE_VM_WAIT_SELECTION,
            !(input.held&(PAL3_ACTION_UP|PAL3_ACTION_DOWN|PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT|
                PAL3_ACTION_CAMERA_LEFT|PAL3_ACTION_CAMERA_RIGHT|PAL3_ACTION_CAMERA_UP|PAL3_ACTION_CAMERA_DOWN)) &&
                !input.raw_touch_down && !game.player.moving);
        pal3_asset_actor_lod_pump(0,0);
        pal3_audio_pump(&audio);
#endif
        animation_frame = pal3_game_animation_frame(
            &game, assets->actor.info->frame_count
        );
        if (game.combat.combo_pending == 1u) {
            const pal3_performance_quad_t *quads;
            u32 count;
            /* Catch-up logic may skip display frames. Stream only the frame
             * we will actually draw; the renderer reuses this decoded frame. */
            if (pal3_performance_frame(game.combat.event_effect_age,
                    &quads, &count) != 1) {
                pal3_log_text("COMBAT_PERFORMANCE=FRAME_ERROR");
                (void)bda_msgbox("PAL3 FOR H1",
                    "Invalid combo frame. Install the matching full PAL3 resource set.");
                running = 0;
                break;
            }
        }
        pal3_renderer_render(
            &renderer,
            assets,
            &game,
            &vm,
            &menu,
            &audio,
            animation_frame,
            &input,
            rotation,
            config.edge_aa,
            config.bilinear_filter,
            &metrics
        );
        present_start = pal3_platform_time_ms();
        (void)pal3_platform_present(
            platform, pal3_renderer_pixels(&renderer), rotation
        );
        metrics.present_ms =
            pal3_platform_time_ms() - present_start;
        metrics.total_ms =
            pal3_platform_time_ms() - frame_start;
        ++metrics.frame_count;
#if defined(PAL3_AUTOTEST_TIMEOUT_MS) && PAL3_AUTOTEST_TIMEOUT_MS > 0
        /* Explicit hardware fixtures alone have a bounded exit if their USB
         * controller disappears. Ordinary play has no fixture and no limit. */
        if(autotest_enabled) {
            if(metrics.frame_count==1u)autotest_wall_start=now;
            else if((u32)(now-autotest_wall_start)>=PAL3_AUTOTEST_TIMEOUT_MS) {
                pal3_log_u32("AUTOTEST_TIMEOUT_FRAMES=",metrics.frame_count);running=0;
            }
        }
#endif
#if defined(PAL3_CLOCK_SMOKE_FRAMES) && PAL3_CLOCK_SMOKE_FRAMES > 0
        if(metrics.frame_count>=PAL3_CLOCK_SMOKE_FRAMES) {
            pal3_log_u32("CPU_CLOCK_BOUNDED_TEST_FRAMES=",metrics.frame_count);
            running=0;
        }
#endif
        ++fps_window_frames;
        pal3_perf_accumulate(&perf_window, &metrics);
        {
            u32 fps_now = pal3_platform_time_ms();
            u32 fps_elapsed = fps_now - fps_window_start;
            if (fps_elapsed >= 1000u) {
                metrics.fps = (
                    fps_window_frames * 1000u + fps_elapsed / 2u
                ) / fps_elapsed;
                fps_window_start = fps_now;
                fps_window_frames = 0u;
            }
            pal3_perf_emit(
                &perf_window, fps_now, &game, &vm, &menu, &audio
            );
        }
        if (autotest_enabled &&
            autotest.effect_group_id != 0u &&
            !autotest_effect_metrics_logged &&
            game.effect_group_id == autotest.effect_group_id) {
            if (game.effect_active) {
                ++autotest_effect_frames;
                autotest_effect_render_sum += metrics.render_ms;
                autotest_effect_total_sum += metrics.total_ms;
                if (metrics.render_ms > autotest_effect_render_max)
                    autotest_effect_render_max = metrics.render_ms;
                if (metrics.total_ms > autotest_effect_total_max)
                    autotest_effect_total_max = metrics.total_ms;
            } else if (autotest_effect_frames != 0u &&
                autotest_baseline_frames < autotest_effect_frames) {
                ++autotest_baseline_frames;
                autotest_baseline_render_sum += metrics.render_ms;
                autotest_baseline_total_sum += metrics.total_ms;
                if (autotest_baseline_frames ==
                    autotest_effect_frames) {
                    pal3_log_u32(
                        PAL3_LOG_AUTOTEST "EFFECT_FRAMES=",
                        autotest_effect_frames
                    );
                    pal3_log_u32(
                        PAL3_LOG_AUTOTEST "EFFECT_RENDER_AVG_MS=",
                        autotest_effect_render_sum /
                            autotest_effect_frames
                    );
                    pal3_log_u32(
                        PAL3_LOG_AUTOTEST "EFFECT_RENDER_MAX_MS=",
                        autotest_effect_render_max
                    );
                    pal3_log_u32(
                        PAL3_LOG_AUTOTEST "EFFECT_TOTAL_AVG_MS=",
                        autotest_effect_total_sum /
                            autotest_effect_frames
                    );
                    pal3_log_u32(
                        PAL3_LOG_AUTOTEST "EFFECT_TOTAL_MAX_MS=",
                        autotest_effect_total_max
                    );
                    pal3_log_u32(
                        PAL3_LOG_AUTOTEST "BASELINE_FRAMES=",
                        autotest_baseline_frames
                    );
                    pal3_log_u32(
                        PAL3_LOG_AUTOTEST "BASELINE_RENDER_AVG_MS=",
                        autotest_baseline_render_sum /
                            autotest_baseline_frames
                    );
                    pal3_log_u32(
                        PAL3_LOG_AUTOTEST "BASELINE_TOTAL_AVG_MS=",
                        autotest_baseline_total_sum /
                            autotest_baseline_frames
                    );
                    pal3_log_flush_with_audio(&audio);
                    autotest_effect_metrics_logged = 1u;
                }
            }
        }
        if (metrics.frame_count - last_log_frame >= 300u) {
            pal3_log_u32("FRAME_COUNT=", metrics.frame_count);
            pal3_log_u32("MAP_MS=", metrics.map_ms);
            pal3_log_u32(
                "VISIBLE_TRIANGLES=", metrics.visible_triangles
            );
            pal3_log_u32(
                "VISIBLE_SECTORS=", metrics.visible_sectors
            );
            pal3_log_u32(PAL3_LOG_ROLE "MS=", metrics.actor_ms);
            pal3_log_u32("RENDER_MS=", metrics.render_ms);
            pal3_log_u32("PRESENT_MS=", metrics.present_ms);
            pal3_log_u32("TOTAL_MS=", metrics.total_ms);
            pal3_log_u32(
                PAL3_LOG_MEM "CURRENT=", pal3_memory_current()
            );
            pal3_log_u32(
                PAL3_LOG_MEM "HIGH_WATER=", pal3_memory_high_water()
            );
            pal3_log_u32(
                "NEAR_PROC=", game.interaction_proc_id
            );
            pal3_log_u32(PAL3_LOG_SCE PAL3_LOG_STATE, vm.state);
#if !defined(PAL3_DEFER_PERF_LOG) || !PAL3_DEFER_PERF_LOG
            pal3_log_flush_with_audio(&audio);
#endif
            last_log_frame = metrics.frame_count;
        }
    }
    pal3_log_u32(PAL3_LOG_FINAL "FRAMES=", metrics.frame_count);
#if PAL3_ACTOR_LOD
    pal3_log_u32("ACTOR_LOD_SWAPS=",assets->actor_lod_swaps);
    pal3_log_u32("ACTOR_LOD_FAILURES=",assets->actor_lod_failures);
    {
        u32 low=0u,geometry=0u,textures=0u;
        for(u32 i=0u;i<PAL3_ACTOR_CLIP_CACHE_CAPACITY;++i) {
            if(assets->actor_clip_cache[i].info) {
                low+=assets->actor_clip_cache[i].lod_level!=0u;
                geometry+=assets->actor_clip_cache[i].pack.size;
            }
        }
#ifdef H1PAL3_NATIVE
        for(u32 i=0u;i<=PAL3_ACTOR_CLIP_CACHE_CAPACITY;++i)textures+=assets->actor_textures[i].bytes;
#endif
        pal3_log_u32("ACTOR_LOD_LOW_CLIPS=",low);
        pal3_log_u32("ACTOR_LOD_RESIDENT_PACK_BYTES=",geometry);
        pal3_log_u32("ACTOR_LOD_RESIDENT_TEXTURE_BYTES=",textures);
    }
#endif
    pal3_log_u32(PAL3_LOG_FINAL "TOTAL_MS=", metrics.total_ms);
    pal3_log_u32(
        PAL3_LOG_FINAL "PLAYER_X=", (u32)(game.player.world_x_q16 >> 16)
    );
    pal3_log_u32(
        PAL3_LOG_FINAL "PLAYER_Z_ABS=", (u32)(-(
            game.player.world_z_q16 >> 16
        ))
    );
    pal3_log_u32(PAL3_LOG_FINAL "LOGIC_TICKS=", game.logic_ticks);
    pal3_log_u32(PAL3_LOG_FINAL PAL3_LOG_TRIGGER "COUNT=", game.trigger_count);
    pal3_log_u32(
        PAL3_LOG_FINAL PAL3_LOG_TRIGGER "PROC=", game.last_trigger_proc_id
    );
    pal3_log_u32(PAL3_LOG_FINAL_SCE PAL3_LOG_STATE, vm.state);
    pal3_log_u32(
        PAL3_LOG_FINAL_SCE "EXECUTED=", vm.executed_instructions
    );
    pal3_log_u32(
        PAL3_LOG_FINAL_SCE "COMPLETED=", vm.completed_procedures
    );
    pal3_log_u32(PAL3_LOG_FINAL_SCE "PROC=", vm.last_procedure_id);
    pal3_log_u32(PAL3_LOG_FINAL_SCE "PC=", vm.last_source_pc);
    pal3_log_u32(PAL3_LOG_FINAL_SCE "OPCODE=", vm.last_opcode);
    pal3_log_u32(PAL3_LOG_FINAL PAL3_LOG_MEM "CURRENT=", pal3_memory_current());
    pal3_log_u32(
        PAL3_LOG_FINAL PAL3_LOG_MEM "HIGH_WATER=", pal3_memory_high_water()
    );
    pal3_log_text(
        rotation == PAL3_ROTATE_CW
            ? PAL3_LOG_FINAL "ROTATION=CW" : PAL3_LOG_FINAL "ROTATION=CCW"
    );
    pal3_performance_release();
    pal3_sce_vm_shutdown(&vm);
    pal3_audio_shutdown(&audio);
    pal3_renderer_shutdown(&renderer);
    return return_to_title ? PAL3_RUN_RETURN_TITLE : 0;
}

__attribute__((section(".text.bda_main")))
int bda_main(void)
{
    pal3_platform_t platform;
    pal3_asset_bundle_t assets;
    pal3_asset_result_t asset_result;
    pal3_autotest_config_t autotest_probe;
    int result;

    pal3_memory_reset();
    pal3_log_reset();
    if (pal3_platform_init(&platform) != 0) {
        (void)bda_msgbox(
            "PAL3 FOR H1", "Unable to initialize framebuffer."
        );
        pal3_log_text("PLATFORM_INIT=FAILED");
        return 1;
    }
    pal3_log_u32(
        "FRAMEBUFFER_ROTATE_180=", platform.framebuffer.rotate_180
    );
#if defined(H1PAL3_NATIVE) && PAL3_CPU_MHZ > 336
    pal3_log_u32("CPU_CLOCK_REQUEST_MHZ=",PAL3_CPU_MHZ);
    pal3_log_u32("CPU_CLOCK_START_STATE=",h1_clock_stats[2]);
    pal3_log_u32("CPU_CLOCK_START_ERROR=",h1_clock_stats[3]);
    pal3_log_u32("CPU_CLOCK_RUNNING_CPCCR=",h1_clock_stats[30]);
    pal3_log_u32("CPU_CLOCK_RUNNING_CPPCR=",h1_clock_stats[31]);
#endif
#ifdef PAL3_STORAGE_BENCH
    {
        extern int pal3_asset_storage_benchmark(void);
        pal3_log_u32("STORAGE_BENCH_RESULT=",pal3_asset_storage_benchmark());
    }
#endif
    asset_result = pal3_asset_bundle_load_title(&assets);
    if (asset_result != PAL3_ASSET_OK) {
        pal3_log_text("ASSET_LOAD=FAILED");
        pal3_log_text(pal3_asset_result_text(asset_result));
        result = pal3_run_error(&platform, asset_result);
    } else {
        const char *title_status = "";
        pal3_log_text("TITLE_ASSETS=READY");
        if (pal3_read_autotest_config(&autotest_probe)) {
            pal3_log_text("TITLE=BYPASS_AUTOTEST");
            asset_result = pal3_asset_bundle_prepare_gameplay(&assets);
            if (asset_result == PAL3_ASSET_OK) {
                pal3_log_assets(&assets);
                result = pal3_run_game(&platform, &assets, PAL3_START_AUTOTEST);
            } else result = pal3_run_error(&platform, asset_result);
        } else {
            result = PAL3_RUN_RETURN_TITLE;
        }
        while (result == PAL3_RUN_RETURN_TITLE ||
               result == PAL3_RUN_LOAD_FAILED) {
                pal3_title_choice_t choice = pal3_run_title(
                    &platform, &assets, title_status
                );
                if (choice == PAL3_TITLE_EXIT) {
                    result = 0;
                    break;
                }
                asset_result = pal3_asset_bundle_prepare_gameplay(&assets);
                if (asset_result != PAL3_ASSET_OK) {
                    result = pal3_run_error(&platform, asset_result);
                    break;
                }
                pal3_log_assets(&assets);
                result = pal3_run_game(
                    &platform,
                    &assets,
                    choice == PAL3_TITLE_NEW_GAME
                        ? PAL3_START_NEW_GAME
                        : PAL3_START_LOAD_GAME
                );
                title_status = result == PAL3_RUN_LOAD_FAILED
                    ? "没有可读取的存档" : "";
        }
        pal3_asset_bundle_unload(&assets);
    }
    pal3_log_u32(
        "PRE_PLATFORM_SHUTDOWN_MEM_CURRENT=", pal3_memory_current()
    );
    pal3_log_u32(
        "SHUTDOWN_MEM_HIGH_WATER=", pal3_memory_high_water()
    );
    pal3_platform_shutdown(&platform);
#if defined(H1PAL3_NATIVE) && PAL3_CPU_MHZ > 336
    /* Do not issue filesystem writes after an unconfirmed clock restore. */
    if(h1_clock_stats[2]==4u)return 42;
    pal3_log_u32("CPU_CLOCK_EXIT_STATE=",h1_clock_stats[2]);
    pal3_log_u32("CPU_CLOCK_EXIT_ERROR=",h1_clock_stats[3]);
    pal3_log_u32("CPU_CLOCK_RESTORED_CPCCR=",h1_clock_stats[41]);
    pal3_log_u32("CPU_CLOCK_RESTORED_CPPCR=",h1_clock_stats[42]);
#endif
    pal3_log_u32("SHUTDOWN_MEM_CURRENT=", pal3_memory_current());
    pal3_log_u32(
        PAL3_LOG_MEM "FAILED_ALLOCS=", pal3_memory_failed_allocations()
    );
    pal3_log_u32(
        PAL3_LOG_MEM "INVALID_FREES=", pal3_memory_invalid_frees()
    );
    pal3_log_flush();
    if (pal3_memory_current() != 0u)
        result = result == 0 ? 40 : result;
    return result;
}
