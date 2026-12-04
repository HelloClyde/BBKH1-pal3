#include "bda_sdk.h"
#include "pal3_diagnostics.h"
#include "pal3_game.h"
#include "pal3_combo.h"
#include "pal3_combo_camera.h"
#include "pal3_combo_weapon.h"
#include "pal3_performance.h"
#include "pal3_memory.h"
#include "pal3_nav.h"
#include "pal3_renderer.h"
#include "pal3_combat_ui.h"
#include "pal3_viewport.h"
#include "pal3_actor_pose.h"
#include "pal3_field_hud.h"
#include "npc_ai_data.inc"

#define PAL3_START_X_Q16 (676 * 65536)
#define PAL3_START_Z_Q16 (-918 * 65536)
#define PAL3_MOVE_Q16_PER_TICK 196608
#define PAL3_FREE_CAMERA_YAW_Q16_PER_TICK (2 * 65536)
#define PAL3_FREE_CAMERA_PITCH_Q16_PER_TICK (2 * 65536)
#define PAL3_SAILING_MOVE_Q16_PER_TICK 393216
#define PAL3_SKI_JUMP_TICKS 24u
#define PAL3_SKI_JUMP_HEIGHT 90
#define PAL3_SKI_BOOST_ADD_TICKS 6u
#define PAL3_SKI_BOOST_MAX_TICKS 18u
#define PAL3_SKI_STUMBLE_TICKS 12u
#define PAL3_SKI_BALL_INITIAL_GAP 60u
#define PAL3_SKI_BALL_COLLISION_GAP 6u
#define PAL3_INTERACTION_RANGE_UNITS 180
#define PAL3_SWITCH_INTERACTION_RANGE_UNITS 300
#define PAL3_HIDE_FIGHT_GUARD_ACTOR_ID 277u
#define PAL3_HIDE_FIGHT_SUCCESS_PROC_ID 1701u
#define PAL3_HIDE_FIGHT_FAILURE_PROC_ID 1702u
#define PAL3_HIDE_FIGHT_CLOSE_RANGE 24u
#define PAL3_HIDE_FIGHT_VIEW_RANGE 72u
#define PAL3_CAVE_GAME_DURATION_TICKS 1800u
#define PAL3_CAVE_GAME_RESULT_TICKS 45u
#define PAL3_CAVE_GAME_CATCH_RANGE 24u
#define PAL3_CAVE_GAME_EXIT_PROC_ID 122u
#define PAL3_NO_TRIGGER_NODE 0xffffu

#define PAL3_CAMERA_RIGHT_X_Q15 26554
#define PAL3_CAMERA_RIGHT_Z_Q15 (-19200)
#define PAL3_CAMERA_FORWARD_X_Q15 (-19200)
#define PAL3_CAMERA_FORWARD_Z_Q15 (-26554)
#define PAL3_DIAGONAL_Q15 23170
#define PAL3_SCRIPT_WALK_Q16_PER_TICK 196608
#define PAL3_SCRIPT_RUN_Q16_PER_TICK 393216
#include "pal3_emote.h"
#define PAL3_EFFECT_DURATION_TICKS 45u
#define PAL3_COMBAT_ACTION_DURATION_TICKS 12u
#define PAL3_COMBAT_AUTO_TARGET_ALLY 0x80u
#define PAL3_COMBAT_AUTO_TARGET_EXACT 0x40u
#define PAL3_COMBAT_AUTO_TARGET_INDEX_MASK 0x3fu
#define PAL3_COMBAT_AUTO_TARGET_NONE 0xffu
#define PAL3_FADE_DURATION_TICKS 90u
#define PAL3_ROLE_FADE_DURATION_TICKS 75u
#define PAL3_CLIMB_SPEED_UNITS_PER_SECOND 40u
#define PAL3_CLIMB_MIN_HEIGHT 40
#define PAL3_CLIMB_MAX_HEIGHT 400
#define PAL3_CARRIER_SPEED_UNITS_PER_SECOND 100u
#define PAL3_CARRIER_BOARD_RANGE_UNITS 48u
#define PAL3_ROLE_COLLISION_RANGE_UNITS 48
#define PAL3_ITEM_INTERACTION_RANGE_UNITS 100
#define PAL3_PARTY_TRAIL_SAMPLE_UNITS 12
#define PAL3_PARTY_FOLLOW_GAP_SAMPLES 4u
#define PAL3_PARTY_FOLLOW_REACHED_UNITS 4
#define PAL3_PARTY_FOLLOW_STEP_Q16 (4 * 65536)
#define PAL3_PARTY_FOLLOW_WARP_UNITS 240
#define PAL3_CARRIER_HEIGHT_RANGE_UNITS 24
#define PAL3_CARRIER_EXIT_DISTANCE_UNITS 72
#define PAL3_LIFT_DURATION_TICKS 75u
#define PAL3_CARRIER_STATE_BASE 0xf8u
#define PAL3_CARRIER_STATE_REVERSE 0x01u
#define PAL3_CARRIER_STATE_CARRY 0x02u
#define PAL3_CARRIER_STATE_LATCH 0xf7u
#define PAL3_LIFT_STATE_CARRY 0xfcu
#define PAL3_OBJECT_ANIMATION_FORWARD 1u
#define PAL3_OBJECT_ANIMATION_REVERSE 2u

#define PAL3_VIEW_RIGHT_X_Q15 26554
#define PAL3_VIEW_RIGHT_Y_Q15 0
#define PAL3_VIEW_RIGHT_Z_Q15 (-19200)
#define PAL3_VIEW_UP_X_Q15 (-7679)
#define PAL3_VIEW_UP_Y_Q15 30033
#define PAL3_VIEW_UP_Z_Q15 (-10620)
#define PAL3_VIEW_FORWARD_X_Q15 (-17598)
#define PAL3_VIEW_FORWARD_Y_Q15 (-13105)
#define PAL3_VIEW_FORWARD_Z_Q15 (-24338)
#define PAL3_VIEW_DISTANCE_Q16 (888 * 65536)

const s16 g_pal3_sine_q15[16] = {
    0, 12539, 23170, 30273,
    32767, 30273, 23170, 12539,
    0, -12539, -23170, -30273,
    -32767, -30273, -23170, -12539
};

const s16 g_pal3_cosine_q15[16] = {
    32767, 30273, 23170, 12539,
    0, -12539, -23170, -30273,
    -32767, -30273, -23170, -12539,
    0, 12539, 23170, 30273
};

static s16 pal3_sine_degrees_q15(s32 degrees);
static u32 pal3_sine_ratio_q16(u32 elapsed, u32 duration);
static const pal3_scn_node_disk_t *pal3_scene_node_by_id(
    const pal3_scene_asset_t *scene, u16 object_id
);
static void pal3_game_world_rotation_reset(pal3_game_t *game);
static void pal3_game_script_path_clear(pal3_game_t *game);
static u16 pal3_party_actor_model(
    const pal3_game_t *game, u32 actor_id
);
static int pal3_game_team_spawn_member(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 actor_id,
    u32 spawn_index
);
static pal3_npc_t *pal3_game_find_npc(
    pal3_game_t *game, s32 role_id
);
static int pal3_game_role_is_player(
    const pal3_game_t *game, s32 role_id
);
static int pal3_game_npc_is_party_follower(
    const pal3_game_t *game, const pal3_npc_t *npc
);
static void pal3_game_party_trail_reset(pal3_game_t *game);
static void pal3_game_party_follow_update(
    pal3_game_t *game, const pal3_scene_asset_t *scene
);
static int pal3_game_maze_switch_exists(
    const pal3_game_t *game,
    const char *scene,
    const char *subscene,
    u16 object_id
);

static const u32 g_cave_game_rewards[4] = {
    80015u, 83012u, 8154u, 8153u
};

static s32 pal3_abs_s32(s32 value)
{
    return value < 0 ? -value : value;
}

s32 __attribute__((noinline)) pal3_div_s64_s32(
    long long numerator, s32 denominator
)
{
    unsigned long long bits = (unsigned long long)numerator;
    u32 low = (u32)bits;
    u32 high = (u32)(bits >> 32);
    u32 divisor = (u32)denominator;
    u32 negative = high >> 31;
    u32 quotient = 0u;
    u32 remainder;
    u32 index;
    if (negative != 0u) {
        low = 0u - low;
        high = ~high + (low == 0u);
    }
    if (denominator < 0) {
        divisor = 0u - divisor;
        negative ^= 1u;
    }
    if (divisor == 0u || high >= divisor)
        return 0;
    remainder = high;
    for (index = 0u; index < 32u; ++index) {
        u32 overflow = remainder >> 31;
        remainder = (remainder << 1) | (low >> 31);
        low <<= 1;
        quotient <<= 1;
        if (overflow != 0u || remainder >= divisor) {
            remainder -= divisor;
            quotient |= 1u;
        }
    }
    return negative != 0u
        ? (s32)(0u - quotient)
        : (s32)quotient;
}

static s32 __attribute__((noinline)) pal3_lerp_q16(
    s32 start, s32 target, u32 elapsed, u32 duration
)
{
    return start + (s32)(
        pal3_div_s64_s32(
            ((long long)target - (long long)start) * elapsed,
            (s32)duration
        )
    );
}

static char pal3_ascii_upper(char value)
{
    if (value >= 'a' && value <= 'z')
        return (char)(value - ('a' - 'A'));
    return value;
}

static int __attribute__((noinline)) pal3_action_name_equal(
    const char *left, const char *right
)
{
    if (!left || !right)
        return 0;
    while (*left && *right) {
        if (pal3_ascii_upper(*left) != pal3_ascii_upper(*right))
            return 0;
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

static const char *pal3_default_action(u16 actor_id);

static int __attribute__((noinline))
pal3_game_actor_action_used_by_other_role(
    const pal3_game_t *game,
    u16 actor_id,
    const char *action,
    int exclude_player,
    const pal3_npc_t *excluded_npc
)
{
    u32 index;
    if (!game || actor_id == 0u || !action)
        return 0;
    if (!exclude_player && actor_id == 101u &&
        ((game->player.action_active &&
          pal3_action_name_equal(game->player.action_name, action)) ||
         pal3_action_name_equal(game->player.texture_action, action)))
        return 1;
    for (index = 0u; index < game->npc_count; ++index) {
        const pal3_npc_t *npc = &game->npcs[index];
        if (npc == excluded_npc || npc->actor_id != actor_id)
            continue;
        if (pal3_action_name_equal(npc->action_name, action) ||
            pal3_action_name_equal(npc->texture_action, action))
            return 1;
    }
    return 0;
}

const char *pal3_game_actor_movement_action(
    u16 actor_id, s32 mode
)
{
    if (actor_id >= 101u && actor_id <= 110u) {
        if (mode == 1)
            return "C03";
        if (mode == 2)
            return "C15";
        return "C02";
    }
    return "Z3";
}

int pal3_game_role_movement_begin(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 mode
)
{
    pal3_npc_t *npc;
    const char *action;
    u16 actor_id;
    /* Q09/1001 authors mode 9; retail falls back to walking for an unknown
     * non-run/non-backwards mode. Keep other unsupported values strict. */
    if (!game || !assets || mode < 0 || (mode > 2 && mode != 9))
        return -1;
    npc = pal3_game_find_npc(game, role_id);
    if (pal3_game_role_is_player(game, role_id)) {
        actor_id = 101u;
    } else if (npc) {
        actor_id = npc->actor_id;
    } else {
        return -2;
    }
    if (pal3_game_role_action_stop(
            game, assets, role_id, 0
        ) != 0)
        return -3;
    action = pal3_game_actor_movement_action(actor_id, mode);
    if (!pal3_asset_find_actor_clip(assets, actor_id, action) &&
        pal3_asset_bundle_load_actor_clip(
            assets, actor_id, action
        ) != PAL3_ASSET_OK) {
        if ((action[0] == 'C' && action[1] == '0' &&
             action[2] == '2') ||
            (!pal3_asset_find_actor_clip(assets, actor_id, "C02") &&
             pal3_asset_bundle_load_actor_clip(
                 assets, actor_id, "C02"
             ) != PAL3_ASSET_OK)) {
            /*
             * Movement is story state; its optional display clip is not.
             * A stale resource tree or a transient clip-cache failure must
             * not strand the SCE VM before the role has moved.  The renderer
             * already falls back to the actor's standing clip when C02/C03/
             * C15 is unavailable, so keep the authored path executable and
             * leave one explicit diagnostic for the device log.
             */
            pal3_log_u32(
                PAL3_LOG_SCE_ROLE "MOVE_CLIP_FALLBACK=", actor_id
            );
        }
    }
    if (npc) {
        npc->movement_mode = (u8)mode;
        npc->movement_ticks = 0u;
    } else {
        game->player.movement_mode = (u8)mode;
        game->player.movement_ticks = 0u;
    }
    return 0;
}

static void pal3_game_release_action_clip(
    const pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    u16 actor_id,
    const char *action,
    const char *texture_action,
    int exclude_player,
    const pal3_npc_t *excluded_npc
)
{
    if (!game || !assets || actor_id == 0u || !action ||
        action[0] == '\0' ||
        /* Dynamic story roles return to this clip after every finite or
         * explicitly ended action.  Keep the standing clip resident until
         * the scene collector unloads it; otherwise RoleEndAction/auto-stand
         * only restores its name and the actor vanishes until another clip
         * is requested. */
        pal3_action_name_equal(
            action, pal3_default_action(actor_id)
        ) ||
        pal3_action_name_equal(texture_action, action) ||
        pal3_game_actor_action_used_by_other_role(
            game, actor_id, action, exclude_player, excluded_npc
        ))
        return;
    pal3_asset_bundle_unload_actor_clip(assets, actor_id, action);
}

static int pal3_scene_code_equal(
    const char *value, char prefix, char first_digit, char second_digit
)
{
    return value &&
        pal3_ascii_upper(value[0]) == prefix &&
        value[1] == first_digit &&
        value[2] == second_digit &&
        value[3] == '\0';
}

static int pal3_subscene_equal(
    const char *value, char digit
)
{
    return value && value[0] == digit && value[1] == '\0';
}

static s32 pal3_scale_diagonal(s32 value)
{
    return value * PAL3_DIAGONAL_Q15 / 32768;
}

static s32 pal3_max_abs_s32(s32 first, s32 second)
{
    s32 first_abs = pal3_abs_s32(first);
    s32 second_abs = pal3_abs_s32(second);
    return first_abs > second_abs ? first_abs : second_abs;
}

static u32 pal3_scene_key(
    const char *scene, const char *subscene
)
{
    const char *parts[2];
    u32 hash = 2166136261u;
    u32 part_index;
    parts[0] = scene;
    parts[1] = subscene;
    if (!scene || !subscene ||
        scene[0] == '\0' || subscene[0] == '\0')
        return 0u;
    for (part_index = 0u; part_index < 2u; ++part_index) {
        const char *cursor = parts[part_index];
        while (*cursor) {
            hash ^= (u8)*cursor++;
            hash *= 16777619u;
        }
        if (part_index == 0u) {
            hash ^= (u8)'/';
            hash *= 16777619u;
        }
    }
    return hash != 0u ? hash : 1u;
}

static void pal3_copy_action(
    char destination[PAL3_ACTION_NAME_CAPACITY],
    const char *source
)
{
    u32 index = 0u;
    if (!destination)
        return;
    if (source) {
        while (index + 1u < PAL3_ACTION_NAME_CAPACITY &&
               source[index] != '\0') {
            destination[index] = source[index];
            ++index;
        }
    }
    destination[index] = '\0';
    while (++index < PAL3_ACTION_NAME_CAPACITY)
        destination[index] = '\0';
}

static int pal3_copy_texture_action(
    char destination[PAL3_ACTION_NAME_CAPACITY],
    const char *source
)
{
    u32 input = 0u;
    u32 output = 0u;
    if (!destination || !source)
        return -1;
    while (source[input] != '\0') {
        char value = source[input++];
        if ((value >= 'a' && value <= 'z') ||
            (value >= 'A' && value <= 'Z') ||
            (value >= '0' && value <= '9')) {
            if (output + 1u >= PAL3_ACTION_NAME_CAPACITY)
                return -2;
            destination[output++] = value;
        } else if (value != '_' && value != '-') {
            return -3;
        }
    }
    if (output == 0u)
        return -4;
    destination[output] = '\0';
    while (++output < PAL3_ACTION_NAME_CAPACITY)
        destination[output] = '\0';
    return 0;
}

static const char *pal3_default_action(u16 actor_id)
{
    if (actor_id == 101u || actor_id == 104u ||
        actor_id == 105u || actor_id == 107u ||
        actor_id == 102u || actor_id == 109u)
        return "J01";
    if (actor_id == 106u)
        return "Z04";
    if (actor_id == 108u)
        return "C01";
    if (actor_id == 110u)
        return "J02";
    if (actor_id == 259u)
        return "Z2";
    if (actor_id == 289u)
        return "30";
    return "Z1";
}

static pal3_nav_result_t pal3_try_position(
    pal3_player_t *player,
    const pal3_scene_asset_t *scene,
    const pal3_object_state_t *objects,
    s32 world_x_q16,
    s32 world_z_q16
)
{
    s16 height = player->world_y;
    u16 distance = 0u;
    pal3_nav_result_t result = pal3_nav_sample(
        scene,
        player->nav_layer,
        world_x_q16,
        world_z_q16,
        &height,
        &distance
    );
    if (result == PAL3_NAV_BLOCKED && objects) {
        s32 world_x = world_x_q16 >> 16;
        s32 world_z = world_z_q16 >> 16;
        u32 sector_index;
        for (sector_index = 0u;
             sector_index < scene->sector_count;
             ++sector_index) {
            const pal3_scene_sector_disk_t *sector =
                &scene->sectors[sector_index];
            u16 object_id = sector->object_id;
            const pal3_scn_node_disk_t *node;
            if (object_id >= PAL3_MAX_SCENE_OBJECTS ||
                objects[object_id].disabled ||
                objects[object_id].move_duration_ticks != 0u)
                continue;
            node = pal3_scene_node_by_id(scene, object_id);
            if (!node || node->node_type != 22u ||
                pal3_abs_s32(
                    height - sector->maximum_y -
                    (objects[object_id].offset_y_q16 >> 16)
                ) > 8)
                continue;
            if (world_x >= sector->minimum_x &&
                world_x <= sector->maximum_x &&
                world_z >= sector->minimum_z &&
                world_z <= sector->maximum_z) {
                result = PAL3_NAV_OK;
                break;
            }
        }
    }
    if (result == PAL3_NAV_OK) {
        player->world_x_q16 = world_x_q16;
        player->world_z_q16 = world_z_q16;
        player->world_y = height;
        player->nav_distance = distance;
    }
    return result;
}

static int pal3_game_snap_player_to_nav(
    pal3_player_t *player,
    const pal3_scene_asset_t *scene,
    const pal3_object_state_t *objects
)
{
    const pal3_nav_layer_disk_t *layer;
    u32 origin_x;
    u32 origin_z;
    u32 radius;
    u32 maximum_radius;
    if (!player || !scene || scene->nav_layer_count == 0u)
        return -1;
    if (player->nav_layer >= scene->nav_layer_count)
        player->nav_layer = 0u;
    layer = &scene->nav_layers[player->nav_layer];
    if (pal3_try_position(
            player,
            scene,
            objects,
            player->world_x_q16,
            player->world_z_q16
        ) == PAL3_NAV_OK)
        return 0;
    if (pal3_nav_world_to_cell(
            scene,
            player->nav_layer,
            player->world_x_q16,
            player->world_z_q16,
            &origin_x,
            &origin_z
        ) != PAL3_NAV_OK) {
        origin_x = layer->width / 2u;
        origin_z = layer->height / 2u;
    }
    maximum_radius = layer->width > layer->height
        ? layer->width : layer->height;
    for (radius = 1u; radius <= maximum_radius; ++radius) {
        s32 delta_x;
        for (delta_x = -(s32)radius;
             delta_x <= (s32)radius;
             ++delta_x) {
            s32 absolute_x =
                delta_x < 0 ? -delta_x : delta_x;
            s32 delta_z = (s32)radius - absolute_x;
            u32 sign_count = delta_z == 0 ? 1u : 2u;
            u32 sign_index;
            for (sign_index = 0u;
                 sign_index < sign_count;
                 ++sign_index) {
                s32 cell_x = (s32)origin_x + delta_x;
                s32 cell_z = (s32)origin_z +
                    (sign_index == 0u ? delta_z : -delta_z);
                s32 world_x;
                s32 world_z;
                if (cell_x < 0 || cell_z < 0 ||
                    (u32)cell_x >= layer->width ||
                    (u32)cell_z >= layer->height)
                    continue;
                world_x = layer->origin_x_q16 +
                    cell_x * layer->step_x_q16;
                world_z = layer->origin_z_q16 +
                    cell_z * layer->step_z_q16;
                if (pal3_try_position(
                        player, scene, objects, world_x, world_z
                    ) == PAL3_NAV_OK)
                    return 0;
            }
        }
    }
    return -2;
}

static int pal3_game_player_set_nav_cell(
    pal3_game_t *game,
    const pal3_scene_asset_t *scene,
    u32 nav_x,
    u32 nav_z
)
{
    const pal3_nav_layer_disk_t *layer;
    s32 world_x_q16;
    s32 world_z_q16;
    s16 height;
    u16 distance;
    if (!game || !scene || scene->nav_layer_count == 0u ||
        game->player.nav_layer >= scene->nav_layer_count)
        return -1;
    layer = &scene->nav_layers[game->player.nav_layer];
    if (nav_x >= layer->width || nav_z >= layer->height)
        return -2;
    world_x_q16 = layer->origin_x_q16 +
        (s32)nav_x * layer->step_x_q16;
    world_z_q16 = layer->origin_z_q16 +
        (s32)nav_z * layer->step_z_q16;
    if (pal3_nav_sample(
            scene,
            game->player.nav_layer,
            world_x_q16,
            world_z_q16,
            &height,
            &distance
        ) != PAL3_NAV_OK)
        return -3;
    game->player.world_x_q16 = world_x_q16;
    game->player.world_z_q16 = world_z_q16;
    game->player.world_y = height;
    game->player.nav_distance = distance;
    game->player.moving = 0u;
    return 0;
}

static void pal3_game_ski_place_at_index(
    pal3_game_t *game,
    const pal3_scene_asset_t *scene,
    u32 index
)
{
    const pal3_ski_path_point_disk_t *point;
    point = &scene->ski_path[index];
    game->ski_path_index = (u16)index;
    game->player.world_x_q16 = (s32)point->x * 65536;
    game->player.world_z_q16 = (s32)point->z * 65536;
    game->player.world_y = point->y;
    game->ski_camera_ground_y = point->y;
    /* Rounded 16-way headings alternate at their boundary (e.g. samples
     * 91/92). A 160-unit course tangent keeps board and camera continuous. */
    {
        u32 first = index > 8u ? index-8u : 0u;
        u32 last = index+8u < scene->ski_path_count ? index+8u : scene->ski_path_count-1u;
        s32 fx, fz;
        pal3_actor_unit_facing(
            (s16)(scene->ski_path[last].x-scene->ski_path[first].x),
            (s16)(scene->ski_path[last].z-scene->ski_path[first].z), &fx, &fz);
        game->player.facing_x_q15 = (s16)fx;
        game->player.facing_z_q15 = (s16)fz;
    }
}

static void pal3_game_ski_update(
    pal3_game_t *game,
    const pal3_scene_asset_t *scene,
    const pal3_input_state_t *input
)
{
    u32 step = 1u;
    u32 old_index = game->ski_path_index;
    u32 next_index;
    u32 index;
    if (game->ski_elapsed_ticks >= PAL3_SKI_TIME_LIMIT_SECONDS*30u-1u) {
        game->ski_elapsed_ticks=(u16)(PAL3_SKI_TIME_LIMIT_SECONDS*30u);
        game->ski_failed=1u;
        game->ski_treasure_mask=0u;
        game->sailing_reached_exit=1u;
        game->player.moving=0u;
        return;
    }
    if (old_index + 1u >= scene->ski_path_count) {
        game->sailing_reached_exit = 1u;
        game->player.moving = 0u;
        return;
    }
    if (input->pressed & PAL3_ACTION_CONFIRM) {
        u32 boost_ticks = game->ski_boost_ticks +
            PAL3_SKI_BOOST_ADD_TICKS;
        game->ski_boost_ticks = (u8)(
            boost_ticks > PAL3_SKI_BOOST_MAX_TICKS
                ? PAL3_SKI_BOOST_MAX_TICKS : boost_ticks
        );
    }
    if ((input->pressed & (PAL3_ACTION_CANCEL | PAL3_ACTION_UP)) &&
        game->ski_jump_ticks == 0u)
        game->ski_jump_ticks = PAL3_SKI_JUMP_TICKS;
    if (game->ski_stumble_ticks != 0u) {
        --game->ski_stumble_ticks;
        game->ski_jump_ticks = 0u;
        game->ski_boost_ticks = 0u;
        step = 0u;
    } else if (game->ski_boost_ticks != 0u) {
        /* The restored 59-second limit needs sustained acceleration to
         * finish the complete 2709-sample retail course. The old alternating
         * 1/2-sample boost could not reach the exit even with perfect input. */
        step=2u;
        --game->ski_boost_ticks;
    }
    next_index = old_index + step;
    if (next_index >= scene->ski_path_count)
        next_index = scene->ski_path_count - 1u;
    if (step != 0u) {
        pal3_game_ski_place_at_index(game, scene, next_index);
        for (index = old_index + 1u;
             index <= next_index;
             ++index) {
            u32 event = scene->ski_path[index].event;
            if (event >= PAL3_SKI_EVENT_OBSTACLE_FIRST &&
                event <= PAL3_SKI_EVENT_OBSTACLE_LAST) {
                u32 obstacle = event - PAL3_SKI_EVENT_OBSTACLE_FIRST;
                game->ski_obstacle_mask |= (u8)(1u << obstacle);
                if (game->ski_jump_ticks == 0u) {
                    if (obstacle == 4u) {
                        game->ski_failed = 1u;
                        game->ski_treasure_mask = 0u;
                        game->sailing_reached_exit = 1u;
                        game->player.moving = 0u;
                        return;
                    }
                    game->ski_stumble_ticks =
                        PAL3_SKI_STUMBLE_TICKS;
                    game->ski_boost_ticks = 0u;
                }
            } else if (
                event >= PAL3_SKI_EVENT_TREASURE_FIRST &&
                event <= PAL3_SKI_EVENT_TREASURE_LAST &&
                game->ski_jump_ticks != 0u
            ) {
                u32 slot = event - PAL3_SKI_EVENT_TREASURE_FIRST;
                u32 reward;
                for (reward = 0u; reward < 3u; ++reward) {
                    u32 reward_slot = PAL3_SKI_REWARD_SLOT(
                        game->ski_reward_seed, reward
                    );
                    if (slot == reward_slot)
                        game->ski_treasure_mask |= (u8)(1u << slot);
                }
            } else if (event == PAL3_SKI_EVENT_BALL_START &&
                       game->ski_ball_index == 0u) {
                game->ski_ball_index = (u16)(
                    index > PAL3_SKI_BALL_INITIAL_GAP
                        ? index - PAL3_SKI_BALL_INITIAL_GAP : 1u
                );
            }
        }
    }
    if (game->ski_jump_ticks != 0u) {
        u32 elapsed = PAL3_SKI_JUMP_TICKS -
            game->ski_jump_ticks + 1u;
        s32 jump_height = (s32)(
            4u * PAL3_SKI_JUMP_HEIGHT * elapsed *
            (PAL3_SKI_JUMP_TICKS - elapsed) /
            (PAL3_SKI_JUMP_TICKS * PAL3_SKI_JUMP_TICKS)
        );
        game->player.world_y = (s16)(
            (s32)game->player.world_y + jump_height
        );
        --game->ski_jump_ticks;
    }
    if (game->ski_elapsed_ticks != 0xffffu)
        ++game->ski_elapsed_ticks;
    game->player.moving = step != 0u;
    if (step != 0u)
        ++game->player.movement_ticks;
    if (game->ski_ball_index != 0u) {
        u32 ball_step = 1u +
            (game->ski_elapsed_ticks % 3u == 0u);
        u32 ball_index = game->ski_ball_index + ball_step;
        game->ski_ball_index = (u16)(
            ball_index >= scene->ski_path_count
                ? scene->ski_path_count - 1u : ball_index
        );
        if ((u32)game->ski_ball_index +
                PAL3_SKI_BALL_COLLISION_GAP >= next_index) {
            game->ski_failed = 1u;
            game->ski_treasure_mask = 0u;
            game->sailing_reached_exit = 1u;
            game->player.moving = 0u;
            return;
        }
    }
    if (next_index + 1u >= scene->ski_path_count) {
        for (index = 0u; index < PAL3_SKI_REWARD_COUNT; ++index) {
            u32 slot = PAL3_SKI_REWARD_SLOT(
                game->ski_reward_seed, index
            );
            if (game->ski_treasure_mask & (1u << slot))
                (void)pal3_game_inventory_add(
                    game, scene->ski_rewards[index], 1u
                );
        }
        game->ski_failed = 2u;
        game->sailing_reached_exit = 1u;
        game->player.moving = 0u;
    }
}

static int pal3_game_sailing_place_player(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    u32 nav_x;
    u32 nav_z;
    if (!game || !assets || !game->sailing_active)
        return -1;
    if (pal3_scene_code_equal(
            assets->current_scene, 'M', '0', '4'
        ) && game->sailing_segment == 0u) {
        if (pal3_subscene_equal(assets->current_subscene, '1')) {
            const pal3_nav_layer_disk_t *layer;
            if (assets->scene.nav_layer_count == 0u)
                return -2;
            layer = &assets->scene.nav_layers[0];
            if (layer->height <= 48u)
                return -2;
            nav_x = layer->width / 2u;
            nav_z = layer->height - 48u;
            game->sailing_subscene = 1u;
        } else if (pal3_subscene_equal(
                       assets->current_subscene, '2'
                   )) {
            nav_x = 38u;
            nav_z = 555u;
            game->sailing_subscene = 2u;
        } else {
            return -2;
        }
        game->player.facing_x_q15 = 0;
        game->player.facing_z_q15 = -32767;
    } else if (pal3_scene_code_equal(
                   assets->current_scene, 'M', '0', '5'
               ) && game->sailing_segment == 1u) {
        nav_x = 194u;
        if (pal3_subscene_equal(assets->current_subscene, '1')) {
            nav_z = 50u;
            game->sailing_subscene = 1u;
        } else if (pal3_subscene_equal(
                       assets->current_subscene, '2'
                   )) {
            nav_z = 50u;
            game->sailing_subscene = 2u;
        } else if (pal3_subscene_equal(
                       assets->current_subscene, '3'
                   )) {
            nav_z = 54u;
            game->sailing_subscene = 3u;
        } else {
            return -2;
        }
        game->player.facing_x_q15 = 0;
        game->player.facing_z_q15 = 32767;
    } else if (pal3_scene_code_equal(
                   assets->current_scene, 'M', '2', '2'
               ) && game->sailing_segment == 2u &&
               pal3_subscene_equal(
                   assets->current_subscene, '6'
               )) {
        if (!assets->scene.ski_path ||
            assets->scene.ski_path_count < 2u ||
            !assets->scene.ski_rewards ||
            assets->scene.ski_reward_count != 3u) {
            game->sailing_active = 0u;
            return -2;
        }
        game->player.nav_layer = 1u;
        game->sailing_subscene = 6u;
        game->sailing_reached_exit = 0u;
        game->ski_path_index = 0u;
        pal3_game_ski_place_at_index(game, &assets->scene, 0u);
        pal3_game_fade_start(game, 1, 0);
        return 0;
    } else {
        game->sailing_active = 0u;
        game->sailing_reached_exit = 0u;
        return 1;
    }
    game->sailing_reached_exit = 0u;
    {
        int place_result = pal3_game_player_set_nav_cell(
            game, &assets->scene, nav_x, nav_z
        );
        if (place_result == 0)
            pal3_game_fade_start(game, 1, 0);
        return place_result;
    }
}

static int pal3_game_sailing_at_exit(
    const pal3_game_t *game, const pal3_scene_asset_t *scene
)
{
    const pal3_nav_layer_disk_t *layer;
    u32 cell_x;
    u32 cell_z;
    if (!game || !scene || !game->sailing_active)
        return 0;
    if (
        scene->nav_layer_count == 0u ||
        pal3_nav_world_to_cell(
            scene,
            game->player.nav_layer,
            game->player.world_x_q16,
            game->player.world_z_q16,
            &cell_x,
            &cell_z
        ) != PAL3_NAV_OK)
        return 0;
    layer = &scene->nav_layers[game->player.nav_layer];
    if (game->sailing_segment == 0u)
        return cell_z <= 5u;
    return layer->height > 6u &&
        cell_z >= layer->height - 6u;
}

static u16 pal3_role_actor_id(
    const pal3_scene_asset_t *scene,
    const pal3_scn_role_disk_t *role
)
{
    const char *name;
    u32 value = 0u;
    u32 count = 0u;
    if (!scene || !role ||
        role->name_offset >= scene->scn_strings_size)
        return 0u;
    name = scene->scn_strings + role->name_offset;
    if ((name[0] == 'b' || name[0] == 'B') &&
        name[1] >= '0' && name[1] <= '9' &&
        name[2] >= '0' && name[2] <= '9' &&
        name[3] == '\0') {
        return (u16)(
            0xb000u +
            (u16)(name[1] - '0') * 10u +
            (u16)(name[2] - '0')
        );
    }
    while (*name >= '0' && *name <= '9' && count < 5u) {
        value = value * 10u + (u32)(*name - '0');
        ++name;
        ++count;
    }
    return count != 0u && value <= 0xffffu ? (u16)value : 0u;
}

static void pal3_facing_from_degrees(
    s32 degrees_q16, s16 *facing_x, s16 *facing_z
)
{
    s32 degrees = degrees_q16 / 65536;
    u32 direction;
    while (degrees < 0)
        degrees += 360;
    degrees %= 360;
    direction = (u32)(degrees * 16 + 180) / 360u;
    direction &= 15u;
    *facing_x = g_pal3_sine_q15[direction];
    *facing_z = g_pal3_cosine_q15[direction];
}

static const pal3_scene_encounter_disk_t *pal3_scene_encounter_find(
    const pal3_scene_asset_t *scene, u16 role_id
)
{
    u32 i;
    for (i = 0u; i < scene->encounter_count; ++i)
        if (scene->encounters[i].role_id == role_id)
            return &scene->encounters[i];
    return 0;
}

static u16 pal3_scene_pickup_slot(
    const pal3_scene_asset_t *scene, u16 object_id
)
{
    u32 i;
    for (i = 0u; i < scene->pickup_count; ++i)
        if (scene->pickups[i].object_id == object_id)
            return scene->pickups[i].persistent_slot;
    return 0u;
}

static int pal3_progress_bit(const u32 *words, u16 encoded_slot)
{
    u32 slot;
    if (encoded_slot == 0u || encoded_slot > 1024u)
        return 0;
    slot = encoded_slot - 1u;
    return (words[slot / 32u] >> (slot % 32u)) & 1u;
}

static void pal3_game_init_npcs(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    u32 role_index;
    for (role_index = 0u;
         role_index < assets->scene.role_count &&
         game->npc_count < PAL3_MAX_SCENE_NPCS;
         ++role_index) {
        const pal3_scn_role_disk_t *source =
            &assets->scene.roles[role_index];
        pal3_npc_t *npc;
        u16 actor_id = pal3_role_actor_id(&assets->scene, source);
        s16 height = 0;
        u16 distance = 0u;
        pal3_nav_result_t result;
        result = pal3_nav_sample(
            &assets->scene,
            source->nav_layer,
            source->position_x_q16,
            source->position_z_q16,
            &height,
            &distance
        );
        /* Retail Q11/n03 role 11 lies outside NAV. The walk mesh must not
         * delete authored actors, including static dialogue targets. */
        if (result == PAL3_NAV_OUTSIDE || result == PAL3_NAV_BAD_LAYER) {
            height = 0;
            distance = 0u;
        }
        if (source->index == 2u &&
            (actor_id == 105u || actor_id == 106u)) {
            actor_id = game->longkui_ghost ? 106u : 105u;
        }
        npc = &game->npcs[game->npc_count++];
        bda_memset(npc, 0, sizeof(*npc));
        npc->world_x_q16 = source->position_x_q16;
        npc->world_z_q16 = source->position_z_q16;
        npc->world_y = height;
        npc->scale_q8 = 256u;
        npc->nav_distance = distance;
        npc->source_role_index = source->index;
        npc->actor_id = actor_id;
        npc->first_waypoint = source->first_waypoint;
        npc->waypoint_count = source->waypoint_count;
        npc->waypoint_index = 0u;
        npc->nav_layer = source->nav_layer;
        npc->path_mode = source->path_mode;
        /* 0x4128AB: authored WalkSpeed, or retail default 80 units/s.
         * Wander halves it (0x412A69); Patrol does not. */
        npc->move_speed = source->move_speed ? source->move_speed : 80u;
        npc->home_x_q16 = npc->world_x_q16;
        npc->home_z_q16 = npc->world_z_q16;
        npc->ai_seed = 1u + source->index * 65537u + actor_id;
        npc->ai_radius = 100u;
        npc->ai_walk_speed = (u16)npc->move_speed;
        npc->ai_state = source->path_mode == 1u;
        npc->ai_can_wander = source->path_mode == 1u;
        npc->ai_is_enemy = source->flags == 2u;
        npc->ai_idle_enabled = source->flags == 3u && source->path_mode == 0u;
        if (source->path_mode == 3u && PAL3_SCN_ROLE_HAS_HOLD_METADATA(source)) {
            npc->world_y = PAL3_SCN_ROLE_FIXED_Y(source);
            npc->initial_hold_frozen = !PAL3_SCN_ROLE_HOLD_ANIMATED(source);
        }
        if (npc->ai_is_enemy) {
            const pal3_scene_encounter_disk_t *encounter =
                pal3_scene_encounter_find(&assets->scene, source->index);
            u32 profile_index;
            npc->ai_state = 0u;
            npc->ai_can_wander = 0u;
            npc->ai_radius = 40u;
            npc->ai_walk_speed = 0u;
            npc->ai_chase_speed = 160u;
            for (profile_index = 0u; encounter && profile_index <
                 sizeof(pal3_npc_ai_profiles) / sizeof(pal3_npc_ai_profiles[0]);
                 ++profile_index) {
                const struct pal3_npc_ai_profile *profile =
                    &pal3_npc_ai_profiles[profile_index];
                static const u16 radii[4] = {40u, 40u, 60u, 100u};
                static const u16 walk[4] = {0u, 30u, 50u, 100u};
                static const u16 chase[3] = {160u, 210u, 240u};
                if (profile->actor_id != encounter->monster_ids[0])
                    continue;
                npc->ai_radius = radii[profile->radius];
                npc->ai_walk_speed = walk[profile->walk];
                npc->ai_chase_speed = chase[profile->chase];
                npc->ai_can_wander = profile->radius != 0u;
                break;
            }
        }
        npc->sce_proc_id = source->sce_proc_id;
        /* SCN byte 1 is actor TYPE, not activation flags. InitActive is
         * the separate 0x54 field (also applies to story/shop NPCs). */
        npc->visible = source->flag_0x54 != 0u;
        {
            const pal3_scene_encounter_disk_t *encounter =
                pal3_scene_encounter_find(&assets->scene, source->index);
            if (encounter && !encounter->can_respawn && pal3_progress_bit(
                    game->encounter_defeated_words, encounter->persistent_slot))
                npc->visible = 0u;
        }
        npc->opacity = 255u;
        npc->action_auto_stand = 1u;
        if (!npc->ai_idle_enabled &&
            source->action_offset < assets->scene.scn_strings_size &&
            assets->scene.scn_strings[source->action_offset] != '\0') {
            pal3_copy_action(
                npc->action_name,
                assets->scene.scn_strings + source->action_offset
            );
        } else {
            pal3_copy_action(
                npc->action_name, pal3_default_action(actor_id)
            );
        }
        pal3_facing_from_degrees(
            source->facing_degrees_q16,
            &npc->facing_x_q15,
            &npc->facing_z_q15
        );
    }
}

/* NPC rules below are transcribed from retail Role_Update (0x417420/0x417C50).
 * Fixed-point integration and the shared H1 NAV grid replace D3DX vectors;
 * the behavior modes, timers, profiles and detection thresholds are original. */
static u32 pal3_npc_sqrt(unsigned long long value)
{
    unsigned long long result = 0u, bit = 1ull << 62;
    while (bit > value) bit >>= 2;
    while (bit) {
        if (value >= result + bit) {
            value -= result + bit;
            result = (result >> 1) + bit;
        } else result >>= 1;
        bit >>= 2;
    }
    return (u32)result;
}

static u32 pal3_npc_length(s32 x, s32 z)
{
    return pal3_npc_sqrt((unsigned long long)((long long)x * x) +
                         (unsigned long long)((long long)z * z));
}

static u32 pal3_npc_length3(s32 x, s32 y, s32 z)
{
    return pal3_npc_sqrt((unsigned long long)((long long)x*x) +
        (unsigned long long)((long long)y*y) + (unsigned long long)((long long)z*z));
}

static u32 pal3_npc_random(pal3_npc_t *npc)
{
    /* Retail MSVCRT rand: retain its 15-bit distribution, with per-role seeds
     * so actor streaming does not perturb combat/item RNG. */
    npc->ai_seed = npc->ai_seed * 214013u + 2531011u;
    return (npc->ai_seed >> 16u) & 32767u;
}

static int pal3_npc_nav_line(const pal3_scene_asset_t *scene, u16 layer,
    s32 x, s32 z, s32 target_x, s32 target_z)
{
    s32 dx = (target_x - x) / 256, dz = (target_z - z) / 256;
    u32 count = pal3_npc_length(dx, dz) / (6u * 256u) + 1u, i;
    if (count > 2048u) return 0;
    for (i = 1u; i <= count; ++i)
        if (pal3_nav_sample(scene, layer,
                x + (s32)((long long)(target_x - x) * i / count),
                z + (s32)((long long)(target_z - z) * i / count), 0, 0)
            != PAL3_NAV_OK)
            return 0;
    return 1;
}

static int pal3_npc_can_see(const pal3_game_t *game,
    const pal3_scene_asset_t *scene, const pal3_npc_t *npc)
{
    s32 x, z, y;
    u32 length, home_distance;
    long long dot;
    /* Original 0x4178A0 checks item 6402 before even the close-range test. */
    if (game->field_effects_mask & PAL3_FIELD_REPEL) return 0;
    if (npc->nav_layer != game->player.nav_layer) return 0;
    x = (game->player.world_x_q16 - npc->home_x_q16) / 65536;
    z = (game->player.world_z_q16 - npc->home_z_q16) / 65536;
    home_distance = pal3_npc_length3(x, game->player.world_y, z);
    /* 0x4178A0: player must be within 80% of the 10*roam-radius leash. */
    if (home_distance > (u32)npc->ai_radius * 8u) return 0;
    x = (game->player.world_x_q16 - npc->world_x_q16) / 65536;
    z = (game->player.world_z_q16 - npc->world_z_q16) / 65536;
    y = game->player.world_y - npc->world_y;
    length = pal3_npc_length3(x,y,z);
    /* The close-distance branch precedes view-cone and LOS checks in retail. */
    if (length < 120u) return 1;
    if (length >= 400u) return 0;
    dot = (long long)x * npc->facing_x_q15 + (long long)z * npc->facing_z_q15;
    if (dot * 10 <= (long long)length * 32767 * 7) return 0;
    return pal3_npc_nav_line(scene, npc->nav_layer,
        npc->world_x_q16, npc->world_z_q16,
        game->player.world_x_q16, game->player.world_z_q16);
}

/* A separate work area is essential: autonomous NPCs must never overwrite
 * the SCE or player's path. Retail also routes pursuit/home movement on NAV.
 * This bounded grid BFS is the H1 path solver, not a claim of identical retail
 * tie-breaking or spline smoothing. */
static int pal3_npc_route(pal3_npc_t *npc, const pal3_scene_asset_t *scene,
    s32 target_x, s32 target_z)
{
    static u8 parent[128u * 128u];
    static u16 queue[128u * 128u];
    static const s32 dx[4] = {1, -1, 0, 0};
    static const s32 dz[4] = {0, 0, 1, -1};
    const pal3_nav_layer_disk_t *layer;
    u32 sx, sz, gx, gz, min_x, min_z, max_x, max_z, width, count;
    u32 start, goal, read = 0u, write = 0u, current, dir;
    if (pal3_nav_world_to_cell(scene,npc->nav_layer,npc->world_x_q16,
            npc->world_z_q16,&sx,&sz) != PAL3_NAV_OK ||
        pal3_nav_world_to_cell(scene,npc->nav_layer,target_x,target_z,&gx,&gz)
            != PAL3_NAV_OK) return 0;
    layer = &scene->nav_layers[npc->nav_layer];
    min_x = sx < gx ? sx : gx; min_z = sz < gz ? sz : gz;
    max_x = sx > gx ? sx : gx; max_z = sz > gz ? sz : gz;
    min_x = min_x > 16u ? min_x - 16u : 0u;
    min_z = min_z > 16u ? min_z - 16u : 0u;
    max_x = max_x + 16u < layer->width ? max_x + 16u : layer->width - 1u;
    max_z = max_z + 16u < layer->height ? max_z + 16u : layer->height - 1u;
    width = max_x - min_x + 1u;
    if (width > 128u || max_z - min_z + 1u > 128u) return 0;
    count = width * (max_z - min_z + 1u);
    bda_memset(parent, 0, count);
    start = (sz-min_z)*width+sx-min_x; goal = (gz-min_z)*width+gx-min_x;
    if (start == goal) return 0;
    parent[start] = 255u; queue[write++] = (u16)start;
    while (read < write && !parent[goal]) {
        current = queue[read++];
        for (dir=0u; dir<4u; ++dir) {
            s32 x = (s32)(current%width+min_x)+dx[dir];
            s32 z = (s32)(current/width+min_z)+dz[dir];
            u32 next, cell;
            if (x<(s32)min_x || z<(s32)min_z || x>(s32)max_x || z>(s32)max_z)
                continue;
            next = ((u32)z-min_z)*width+(u32)x-min_x;
            cell = layer->first_cell+(u32)z*layer->width+(u32)x;
            if (parent[next] || cell>=scene->nav_cell_count ||
                scene->nav_cells[cell].distance_to_border==0u) continue;
            parent[next] = (u8)(dir+1u); queue[write++] = (u16)next;
        }
    }
    if (!parent[goal]) return 0;
    current = goal;
    while (parent[current] != 255u) {
        s32 previous;
        dir = parent[current]-1u;
        previous = (s32)current-dx[dir]-dz[dir]*(s32)width;
        if ((u32)previous == start) break;
        current = (u32)previous;
    }
    npc->ai_route_x_q16 = layer->origin_x_q16 +
        (s32)(current%width+min_x)*layer->step_x_q16 + layer->step_x_q16/2;
    npc->ai_route_z_q16 = layer->origin_z_q16 +
        (s32)(current/width+min_z)*layer->step_z_q16 + layer->step_z_q16/2;
    npc->ai_route_active = 1u;
    return 1;
}

static int pal3_npc_move(pal3_game_t *game, pal3_npc_t *npc,
    pal3_asset_bundle_t *assets, s32 target_x, s32 target_z, u32 speed,
    int authored_path)
{
    s32 dx = (target_x-npc->world_x_q16)/256;
    s32 dz = (target_z-npc->world_z_q16)/256;
    u32 length = pal3_npc_length(dx,dz), step = speed*33u*256u/1000u, i;
    s32 x,z;
    s16 height = npc->world_y;
    u16 distance = npc->nav_distance;
    pal3_nav_result_t result;
    if (!length) { npc->moving=0u; return 1; }
    if (step > 18u*256u) step=18u*256u; /* 0x411E44 */
    if (step > length) step=length;
    if (!step) { npc->moving=0u; return 0; }
    x = npc->world_x_q16 + (s32)((long long)dx*step*256/length);
    z = npc->world_z_q16 + (s32)((long long)dz*step*256/length);
    result=pal3_nav_sample(&assets->scene,npc->nav_layer,x,z,&height,&distance);
    /* Retail Patrol uses UpdateMove(dt,false), bypassing AutoPosition's
     * obstacle rejection. Nine shipped patrols contain BLOCKED waypoints,
     * including every point of M17/7 role16. Cell height still grounds them;
     * retail explicitly zeros waypoint Y while importing the SCN path. */
    if (!authored_path && (result!=PAL3_NAV_OK ||
            !pal3_npc_nav_line(&assets->scene,npc->nav_layer,npc->world_x_q16,
                npc->world_z_q16,x,z))) {
        npc->moving=0u; return 0;
    }
    /* Use the same collision envelope as H1's player movement. An actor
     * already overlapping another may move out of the overlap. */
    if (!authored_path && !npc->collision_disabled) for (i=0u; i<=game->npc_count; ++i) {
        s32 other_x,other_z,old_x,old_z,new_x,new_z;
        if (i==game->npc_count) {
            if (npc->ai_is_enemy || game->player.collision_disabled ||
                game->player.nav_layer!=npc->nav_layer) continue;
            other_x=game->player.world_x_q16; other_z=game->player.world_z_q16;
        } else {
            const pal3_npc_t *other=&game->npcs[i];
            if (other==npc || !other->visible || other->collision_disabled ||
                other->nav_layer!=npc->nav_layer ||
                pal3_game_npc_is_party_follower(game,other)) continue;
            other_x=other->world_x_q16; other_z=other->world_z_q16;
        }
        old_x=(npc->world_x_q16-other_x)/65536; old_z=(npc->world_z_q16-other_z)/65536;
        new_x=(x-other_x)/65536; new_z=(z-other_z)/65536;
        if ((long long)new_x*new_x+(long long)new_z*new_z<48*48 &&
            (long long)new_x*new_x+(long long)new_z*new_z<
                (long long)old_x*old_x+(long long)old_z*old_z) {
            npc->moving=0u; return 0;
        }
    }
    npc->world_x_q16=x; npc->world_z_q16=z; npc->world_y=height;
    npc->nav_distance=distance;
    npc->facing_x_q15=(s16)((long long)dx*32767/length);
    npc->facing_z_q15=(s16)((long long)dz*32767/length);
    if (!npc->movement_clip_checked) {
        const char *action=pal3_game_actor_movement_action(npc->actor_id,0);
        if (!pal3_asset_find_actor_clip(assets,npc->actor_id,action))
            (void)pal3_asset_bundle_load_actor_clip(assets,npc->actor_id,action);
        npc->movement_clip_checked=1u;
    }
    if (!npc->moving) npc->movement_ticks=0u;
    npc->movement_mode=0u; npc->moving=1u; ++npc->movement_ticks;
    return step==length;
}

static void pal3_npc_seek(pal3_game_t *game, pal3_npc_t *npc,
    pal3_asset_bundle_t *assets,s32 x,s32 z,u32 speed)
{
    if (pal3_npc_nav_line(&assets->scene,npc->nav_layer,npc->world_x_q16,
            npc->world_z_q16,x,z)) npc->ai_route_active=0u;
    else {
        if (!npc->ai_route_active && !pal3_npc_route(npc,&assets->scene,x,z)) {
            npc->moving=0u; return;
        }
        x=npc->ai_route_x_q16; z=npc->ai_route_z_q16;
    }
    if (pal3_npc_move(game,npc,assets,x,z,speed,0)) npc->ai_route_active=0u;
}

static void pal3_npc_wander(pal3_game_t *game,pal3_npc_t *npc,
    pal3_asset_bundle_t *assets)
{
    /* 0x414003: perturb the persistent local wander vector by normalized
     * 3D rand[-1,1]*0.2, transform into forward/right space, then add the
     * 1.414 forward bias. 0x41ABE0/0x41AD40 steer back inside home radius. */
    s32 rx=(s32)pal3_npc_random(npc)*2-32767;
    s32 ry=(s32)pal3_npc_random(npc)*2-32767;
    s32 rz=(s32)pal3_npc_random(npc)*2-32767;
    u32 length=pal3_npc_sqrt((unsigned long long)((long long)rx*rx)+
        (unsigned long long)((long long)ry*ry)+(unsigned long long)((long long)rz*rz));
    s32 side=npc->ai_wander_side_q15,forward=npc->ai_wander_forward_q15;
    s32 fx=npc->facing_x_q15,fz=npc->facing_z_q15;
    s32 ax,az,dx,dz; u32 speed=npc->ai_walk_speed/2u, radius=npc->ai_radius;
    if (length) { side+=(s32)((long long)rz*6553/length); forward+=(s32)((long long)rx*6553/length); }
    length=pal3_npc_length(side,forward);
    if (length) { side=(s32)((long long)side*32767/length); forward=(s32)((long long)forward*32767/length); }
    npc->ai_wander_side_q15=(s16)side; npc->ai_wander_forward_q15=(s16)forward;
    if (!fx && !fz) fz=32767;
    ax=(s32)(((long long)fz*side+(long long)fx*forward)/32767);
    az=(s32)((-(long long)fx*side+(long long)fz*forward)/32767);
    ax=(ax+fx*1414/1000)*80/32767; az=(az+fz*1414/1000)*80/32767;
    length=pal3_npc_length(ax,az);
    if (length>120u) { ax=(s32)((long long)ax*120/length); az=(s32)((long long)az*120/length); }
    dx=(npc->world_x_q16-npc->home_x_q16)/65536+fx*(s32)speed*14/(32767*10);
    dz=(npc->world_z_q16-npc->home_z_q16)/65536+fz*(s32)speed*14/(32767*10);
    length=pal3_npc_length(dx,dz);
    if (length>radius) {
        s32 force=(s32)(length-radius)*14/10;
        dx=(npc->world_x_q16-npc->home_x_q16)/65536;
        dz=(npc->world_z_q16-npc->home_z_q16)/65536;
        length=pal3_npc_length(dx,dz);
        if (length) {
            ax-=(s32)((long long)dx*force/length);
            az-=(s32)((long long)dz*force/length);
        }
        length=pal3_npc_length(ax,az);
        if (length>400u) { ax=(s32)((long long)ax*400/length); az=(s32)((long long)az*400/length); }
    }
    dx=fx*(s32)speed/32767+ax*33/1000;
    dz=fz*(s32)speed/32767+az*33/1000;
    length=pal3_npc_length(dx,dz);
    if (!length || !speed) { npc->moving=0u; return; }
    pal3_npc_move(game,npc,assets,
        npc->world_x_q16+(s32)((long long)dx*100*65536/length),
        npc->world_z_q16+(s32)((long long)dz*100*65536/length),speed,0);
}

static void pal3_update_npc(pal3_game_t *game,
    pal3_npc_t *npc, pal3_asset_bundle_t *assets)
{
    const pal3_scene_asset_t *scene;
    if (!game || !npc || !assets || !npc->visible || npc->script_moving ||
        npc->action_active || pal3_game_npc_is_party_follower(game,npc)) return;
    scene=&assets->scene;
    if (npc->ai_idle_enabled) {
        /* Retail type3/None (0x417C50): every >3 seconds a 50% chance
         * to play the authored idle action once, then stand again. */
        npc->moving=0u; npc->ai_elapsed_ms+=33u;
        if (npc->ai_elapsed_ms>3000u) {
            u32 index;
            npc->ai_elapsed_ms=0u;
            if (pal3_npc_random(npc)&1u) return;
            for (index=0u; index<scene->role_count; ++index) {
                const pal3_scn_role_disk_t *source=&scene->roles[index];
                const pal3_actor_asset_t *clip;
                const char *action="Z2"; /* retail animation index 0x33 */
                if (source->index!=npc->source_role_index) continue;
                if (source->action_offset<scene->scn_strings_size &&
                    scene->scn_strings[source->action_offset])
                    action=scene->scn_strings+source->action_offset;
                clip=pal3_asset_find_actor_clip(assets,npc->actor_id,action);
                if (!clip && pal3_asset_bundle_load_actor_clip(assets,npc->actor_id,action)==PAL3_ASSET_OK)
                    clip=pal3_asset_find_actor_clip(assets,npc->actor_id,action);
                if (clip && clip->duration_ticks) {
                    pal3_copy_action(npc->action_name,action);
                    npc->action_ticks=0u; npc->action_duration_ticks=clip->duration_ticks;
                    npc->action_loop_count=1; npc->action_active=1u;
                    npc->action_hold=0u; npc->action_auto_stand=1u;
                }
                break;
            }
        }
        return;
    }
    if (npc->ai_is_enemy) {
        int flee_effect=(game->field_effects_mask & PAL3_FIELD_FLEE)!=0u;
        u32 home_distance=pal3_npc_length3(
            (npc->world_x_q16-npc->home_x_q16)/65536,
            npc->world_y,
            (npc->world_z_q16-npc->home_z_q16)/65536);
        if (npc->ai_state==1u || npc->ai_state==3u) {
            u32 player_distance=pal3_npc_length3(
                (npc->world_x_q16-game->player.world_x_q16)/65536,
                npc->world_y-game->player.world_y,
                (npc->world_z_q16-game->player.world_z_q16)/65536);
            /* 0x417496: during 6404 use 1.4*400 player distance instead
             * of the ordinary home leash. Returning actors may detect again. */
            if ((flee_effect && player_distance>560u) ||
                (!flee_effect && home_distance>(u32)npc->ai_radius*10u)) {
                npc->ai_state=2u; npc->ai_route_active=0u;
            } else if (!flee_effect) npc->ai_state=1u;
        } else if (pal3_npc_can_see(game,scene,npc)) {
            /* 0x417850 latches movement type 6 only on acquisition. An
             * already chasing actor retains its last destination while the
             * incense is active, matching the original branch at 0x4174FF. */
            npc->ai_state=flee_effect?3u:1u; npc->ai_route_active=0u;
            npc->ai_pursuit_x_q16=game->player.world_x_q16;
            npc->ai_pursuit_z_q16=game->player.world_z_q16;
        }
        if (npc->ai_state==1u) {
            if (!flee_effect) {
                npc->ai_pursuit_x_q16=game->player.world_x_q16;
                npc->ai_pursuit_z_q16=game->player.world_z_q16;
            }
            pal3_npc_seek(game,npc,assets,npc->ai_pursuit_x_q16,
                npc->ai_pursuit_z_q16,npc->ai_chase_speed); return;
        }
        if (npc->ai_state==3u) {
            s32 dx=(npc->world_x_q16-game->player.world_x_q16)/256;
            s32 dz=(npc->world_z_q16-game->player.world_z_q16)/256;
            u32 length=pal3_npc_length(dx,dz);
            /* Original movement 6 calls 0x413390 with -1 (0x413DE3). */
            if (length) pal3_npc_move(game,npc,assets,
                npc->world_x_q16+(s32)((long long)dx*32*65536/length),
                npc->world_z_q16+(s32)((long long)dz*32*65536/length),
                npc->ai_chase_speed,0);
            else npc->moving=0u;
            return;
        }
        if (npc->ai_state==2u) {
            if (pal3_npc_length((npc->world_x_q16-npc->home_x_q16)/65536,
                    (npc->world_z_q16-npc->home_z_q16)/65536)<12u) {
                npc->ai_state=0u; npc->ai_route_active=0u;
            }
            else { pal3_npc_seek(game,npc,assets,npc->home_x_q16,
                    npc->home_z_q16,npc->ai_walk_speed); return; }
        }
        if (npc->ai_can_wander) pal3_npc_wander(game,npc,assets);
        else npc->moving=0u;
        return;
    }
    if (npc->path_mode==0u || npc->path_mode==3u) { npc->moving=0u; return; }
    if (npc->path_mode==2u) {
        const pal3_scn_waypoint_disk_t *target;
        if (!npc->waypoint_count || npc->first_waypoint>=scene->waypoint_count ||
            npc->waypoint_count>scene->waypoint_count-npc->first_waypoint) {
            npc->moving=0u; return;
        }
        if (!npc->ai_state) {
            npc->moving=0u; npc->ai_elapsed_ms+=33u;
            if (npc->ai_elapsed_ms>4000u) { npc->ai_state=1u; npc->ai_elapsed_ms=0u; }
            return;
        }
        if (npc->waypoint_index>=npc->waypoint_count) npc->waypoint_index=0u;
        target=&scene->waypoints[npc->first_waypoint+npc->waypoint_index];
        if (pal3_npc_move(game,npc,assets,target->x_q16,target->z_q16,npc->move_speed,1)) {
            if ((!npc->patrol_reverse && npc->waypoint_index+1u==npc->waypoint_count) ||
                (npc->patrol_reverse && !npc->waypoint_index)) {
                npc->patrol_reverse=!npc->patrol_reverse; npc->ai_state=0u;
                npc->ai_elapsed_ms=0u; npc->moving=0u;
            } else if (npc->patrol_reverse) --npc->waypoint_index;
            else ++npc->waypoint_index;
        }
        return;
    }
    if (npc->path_mode!=1u) { npc->moving=0u; return; }
    npc->ai_elapsed_ms+=33u;
    if (npc->ai_elapsed_ms>8000u) {
        npc->ai_elapsed_ms=0u;
        if (npc->ai_state) { npc->ai_state=0u; npc->ai_route_active=0u; }
        else if (!(pal3_npc_random(npc)&1u)) {
            /* Preserve the retail restart predicate, including its unusual
             * Y-homeZ component (0x417F78). Boundary steering itself uses
             * ordinary XZ distance (0x41ABE0). */
            u32 distance=pal3_npc_length3((npc->world_x_q16-npc->home_x_q16)/65536,
                npc->world_y-npc->home_z_q16/65536,npc->world_z_q16/65536);
            npc->ai_state=distance<100u?1u:2u;
        }
    }
    if (npc->ai_state==1u) pal3_npc_wander(game,npc,assets);
    else if (npc->ai_state==2u) {
        if (pal3_npc_length((npc->world_x_q16-npc->home_x_q16)/65536,
                (npc->world_z_q16-npc->home_z_q16)/65536)<12u) {
            npc->ai_state=0u; npc->moving=0u;
        } else pal3_npc_seek(game,npc,assets,npc->home_x_q16,npc->home_z_q16,npc->move_speed);
    } else npc->moving=0u;
}

static u32 pal3_distance_squared_units(
    s32 first_x_q16,
    s32 first_z_q16,
    s32 second_x_q16,
    s32 second_z_q16,
    u16 *maximum_distance
)
{
    s32 delta_x = (first_x_q16 - second_x_q16) / 65536;
    s32 delta_z = (first_z_q16 - second_z_q16) / 65536;
    s32 absolute_x = pal3_abs_s32(delta_x);
    s32 absolute_z = pal3_abs_s32(delta_z);
    if (maximum_distance) {
        s32 maximum = absolute_x > absolute_z
            ? absolute_x : absolute_z;
        *maximum_distance = maximum > 65535
            ? 65535u : (u16)maximum;
    }
    return (u32)(delta_x * delta_x + delta_z * delta_z);
}

static int pal3_game_player_role_blocked(
    const pal3_game_t *game, s32 x_q16, s32 z_q16
)
{
    u32 index;
    const u32 collision_distance_squared =
        PAL3_ROLE_COLLISION_RANGE_UNITS *
        PAL3_ROLE_COLLISION_RANGE_UNITS;
    if (!game || game->player.collision_disabled)
        return 0;
    for (index = 0u; index < game->npc_count; ++index) {
        const pal3_npc_t *npc = &game->npcs[index];
        u32 target_distance_squared;
        u32 current_distance_squared;
        if (!npc->visible || npc->collision_disabled ||
            pal3_game_npc_is_party_follower(game, npc) ||
            npc->nav_layer != game->player.nav_layer)
            continue;
        target_distance_squared = pal3_distance_squared_units(
            x_q16, z_q16,
            npc->world_x_q16, npc->world_z_q16, 0
        );
        if (target_distance_squared >= collision_distance_squared)
            continue;
        current_distance_squared = pal3_distance_squared_units(
            game->player.world_x_q16,
            game->player.world_z_q16,
            npc->world_x_q16,
            npc->world_z_q16,
            0
        );
        /* Authored paths can finish after moving an NPC into the player's
         * collision radius.  Keep the solid role boundary, but never trap the
         * player inside it: a step that increases separation is an escape,
         * while tangential or inward movement remains blocked. */
        if (current_distance_squared < collision_distance_squared &&
            target_distance_squared > current_distance_squared)
            continue;
        return 1;
    }
    return 0;
}

static int pal3_game_player_switch_blocked(
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 x_q16,
    s32 z_q16
)
{
    const pal3_scene_asset_t *scene;
    s32 x;
    s32 z;
    u32 node_index;
    if (!game || !assets || game->player.collision_disabled)
        return 0;
    scene = &assets->scene;
    x = x_q16 >> 16;
    z = z_q16 >> 16;
    for (node_index = 0u; node_index < scene->node_count; ++node_index) {
        const pal3_scn_node_disk_t *node = &scene->nodes[node_index];
        const pal3_object_state_t *object;
        s32 minimum_x;
        s32 maximum_x;
        s32 minimum_y;
        s32 maximum_y;
        s32 minimum_z;
        s32 maximum_z;
        if (node->node_type != 23u || node->parameters[0] != 1 ||
            node->nav_layer != game->player.nav_layer)
            continue;
        object = &game->objects[node->index];
        if (object->disabled || object->triggered)
            continue;
        minimum_x = (
            node->position_x_q16 + node->aabb_min_x_q16
        ) >> 16;
        maximum_x = (
            node->position_x_q16 + node->aabb_max_x_q16
        ) >> 16;
        minimum_y = (
            node->position_y_q16 + node->aabb_min_y_q16
        ) >> 16;
        maximum_y = (
            node->position_y_q16 + node->aabb_max_y_q16
        ) >> 16;
        minimum_z = (
            node->position_z_q16 + node->aabb_min_z_q16
        ) >> 16;
        maximum_z = (
            node->position_z_q16 + node->aabb_max_z_q16
        ) >> 16;
        if (x >= minimum_x - PAL3_ROLE_COLLISION_RANGE_UNITS / 2 &&
            x <= maximum_x + PAL3_ROLE_COLLISION_RANGE_UNITS / 2 &&
            z >= minimum_z - PAL3_ROLE_COLLISION_RANGE_UNITS / 2 &&
            z <= maximum_z + PAL3_ROLE_COLLISION_RANGE_UNITS / 2 &&
            (s32)game->player.world_y <= maximum_y &&
            (s32)game->player.world_y +
                PAL3_PLAYER_BODY_HEIGHT_UNITS >= minimum_y)
            return 1;
    }
    return 0;
}

static int pal3_game_player_blocked(
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 x_q16,
    s32 z_q16
)
{
    return pal3_game_player_role_blocked(game, x_q16, z_q16) ||
        pal3_game_player_switch_blocked(
            game, assets, x_q16, z_q16
        );
}

/* Retail 0x407640: Q01 settles when any requested dress is owned.
 * The other stealth course (Q09) settles in nav rectangle23,93..30,96. */
static int pal3_game_hide_fight_succeeded(
    const pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    u32 cell_x, cell_z;
    if ((assets->current_scene[0] == 'Q' ||
         assets->current_scene[0] == 'q') &&
        assets->current_scene[1] == '0' &&
        assets->current_scene[2] == '1' &&
        assets->current_scene[3] == 0) {
        return pal3_game_inventory_count(game, 6308u) != 0u ||
            pal3_game_inventory_count(game, 6309u) != 0u ||
            pal3_game_inventory_count(game, 6310u) != 0u;
    }
    return pal3_nav_world_to_cell(
        &assets->scene, game->player.nav_layer,
        game->player.world_x_q16, game->player.world_z_q16,
        &cell_x, &cell_z) == PAL3_NAV_OK &&
        cell_x >= 23u && cell_x <= 30u &&
        cell_z >= 93u && cell_z <= 96u;
}

static int pal3_game_hide_fight_update(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    u32 npc_index;
    if (!game->hide_fight_active || !game->triggers_enabled)
        return 0;
    if (pal3_game_hide_fight_succeeded(game, assets)) {
        game->hide_fight_active = 0u;
        game->last_trigger_proc_id =
            PAL3_HIDE_FIGHT_SUCCESS_PROC_ID;
        ++game->trigger_count;
        pal3_log_text("HIDE_FIGHT=SUCCESS");
        return 1;
    }
    for (npc_index = 0u;
         npc_index < game->npc_count;
         ++npc_index) {
        const pal3_npc_t *npc = &game->npcs[npc_index];
        u16 distance;
        s32 delta_x;
        s32 delta_z;
        s32 facing_dot;
        if (!npc->visible ||
            npc->actor_id != PAL3_HIDE_FIGHT_GUARD_ACTOR_ID ||
            npc->nav_layer != game->player.nav_layer)
            continue;
        (void)pal3_distance_squared_units(
            npc->world_x_q16,
            npc->world_z_q16,
            game->player.world_x_q16,
            game->player.world_z_q16,
            &distance
        );
        if (distance > PAL3_HIDE_FIGHT_VIEW_RANGE)
            continue;
        delta_x = (
            game->player.world_x_q16 - npc->world_x_q16
        ) / 65536;
        delta_z = (
            game->player.world_z_q16 - npc->world_z_q16
        ) / 65536;
        facing_dot =
            delta_x * npc->facing_x_q15 +
            delta_z * npc->facing_z_q15;
        if (distance > PAL3_HIDE_FIGHT_CLOSE_RANGE &&
            facing_dot < (s32)distance * 16384)
            continue;
        game->hide_fight_active = 0u;
        game->last_trigger_proc_id =
            PAL3_HIDE_FIGHT_FAILURE_PROC_ID;
        ++game->trigger_count;
        pal3_log_text("HIDE_FIGHT=FAIL");
        pal3_log_u32(
            "HIDE_FIGHT_GUARD=", npc->source_role_index
        );
        return 1;
    }
    return 0;
}

static int pal3_game_cave_update(
    pal3_game_t *game
)
{
    pal3_npc_t *target;
    u16 distance;
    if (!game->cave_game_active || !game->triggers_enabled)
        return 0;
    if (game->cave_game_active != 1u) {
        if (game->cave_game_result_ticks != 0u)
            --game->cave_game_result_ticks;
        if (game->cave_game_result_ticks == 0u) {
            game->cave_game_active = 0u;
            game->last_trigger_proc_id = PAL3_CAVE_GAME_EXIT_PROC_ID;
            ++game->trigger_count;
        }
        return 1;
    }
    target = pal3_game_find_npc(
        game, (s32)game->cave_game_target_role
    );
    if (target && target->nav_layer == game->player.nav_layer &&
        (pal3_distance_squared_units(
            target->world_x_q16,
            target->world_z_q16,
            game->player.world_x_q16,
            game->player.world_z_q16,
            &distance
        ), distance <= PAL3_CAVE_GAME_CATCH_RANGE)) {
        u32 reward = game->cave_game_wins;
        if (reward < 4u &&
            pal3_game_inventory_add(
                game, g_cave_game_rewards[reward], 1u
            ) == 0)
            game->cave_game_wins = (u8)(reward + 1u);
        game->cave_game_active = 2u;
        game->cave_game_result_ticks = PAL3_CAVE_GAME_RESULT_TICKS;
        target->waypoint_count = 0u;
        target->moving = 0u;
        return 1;
    }
    if (!target || game->cave_game_ticks == 0u ||
        --game->cave_game_ticks == 0u) {
        game->cave_game_active = 3u;
        game->cave_game_result_ticks = PAL3_CAVE_GAME_RESULT_TICKS;
        if (target) {
            target->waypoint_count = 0u;
            target->moving = 0u;
        }
        return 1;
    }
    return 0;
}

static int pal3_node_has_nav_trigger(
    const pal3_scn_node_disk_t *node
)
{
    if (!node)
        return 0;
    if (node->nav_trigger_min_x > node->nav_trigger_max_x ||
        node->nav_trigger_min_z > node->nav_trigger_max_z)
        return 0;
    return node->nav_trigger_min_x != 0 ||
        node->nav_trigger_min_z != 0 ||
        node->nav_trigger_max_x != 0 ||
        node->nav_trigger_max_z != 0;
}

static int pal3_node_is_item_trigger(
    const pal3_scn_node_disk_t *node
)
{
    return node && (
        node->node_type == 11u ||
        node->node_type == 16u ||
        node->node_type == 33u
    );
}

static const pal3_scn_node_disk_t *pal3_scene_node_by_id(
    const pal3_scene_asset_t *scene, u16 object_id
)
{
    u32 node_index;
    if (!scene || object_id >= PAL3_MAX_SCENE_OBJECTS)
        return 0;
    for (node_index = 0u;
         node_index < scene->node_count;
         ++node_index) {
        if (scene->nodes[node_index].index == object_id)
            return &scene->nodes[node_index];
    }
    return 0;
}

static void __attribute__((noinline)) pal3_game_object_move_to(
    pal3_object_state_t *object,
    s32 target_x_q16,
    s32 target_y_q16,
    s32 target_z_q16
)
{
    u32 distance = (u32)pal3_abs_s32(
        (target_x_q16 - object->offset_x_q16) >> 16
    );
    u32 value = (u32)pal3_abs_s32(
        (target_z_q16 - object->offset_z_q16) >> 16
    );
    u32 duration;
    if (value > distance) {
        u32 swap = distance;
        distance = value;
        value = swap;
    }
    distance += value * 3u / 8u;
    duration = (
        distance * 30u + PAL3_CARRIER_SPEED_UNITS_PER_SECOND - 1u
    ) / PAL3_CARRIER_SPEED_UNITS_PER_SECOND;
    if (duration == 0u)
        duration = 1u;
    object->move_start_x_q16 = object->offset_x_q16;
    object->move_start_y_q16 = object->offset_y_q16;
    object->move_start_z_q16 = object->offset_z_q16;
    object->move_target_x_q16 = target_x_q16;
    object->move_target_y_q16 = target_y_q16;
    object->move_target_z_q16 = target_z_q16;
    object->move_elapsed_ticks = 0u;
    object->move_duration_ticks = (u16)duration;
}

static void __attribute__((noinline)) pal3_game_carrier_start_segment(
    pal3_object_state_t *object,
    const pal3_asset_bundle_t *assets,
    const pal3_scn_node_disk_t *node
)
{
    const pal3_scn_waypoint_disk_t *target =
        &assets->scene.waypoints[
            node->first_waypoint + object->animation_elapsed_ticks
        ];
    pal3_game_object_move_to(
        object,
        target->x_q16 - node->position_x_q16,
        target->y_q16 - node->position_y_q16,
        target->z_q16 - node->position_z_q16
    );
}

static void __attribute__((noinline)) pal3_game_carrier_snap(
    pal3_object_state_t *object,
    const pal3_asset_bundle_t *assets,
    const pal3_scn_node_disk_t *node,
    int last
)
{
    const pal3_scn_waypoint_disk_t *target =
        &assets->scene.waypoints[
            node->first_waypoint +
            (last ? node->waypoint_count - 1u : 0u)
        ];
    object->offset_x_q16 = target->x_q16 - node->position_x_q16;
    object->offset_y_q16 = target->y_q16 - node->position_y_q16;
    object->offset_z_q16 = target->z_q16 - node->position_z_q16;
    object->move_duration_ticks = 0u;
    object->triggered = last ? 1u : 0u;
    object->reserved = node->times;
}

static void pal3_game_carrier_toggle(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    const pal3_scn_node_disk_t *node,
    int carry_player
)
{
    const pal3_scn_waypoint_disk_t *first;
    const pal3_scn_waypoint_disk_t *last;
    pal3_object_state_t *object;
    s32 current_x;
    s32 current_z;
    s32 first_distance;
    s32 last_distance;
    if (!game || !assets || !node || node->waypoint_count < 2u ||
        node->first_waypoint > assets->scene.waypoint_count ||
        node->waypoint_count >
            assets->scene.waypoint_count - node->first_waypoint)
        return;
    first = &assets->scene.waypoints[node->first_waypoint];
    last = &assets->scene.waypoints[
        node->first_waypoint + node->waypoint_count - 1u
    ];
    object = &game->objects[node->index];
    current_x = node->position_x_q16 + object->offset_x_q16;
    current_z = node->position_z_q16 + object->offset_z_q16;
    first_distance =
        pal3_abs_s32((current_x - first->x_q16) >> 16) +
        pal3_abs_s32((current_z - first->z_q16) >> 16);
    last_distance =
        pal3_abs_s32((current_x - last->x_q16) >> 16) +
        pal3_abs_s32((current_z - last->z_q16) >> 16);
    if (object->move_duration_ticks != 0u)
        return;
    object->reserved = PAL3_CARRIER_STATE_BASE |
        (first_distance > last_distance
            ? PAL3_CARRIER_STATE_REVERSE : 0u) |
        (carry_player ? PAL3_CARRIER_STATE_CARRY : 0u);
    object->animation_elapsed_ticks =
        first_distance <= last_distance
            ? 1u : node->waypoint_count - 2u;
    object->triggered = first_distance <= last_distance ? 1u : 0u;
    game->carrier_active = carry_player ? 1u : 0u;
    pal3_log_u32(
        "CARRIER_START_STATE=",
        (u32)node->index |
            ((object->reserved & PAL3_CARRIER_STATE_REVERSE)
                ? 0x100u : 0u) |
            (carry_player ? 0x200u : 0u)
    );
    pal3_game_carrier_start_segment(object, assets, node);
}

static void __attribute__((noinline)) pal3_game_carrier_advance(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    const pal3_scn_node_disk_t *node,
    pal3_object_state_t *object
)
{
    u8 state = object->reserved;
    if (state & PAL3_CARRIER_STATE_REVERSE) {
        if (object->animation_elapsed_ticks > 0u) {
            --object->animation_elapsed_ticks;
            pal3_game_carrier_start_segment(object, assets, node);
            return;
        }
    } else if (object->animation_elapsed_ticks + 1u <
               node->waypoint_count) {
        ++object->animation_elapsed_ticks;
        pal3_game_carrier_start_segment(object, assets, node);
        return;
    }
    if (state & PAL3_CARRIER_STATE_CARRY) {
        const pal3_scn_waypoint_disk_t *edge;
        const pal3_scn_waypoint_disk_t *previous;
        s32 target_x_q16;
        s32 target_z_q16;
        s32 dx;
        s32 dz;
        s32 abs_dx;
        s32 abs_dz;
        s32 length;
        u16 edge_index = (state & PAL3_CARRIER_STATE_REVERSE)
            ? 0u : (u16)(node->waypoint_count - 1u);
        u16 previous_index = (state & PAL3_CARRIER_STATE_REVERSE)
            ? 1u : (u16)(node->waypoint_count - 2u);
        edge = &assets->scene.waypoints[
            node->first_waypoint + edge_index
        ];
        previous = &assets->scene.waypoints[
            node->first_waypoint + previous_index
        ];
        dx = (edge->x_q16 - previous->x_q16) >> 16;
        dz = (edge->z_q16 - previous->z_q16) >> 16;
        abs_dx = pal3_abs_s32(dx);
        abs_dz = pal3_abs_s32(dz);
        length = abs_dx > abs_dz
            ? abs_dx + ((abs_dz * 3) >> 3)
            : abs_dz + ((abs_dx * 3) >> 3);
        target_x_q16 = game->player.world_x_q16;
        target_z_q16 = game->player.world_z_q16;
        if (length > 0) {
            target_x_q16 +=
                dx * PAL3_CARRIER_EXIT_DISTANCE_UNITS /
                    length * 65536;
            target_z_q16 +=
                dz * PAL3_CARRIER_EXIT_DISTANCE_UNITS /
                    length * 65536;
        }
        game->player.nav_layer = node->nav_layer;
        if (pal3_try_position(
                &game->player,
                &assets->scene,
                game->objects,
                target_x_q16,
                target_z_q16
            ) != PAL3_NAV_OK &&
            !(state & PAL3_CARRIER_STATE_REVERSE)) {
            object->reserved = PAL3_CARRIER_STATE_BASE |
                PAL3_CARRIER_STATE_REVERSE |
                PAL3_CARRIER_STATE_CARRY;
            object->animation_elapsed_ticks =
                node->waypoint_count - 2u;
            object->triggered = 0u;
            pal3_game_carrier_start_segment(object, assets, node);
            return;
        }
        game->carrier_active = 0u;
        game->player.moving = 0u;
    }
    object->reserved = (state & PAL3_CARRIER_STATE_CARRY)
        ? PAL3_CARRIER_STATE_LATCH : node->times;
    pal3_log_u32("CARRIER_COMPLETE=", node->index);
    (void)pal3_game_maze_switch_set(
        game,
        assets->current_scene,
        assets->current_subscene,
        node->index,
        (state & PAL3_CARRIER_STATE_REVERSE) ? 0 : 1
    );
}

static void pal3_game_switch_toggle(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    const pal3_scn_node_disk_t *node
)
{
    pal3_object_state_t *object;
    const pal3_scene_object_animation_disk_t *animation;
    if (!game || !assets || !node || node->node_type != 23u)
        return;
    object = &game->objects[node->index];
    object->triggered ^= 1u;
    (void)pal3_game_maze_switch_set(
        game,
        assets->current_scene,
        assets->current_subscene,
        node->index,
        object->triggered
    );
    animation = pal3_asset_find_object_animation(
        &assets->scene, node->index
    );
    if (animation) {
        object->animation_duration_ticks = animation->duration_ticks;
        object->animation_elapsed_ticks = object->triggered
            ? 0u : animation->duration_ticks;
        object->animation_active = object->triggered
            ? PAL3_OBJECT_ANIMATION_FORWARD
            : PAL3_OBJECT_ANIMATION_REVERSE;
    }
    pal3_log_u32(PAL3_LOG_SCE "SWITCH_OBJECT=", node->index);
    pal3_log_u32(PAL3_LOG_SCE "SWITCH_STATE=", object->triggered);
    pal3_log_u32(PAL3_LOG_SCE "SWITCH_REMAINING=", object->reserved);
    pal3_log_u32(
        PAL3_LOG_SCE "SWITCH_ANIMATION_TICKS=",
        object->animation_duration_ticks
    );
    pal3_log_flush();
}

static void pal3_game_switch_interact(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    const pal3_scn_node_disk_t *node
)
{
    const pal3_scn_node_disk_t *linked;
    pal3_object_state_t *object;
    if (!game || !assets || !node || node->node_type != 23u ||
        node->parameters[1] == 2)
        return;
    pal3_game_switch_toggle(game, assets, node);
    if (node->linked_object_id == PAL3_NO_OBJECT_ID)
        return;
    linked = pal3_scene_node_by_id(
        &assets->scene, node->linked_object_id
    );
    if (!linked)
        return;
    if (!pal3_game_object_is_active(game, linked->index)) {
        (void)pal3_game_object_set_active(game, linked->index, 1);
        return;
    }
    if (linked->node_type == 23u) {
        object = &game->objects[linked->index];
        if (object->reserved == 0u)
            return;
        if (object->reserved != 0xffu)
            --object->reserved;
        if (linked->parameters[1] != 2)
            pal3_game_switch_toggle(game, assets, linked);
        return;
    }
    if (linked->node_type == 5u) {
        object = &game->objects[linked->index];
        pal3_game_carrier_snap(
            object, assets, linked, object->triggered == 0u
        );
        (void)pal3_game_maze_switch_set(
            game,
            assets->current_scene,
            assets->current_subscene,
            linked->index,
            object->triggered
        );
        return;
    }
    if (pal3_game_object_trigger(game, assets, linked->index) != 0)
        return;
    if (linked->node_type == 22u &&
        linked->parameters[2] == node->index)
        game->objects[linked->index].reserved = PAL3_LIFT_STATE_CARRY;
}

static u32 pal3_encounter_random(pal3_game_t *game);

u8 pal3_game_chest_threshold(u8 element, u8 member_index)
{
    /* Retail v1.04 0x59050c; 0x428cf2 accepts roll <= threshold. */
    static const u8 thresholds[5][5] = {
        {50u,50u,50u,80u,30u}, {50u,50u,30u,50u,80u},
        {80u,30u,50u,50u,50u}, {30u,50u,80u,50u,50u},
        {50u,80u,50u,30u,50u}
    };
    return element < 5u && member_index < 5u
        ? thresholds[element][member_index] : 0u;
}

u8 pal3_game_chest_failures(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u16 object_id)
{
    u16 slot;
    if (!game || !assets) return 0u;
    slot = pal3_scene_pickup_slot(&assets->scene, object_id);
    if (!slot || slot > PAL3_PICKUP_STATE_BITS) return 0u;
    --slot;
    return (u8)((game->pickup_failure_words[slot / 16u] >>
        ((slot % 16u) * 2u)) & 3u);
}

int pal3_game_pickup_as(pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u16 object_id, u8 member_index)
{
    const pal3_scn_node_disk_t *node;
    u16 encoded_slot;
    u32 item_ids[6];
    u32 item_counts[6];
    u32 count = 0u, money = 0u, new_slots = 0u, i, j;
    if (!game || !assets || object_id >= PAL3_MAX_SCENE_OBJECTS)
        return -1;
    node = pal3_scene_node_by_id(&assets->scene, object_id);
    if (!node || (node->node_type != 24u && node->node_type != 26u))
        return -1;
    encoded_slot = pal3_scene_pickup_slot(&assets->scene, object_id);
    if (!encoded_slot || encoded_slot > PAL3_PICKUP_STATE_BITS)
        return -2;
    if (pal3_progress_bit(game->pickup_taken_words, encoded_slot))
        return 1;
    if (!pal3_game_object_is_active(game, object_id))
        return -3;
    if (node->node_type == 26u && (member_index >= PAL3_PARTY_MEMBER_CAPACITY ||
        ((node->flags >> 2) & 7u) >= 5u ||
        !pal3_game_actor_in_team(game, game->party_members[member_index].actor_id) ||
        game->party_members[member_index].current_hp <= 0))
        return -9;
    for (i = 0u; i < (node->node_type == 26u ? 6u : 1u); ++i) {
        u32 id = (u32)node->parameters[i];
        if (id == 0u)
            continue;
        if (!pal3_asset_find_game_item(assets, id))
            return -4;
        for (j = 0u; j < count && item_ids[j] != id; ++j) { }
        if (j == count) {
            item_ids[count] = id;
            item_counts[count++] = 0u;
        }
        ++item_counts[j];
    }
    if (count == 0u && node->node_type == 24u) {
        s32 amount = node->parameters[1] > 1 ? node->parameters[1]
            : node->parameters[2];
        if (amount <= 0 || game->money > 0xffffffffu - (u32)amount)
            return -5;
        money = (u32)amount;
    }
    if (count == 0u && money == 0u)
        return -5;
    /* Validate the entire six-item chest before committing any reward. */
    for (i = 0u; i < count; ++i) {
        u32 owned = pal3_game_inventory_count(game, item_ids[i]);
        if (owned > 0xffffu - item_counts[i])
            return -6;
        if (owned == 0u)
            ++new_slots;
    }
    if (new_slots > PAL3_INVENTORY_CAPACITY - game->inventory_count)
        return -6;
    if (node->node_type == 26u) {
        u8 failures = pal3_game_chest_failures(game, assets, object_id);
        u32 slot = encoded_slot - 1u;
        game->pending_chest = 0u;
        if (failures >= 3u) return -8;
        if (pal3_encounter_random(game) % 100u >
            pal3_game_chest_threshold((u8)((node->flags >> 2) & 7u), member_index)) {
            u32 shift = (slot % 16u) * 2u;
            ++failures;
            game->pickup_failure_words[slot / 16u] =
                (game->pickup_failure_words[slot / 16u] & ~(3u << shift)) |
                ((u32)failures << shift);
            if (failures < 3u) return -7;
            game->pickup_taken_words[slot / 32u] |= 1u << (slot % 32u);
            game->objects[object_id].disabled = game->objects[object_id].triggered = 1u;
            if (member_index != 0u)
                (void)pal3_game_favor_add(game, member_index, -2);
            return -8;
        }
        /* Retail 0x428c19: 55 * {100,60,20}[failed attempts] / 100.
         * The original adds experience here without a battle level-up pass. */
        {
            pal3_party_member_state_t *member = &game->party_members[member_index];
            u32 xp = failures == 0u ? 55u : failures == 1u ? 33u : 11u;
            member->experience = member->experience > 0xffffffffu - xp
                ? 0xffffffffu : member->experience + xp;
        }
    }
    for (i = 0u; i < count; ++i)
        (void)pal3_game_inventory_add(game, item_ids[i], item_counts[i]);
    game->money += money;
    --encoded_slot;
    game->pickup_taken_words[encoded_slot / 32u] |= 1u << (encoded_slot % 32u);
    game->objects[object_id].disabled = 1u;
    game->objects[object_id].triggered = 1u;
    game->objects[object_id].reserved = 0u;
    pal3_log_u32("PICKUP_OBJECT=", object_id);
    if (count) pal3_log_u32("PICKUP_ITEM=", item_ids[0]);
    return 0;
}

int pal3_game_pickup(pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u16 object_id)
{
    return pal3_game_pickup_as(game, assets, object_id, 0u);
}

u8 pal3_game_pickup_failures(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u16 object_id)
{
    return pal3_game_chest_failures(game, assets, object_id);
}

u8 pal3_game_pickup_threshold(const pal3_asset_bundle_t *assets,
    u16 object_id, u8 member_index)
{
    const pal3_scn_node_disk_t *node = assets
        ? pal3_scene_node_by_id(&assets->scene, object_id) : 0;
    return node && node->node_type == 26u
        ? pal3_game_chest_threshold((u8)((node->flags >> 2) & 7u), member_index) : 0u;
}

static u32 pal3_encounter_random(pal3_game_t *game)
{
    if (!game->encounter_seed)
        game->encounter_seed = 0x50334e43u ^ game->logic_ticks;
    game->encounter_seed = game->encounter_seed * 1664525u + 1013904223u;
    return game->encounter_seed;
}

int pal3_game_encounter_begin(pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u16 role_id)
{
    const pal3_scene_encounter_disk_t *entry;
    pal3_npc_t *npc = 0;
    u32 pool[3], monsters[6] = {0u};
    u32 pool_count = 0u, i, j, amount;
    if (!game || !assets || game->combat.active || game->combat_pending ||
        game->encounter_cooldown || !game->triggers_enabled)
        return -1;
    entry = pal3_scene_encounter_find(&assets->scene, role_id);
    if (!entry || entry->persistent_slot == 0u ||
        entry->persistent_slot > PAL3_ENCOUNTER_STATE_BITS ||
        entry->monster_count == 0u || entry->monster_count > 6u)
        return -2;
    for (i = 0u; i < game->npc_count; ++i)
        if (game->npcs[i].source_role_index == role_id) npc = &game->npcs[i];
    if (!npc || !npc->visible || npc->script_moving || npc->collision_disabled ||
        npc->nav_layer != game->player.nav_layer ||
        (!entry->can_respawn && pal3_progress_bit(
            game->encounter_defeated_words, entry->persistent_slot)))
        return -3;
    for (i = 0u; i < 3u; ++i) {
        u32 id = entry->monster_ids[i];
        if (!id) continue;
        if (!pal3_asset_find_combat_actor(assets, id)) return -4;
        for (j = 0u; j < pool_count && pool[j] != id; ++j) { }
        if (j == pool_count) pool[pool_count++] = id;
    }
    if (!pool_count) return -4;
    /* Retail 0x4075b1: purple powder fills ordinary encounters to six. */
    amount = game->encounter_lure_ms ? 6u : entry->monster_count;
    if (amount < pool_count) amount = pool_count;
    for (i = 0u; i < amount; ++i)
        monsters[i] = i < pool_count ? pool[i]
            : pool[pal3_encounter_random(game) % pool_count];
    for (i = 0u; i < 5u; ++i) {
        u32 swap, other = i + pal3_encounter_random(game) % (6u - i);
        swap = monsters[i]; monsters[i] = monsters[other]; monsters[other] = swap;
    }
    game->combat_max_round = 0u;
    game->combat_unbeatable = game->combat_no_game_over =
        game->combat_flee_disabled = 0u;
    pal3_game_combat_request(game, monsters);
    game->encounter_role = role_id + 1u;
    game->encounter_slot = entry->persistent_slot;
    game->encounter_can_respawn = entry->can_respawn;
    game->player.moving = 0u;
    pal3_log_u32("ENCOUNTER_ROLE=", role_id);
    return 0;
}

void pal3_game_encounter_resolve(pal3_game_t *game, pal3_combat_result_t result)
{
    u32 i;
    if (!game || !game->encounter_role) return;
    if (result == PAL3_COMBAT_RESULT_WIN) {
        for (i = 0u; i < game->npc_count; ++i)
            if (game->npcs[i].source_role_index + 1u == game->encounter_role)
                game->npcs[i].visible = 0u;
        if (!game->encounter_can_respawn && game->encounter_slot &&
            game->encounter_slot <= PAL3_ENCOUNTER_STATE_BITS) {
            u32 slot = game->encounter_slot - 1u;
            game->encounter_defeated_words[slot / 32u] |= 1u << (slot % 32u);
        }
    }
    game->encounter_role = game->encounter_slot = 0u;
    game->encounter_cooldown = 90u;
}

static void pal3_update_encounters(pal3_game_t *game,
    const pal3_asset_bundle_t *assets)
{
    u32 i;
    if (game->encounter_cooldown) { --game->encounter_cooldown; return; }
    if (!game->triggers_enabled || game->combat_pending || game->combat.active ||
        game->sailing_active || game->climb_active || game->carrier_active)
        return;
    for (i = 0u; i < game->npc_count; ++i) {
        const pal3_npc_t *npc = &game->npcs[i];
        if (!npc->visible || npc->nav_layer != game->player.nav_layer ||
            pal3_abs_s32(npc->world_y - game->player.world_y) > 76)
            continue;
        /* Detect contact just outside the movement collision radius. */
        if (pal3_distance_squared_units(npc->world_x_q16, npc->world_z_q16,
                game->player.world_x_q16, game->player.world_z_q16, 0) <=
                (PAL3_ROLE_COLLISION_RANGE_UNITS + 5u) *
                (PAL3_ROLE_COLLISION_RANGE_UNITS + 5u) &&
            pal3_game_encounter_begin(game, assets, npc->source_role_index) == 0)
            return;
    }
}

static int pal3_game_treasure_open(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    const pal3_scn_node_disk_t *node
)
{
    u32 encoded_index;
    u32 state_index;
    u32 item_id;
    u32 money;
    if (!game || !assets || !node || node->node_type != 41u)
        return -1;
    encoded_index = (u32)node->parameters[5];
    if (encoded_index == 0u ||
        encoded_index > PAL3_TREASURE_STATE_BITS ||
        pal3_asset_find_object_animation(
            &assets->scene, node->index
        ) == 0)
        return -2;
    state_index = encoded_index - 1u;
    if (game->treasure_open_words[state_index / 32u] &
        (1u << (state_index % 32u)))
        return 0;
    item_id = (u32)node->parameters[0];
    money = (u32)node->parameters[2];
    if (item_id != 0u) {
        if (!pal3_asset_find_game_item(assets, item_id) ||
            pal3_game_inventory_add(game, item_id, 1u) != 0)
            return -3;
        pal3_log_u32("TREASURE_ITEM=", item_id);
    } else {
        if (money == 0u || money > 0x7fffffffu ||
            pal3_game_money_add(game, (s32)money) != 0)
            return -4;
        pal3_log_u32("TREASURE_MONEY=", money);
    }
    game->treasure_open_words[state_index / 32u] |=
        1u << (state_index % 32u);
    if (pal3_game_object_open_door(
            game, assets, node->index
        ) != 0)
        return -5;
    pal3_log_u32("TREASURE_OBJECT=", node->index);
    return 0;
}

static void pal3_update_interaction(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    const pal3_input_state_t *input
)
{
    const pal3_scene_asset_t *scene = &assets->scene;
    const u32 range_squared =
        PAL3_INTERACTION_RANGE_UNITS *
        PAL3_INTERACTION_RANGE_UNITS;
    u32 best_distance_squared = 0xffffffffu;
    u32 npc_index;
    u32 node_index;
    u32 cell_x = 0u;
    u32 cell_z = 0u;
    u16 inside_trigger_node = PAL3_NO_TRIGGER_NODE;
    u32 inside_trigger_proc = 0u;
    int have_nav_cell;
    game->interaction_kind = PAL3_INTERACTION_NONE;
    game->interaction_index = 0u;
    game->interaction_proc_id = 0u;
    game->interaction_distance = 0xffffu;
    have_nav_cell = pal3_nav_world_to_cell(
        scene,
        game->player.nav_layer,
        game->player.world_x_q16,
        game->player.world_z_q16,
        &cell_x,
        &cell_z
    ) == PAL3_NAV_OK;

    for (npc_index = 0u; npc_index < game->npc_count; ++npc_index) {
        const pal3_npc_t *npc = &game->npcs[npc_index];
        u16 distance;
        u32 distance_squared;
        if (!npc->visible || npc->sce_proc_id == 0u)
            continue;
        distance_squared = pal3_distance_squared_units(
            npc->world_x_q16,
            npc->world_z_q16,
            game->player.world_x_q16,
            game->player.world_z_q16,
            &distance
        );
        if (distance_squared > range_squared ||
            distance_squared >= best_distance_squared)
            continue;
        best_distance_squared = distance_squared;
        game->interaction_kind = PAL3_INTERACTION_NPC;
        game->interaction_index = npc->source_role_index;
        game->interaction_proc_id = npc->sce_proc_id;
        game->interaction_distance = distance;
    }

    for (node_index = 0u;
         node_index < scene->node_count;
         ++node_index) {
        const pal3_scn_node_disk_t *node =
            &scene->nodes[node_index];
        u16 object_id = node->index;
        s32 offset_x = 0;
        s32 offset_z = 0;
        u16 distance;
        u32 distance_squared;
        int inside_trigger = 0;
        const pal3_object_state_t *object;
        int is_switch;
        int is_carrier;
        int is_item_trigger;
        int is_direct;
        u32 node_range;
        u32 node_range_squared;
        object = &game->objects[object_id];
        if ((node->node_type == 41u || node->node_type == 24u ||
             node->node_type == 26u) && object->triggered)
            continue;
        is_switch = node->node_type == 23u &&
            object->reserved != 0u &&
            (node->parameters[1] == 0 ||
             node->parameters[1] == 2);
        is_carrier = node->node_type == 5u &&
            node->waypoint_count > 1u;
        is_item_trigger = pal3_node_is_item_trigger(node);
        is_direct = is_switch || is_item_trigger ||
            (node->node_type == 38u &&
             (node->parameters[0] > 0 || node->parameters[1] > 0)) ||
            node->trigger_type == 2u;
        node_range = is_switch
            ? PAL3_SWITCH_INTERACTION_RANGE_UNITS
            : is_item_trigger
                ? PAL3_ITEM_INTERACTION_RANGE_UNITS
                : PAL3_INTERACTION_RANGE_UNITS;
        node_range_squared = node_range * node_range;
        /* PAL3 scene portals (node type 14) use trigger type 3 in the
         * licensed SCN files, but still fire from their authored NAV
         * rectangle.  Keep them in the passive-trigger pass; they are not
         * confirm-range interactions. */
        if ((!is_direct && node->trigger_type != 1u &&
             node->node_type != 14u && !is_carrier) ||
            !pal3_game_object_is_active(
                game, object_id
            ))
            continue;
        pal3_game_object_offset(
            game,
            object_id,
            &offset_x,
            0,
            &offset_z
        );
        if (have_nav_cell &&
            node->nav_layer == game->player.nav_layer &&
            pal3_node_has_nav_trigger(node) &&
            (s32)cell_x >= node->nav_trigger_min_x &&
            (s32)cell_x <= node->nav_trigger_max_x &&
            (s32)cell_z >= node->nav_trigger_min_z &&
            (s32)cell_z <= node->nav_trigger_max_z)
            inside_trigger = 1;
        distance_squared = pal3_distance_squared_units(
            node->position_x_q16 + offset_x * 65536,
            node->position_z_q16 + offset_z * 65536,
            game->player.world_x_q16,
            game->player.world_z_q16,
            &distance
        );
        if (is_carrier) {
            pal3_object_state_t *carrier = &game->objects[object_id];
            s32 platform_y = (
                node->position_y_q16 + carrier->offset_y_q16
            ) >> 16;
            int standing = distance_squared <=
                    PAL3_CARRIER_BOARD_RANGE_UNITS *
                    PAL3_CARRIER_BOARD_RANGE_UNITS &&
                pal3_abs_s32(
                    (s32)game->player.world_y - platform_y
                ) <= PAL3_CARRIER_HEIGHT_RANGE_UNITS;
            if (!standing) {
                if (carrier->move_duration_ticks == 0u &&
                    carrier->reserved == PAL3_CARRIER_STATE_LATCH)
                    carrier->reserved = node->times;
                continue;
            }
            if (carrier->reserved != PAL3_CARRIER_STATE_LATCH &&
                carrier->move_duration_ticks == 0u) {
                game->player.world_x_q16 =
                    node->position_x_q16 + carrier->offset_x_q16;
                game->player.world_z_q16 =
                    node->position_z_q16 + carrier->offset_z_q16;
                game->player.world_y = (s16)platform_y;
                game->player.moving = 0u;
                pal3_game_carrier_toggle(game, assets, node, 1);
            }
            continue;
        }
        if (is_item_trigger && node->times != 0xffu &&
            object->reserved == 0u)
            continue;
        if (is_item_trigger &&
            node->nav_layer != game->player.nav_layer)
            continue;
        if (node->trigger_type == 1u && !object->reserved)
            continue;
        if (inside_trigger) {
            inside_trigger_node = object_id;
            inside_trigger_proc = node->sce_proc_id;
            if (!is_direct)
                continue;
        } else if (!is_direct) {
            continue;
        }
        if (!is_direct ||
            distance_squared > node_range_squared ||
            distance_squared >= best_distance_squared)
            continue;
        best_distance_squared = distance_squared;
        game->interaction_kind = PAL3_INTERACTION_NODE;
        game->interaction_index = object_id;
        game->interaction_proc_id = node->sce_proc_id;
        game->interaction_distance = distance;
    }

    if (game->trigger_flash_ticks != 0u)
        --game->trigger_flash_ticks;
    if (inside_trigger_node != PAL3_NO_TRIGGER_NODE) {
        if (game->triggers_enabled &&
            (!game->trigger_node_inside ||
             game->active_trigger_node != inside_trigger_node)) {
            game->objects[inside_trigger_node].reserved -=
                game->objects[inside_trigger_node].reserved != 0xffu;
            game->last_trigger_proc_id = inside_trigger_proc;
            ++game->trigger_count;
            game->trigger_flash_ticks = 30u;
            game->interaction_requires_movement = 1u;
        }
        game->active_trigger_node = inside_trigger_node;
        game->trigger_node_inside = 1u;
    } else {
        game->active_trigger_node = PAL3_NO_TRIGGER_NODE;
        game->trigger_node_inside = 0u;
    }
    if (!game->interaction_requires_movement &&
        (input->pressed & PAL3_ACTION_CONFIRM) &&
        game->interaction_kind != PAL3_INTERACTION_NONE) {
        if (game->interaction_kind == PAL3_INTERACTION_NODE) {
            const pal3_scn_node_disk_t *node =
                pal3_scene_node_by_id(
                    scene, game->interaction_index
                );
            if (node && node->node_type == 38u) {
                game->pending_floor = node->index + 1u;
                game->player.moving = 0u;
                return;
            } else if (node && node->node_type == 26u) {
                game->pending_chest = node->index + 1u;
                return;
            } else if (node && node->node_type == 24u) {
                (void)pal3_game_pickup(game, assets, node->index);
                game->trigger_flash_ticks = 30u;
                return;
            } else if (node && node->node_type == 23u) {
                pal3_object_state_t *object =
                    &game->objects[node->index];
                if (object->reserved != 0xffu)
                    --object->reserved;
                pal3_game_switch_interact(game, assets, node);
            } else if (pal3_node_is_item_trigger(node)) {
                pal3_object_state_t *object =
                    &game->objects[node->index];
                if (object->reserved != 0u &&
                    object->reserved != 0xffu)
                    --object->reserved;
            } else if (node && node->node_type == 41u &&
                       pal3_game_treasure_open(
                           game, assets, node
                       ) != 0) {
                game->trigger_flash_ticks = 30u;
                return;
            }
        }
        if (game->interaction_proc_id != 0u) {
            game->last_trigger_proc_id = game->interaction_proc_id;
            ++game->trigger_count;
        }
        game->trigger_flash_ticks = 30u;
    }
}

static int pal3_game_skill_actor_index(u32 actor_id)
{
    switch (actor_id) {
    case 101u: return 0;
    case 104u: return 1;
    case 106u: return 2;
    case 107u: return 3;
    case 102u: return 4;
    default: return -1;
    }
}

static int pal3_game_skill_add_to_member(
    pal3_party_member_state_t *member,
    const pal3_combat_skill_disk_t *skill
)
{
    int actor_index;
    u32 index;
    if (!member || !skill) return -2;
    actor_index = pal3_game_skill_actor_index(member->actor_id);
    if (actor_index < 0) return -2;
    if (!skill->applicable_actors[actor_index]) return -3;
    for (index = 0u; index < member->skill_count &&
         index < PAL3_LEARNED_SKILL_CAPACITY; ++index)
        if (member->skill_ids[index] == skill->skill_id) return 0;
    if (member->skill_count >= PAL3_LEARNED_SKILL_CAPACITY) return -4;
    index = member->skill_count++;
    member->skill_ids[index] = skill->skill_id;
    member->skill_levels[index] = 1u;
    member->skill_usage_counts[index] = 0u;
    return 1;
}

static u8 pal3_game_member_skill_level(
    const pal3_party_member_state_t *member, u32 skill_id
)
{
    u32 index;
    if (!member || !skill_id) return 0u;
    for (index = 0u; index < member->skill_count &&
         index < PAL3_LEARNED_SKILL_CAPACITY; ++index) {
        if (member->skill_ids[index] == skill_id)
            return member->skill_levels[index] > 4u ? 4u :
                member->skill_levels[index] ? member->skill_levels[index] : 1u;
    }
    return 0u;
}

static int pal3_game_member_learn_automatic(
    pal3_party_member_state_t *member, const pal3_asset_bundle_t *assets,
    u32 skill_id
)
{
    const pal3_combat_skill_disk_t *skill =
        pal3_asset_find_combat_skill(assets, skill_id);
    int actor_index = pal3_game_skill_actor_index(member->actor_id);
    if (!skill) return -2;
    if (actor_index < 0 || !skill->applicable_actors[actor_index] ||
        skill->skill_type == 4u) return 0;
    return pal3_game_skill_add_to_member(member, skill);
}

/* Work on a copy so an invalid table/capacity failure cannot partially learn
 * a dependency chain. The same closure is used after usage, level growth,
 * books, script grants and loading old saves. */
static int pal3_game_member_refresh_skills(
    pal3_party_member_state_t *member, const pal3_asset_bundle_t *assets
)
{
    pal3_party_member_state_t updated;
    u32 index;
    int actor_index;
    int total = 0;
    int changed;
    if (!member || !assets || member->skill_count > PAL3_LEARNED_SKILL_CAPACITY)
        return -1;
    actor_index = pal3_game_skill_actor_index(member->actor_id);
    if (actor_index < 0) return 0;
    updated = *member;
    do {
        changed = 0;
        for (index = 0u; assets->combat.skills && index < assets->combat.skill_count; ++index) {
            const pal3_combat_skill_disk_t *skill = &assets->combat.skills[index];
            int result;
            /* Type 0 with a positive level requirement is a level-earned
             * character technique. Zero-level techniques are story grants;
             * 4106 is the retail exception: 0x40B962 stores -1 in its
             * level table despite GDB's 58; M22/1008 grants it by script.
             * Type 4 belongs to the magic sword and is never auto-granted. */
            if (skill->skill_type != 0u || skill->required_actor_level == 0u ||
                skill->skill_id == 4106u ||
                skill->required_actor_level > updated.level ||
                !skill->applicable_actors[actor_index]) continue;
            result = pal3_game_skill_add_to_member(&updated, skill);
            if (result < 0) return result;
            changed += result;
        }
        for (index = 0u; index < updated.skill_count; ++index) {
            const pal3_combat_skill_disk_t *skill = pal3_asset_find_combat_skill(
                assets, updated.skill_ids[index]
            );
            u8 level = pal3_game_member_skill_level(&updated, updated.skill_ids[index]);
            u32 slot;
            int result;
            if (!skill || skill->skill_type == 4u) continue;
            if (skill->next_level_skill_id && level >= skill->magic_level &&
                updated.level >= skill->required_actor_level) {
                result = pal3_game_member_learn_automatic(
                    &updated, assets, skill->next_level_skill_id
                );
                if (result < 0) return result;
                changed += result;
            }
            /* Each retail composite slot is an independent recipe: the
             * current art, another learned art, their proficiency levels,
             * and the character's level must all meet the same slot. */
            for (slot = 0u; slot < 3u; ++slot) {
                u8 other_level;
                if (!skill->composite_skill_ids[slot] ||
                    level < skill->composite_required_current_skill_levels[slot] ||
                    updated.level < skill->composite_required_actor_levels[slot]) continue;
                other_level = pal3_game_member_skill_level(
                    &updated, skill->composite_required_skill_ids[slot]
                );
                if (!other_level || other_level < skill->composite_required_skill_levels[slot]) continue;
                result = pal3_game_member_learn_automatic(
                    &updated, assets, skill->composite_skill_ids[slot]
                );
                if (result < 0) return result;
                changed += result;
            }
        }
        total += changed;
    } while (changed);
    *member = updated;
    return total;
}

int pal3_game_refresh_skills(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    pal3_party_member_state_t updated[PAL3_PARTY_MEMBER_CAPACITY];
    u32 index;
    int total = 0;
    if (!game || !assets) return -1;
    for (index = 0u; index < PAL3_PARTY_MEMBER_CAPACITY; ++index) {
        int result;
        updated[index] = game->party_members[index];
        result = pal3_game_member_refresh_skills(&updated[index], assets);
        if (result < 0) return result;
        total += result;
    }
    for (index = 0u; index < PAL3_PARTY_MEMBER_CAPACITY; ++index)
        game->party_members[index] = updated[index];
    return total;
}

int pal3_game_seed_initial_skills(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    /* Retail 0x408FD0. Only innate entries belong here; zero-level
     * story grants (4101/4201/4305/4402 etc.) are never inferred. */
    static const struct { u16 id; u8 actor, level, usage; } initial[] = {
        {301u,0u,1u,0u}, {321u,1u,1u,0u},
        {4301u,2u,1u,0u}, {4302u,2u,1u,0u},
        {311u,2u,4u,45u}, {312u,2u,1u,0u},
        {4401u,3u,1u,0u}, {316u,3u,4u,45u},
        {317u,3u,4u,15u}, {318u,3u,1u,0u},
        {4501u,4u,1u,0u}, {306u,4u,4u,45u},
        {307u,4u,4u,15u}, {308u,4u,1u,0u}
    };
    pal3_party_member_state_t updated[PAL3_PARTY_MEMBER_CAPACITY];
    u32 member_index, index;
    int total = 0;
    if (!game || !assets) return -1;
    for (member_index = 0u; member_index < PAL3_PARTY_MEMBER_CAPACITY; ++member_index) {
        pal3_party_member_state_t *member = &updated[member_index];
        int actor_index;
        *member = game->party_members[member_index];
        if (member->skill_count > PAL3_LEARNED_SKILL_CAPACITY) return -4;
        actor_index = pal3_game_skill_actor_index(member->actor_id);
        for (index = 0u; index < sizeof(initial) / sizeof(initial[0]); ++index) {
            int result;
            u32 slot;
            if (actor_index != initial[index].actor) continue;
            result = pal3_game_skill_add_to_member(member,
                pal3_asset_find_combat_skill(assets, initial[index].id));
            if (result < 0) return result;
            if (!result) continue; /* Preserve all existing proficiency. */
            slot = member->skill_count - 1u;
            member->skill_levels[slot] = initial[index].level;
            member->skill_usage_counts[slot] = initial[index].usage;
            ++total;
        }
    }
    /* A bad asset or full later member must not partially migrate anyone. */
    for (member_index = 0u; member_index < PAL3_PARTY_MEMBER_CAPACITY; ++member_index)
        game->party_members[member_index] = updated[member_index];
    return total;
}

int pal3_game_skill_add(
    pal3_game_t *game, const pal3_asset_bundle_t *assets,
    u32 actor_id, u32 skill_id
)
{
    pal3_party_member_state_t *member;
    pal3_party_member_state_t updated;
    int result;
    int refresh;
    if (!game || !assets || skill_id == 0u) return -1;
    member = pal3_game_party_member(game, actor_id);
    if (!member) return -2;
    updated = *member;
    result = pal3_game_skill_add_to_member(
        &updated, pal3_asset_find_combat_skill(assets, skill_id)
    );
    if (result < 0) return result;
    refresh = pal3_game_member_refresh_skills(&updated, assets);
    if (refresh < 0) return refresh;
    *member = updated;
    return result;
}

int pal3_game_progression_reset(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    static const u32 actor_ids[PAL3_PARTY_MEMBER_CAPACITY] = {
        101u, 104u, 106u, 107u, 102u
    };
    u32 index;
    if (!game || !assets)
        return -1;
    bda_memset(
        game->party_members, 0, sizeof(game->party_members)
    );
    pal3_sword_reset(game);
    bda_memset(game->pickup_taken_words, 0, sizeof(game->pickup_taken_words));
    bda_memset(game->pickup_failure_words, 0, sizeof(game->pickup_failure_words));
    game->pending_chest = 0u;
    game->pending_floor = 0u;
    bda_memset(game->encounter_defeated_words, 0, sizeof(game->encounter_defeated_words));
    game->encounter_role = game->encounter_slot = game->encounter_cooldown = 0u;
    game->encounter_seed = 0u;
    game->encounter_lure_ms = 0u;
    game->field_effects_ms = 0u;
    game->field_effects_mask = 0u;
    game->treasure_hint_object = game->treasure_hint_ticks = 0u;
    bda_memset(game->inventory, 0, sizeof(game->inventory));
    bda_memset(game->favor, 0, sizeof(game->favor));
    bda_memset(
        game->learned_compose_ids,
        0,
        sizeof(game->learned_compose_ids)
    );
    bda_memset(
        game->world_map_regions,
        0,
        sizeof(game->world_map_regions)
    );
    game->money = 0u;
    game->pawnshop_investment = 0u;
    game->inventory_count = 0u;
    game->compose_count = game->sword_enabled =
        game->sword_skill_enabled = game->justice_book_enabled =
        game->cave_game_wins = 0u;
    game->pawnshop_manage_type = 0u;
    game->pawnshop_period_type = 0u;
    game->pawnshop_accrual_type = 0u;
    game->pawnshop_unhock_type = 0u;
    game->pawnshop_dividend_mask = 0u;
    game->pawnshop_stock_epoch = 0u;
    game->pawnshop_stock_bought_mask = 0u;
    game->pawnshop_stock_level = 0u;
    game->pawnshop_stock_visit = 0u;
    game->pawnshop_stock_reserved = 0u;
    game->pawnshop_stock_seed = PAL3_PAWNSHOP_INITIAL_SEED;
    bda_memset(
        game->pawnshop_stock_bought_words,
        0,
        sizeof(game->pawnshop_stock_bought_words)
    );
    game->party_mask = 0u;
    for (index = 0u;
         index < PAL3_PARTY_MEMBER_CAPACITY;
         ++index) {
        pal3_party_member_state_t *member =
            &game->party_members[index];
        const pal3_combat_actor_disk_t *actor =
            pal3_asset_find_combat_actor(assets, actor_ids[index]);
        u32 attribute_index;
        if (!actor)
            return -2;
        member->actor_id = actor->actor_id;
        member->level = (u8)(
            actor->level < 0 ? 0 :
            actor->level > 255 ? 255 : actor->level
        );
        member->attributes[0] = actor->hp;
        member->attributes[1] = actor->sp;
        member->attributes[2] = actor->mp;
        member->current_hp = actor->hp;
        member->current_sp = actor->sp;
        member->current_mp = actor->mp;
        member->attributes[3] = actor->attack;
        member->attributes[4] = actor->defense;
        member->attributes[5] = actor->speed;
        member->attributes[6] = actor->luck;
        member->formation_slot = (u8)index;
        for (attribute_index = 0u;
             attribute_index < 5u;
             ++attribute_index)
            member->attributes[7u + attribute_index] =
                actor->element_attributes[attribute_index];
    }
    if (pal3_game_seed_initial_skills(game, assets) < 0)
        return -3;
    if (pal3_game_refresh_skills(game, assets) < 0)
        return -3;
    return 0;
}

static void pal3_game_init_objects(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    const pal3_scene_asset_t *scene;
    u32 node_index;
    if (!game || !assets)
        return;
    scene = &assets->scene;
    bda_memset(game->objects, 0, sizeof(game->objects));
    for (node_index = 0u;
         node_index < scene->node_count;
         ++node_index) {
        const pal3_scn_node_disk_t *node =
            &scene->nodes[node_index];
        pal3_object_state_t *object = &game->objects[node->index];
        int switch_state = pal3_game_maze_switch_get(
            game,
            assets->current_scene,
            assets->current_subscene,
            node->index
        );
        int switch_seen = pal3_game_maze_switch_exists(
            game,
            assets->current_scene,
            assets->current_subscene,
            node->index
        );
        object->disabled = node->init_active ? 0u : 1u;
        if (node->node_type == 22u && switch_seen)
            object->disabled = 0u;
        object->reserved = (
            node->node_type == 23u && node->times != 0xffu && switch_seen
        ) ? 0u : node->times;
        object->triggered = node->node_type == 5u
            ? (switch_state != 0)
            : (switch_state || node->switch_state);
        if ((node->node_type == 24u || node->node_type == 26u) &&
            pal3_progress_bit(game->pickup_taken_words,
                pal3_scene_pickup_slot(scene, node->index))) {
            object->disabled = 1u;
            object->triggered = 1u;
            object->reserved = 0u;
        }
        if (node->node_type == 41u &&
            node->parameters[5] > 0 &&
            node->parameters[5] <= (s32)PAL3_TREASURE_STATE_BITS) {
            u32 state_index = (u32)node->parameters[5] - 1u;
            object->triggered = (u8)(
                (game->treasure_open_words[state_index / 32u] >>
                 (state_index % 32u)) & 1u
            );
        }
        if (object->triggered) {
            const pal3_scene_object_animation_disk_t *animation =
                pal3_asset_find_object_animation(
                scene, node->index
            );
            if (animation) {
                object->animation_duration_ticks =
                    animation->duration_ticks;
                object->animation_active =
                    object->reserved == 0xfeu;
                object->animation_elapsed_ticks =
                    object->animation_active
                        ? 0u : animation->duration_ticks;
            }
        }
        if (node->node_type == 22u && object->triggered)
            object->offset_y_q16 =
                node->parameters[0] * 65536 -
                node->position_y_q16;
        else if (node->node_type == 5u && switch_state &&
                 node->waypoint_count > 1u)
            pal3_game_carrier_snap(object, assets, node, 1);
        if (node->node_type == 22u && switch_seen) {
            pal3_log_u32(
                PAL3_LOG_SCE "OBJECT_RESTORE=", node->index
            );
            pal3_log_u32(
                PAL3_LOG_SCE "OBJECT_RESTORE_ACTIVE=",
                object->disabled == 0u
            );
            pal3_log_u32(
                PAL3_LOG_SCE "OBJECT_RESTORE_STATE=",
                object->triggered
            );
            pal3_log_u32(
                PAL3_LOG_SCE "OBJECT_RESTORE_OFFSET_Y_Q16=",
                (u32)object->offset_y_q16
            );
        }
    }
    for (node_index = 0u;
         node_index < scene->node_count;
         ++node_index) {
        const pal3_scn_node_disk_t *node = &scene->nodes[node_index];
        const pal3_scn_node_disk_t *linked;
        pal3_object_state_t *object;
        s32 lift_q16;
        if (node->node_type != 23u ||
            !game->objects[node->index].triggered ||
            node->linked_object_id == PAL3_NO_OBJECT_ID)
            continue;
        linked = pal3_scene_node_by_id(
            scene, node->linked_object_id
        );
        if (!linked)
            continue;
        object = &game->objects[linked->index];
        object->triggered = 1u;
        if (linked->node_type == 5u &&
            linked->waypoint_count > 1u) {
            pal3_game_carrier_snap(object, assets, linked, 1);
        } else if (linked->node_type == 22u) {
            lift_q16 = linked->parameters[0] * 65536 -
                linked->position_y_q16;
            object->offset_y_q16 = lift_q16;
            if (linked->parameters[2] > 0 &&
                (u32)linked->parameters[2] <
                    PAL3_MAX_SCENE_OBJECTS)
                game->objects[
                    linked->parameters[2]
                ].offset_y_q16 = lift_q16;
        }
    }
}

static void pal3_game_consume_object_load_hints(
    pal3_game_t *game
)
{
    /*
     * ObjNotLoad is a scene-loader hint, not the logical inverse of
     * ObjectActive.  P3S already contains the complete scene, so consume the
     * hint without disabling the SCN node.  Disabling it here removes M17's
     * switches, lifts and carriers before the player can use them.
     */
    u32 object_id;
    if (!game)
        return;
    for (object_id = 0u;
         object_id < PAL3_MAX_SCENE_OBJECTS;
         ++object_id) {
        if (!game->object_load_hints[object_id])
            continue;
        game->object_load_hints[object_id] = 0u;
    }
}

int pal3_game_init_menu_trial(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    if (!game || !assets)
        return -1;
    bda_memset(game, 0, sizeof(*game));
    game->player.world_x_q16 = PAL3_START_X_Q16;
    game->player.world_z_q16 = PAL3_START_Z_Q16;
    game->player.facing_x_q15 = -18795;
    game->player.facing_z_q15 = 26842;
    game->player.scale_q8 = 256u;
    game->player.nav_layer = 0u;
    game->player.visible = 1u;
    game->player.opacity = 255u;
    game->player.action_auto_stand = 1u;
    pal3_copy_action(game->player.action_name, "J01");
    game->active_trigger_node = PAL3_NO_TRIGGER_NODE;
    game->controlled_actor_id = 0;
    game->camera_default_option = assets->scene.scn_info &&
        assets->scene.scn_info->global_scene_index == PAL3_SCN_TYPE_INDOOR;
    pal3_game_camera_default(game);
    game->triggers_enabled = 1u;
    pal3_game_world_rotation_reset(game);
    if (pal3_game_progression_reset(game, assets) != 0)
        return -3;
    pal3_game_init_objects(game, assets);
    return 0;
}

int pal3_game_init(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    int result=pal3_game_init_menu_trial(game,assets);
    if (result!=0) return result;
    if (pal3_try_position(
            &game->player,
            &assets->scene,
            game->objects,
            game->player.world_x_q16,
            game->player.world_z_q16
        ) != PAL3_NAV_OK)
        return -2;
    pal3_game_init_npcs(game, assets);
    pal3_game_party_trail_reset(game);
    return 0;
}

void pal3_game_scene_changed(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    if (!game || !assets)
        return;
    game->touch_destination_active=0u;
    game->camera_default_option = assets->scene.scn_info &&
        assets->scene.scn_info->global_scene_index == PAL3_SCN_TYPE_INDOOR;
    bda_memset(game->npcs, 0, sizeof(game->npcs));
    game->player.collision_disabled = 0u;
    game->npc_count = 0u;
    game->interaction_proc_id = 0u;
    game->encounter_role = game->encounter_slot = 0u;
    game->encounter_cooldown = 30u;
    game->pending_chest = 0u;
    game->pending_floor = 0u;
    game->treasure_hint_object = game->treasure_hint_ticks = 0u;
    game->interaction_index = 0u;
    game->interaction_distance = 0xffffu;
    game->interaction_kind = PAL3_INTERACTION_NONE;
    game->trigger_flash_ticks = 0u;
    game->active_trigger_node = PAL3_NO_TRIGGER_NODE;
    game->trigger_node_inside = 0u;
    /* Stealth spans warehouse floors / mansion rooms. Only its win/lose
     * path or a new game owns this mode, not an ordinary scene transition. */
    game->cave_game_active = 0u;
    /*
     * trigger_count is the main-loop event sequence, so it must remain
     * monotonic when a trigger itself changes scenes.  Resetting it here
     * makes the next tick look like a second event and starts procedure 0.
     * active_trigger_node/trigger_node_inside above remain scene-local.
     */
    pal3_game_world_rotation_reset(game);
    pal3_game_init_objects(game, assets);
    pal3_game_consume_object_load_hints(game);
    game->camera_stack_depth = 0u;
    game->camera_move_duration_ticks = 0u;
    game->camera_rotate_duration_ticks = 0u;
    game->camera_focus_object_active = 0u;
    game->hazard_flash_ticks = 0u;
    game->camera_shake_ticks = 0u;
    game->camera_shake_x_q16 = 0;
    game->camera_shake_y_q16 = 0;
    game->camera_shake_z_q16 = 0;
    game->climb_active = 0u;
    game->climb_elapsed_ticks = 0u;
    game->climb_duration_ticks = 0u;
    game->effect_ticks = 0u;
    game->effect_duration_ticks = 0u;
    game->effect_position_valid = 0u;
    game->effect_active = 0u;
    game->party_open = 0u;
    pal3_game_script_path_clear(game);
    game->combat_pending = 0u;
    bda_memset(&game->combat, 0, sizeof(game->combat));
    game->player.moving = 0u;
    game->player.nav_layer = 0u;
    game->player.action_active = 0u;
    game->player.action_hold = 0u;
    game->player.action_ticks = 0u;
    game->player.action_auto_stand = 1u;
    game->player.scale_q8 = 256u;
    pal3_copy_action(game->player.action_name, "J01");
    (void)pal3_game_snap_player_to_nav(
        &game->player, &assets->scene, game->objects
    );
    if (game->sailing_active) {
        (void)pal3_game_sailing_place_player(game, assets);
    }
    pal3_game_camera_default(game);
    pal3_game_init_npcs(game, assets);
    pal3_game_party_trail_reset(game);
}

int pal3_game_sailing_begin(
    pal3_game_t *game, u32 segment
)
{
    if (!game || segment > 2u)
        return -1;
    game->sailing_active = 1u;
    game->sailing_segment = (u8)segment;
    game->sailing_subscene = 0u;
    game->sailing_reached_exit = 0u;
    game->ski_path_index = 0u;
    game->ski_elapsed_ticks = 0u;
    game->ski_ball_index = 0u;
    game->ski_jump_ticks = 0u;
    game->ski_boost_ticks = 0u;
    game->ski_treasure_mask = 0u;
    game->ski_obstacle_mask = 0u;
    game->ski_failed = 0u;
    game->ski_stumble_ticks = 0u;
    game->ski_reward_seed = (u8)(game->logic_ticks & 7u);
    game->player.moving = 0u;
    pal3_game_camera_default(game);
    return 0;
}

int pal3_game_hide_fight_begin(pal3_game_t *game)
{
    if (!game)
        return -1;
    game->hide_fight_active = 1u;
    game->interaction_kind = PAL3_INTERACTION_NONE;
    game->interaction_proc_id = 0u;
    game->active_trigger_node = PAL3_NO_TRIGGER_NODE;
    game->trigger_node_inside = 0u;
    pal3_log_text("HIDE_FIGHT=START");
    return 0;
}

int pal3_game_cave_begin(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 target_role
)
{
    u32 npc_index;
    pal3_npc_t *target;
    if (!game || !assets ||
        (target_role != 1 && target_role != 2))
        return -1;
    target = pal3_game_find_npc(game, target_role);
    if (!target || assets->scene.waypoint_count < 6u)
        return -1;
    for (npc_index = 0u; npc_index < game->npc_count; ++npc_index)
        game->npcs[npc_index].visible =
            game->npcs[npc_index].source_role_index ==
                (u16)target_role;
    game->cave_game_active = 1u;
    game->cave_game_target_role = (u8)target_role;
    game->cave_game_result_ticks = 0u;
    game->cave_game_ticks = PAL3_CAVE_GAME_DURATION_TICKS;
    target->first_waypoint = assets->scene.waypoint_count - 6u;
    target->waypoint_count = 6u;
    target->waypoint_index = (u16)(game->logic_ticks % 6u);
    target->move_speed = 60u;
    game->interaction_kind = PAL3_INTERACTION_NONE;
    game->interaction_proc_id = 0u;
    return 0;
}

int pal3_game_restore_player(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 world_x_q16,
    s32 world_z_q16,
    u16 nav_layer,
    s16 facing_x_q15,
    s16 facing_z_q15
)
{
    u8 previous_nav_layer;
    pal3_nav_result_t result;
    if (!game || !assets ||
        nav_layer >= assets->scene.nav_layer_count)
        return -1;
    previous_nav_layer = game->player.nav_layer;
    game->player.nav_layer = (u8)nav_layer;
    result = pal3_try_position(
        &game->player,
        &assets->scene,
        game->objects,
        world_x_q16,
        world_z_q16
    );
    if (result != PAL3_NAV_OK) {
        game->player.nav_layer = previous_nav_layer;
        return -2;
    }
    game->player.facing_x_q15 = facing_x_q15;
    game->player.facing_z_q15 = facing_z_q15;
    game->player.moving = 0u;
    game->player.action_active = 0u;
    game->player.action_hold = 0u;
    game->player.action_ticks = 0u;
    pal3_copy_action(game->player.action_name, "J01");
    pal3_game_camera_default(game);
    return 0;
}

void pal3_game_camera_default(pal3_game_t *game)
{
    if (!game)
        return;
    game->camera_move_duration_ticks = 0u;
    game->camera_rotate_duration_ticks = 0u;
    game->camera_focus_object_active = 0u;
    game->camera_mode = PAL3_CAMERA_FOLLOW;
    if (game->camera_default_option != 0u) {
        /* Retail presets 1..3: pitch -19.48 degrees, yaw +33.24/-33.24/0,
         * distance 688 and look-at height 32. Basis sampled from the retail
         * camera math offline; no floating point in the H1 frame loop. */
        static const s16 basis[3][9] = {
            {27406,0,17961,5990,30891,-9139,16933,-10927,-25837},
            {27406,0,-17961,-5990,30891,-9139,-16933,-10927,-25837},
            {32767,0,0,0,30891,-10927,0,-10927,-30891}
        };
        const s16 *b=basis[game->camera_default_option-1u];
        game->camera_right_x_q15=b[0];game->camera_right_y_q15=b[1];game->camera_right_z_q15=b[2];
        game->camera_up_x_q15=b[3];game->camera_up_y_q15=b[4];game->camera_up_z_q15=b[5];
        game->camera_forward_x_q15=b[6];game->camera_forward_y_q15=b[7];game->camera_forward_z_q15=b[8];
        game->camera_distance_q16=688*65536;
        game->camera_eye_x_q16=game->player.world_x_q16-(s32)b[6]*1376;
        game->camera_eye_y_q16=((s32)game->player.world_y+32)*65536-(s32)b[7]*1376;
        game->camera_eye_z_q16=game->player.world_z_q16-(s32)b[8]*1376;
        game->camera_focus_object_id=0u;
        game->camera_focus_last_x_q16=game->player.world_x_q16;
        game->camera_focus_last_y_q16=(s32)game->player.world_y*65536;
        game->camera_focus_last_z_q16=game->player.world_z_q16;
        game->camera_focus_object_active=2u;
        game->camera_mode=PAL3_CAMERA_SCRIPT;
    }
}

void pal3_game_camera_preset(pal3_game_t *game, s32 option)
{
    if (!game || option<0 || option>3) return;
    game->camera_default_option=(u8)option;
    pal3_game_camera_default(game);
}

void pal3_game_camera_follow(pal3_game_t *game, int follow)
{
    if (!game)
        return;
    if (follow) {
        pal3_game_camera_default(game);
        return;
    }
    if (game->camera_mode == PAL3_CAMERA_SCRIPT)
        return;
    game->camera_eye_x_q16 =
        game->player.world_x_q16 + 444 * 65536;
    game->camera_eye_y_q16 =
        ((s32)game->player.world_y + 380) * 65536;
    game->camera_eye_z_q16 =
        game->player.world_z_q16 + 668 * 65536;
    game->camera_right_x_q15 = PAL3_VIEW_RIGHT_X_Q15;
    game->camera_right_y_q15 = PAL3_VIEW_RIGHT_Y_Q15;
    game->camera_right_z_q15 = PAL3_VIEW_RIGHT_Z_Q15;
    game->camera_up_x_q15 = PAL3_VIEW_UP_X_Q15;
    game->camera_up_y_q15 = PAL3_VIEW_UP_Y_Q15;
    game->camera_up_z_q15 = PAL3_VIEW_UP_Z_Q15;
    game->camera_forward_x_q15 = PAL3_VIEW_FORWARD_X_Q15;
    game->camera_forward_y_q15 = PAL3_VIEW_FORWARD_Y_Q15;
    game->camera_forward_z_q15 = PAL3_VIEW_FORWARD_Z_Q15;
    game->camera_distance_q16 = PAL3_VIEW_DISTANCE_Q16;
    game->camera_mode = PAL3_CAMERA_SCRIPT;
}

static void pal3_camera_basis_from_angles(
    s32 yaw_q16, s32 pitch_q16, s16 *basis
)
{
    s32 yaw_degrees = yaw_q16 / 65536;
    s32 pitch_degrees = pitch_q16 / 65536;
    s32 sine_yaw = pal3_sine_degrees_q15(yaw_degrees);
    s32 cosine_yaw = pal3_sine_degrees_q15(yaw_degrees + 90);
    s32 sine_pitch = pal3_sine_degrees_q15(pitch_degrees);
    s32 cosine_pitch = pal3_sine_degrees_q15(pitch_degrees + 90);
    if (!basis)
        return;
    basis[0] = (s16)cosine_yaw;
    basis[1] = 0;
    basis[2] = (s16)sine_yaw;
    basis[3] = (s16)(
        -sine_yaw * sine_pitch / 32768
    );
    basis[4] = (s16)cosine_pitch;
    basis[5] = (s16)(
        cosine_yaw * sine_pitch / 32768
    );
    basis[6] = (s16)(
        sine_yaw * cosine_pitch / 32768
    );
    basis[7] = (s16)sine_pitch;
    basis[8] = (s16)(
        -cosine_yaw * cosine_pitch / 32768
    );
}

static void pal3_camera_basis_store(
    pal3_game_t *game, const s16 *basis
)
{
    if (!game || !basis)
        return;
    game->camera_right_x_q15 = basis[0];
    game->camera_right_y_q15 = basis[1];
    game->camera_right_z_q15 = basis[2];
    game->camera_up_x_q15 = basis[3];
    game->camera_up_y_q15 = basis[4];
    game->camera_up_z_q15 = basis[5];
    game->camera_forward_x_q15 = basis[6];
    game->camera_forward_y_q15 = basis[7];
    game->camera_forward_z_q15 = basis[8];
}

void pal3_game_camera_set(
    pal3_game_t *game,
    s32 yaw_q16,
    s32 pitch_q16,
    s32 distance_q16,
    s32 position_x_q16,
    s32 position_y_q16,
    s32 position_z_q16
)
{
    s16 basis[9];
    if (!game)
        return;
    game->camera_move_duration_ticks = 0u;
    game->camera_rotate_duration_ticks = 0u;
    game->camera_focus_object_active = 0u;
    pal3_camera_basis_from_angles(yaw_q16, pitch_q16, basis);
    /*
     * CameraSet's final three operands are the authored camera position.
     * Distance locates the look-at point along the camera's forward axis;
     * it must not be added to the position a second time.
     */
    game->camera_eye_x_q16 = position_x_q16;
    game->camera_eye_y_q16 = position_y_q16;
    game->camera_eye_z_q16 = position_z_q16;
    game->camera_distance_q16 = distance_q16;
    pal3_camera_basis_store(game, basis);
    game->camera_mode = PAL3_CAMERA_SCRIPT;
}

static int pal3_game_object_position_q16(
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u16 object_id,
    s32 *position_x_q16,
    s32 *position_y_q16,
    s32 *position_z_q16
)
{
    const pal3_scn_node_disk_t *node;
    const pal3_object_state_t *object;
    if (!game || !assets ||
        object_id >= PAL3_MAX_SCENE_OBJECTS)
        return -1;
    node = pal3_scene_node_by_id(&assets->scene, object_id);
    if (!node)
        return -1;
    object = &game->objects[object_id];
    if (position_x_q16)
        *position_x_q16 =
            node->position_x_q16 + object->offset_x_q16;
    if (position_y_q16)
        *position_y_q16 =
            node->position_y_q16 + object->offset_y_q16;
    if (position_z_q16)
        *position_z_q16 =
            node->position_z_q16 + object->offset_z_q16;
    return 0;
}

static void pal3_game_camera_focus_begin(
    pal3_game_t *game,
    u16 target_id,
    u8 target_kind,
    s32 position_x_q16,
    s32 position_y_q16,
    s32 position_z_q16
)
{
    if (game->camera_mode == PAL3_CAMERA_FOLLOW)
        pal3_game_camera_follow(game, 0);
    game->camera_move_duration_ticks = 0u;
    game->camera_rotate_duration_ticks = 0u;
    game->camera_focus_object_id = target_id;
    game->camera_focus_last_x_q16 = position_x_q16;
    game->camera_focus_last_y_q16 = position_y_q16;
    game->camera_focus_last_z_q16 = position_z_q16;
    game->camera_focus_object_active = target_kind;
    game->camera_mode = PAL3_CAMERA_SCRIPT;
}

int pal3_game_camera_focus_object(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u16 object_id
)
{
    s32 position_x_q16;
    s32 position_y_q16;
    s32 position_z_q16;
    if (pal3_game_object_position_q16(
            game,
            assets,
            object_id,
            &position_x_q16,
            &position_y_q16,
            &position_z_q16
        ) != 0)
        return -1;
    pal3_game_camera_focus_begin(
        game, object_id, 1u,
        position_x_q16, position_y_q16, position_z_q16
    );
    return 0;
}

void pal3_camera_state_save(
    const pal3_game_t *game, pal3_camera_state_t *state
)
{
    if (!game || !state)
        return;
    state->eye_x_q16 = game->camera_eye_x_q16;
    state->eye_y_q16 = game->camera_eye_y_q16;
    state->eye_z_q16 = game->camera_eye_z_q16;
    state->distance_q16 = game->camera_distance_q16;
    state->right_x_q15 = game->camera_right_x_q15;
    state->right_y_q15 = game->camera_right_y_q15;
    state->right_z_q15 = game->camera_right_z_q15;
    state->up_x_q15 = game->camera_up_x_q15;
    state->up_y_q15 = game->camera_up_y_q15;
    state->up_z_q15 = game->camera_up_z_q15;
    state->forward_x_q15 = game->camera_forward_x_q15;
    state->forward_y_q15 = game->camera_forward_y_q15;
    state->forward_z_q15 = game->camera_forward_z_q15;
    state->mode = game->camera_mode;
    state->reserved = game->camera_default_option |
        ((game->camera_focus_object_active>=2u && !game->camera_focus_object_id) ? 0x80u : 0u);
}

void pal3_camera_state_restore(
    pal3_game_t *game, const pal3_camera_state_t *state
)
{
    if (!game || !state)
        return;
    game->camera_eye_x_q16 = state->eye_x_q16;
    game->camera_eye_y_q16 = state->eye_y_q16;
    game->camera_eye_z_q16 = state->eye_z_q16;
    game->camera_distance_q16 = state->distance_q16;
    game->camera_right_x_q15 = state->right_x_q15;
    game->camera_right_y_q15 = state->right_y_q15;
    game->camera_right_z_q15 = state->right_z_q15;
    game->camera_up_x_q15 = state->up_x_q15;
    game->camera_up_y_q15 = state->up_y_q15;
    game->camera_up_z_q15 = state->up_z_q15;
    game->camera_forward_x_q15 = state->forward_x_q15;
    game->camera_forward_y_q15 = state->forward_y_q15;
    game->camera_forward_z_q15 = state->forward_z_q15;
    game->camera_move_duration_ticks = 0u;
    game->camera_rotate_duration_ticks = 0u;
    game->camera_focus_object_active = 0u;
    game->camera_mode = state->mode;
    game->camera_default_option=state->reserved&3u;
    if (state->reserved&0x80u) {
        game->camera_focus_object_id=0u;
        game->camera_focus_last_x_q16=game->player.world_x_q16;
        game->camera_focus_last_y_q16=(s32)game->player.world_y*65536;
        game->camera_focus_last_z_q16=game->player.world_z_q16;
        game->camera_focus_object_active=2u;
    }
}

int pal3_game_camera_push(pal3_game_t *game)
{
    u8 original_mode;
    pal3_camera_state_t *state;
    if (!game ||
        game->camera_stack_depth >= PAL3_CAMERA_STACK_DEPTH)
        return -1;
    original_mode = game->camera_mode;
    if (game->camera_mode == PAL3_CAMERA_FOLLOW)
        pal3_game_camera_follow(game, 0);
    state = &game->camera_stack[game->camera_stack_depth++];
    pal3_camera_state_save(game, state);
    state->mode = original_mode;
    game->camera_mode = original_mode;
    return 0;
}

int pal3_game_camera_pop(pal3_game_t *game)
{
    if (!game || game->camera_stack_depth == 0u)
        return -1;
    --game->camera_stack_depth;
    pal3_camera_state_restore(
        game, &game->camera_stack[game->camera_stack_depth]
    );
    return 0;
}

static s16 pal3_sine_degrees_q15(s32 degrees)
{
    s32 product;
    s32 denominator;
    int negative = 0;
    degrees %= 360;
    if (degrees < 0)
        degrees += 360;
    if (degrees > 180) {
        degrees = 360 - degrees;
        negative = 1;
    }
    product = degrees * (180 - degrees);
    denominator = 40500 - product;
    product = pal3_div_s64_s32(
        (long long)4 * product * 32767, denominator
    );
    return (s16)(negative ? -product : product);
}

static u32 pal3_sine_ratio_q16(u32 elapsed, u32 duration)
{
    u32 degrees = elapsed * 90u / duration;
    u32 product = degrees * (180u - degrees);
    return (u32)pal3_div_s64_s32(
        (long long)4 * product * 65536,
        (s32)(40500u - product)
    );
}

static void pal3_game_world_rotation_reset(pal3_game_t *game)
{
    u32 index;
    if (!game)
        return;
    for (index = 0u; index < 9u; ++index)
        game->world_rotation_q15[index] = 0;
    game->world_rotation_q15[0] = 32767;
    game->world_rotation_q15[4] = 32767;
    game->world_rotation_q15[8] = 32767;
    game->world_rotation_active = 0u;
}

static void pal3_world_rotation_multiply(
    const s16 left[9],
    const s16 right[9],
    s16 result[9]
)
{
    u32 row;
    u32 column;
    for (row = 0u; row < 3u; ++row) {
        for (column = 0u; column < 3u; ++column) {
            long long value = 0;
            u32 item;
            for (item = 0u; item < 3u; ++item) {
                value +=
                    (long long)left[row * 3u + item] *
                    right[item * 3u + column];
            }
            result[row * 3u + column] = (s16)
                pal3_div_s64_s32(value, 32767);
        }
    }
}

static void pal3_game_world_rotate_axis(
    pal3_game_t *game, u32 axis, s32 degrees
)
{
    s16 step[9] = {
        32767, 0, 0,
        0, 32767, 0,
        0, 0, 32767
    };
    s16 result[9];
    s16 sine = pal3_sine_degrees_q15(degrees);
    s16 cosine = pal3_sine_degrees_q15(degrees + 90);
    if (degrees == 0)
        return;
    if (axis == 0u) {
        step[4] = cosine;
        step[5] = (s16)-sine;
        step[7] = sine;
        step[8] = cosine;
    } else if (axis == 1u) {
        step[0] = cosine;
        step[2] = sine;
        step[6] = (s16)-sine;
        step[8] = cosine;
    } else {
        step[0] = cosine;
        step[1] = (s16)-sine;
        step[3] = sine;
        step[4] = cosine;
    }
    pal3_world_rotation_multiply(
        step, game->world_rotation_q15, result
    );
    bda_memcpy(
        game->world_rotation_q15, result, sizeof(result)
    );
}

int pal3_game_world_rotate(
    pal3_game_t *game,
    s32 x_degrees,
    s32 y_degrees,
    s32 z_degrees,
    int inverse
)
{
    if (!game ||
        x_degrees < -360 || x_degrees > 360 ||
        y_degrees < -360 || y_degrees > 360 ||
        z_degrees < -360 || z_degrees > 360)
        return -1;
    if (inverse) {
        pal3_game_world_rotate_axis(game, 2u, -z_degrees);
        pal3_game_world_rotate_axis(game, 1u, -y_degrees);
        pal3_game_world_rotate_axis(game, 0u, -x_degrees);
    } else {
        pal3_game_world_rotate_axis(game, 0u, x_degrees);
        pal3_game_world_rotate_axis(game, 1u, y_degrees);
        pal3_game_world_rotate_axis(game, 2u, z_degrees);
    }
    game->world_rotation_active =
        x_degrees != 0 || y_degrees != 0 || z_degrees != 0;
    return 0;
}

void pal3_game_screen_to_world_direction(
    const pal3_game_t *game,
    s32 screen_x,
    s32 screen_y,
    s32 *direction_x,
    s32 *direction_z
)
{
    s32 camera_right_x;
    s32 camera_right_z;
    s32 world_x;
    s32 world_z;
    if (!direction_x || !direction_z)
        return;
    *direction_x = 0;
    *direction_z = 0;
    if (!game)
        return;

    camera_right_x = game->camera_mode == PAL3_CAMERA_SCRIPT
        ? game->camera_right_x_q15 : PAL3_CAMERA_RIGHT_X_Q15;
    camera_right_z = game->camera_mode == PAL3_CAMERA_SCRIPT
        ? game->camera_right_z_q15 : PAL3_CAMERA_RIGHT_Z_Q15;
    /* The horizontal forward vector is the right vector turned 90 degrees.
       It stays unit length when camera pitch changes, so looking steeply up
       or down cannot accidentally slow touch movement. */
    world_x = screen_x * camera_right_x + screen_y * camera_right_z;
    world_z = screen_x * camera_right_z - screen_y * camera_right_x;
    if (game->world_rotation_active) {
        s32 original_maximum =
            pal3_max_abs_s32(world_x, world_z);
        s32 local_x = pal3_div_s64_s32(
                (long long)world_x *
                    game->world_rotation_q15[0] +
                (long long)world_z *
                    game->world_rotation_q15[6],
                32767
        );
        s32 local_z = pal3_div_s64_s32(
                (long long)world_x *
                    game->world_rotation_q15[2] +
                (long long)world_z *
                    game->world_rotation_q15[8],
                32767
        );
        s32 local_maximum =
            pal3_max_abs_s32(local_x, local_z);
        if (local_maximum != 0) {
            world_x = pal3_div_s64_s32(
                (long long)local_x * original_maximum,
                local_maximum
            );
            world_z = pal3_div_s64_s32(
                (long long)local_z * original_maximum,
                local_maximum
            );
        }
    }
    if (screen_x != 0 && screen_y != 0) {
        world_x = pal3_scale_diagonal(world_x);
        world_z = pal3_scale_diagonal(world_z);
    }
    *direction_x = world_x;
    *direction_z = world_z;
}

static void pal3_rotate_q15_yaw(
    s16 x,
    s16 z,
    s16 cosine,
    s16 sine,
    s16 *result_x,
    s16 *result_z
)
{
    s32 rotated_x = (s32)x * cosine + (s32)z * sine;
    s32 rotated_z = -(s32)x * sine + (s32)z * cosine;
    *result_x = (s16)(rotated_x / 32768);
    *result_z = (s16)(rotated_z / 32768);
}

static void __attribute__((noinline, optimize("Oz")))
pal3_game_camera_center_on_player(pal3_game_t *game)
{
    s32 focus_x;
    s32 focus_y;
    s32 focus_z;
    if (game->camera_distance_q16 <= 0)
        game->camera_distance_q16 = PAL3_VIEW_DISTANCE_Q16;
    focus_x = game->player.world_x_q16;
    focus_y = ((s32)game->player.world_y + 25) * 65536;
    focus_z = game->player.world_z_q16;
    game->camera_eye_x_q16 = focus_x - pal3_div_s64_s32(
        (long long)game->camera_forward_x_q15 *
            game->camera_distance_q16, 32768
    );
    game->camera_eye_y_q16 = focus_y - pal3_div_s64_s32(
        (long long)game->camera_forward_y_q15 *
            game->camera_distance_q16, 32768
    );
    game->camera_eye_z_q16 = focus_z - pal3_div_s64_s32(
        (long long)game->camera_forward_z_q15 *
            game->camera_distance_q16, 32768
    );
    game->camera_focus_last_x_q16 = focus_x;
    game->camera_focus_last_y_q16 = focus_y;
    game->camera_focus_last_z_q16 = focus_z;
    game->camera_focus_object_id = 0u;
    game->camera_focus_object_active = 3u;
}

void pal3_game_camera_yaw(
    pal3_game_t *game, s32 yaw_degrees_q16
)
{
    s16 sine;
    s16 cosine;
    s16 basis_x;
    s16 basis_z;
    if (!game)
        return;
    game->camera_rotate_duration_ticks = 0u;
    if (game->camera_mode == PAL3_CAMERA_FOLLOW)
        pal3_game_camera_follow(game, 0);
    sine = pal3_sine_degrees_q15(yaw_degrees_q16 / 65536);
    cosine = pal3_sine_degrees_q15(
        yaw_degrees_q16 / 65536 + 90
    );
    pal3_rotate_q15_yaw(
        game->camera_right_x_q15,
        game->camera_right_z_q15,
        cosine,
        sine,
        &basis_x,
        &basis_z
    );
    game->camera_right_x_q15 = basis_x;
    game->camera_right_z_q15 = basis_z;
    pal3_rotate_q15_yaw(
        game->camera_up_x_q15,
        game->camera_up_z_q15,
        cosine,
        sine,
        &basis_x,
        &basis_z
    );
    game->camera_up_x_q15 = basis_x;
    game->camera_up_z_q15 = basis_z;
    pal3_rotate_q15_yaw(
        game->camera_forward_x_q15,
        game->camera_forward_z_q15,
        cosine,
        sine,
        &basis_x,
        &basis_z
    );
    game->camera_forward_x_q15 = basis_x;
    game->camera_forward_z_q15 = basis_z;
    pal3_game_camera_center_on_player(game);
}

static void pal3_game_camera_pitch(
    pal3_game_t *game, s32 pitch_degrees_q16
)
{
    s16 sine;
    s16 cosine;
    s16 forward[3];
    s16 up[3];
    u32 axis;
    game->camera_rotate_duration_ticks = 0u;
    if (game->camera_mode == PAL3_CAMERA_FOLLOW)
        pal3_game_camera_follow(game, 0);
    sine = pal3_sine_degrees_q15(pitch_degrees_q16 / 65536);
    cosine = pal3_sine_degrees_q15(
        pitch_degrees_q16 / 65536 + 90
    );
    forward[0] = game->camera_forward_x_q15;
    forward[1] = game->camera_forward_y_q15;
    forward[2] = game->camera_forward_z_q15;
    up[0] = game->camera_up_x_q15;
    up[1] = game->camera_up_y_q15;
    up[2] = game->camera_up_z_q15;
    for (axis = 0u; axis < 3u; ++axis) {
        s16 next_forward = (s16)(
            ((s32)forward[axis] * cosine +
             (s32)up[axis] * sine) / 32768
        );
        up[axis] = (s16)(
            ((s32)up[axis] * cosine -
             (s32)forward[axis] * sine) / 32768
        );
        forward[axis] = next_forward;
    }
    if (forward[1] < -28000 || forward[1] > 16384)
        return;
    game->camera_forward_x_q15 = forward[0];
    game->camera_forward_y_q15 = forward[1];
    game->camera_forward_z_q15 = forward[2];
    game->camera_up_x_q15 = up[0];
    game->camera_up_y_q15 = up[1];
    game->camera_up_z_q15 = up[2];
    pal3_game_camera_center_on_player(game);
}

int pal3_game_camera_rotate(
    pal3_game_t *game,
    s32 yaw_q16,
    s32 pitch_q16,
    u32 duration_ticks,
    s32 curve_type
)
{
    s16 current[9];
    u32 index;
    if (!game || duration_ticks > 1800u ||
        (curve_type != 0 && curve_type != 1))
        return -1;
    if (game->camera_mode == PAL3_CAMERA_FOLLOW)
        pal3_game_camera_follow(game, 0);
    current[0] = game->camera_right_x_q15;
    current[1] = game->camera_right_y_q15;
    current[2] = game->camera_right_z_q15;
    current[3] = game->camera_up_x_q15;
    current[4] = game->camera_up_y_q15;
    current[5] = game->camera_up_z_q15;
    current[6] = game->camera_forward_x_q15;
    current[7] = game->camera_forward_y_q15;
    current[8] = game->camera_forward_z_q15;
    for (index = 0u; index < 9u; ++index)
        game->camera_rotate_start_basis_q15[index] =
            current[index];
    pal3_camera_basis_from_angles(
        yaw_q16, pitch_q16,
        game->camera_rotate_target_basis_q15
    );
    game->camera_move_duration_ticks = 0u;
    game->camera_rotate_elapsed_ticks = 0u;
    game->camera_rotate_curve = (u8)curve_type;
    game->camera_mode = PAL3_CAMERA_SCRIPT;
    if (duration_ticks == 0u) {
        pal3_camera_basis_store(
            game, game->camera_rotate_target_basis_q15
        );
        game->camera_rotate_duration_ticks = 0u;
        return 0;
    }
    game->camera_rotate_duration_ticks = (u16)duration_ticks;
    return 0;
}

int pal3_game_camera_orbit(
    pal3_game_t *game,
    s32 yaw_q16,
    s32 pitch_q16,
    u32 duration_ticks,
    s32 curve_type
)
{
    s16 current[9];
    s16 target[9];
    s32 focus_x_q16;
    s32 focus_y_q16;
    s32 focus_z_q16;
    u32 index;
    if (!game || duration_ticks > 1800u ||
        (curve_type != 0 && curve_type != 1))
        return -1;
    if (game->camera_mode == PAL3_CAMERA_FOLLOW)
        pal3_game_camera_follow(game, 0);
    if (game->camera_distance_q16 <= 0)
        return -1;
    current[0] = game->camera_right_x_q15;
    current[1] = game->camera_right_y_q15;
    current[2] = game->camera_right_z_q15;
    current[3] = game->camera_up_x_q15;
    current[4] = game->camera_up_y_q15;
    current[5] = game->camera_up_z_q15;
    current[6] = game->camera_forward_x_q15;
    current[7] = game->camera_forward_y_q15;
    current[8] = game->camera_forward_z_q15;
    pal3_camera_basis_from_angles(yaw_q16, pitch_q16, target);
    focus_x_q16 = game->camera_eye_x_q16 + pal3_div_s64_s32(
        (long long)game->camera_forward_x_q15 *
        game->camera_distance_q16, 32768
    );
    focus_y_q16 = game->camera_eye_y_q16 + pal3_div_s64_s32(
        (long long)game->camera_forward_y_q15 *
        game->camera_distance_q16, 32768
    );
    focus_z_q16 = game->camera_eye_z_q16 + pal3_div_s64_s32(
        (long long)game->camera_forward_z_q15 *
        game->camera_distance_q16, 32768
    );
    game->camera_move_start_x_q16 = game->camera_eye_x_q16;
    game->camera_move_start_y_q16 = game->camera_eye_y_q16;
    game->camera_move_start_z_q16 = game->camera_eye_z_q16;
    game->camera_move_target_x_q16 = focus_x_q16 - pal3_div_s64_s32(
        (long long)target[6] * game->camera_distance_q16, 32768
    );
    game->camera_move_target_y_q16 = focus_y_q16 - pal3_div_s64_s32(
        (long long)target[7] * game->camera_distance_q16, 32768
    );
    game->camera_move_target_z_q16 = focus_z_q16 - pal3_div_s64_s32(
        (long long)target[8] * game->camera_distance_q16, 32768
    );
    for (index = 0u; index < 9u; ++index) {
        game->camera_rotate_start_basis_q15[index] = current[index];
        game->camera_rotate_target_basis_q15[index] = target[index];
    }
    game->camera_move_elapsed_ticks = 0u;
    game->camera_rotate_elapsed_ticks = 0u;
    game->camera_move_curve = (u8)curve_type;
    game->camera_rotate_curve = (u8)curve_type;
    game->camera_focus_object_active = 0u;
    game->camera_mode = PAL3_CAMERA_SCRIPT;
    if (duration_ticks == 0u) {
        game->camera_eye_x_q16 = game->camera_move_target_x_q16;
        game->camera_eye_y_q16 = game->camera_move_target_y_q16;
        game->camera_eye_z_q16 = game->camera_move_target_z_q16;
        pal3_camera_basis_store(game, target);
        game->camera_move_duration_ticks = 0u;
        game->camera_rotate_duration_ticks = 0u;
        return 0;
    }
    game->camera_move_duration_ticks = (u16)duration_ticks;
    game->camera_rotate_duration_ticks = (u16)duration_ticks;
    return 0;
}

int pal3_game_camera_move(
    pal3_game_t *game,
    s32 position_x_q16,
    s32 position_y_q16,
    s32 position_z_q16,
    u32 duration_ticks,
    s32 curve_type
)
{
    if (!game || duration_ticks > 1800u ||
        (curve_type != 0 && curve_type != 1))
        return -1;
    if (game->camera_mode == PAL3_CAMERA_FOLLOW)
        pal3_game_camera_follow(game, 0);
    game->camera_rotate_duration_ticks = 0u;
    game->camera_move_start_x_q16 = game->camera_eye_x_q16;
    game->camera_move_start_y_q16 = game->camera_eye_y_q16;
    game->camera_move_start_z_q16 = game->camera_eye_z_q16;
    game->camera_move_target_x_q16 = position_x_q16;
    game->camera_move_target_y_q16 = position_y_q16;
    game->camera_move_target_z_q16 = position_z_q16;
    game->camera_move_elapsed_ticks = 0u;
    game->camera_move_curve = (u8)curve_type;
    game->camera_mode = PAL3_CAMERA_SCRIPT;
    if (duration_ticks == 0u) {
        game->camera_eye_x_q16 = game->camera_move_target_x_q16;
        game->camera_eye_y_q16 = game->camera_move_target_y_q16;
        game->camera_eye_z_q16 = game->camera_move_target_z_q16;
        game->camera_move_duration_ticks = 0u;
        return 0;
    }
    game->camera_move_duration_ticks = (u16)duration_ticks;
    return 0;
}

int pal3_game_camera_push_to_distance(
    pal3_game_t *game,
    s32 distance_q16,
    u32 duration_ticks,
    s32 curve_type
)
{
    s32 distance_delta_q16;
    s32 target_x_q16;
    s32 target_y_q16;
    s32 target_z_q16;
    int result;
    if (!game ||
        distance_q16 < 0 || duration_ticks > 1800u ||
        game->camera_distance_q16 <= 0)
        return -1;
    distance_delta_q16 =
        game->camera_distance_q16 - distance_q16;
    target_x_q16 = game->camera_eye_x_q16 + pal3_div_s64_s32(
        (long long)game->camera_forward_x_q15 *
        distance_delta_q16, 32768
    );
    target_y_q16 = game->camera_eye_y_q16 + pal3_div_s64_s32(
        (long long)game->camera_forward_y_q15 *
        distance_delta_q16, 32768
    );
    target_z_q16 = game->camera_eye_z_q16 + pal3_div_s64_s32(
        (long long)game->camera_forward_z_q15 *
        distance_delta_q16, 32768
    );
    result = pal3_game_camera_move(
        game,
        target_x_q16,
        target_y_q16,
        target_z_q16,
        duration_ticks,
        curve_type
    );
    if (result == 0)
        game->camera_distance_q16 = distance_q16;
    return result;
}

int pal3_game_camera_shake(
    pal3_game_t *game,
    u32 duration_ticks,
    s32 amplitude_q16
)
{
    if (!game || duration_ticks > 1800u ||
        amplitude_q16 < 0 || amplitude_q16 > 2048 * 65536)
        return -1;
    if (duration_ticks == 0u)
        duration_ticks = 1u;
    game->camera_shake_ticks = (u16)duration_ticks;
    game->camera_shake_amplitude_q16 = amplitude_q16;
    game->camera_shake_x_q16 = 0;
    game->camera_shake_y_q16 = 0;
    game->camera_shake_z_q16 = 0;
    return 0;
}

int pal3_game_camera_animation_active(
    const pal3_game_t *game
)
{
    return game && (
        game->camera_move_duration_ticks != 0u ||
        game->camera_rotate_duration_ticks != 0u ||
        game->camera_shake_ticks != 0u
    );
}

void pal3_game_fade_start(
    pal3_game_t *game, int fade_in, int white
)
{
    if (!game)
        return;
    game->fade_white = white ? 1u : 0u;
    game->fade_start_alpha = game->fade_alpha;
    game->fade_target_alpha = fade_in ? 0u : 255u;
    game->fade_elapsed_ticks = 0u;
    game->fade_duration_ticks = PAL3_FADE_DURATION_TICKS;
}

int pal3_game_fade_active(const pal3_game_t *game)
{
    return game && game->fade_duration_ticks != 0u;
}

void pal3_game_control_role(pal3_game_t *game, s32 role_id)
{
    if (!game)
        return;
    game->controlled_actor_id = (s16)role_id;
}

static s32 pal3_game_resolve_role_id(
    const pal3_game_t *game, s32 role_id
)
{
    if (!game)
        return role_id;
    return role_id == -1
        ? (s32)game->controlled_actor_id : role_id;
}

static int pal3_game_role_is_player(
    const pal3_game_t *game, s32 role_id
)
{
    return pal3_game_resolve_role_id(game, role_id) == 0;
}

static pal3_npc_t *pal3_game_find_npc(
    pal3_game_t *game, s32 role_id
)
{
    u32 index;
    role_id = pal3_game_resolve_role_id(game, role_id);
    if (!game || role_id <= 0 || role_id > 0xffff)
        return 0;
    for (index = 0u; index < game->npc_count; ++index) {
        if (game->npcs[index].source_role_index == (u16)role_id)
            return &game->npcs[index];
    }
    return 0;
}

int pal3_game_camera_focus_role(
    pal3_game_t *game, s32 role_id
)
{
    s32 resolved_role = pal3_game_resolve_role_id(game, role_id);
    if (resolved_role < 0)
        resolved_role = 0;
    if (!game || resolved_role > 0xffff)
        return -1;
    pal3_game_camera_focus_begin(
        game, (u16)resolved_role, 3u, 0, 0, 0
    );
    return 0;
}

static int pal3_game_ensure_main_role(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id
)
{
    u16 model;
    const char *action;
    role_id = pal3_game_resolve_role_id(game, role_id);
    if (!game || !assets || role_id < 1 || role_id > 5)
        return -1;
    if (pal3_game_find_npc(game, role_id))
        return 0;
    model = pal3_party_actor_model(game, (u32)role_id);
    action = pal3_default_action(model);
    if (model == 0u ||
        (!pal3_asset_find_actor_clip(
                assets, model, action
            ) &&
         pal3_asset_bundle_load_actor_clip(
                assets, model, action
            ) != PAL3_ASSET_OK))
        return -2;
    /*
     * Main-role movement is implicit in RolePathTo/RolePathOut.  The SCE
     * does not issue RoleShowAction(C02/C03) around each path, so keep the
     * retail walk/run clips resident as soon as a dynamic party role is
     * created.  Missing optional run data falls back to the walk clip in
     * the renderer; a missing walk clip still leaves the authored idle pose
     * available instead of making RoleActive fail.
     */
    (void)pal3_asset_bundle_load_actor_clip(assets, model, "C02");
    (void)pal3_asset_bundle_load_actor_clip(assets, model, "C03");
    if (pal3_game_team_spawn_member(
            game,
            assets,
            (u32)role_id,
            (u32)(role_id - 1)
        ) != 0)
        return -3;
    return 0;
}

int pal3_game_prepare_main_role(
    pal3_game_t *game, pal3_asset_bundle_t *assets, s32 role_id
)
{
    pal3_npc_t *npc;
    role_id = pal3_game_resolve_role_id(game, role_id);
    if (!game || !assets || role_id < 1 || role_id > 5)
        return -1;
    if (pal3_game_find_npc(game, role_id))
        return 0;
    if (pal3_game_ensure_main_role(game, assets, role_id) != 0)
        return -2;
    npc = pal3_game_find_npc(game, role_id);
    if (!npc)
        return -3;
    npc->visible = 0u;
    return 0;
}

static int pal3_game_action_advance(
    u32 *ticks,
    u32 duration_ticks,
    s32 loop_count,
    u8 *active,
    u8 *hold,
    u8 auto_stand
)
{
    if (!ticks || !active || !hold || !*active)
        return 0;
    if (duration_ticks == 0u) {
        ++*ticks;
        return 0;
    }
    if (*ticks + 1u < duration_ticks) {
        ++*ticks;
        return 0;
    }
    if (loop_count == -2 || !auto_stand) {
        *ticks = duration_ticks - 1u;
        *hold = 1u;
        return 0;
    } else {
        *ticks = 0u;
        *active = 0u;
        *hold = 0u;
        return 1;
    }
}

static void pal3_game_role_fade_advance(
    u8 *opacity,
    u8 start_opacity,
    u8 target_opacity,
    u16 *elapsed_ticks,
    u16 *duration_ticks
)
{
    s32 difference;
    if (!opacity || !elapsed_ticks || !duration_ticks ||
        *duration_ticks == 0u)
        return;
    difference = (s32)target_opacity - (s32)start_opacity;
    ++*elapsed_ticks;
    if (*elapsed_ticks >= *duration_ticks) {
        *opacity = target_opacity;
        *duration_ticks = 0u;
        pal3_log_text(PAL3_LOG_ROLE "FADE=COMPLETE");
        pal3_log_flush();
        return;
    }
    *opacity = (u8)(
        (s32)start_opacity +
        difference * *elapsed_ticks / *duration_ticks
    );
}

static void pal3_game_cold_weapon_contact(
    pal3_game_t *game, pal3_asset_bundle_t *assets
)
{
    const pal3_scene_asset_t *scene;
    u32 animation_index;
    if (!game || !assets || game->hazard_flash_ticks != 0u)
        return;
    scene = &assets->scene;
    for (animation_index = 0u;
         animation_index < scene->object_animation_count;
         ++animation_index) {
        const pal3_scene_object_animation_disk_t *animation =
            &scene->object_animations[animation_index];
        const pal3_scn_node_disk_t *node;
        const pal3_scene_object_animation_vertex_disk_t *contact;
        pal3_object_state_t *object;
        s32 player_x;
        s32 player_z;
        s32 target_x_q16;
        s32 target_z_q16;
        u32 frame_vertex_count;
        u32 frame_index;
        int hit = 0;
        if (animation->reserved == 0u ||
            animation->object_id >= PAL3_MAX_SCENE_OBJECTS)
            continue;
        node = pal3_scene_node_by_id(
            scene, animation->object_id
        );
        object = &game->objects[animation->object_id];
        if (!node || node->node_type != 28u || object->disabled ||
            !object->triggered)
            continue;
        frame_vertex_count = animation->triangle_count * 3u;
        frame_index = (u32)object->animation_elapsed_ticks *
            (animation->frame_count - 1u) /
            animation->duration_ticks;
        if (frame_index >= animation->frame_count)
            frame_index = animation->frame_count - 1u;
        contact = scene->object_animation_vertices +
            animation->first_vertex +
            frame_index * frame_vertex_count +
            animation->reserved - 1u;
        player_x = game->player.world_x_q16 >> 16;
        player_z = game->player.world_z_q16 >> 16;
        target_x_q16 = game->player.world_x_q16;
        target_z_q16 = game->player.world_z_q16;
        if (node->parameters[0] == 0) {
            s32 pivot_x = node->position_x_q16 >> 16;
            s32 pivot_y = node->position_y_q16 >> 16;
            s32 pivot_z = node->position_z_q16 >> 16;
            s32 body_y = (s32)game->player.world_y +
                PAL3_PLAYER_BODY_HEIGHT_UNITS / 2;
            s32 blade_x = contact->x;
            s32 blade_y = contact->y;
            s32 blade_z = contact->z;
            s32 length_y = pivot_y - blade_y;
            if (length_y != 0 &&
                body_y >= (blade_y < pivot_y ? blade_y : pivot_y) &&
                body_y <= (blade_y > pivot_y ? blade_y : pivot_y)) {
                blade_x += (pivot_x - blade_x) *
                    (body_y - blade_y) / length_y;
                blade_z += (pivot_z - blade_z) *
                    (body_y - blade_y) / length_y;
                blade_y = body_y;
            } else if (pal3_abs_s32(body_y - pivot_y) <
                       pal3_abs_s32(body_y - blade_y)) {
                blade_x = pivot_x;
                blade_y = pivot_y;
                blade_z = pivot_z;
            }
            hit =
                pal3_abs_s32(player_x - blade_x) <=
                    PAL3_ROLE_COLLISION_RANGE_UNITS &&
                pal3_abs_s32(player_z - blade_z) <=
                    PAL3_ROLE_COLLISION_RANGE_UNITS &&
                pal3_abs_s32(body_y - blade_y) <=
                    PAL3_PLAYER_BODY_HEIGHT_UNITS / 2;
        } else {
            s32 minimum_x = (
                node->position_x_q16 + node->aabb_min_x_q16
            ) >> 16;
            s32 maximum_x = (
                node->position_x_q16 + node->aabb_max_x_q16
            ) >> 16;
            s32 minimum_z = (
                node->position_z_q16 + node->aabb_min_z_q16
            ) >> 16;
            s32 maximum_z = (
                node->position_z_q16 + node->aabb_max_z_q16
            ) >> 16;
            s32 minimum_y = contact->y;
            s32 maximum_y = minimum_y + (
                (node->aabb_max_y_q16 - node->aabb_min_y_q16) >> 16
            );
            hit =
                player_x >= minimum_x -
                    PAL3_ROLE_COLLISION_RANGE_UNITS &&
                player_x <= maximum_x +
                    PAL3_ROLE_COLLISION_RANGE_UNITS &&
                player_z >= minimum_z -
                    PAL3_ROLE_COLLISION_RANGE_UNITS &&
                player_z <= maximum_z +
                    PAL3_ROLE_COLLISION_RANGE_UNITS &&
                (s32)game->player.world_y <= maximum_y &&
                (s32)game->player.world_y +
                    PAL3_PLAYER_BODY_HEIGHT_UNITS >= minimum_y;
        }
        if (hit) {
            u32 member_index;
            s32 delta_x = player_x -
                (node->position_x_q16 >> 16);
            s32 delta_z = player_z -
                (node->position_z_q16 >> 16);
            for (member_index = 0u;
                 member_index < PAL3_PARTY_MEMBER_CAPACITY;
                 ++member_index) {
                pal3_party_member_state_t *member =
                    &game->party_members[member_index];
                if (member->current_hp <= 1 ||
                    !pal3_game_actor_in_team(game, member->actor_id))
                    continue;
                member->current_hp -=
                    member->current_hp >
                        (s32)PAL3_COLD_WEAPON_DAMAGE
                    ? (s32)PAL3_COLD_WEAPON_DAMAGE
                    : member->current_hp - 1;
            }
            if (pal3_abs_s32(delta_x) >= pal3_abs_s32(delta_z))
                target_x_q16 += (delta_x < 0 ? -1 : 1) *
                    PAL3_ROLE_COLLISION_RANGE_UNITS * 65536;
            else
                target_z_q16 += (delta_z < 0 ? -1 : 1) *
                    PAL3_ROLE_COLLISION_RANGE_UNITS * 65536;
            (void)pal3_try_position(
                &game->player, scene, game->objects,
                target_x_q16, target_z_q16
            );
            game->player.moving = 0u;
            game->hazard_flash_ticks = PAL3_COLD_WEAPON_FLASH_TICKS;
            return;
        }
    }
}

static void __attribute__((optimize("Os", "no-inline-functions")))
pal3_game_advance_script_state(
    pal3_game_t *game, pal3_asset_bundle_t *assets
)
{
    u32 index;
    if (!game)
        return;
    if (game->hazard_flash_ticks != 0u)
        --game->hazard_flash_ticks;
    if (pal3_game_action_advance(
        &game->player.action_ticks,
        game->player.action_duration_ticks,
        game->player.action_loop_count,
        &game->player.action_active,
        &game->player.action_hold,
        game->player.action_auto_stand
    )) {
        pal3_game_release_action_clip(
            game, assets, 101u, game->player.action_name,
            game->player.texture_action, 1, 0
        );
        pal3_copy_action(game->player.action_name, "J01");
    }
    pal3_game_role_fade_advance(
        &game->player.opacity,
        game->player.fade_start_opacity,
        game->player.fade_target_opacity,
        &game->player.fade_elapsed_ticks,
        &game->player.fade_duration_ticks
    );
    if (game->player.emoji_ticks != 0u)
        --game->player.emoji_ticks;
    for (index = 0u; index < game->npc_count; ++index) {
        pal3_npc_t *npc = &game->npcs[index];
        if (pal3_game_action_advance(
            &npc->action_ticks,
            npc->action_duration_ticks,
            npc->action_loop_count,
            &npc->action_active,
            &npc->action_hold,
            npc->action_auto_stand
        )) {
            pal3_game_release_action_clip(
                game, assets, npc->actor_id, npc->action_name,
                npc->texture_action, 0, npc
            );
            pal3_copy_action(
                npc->action_name, pal3_default_action(npc->actor_id)
            );
        }
        pal3_game_role_fade_advance(
            &npc->opacity,
            npc->fade_start_opacity,
            npc->fade_target_opacity,
            &npc->fade_elapsed_ticks,
            &npc->fade_duration_ticks
        );
        if (npc->emoji_ticks != 0u)
            --npc->emoji_ticks;
    }
    if (game->effect_ticks != 0u && game->effect_group_id != 152u) {
        --game->effect_ticks;
        if (game->effect_ticks == 0u) {
            game->effect_active = 0u;
            if (game->effect_group_id == 154u)
                pal3_log_text(PAL3_LOG_SCE "NAV_BEE=COMPLETE");
        }
    }
    if (game->xuejian_picture_ticks != 0u)
        --game->xuejian_picture_ticks;
    if (game->fade_duration_ticks != 0u) {
        s32 difference =
            (s32)game->fade_target_alpha -
            (s32)game->fade_start_alpha;
        ++game->fade_elapsed_ticks;
        if (game->fade_elapsed_ticks >=
            game->fade_duration_ticks) {
            game->fade_alpha = game->fade_target_alpha;
            game->fade_duration_ticks = 0u;
        } else {
            game->fade_alpha = (u8)(
                (s32)game->fade_start_alpha +
                difference * game->fade_elapsed_ticks /
                    game->fade_duration_ticks
            );
        }
    }
    if (game->camera_move_duration_ticks != 0u) {
        u32 ratio_q16;
        s32 ratio;
        ++game->camera_move_elapsed_ticks;
        if (game->camera_move_elapsed_ticks >=
            game->camera_move_duration_ticks) {
            game->camera_eye_x_q16 =
                game->camera_move_target_x_q16;
            game->camera_eye_y_q16 =
                game->camera_move_target_y_q16;
            game->camera_eye_z_q16 =
                game->camera_move_target_z_q16;
            game->camera_move_duration_ticks = 0u;
        } else {
            if (game->camera_move_curve == 1u) {
                ratio_q16 = pal3_sine_ratio_q16(
                    game->camera_move_elapsed_ticks,
                    game->camera_move_duration_ticks
                );
            } else {
                ratio_q16 = (
                    (u32)game->camera_move_elapsed_ticks << 16
                ) / game->camera_move_duration_ticks;
            }
            ratio = ratio_q16;
            game->camera_eye_x_q16 = game->camera_move_start_x_q16 +
                pal3_div_s64_s32(
                    (
                        (long long)game->camera_move_target_x_q16 -
                        game->camera_move_start_x_q16
                    ) * ratio, 65536
                );
            game->camera_eye_y_q16 = game->camera_move_start_y_q16 +
                pal3_div_s64_s32(
                    (
                        (long long)game->camera_move_target_y_q16 -
                        game->camera_move_start_y_q16
                    ) * ratio, 65536
                );
            game->camera_eye_z_q16 = game->camera_move_start_z_q16 +
                pal3_div_s64_s32(
                    (
                        (long long)game->camera_move_target_z_q16 -
                        game->camera_move_start_z_q16
                    ) * ratio, 65536
                );
        }
    }
    if (game->camera_rotate_duration_ticks != 0u) {
        u32 ratio_q16;
        s32 ratio;
        u32 index;
        s16 basis[9];
        ++game->camera_rotate_elapsed_ticks;
        if (game->camera_rotate_elapsed_ticks >=
            game->camera_rotate_duration_ticks) {
            pal3_camera_basis_store(
                game, game->camera_rotate_target_basis_q15
            );
            game->camera_rotate_duration_ticks = 0u;
        } else {
            if (game->camera_rotate_curve == 1u) {
                ratio_q16 = pal3_sine_ratio_q16(
                    game->camera_rotate_elapsed_ticks,
                    game->camera_rotate_duration_ticks
                );
            } else {
                ratio_q16 = (
                    (u32)game->camera_rotate_elapsed_ticks << 16
                ) / game->camera_rotate_duration_ticks;
            }
            ratio = ratio_q16;
            for (index = 0u; index < 9u; ++index) {
                basis[index] = (s16)(
                    game->camera_rotate_start_basis_q15[index] +
                    pal3_div_s64_s32(
                        (
                            (long long)
                            game->camera_rotate_target_basis_q15[index] -
                            game->camera_rotate_start_basis_q15[index]
                        ) * ratio, 65536
                    )
                );
            }
            pal3_camera_basis_store(game, basis);
        }
    }
    if (game->camera_shake_ticks != 0u) {
        static const s32 pattern[8] = {
            -7, 3, -4, 7, -2, 5, -6, 2
        };
        u32 phase = game->camera_shake_ticks & 7u;
        game->camera_shake_x_q16 = pal3_div_s64_s32(
            (long long)game->camera_shake_amplitude_q16 *
            pattern[phase], 80
        );
        game->camera_shake_y_q16 = pal3_div_s64_s32(
            (long long)game->camera_shake_amplitude_q16 *
            pattern[(phase + 3u) & 7u], 16
        );
        game->camera_shake_z_q16 = pal3_div_s64_s32(
            (long long)game->camera_shake_amplitude_q16 *
            pattern[(phase + 5u) & 7u], 80
        );
        --game->camera_shake_ticks;
        if (game->camera_shake_ticks == 0u) {
            game->camera_shake_x_q16 = 0;
            game->camera_shake_y_q16 = 0;
            game->camera_shake_z_q16 = 0;
        }
    }
    if (game->climb_active) {
        s32 difference =
            (s32)game->climb_target_y - game->climb_start_y;
        ++game->climb_elapsed_ticks;
        if (game->climb_elapsed_ticks >=
            game->climb_duration_ticks) {
            game->player.world_y = game->climb_target_y;
            game->climb_active = 0u;
            game->climb_duration_ticks = 0u;
            (void)pal3_game_role_action_stop(
                game, assets, -1, 0
            );
        } else {
            game->player.world_y = (s16)(
                game->climb_start_y +
                difference * game->climb_elapsed_ticks /
                    game->climb_duration_ticks
            );
        }
    }
    for (index = 0u;
         index < PAL3_MAX_SCENE_OBJECTS;
         ++index) {
        pal3_object_state_t *object = &game->objects[index];
        const pal3_scn_node_disk_t *node;
        s32 old_x_q16;
        s32 old_y_q16;
        s32 old_z_q16;
        u32 elapsed;
        u32 duration;
        if (object->animation_active ==
            PAL3_OBJECT_ANIMATION_REVERSE) {
            if (object->animation_elapsed_ticks > 0u)
                --object->animation_elapsed_ticks;
            if (object->animation_elapsed_ticks == 0u)
                object->animation_active = 0u;
        } else if (object->animation_active) {
            ++object->animation_elapsed_ticks;
            if (object->animation_elapsed_ticks >=
                object->animation_duration_ticks) {
                object->animation_active =
                    object->reserved == 0xfeu
                        ? PAL3_OBJECT_ANIMATION_FORWARD : 0u;
                object->animation_elapsed_ticks =
                    object->animation_active
                        ? 0u : object->animation_duration_ticks;
            }
        }
        if (object->move_duration_ticks == 0u)
            continue;
        node = pal3_scene_node_by_id(&assets->scene, (u16)index);
        old_x_q16 = object->offset_x_q16;
        old_y_q16 = object->offset_y_q16;
        old_z_q16 = object->offset_z_q16;
        ++object->move_elapsed_ticks;
        elapsed = object->move_elapsed_ticks;
        duration = object->move_duration_ticks;
        if (elapsed >= duration) {
            object->offset_x_q16 = object->move_target_x_q16;
            object->offset_y_q16 = object->move_target_y_q16;
            object->offset_z_q16 = object->move_target_z_q16;
        } else {
            u32 influence = (u32)elapsed * 65536u / duration;
            if (node && node->node_type == 22u) {
                influence = pal3_sine_ratio_q16(
                    (u32)elapsed, (u32)duration
                );
            }
            object->offset_x_q16 = pal3_lerp_q16(
                object->move_start_x_q16,
                object->move_target_x_q16,
                influence,
                65536u
            );
            object->offset_y_q16 = pal3_lerp_q16(
                object->move_start_y_q16,
                object->move_target_y_q16,
                influence,
                65536u
            );
            object->offset_z_q16 = pal3_lerp_q16(
                object->move_start_z_q16,
                object->move_target_z_q16,
                influence,
                65536u
            );
        }
        if (node && node->node_type == 22u &&
            node->parameters[2] > 0 &&
            (u32)node->parameters[2] < PAL3_MAX_SCENE_OBJECTS) {
            pal3_object_state_t *child = &game->objects[
                node->parameters[2]
            ];
            child->offset_x_q16 += object->offset_x_q16 - old_x_q16;
            child->offset_y_q16 += object->offset_y_q16 - old_y_q16;
            child->offset_z_q16 += object->offset_z_q16 - old_z_q16;
        }
        if (node &&
            ((node->node_type == 5u &&
              (object->reserved & 0xfcu) ==
                  PAL3_CARRIER_STATE_BASE &&
              (object->reserved & PAL3_CARRIER_STATE_CARRY)) ||
             (node->node_type == 22u &&
              object->reserved == PAL3_LIFT_STATE_CARRY))) {
            game->player.world_x_q16 +=
                object->offset_x_q16 - old_x_q16;
            game->player.world_z_q16 +=
                object->offset_z_q16 - old_z_q16;
            game->player.world_y = (s16)(
                (s32)game->player.world_y +
                (object->offset_y_q16 >> 16) -
                (old_y_q16 >> 16)
            );
            game->player.moving = 0u;
        }
        if (elapsed >= duration) {
            object->move_duration_ticks = 0u;
            pal3_log_u32(
                PAL3_LOG_SCE "OBJECT_MOVE_COMPLETE=", index
            );
            pal3_log_u32(
                PAL3_LOG_SCE "OBJECT_MOVE_TRIGGERED=",
                object->triggered
            );
            pal3_log_u32(
                PAL3_LOG_SCE "OBJECT_MOVE_OFFSET_Y_Q16=",
                (u32)object->offset_y_q16
            );
            pal3_log_flush();
            if (node && node->node_type == 5u &&
                (object->reserved & 0xfcu) ==
                    PAL3_CARRIER_STATE_BASE) {
                pal3_game_carrier_advance(
                    game, assets, node, object
                );
            } else if (node && node->node_type == 22u) {
                if (object->reserved == PAL3_LIFT_STATE_CARRY) {
                    game->player.nav_layer = object->triggered
                        ? (u8)node->parameters[1] : node->nav_layer;
                    (void)pal3_game_snap_player_to_nav(
                        &game->player,
                        &assets->scene,
                        game->objects
                    );
                }
                object->reserved = node->times;
            }
        }
    }
    pal3_game_cold_weapon_contact(game, assets);
    if (game->camera_focus_object_active) {
        s32 position_x_q16;
        s32 position_y_q16;
        s32 position_z_q16;
        int focus_result;
        if (game->camera_focus_object_active == 1u) {
            focus_result = pal3_game_object_position_q16(
                game, assets, game->camera_focus_object_id,
                &position_x_q16, &position_y_q16, &position_z_q16
            );
        } else if (game->camera_focus_object_id == 0u) {
            position_x_q16 = game->player.world_x_q16;
            position_y_q16 = (s32)game->player.world_y * 65536;
            position_z_q16 = game->player.world_z_q16;
            focus_result = 0;
        } else {
            pal3_npc_t *npc = pal3_game_find_npc(
                game, (s32)game->camera_focus_object_id
            );
            focus_result = npc ? 0 : -1;
            if (npc) {
                position_x_q16 = npc->world_x_q16;
                position_y_q16 = (s32)npc->world_y * 65536;
                position_z_q16 = npc->world_z_q16;
            }
        }
        if (focus_result != 0) {
            game->camera_focus_object_active = 0u;
        } else {
            if (game->camera_focus_object_active == 3u) {
                game->camera_focus_object_active = 2u;
            } else {
                game->camera_eye_x_q16 += position_x_q16 -
                    game->camera_focus_last_x_q16;
                game->camera_eye_y_q16 += position_y_q16 -
                    game->camera_focus_last_y_q16;
                game->camera_eye_z_q16 += position_z_q16 -
                    game->camera_focus_last_z_q16;
            }
            game->camera_focus_last_x_q16 = position_x_q16;
            game->camera_focus_last_y_q16 = position_y_q16;
            game->camera_focus_last_z_q16 = position_z_q16;
        }
    }
}

static int pal3_game_role_position(
    pal3_game_t *game,
    s32 role_id,
    s32 **world_x_q16,
    s32 **world_z_q16,
    s16 **world_y,
    s16 **facing_x_q15,
    s16 **facing_z_q15,
    u16 **nav_distance,
    u16 *nav_layer
)
{
    pal3_npc_t *npc;
    if (!game)
        return -1;
    if (pal3_game_role_is_player(game, role_id)) {
        *world_x_q16 = &game->player.world_x_q16;
        *world_z_q16 = &game->player.world_z_q16;
        *world_y = &game->player.world_y;
        *facing_x_q15 = &game->player.facing_x_q15;
        *facing_z_q15 = &game->player.facing_z_q15;
        *nav_distance = &game->player.nav_distance;
        *nav_layer = game->player.nav_layer;
        return 0;
    }
    npc = pal3_game_find_npc(game, role_id);
    if (!npc)
        return -2;
    *world_x_q16 = &npc->world_x_q16;
    *world_z_q16 = &npc->world_z_q16;
    *world_y = &npc->world_y;
    *facing_x_q15 = &npc->facing_x_q15;
    *facing_z_q15 = &npc->facing_z_q15;
    *nav_distance = &npc->nav_distance;
    *nav_layer = npc->nav_layer;
    return 0;
}

int pal3_game_role_set_nav_layer(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 nav_layer
)
{
    s32 resolved_role;
    pal3_npc_t *npc;
    pal3_npc_t *created_npc = 0;
    if (!game || !assets || nav_layer < 0 ||
        (u32)nav_layer >= assets->scene.nav_layer_count)
        return -1;
    resolved_role = pal3_game_resolve_role_id(game, role_id);
    if (resolved_role == 0) {
        game->player.nav_layer = (u8)nav_layer;
        return 0;
    }
    npc = pal3_game_find_npc(game, resolved_role);
    if (!npc && resolved_role >= 1 && resolved_role <= 5) {
        if (pal3_game_ensure_main_role(
                game, assets, resolved_role
            ) != 0)
            return -2;
        created_npc = pal3_game_find_npc(game, resolved_role);
        npc = created_npc;
    }
    if (!npc)
        return 0;
    npc->nav_layer = (u8)nav_layer;
    if (created_npc)
        created_npc->visible = 0u;
    return 0;
}

int pal3_game_role_set_nav_position(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 nav_x,
    s32 nav_z
)
{
    const pal3_nav_layer_disk_t *layer;
    s32 *world_x_q16;
    s32 *world_z_q16;
    s16 *world_y;
    s16 *facing_x_q15;
    s16 *facing_z_q15;
    u16 *nav_distance;
    u16 nav_layer;
    s32 target_x;
    s32 target_z;
    s16 height;
    u16 distance;
    pal3_nav_result_t result;
    s32 resolved_role = pal3_game_resolve_role_id(game, role_id);
    pal3_npc_t *created_npc = 0;
    if (resolved_role >= 1 && resolved_role <= 5 &&
        !pal3_game_find_npc(game, resolved_role)) {
        if (pal3_game_ensure_main_role(
                game, assets, resolved_role
            ) != 0)
            return -1;
        created_npc = pal3_game_find_npc(game, resolved_role);
        if (created_npc)
            created_npc->visible = 0u;
    }
    if (!game || !assets ||
        pal3_game_role_position(
            game, role_id,
            &world_x_q16, &world_z_q16, &world_y,
            &facing_x_q15, &facing_z_q15,
            &nav_distance, &nav_layer
        ) != 0 ||
        nav_layer >= assets->scene.nav_layer_count)
        return -1;
    layer = &assets->scene.nav_layers[nav_layer];
    if (nav_x < 0 || nav_z < 0 ||
        (u32)nav_x >= layer->width ||
        (u32)nav_z >= layer->height)
        return -2;
    target_x = layer->origin_x_q16 +
        nav_x * layer->step_x_q16;
    target_z = layer->origin_z_q16 +
        nav_z * layer->step_z_q16;
    height = *world_y;
    distance = *nav_distance;
    result = pal3_nav_sample(
        &assets->scene,
        nav_layer,
        target_x,
        target_z,
        &height,
        &distance
    );
    if (result == PAL3_NAV_OUTSIDE ||
        result == PAL3_NAV_BAD_LAYER)
        return -3;
    *world_x_q16 = target_x;
    *world_z_q16 = target_z;
    *world_y = height;
    *nav_distance = distance;
    return 0;
}

int pal3_game_role_set_face_direction(
    pal3_game_t *game, s32 role_id, s32 direction
)
{
    s32 *world_x_q16;
    s32 *world_z_q16;
    s16 *world_y;
    s16 *facing_x_q15;
    s16 *facing_z_q15;
    u16 *nav_distance;
    u16 nav_layer;
    u32 index;
    if (!game ||
        pal3_game_role_position(
            game, role_id,
            &world_x_q16, &world_z_q16, &world_y,
            &facing_x_q15, &facing_z_q15,
            &nav_distance, &nav_layer
        ) != 0)
        return -1;
    index = ((u32)direction & 7u) * 2u;
    *facing_x_q15 = g_pal3_sine_q15[index];
    *facing_z_q15 = g_pal3_cosine_q15[index];
    return 0;
}

int pal3_game_role_fly_step(
    pal3_game_t *game,
    s32 role_id,
    s32 position_x_q16,
    s32 position_y_q16,
    s32 position_z_q16
)
{
    s32 *world_x_q16;
    s32 *world_z_q16;
    s16 *world_y;
    s16 *facing_x_q15;
    s16 *facing_z_q15;
    u16 *nav_distance;
    u16 nav_layer;
    pal3_npc_t *npc;
    s32 target_x_q16;
    s32 target_z_q16;
    s32 target_y;
    s32 delta_x;
    s32 delta_y;
    s32 delta_z;
    s32 maximum;
    const s32 step = 25;
    if (pal3_game_role_position(
            game, role_id,
            &world_x_q16, &world_z_q16, &world_y,
            &facing_x_q15, &facing_z_q15,
            &nav_distance, &nav_layer
        ) != 0)
        return -1;
    target_x_q16 = position_x_q16;
    target_y = position_y_q16 / 65536;
    target_z_q16 = position_z_q16;
    delta_x = (target_x_q16 - *world_x_q16) / 65536;
    delta_y = target_y - *world_y;
    delta_z = (target_z_q16 - *world_z_q16) / 65536;
    maximum = pal3_max_abs_s32(delta_x, delta_z);
    if (pal3_abs_s32(delta_y) > maximum)
        maximum = pal3_abs_s32(delta_y);
    npc = pal3_game_find_npc(game, role_id);
    if (maximum <= step) {
        *world_x_q16 = target_x_q16;
        *world_y = (s16)target_y;
        *world_z_q16 = target_z_q16;
        if (npc) {
            npc->moving = 0u;
            npc->script_moving = 0u;
        } else {
            game->player.moving = 0u;
        }
        return 1;
    }
    *world_x_q16 += pal3_div_s64_s32(
        (long long)delta_x * step * 65536, maximum
    );
    *world_y = (s16)(
        *world_y + delta_y * step / maximum
    );
    *world_z_q16 += pal3_div_s64_s32(
        (long long)delta_z * step * 65536, maximum
    );
    if (delta_x != 0 || delta_z != 0) {
        s32 horizontal =
            pal3_max_abs_s32(delta_x, delta_z);
        *facing_x_q15 = (s16)pal3_div_s64_s32(
            (long long)delta_x * 32767, horizontal
        );
        *facing_z_q15 = (s16)pal3_div_s64_s32(
            (long long)delta_z * 32767, horizontal
        );
    }
    if (npc) {
        if (!npc->moving)
            npc->movement_ticks = 0u;
        npc->movement_mode = 0u;
        npc->moving = 1u;
        npc->script_moving = 1u;
        ++npc->movement_ticks;
    } else {
        if (!game->player.moving)
            game->player.movement_ticks = 0u;
        game->player.movement_mode = 0u;
        game->player.moving = 1u;
        ++game->player.movement_ticks;
    }
    return 0;
}

static void pal3_game_script_path_clear(pal3_game_t *game)
{
    if (!game)
        return;
    game->touch_destination_active = 0u;
    game->script_path_active = 0u;
    game->script_path_async_active = 0u;
    game->script_path_count = 0u;
    game->script_path_index = 0u;
}

void pal3_game_role_path_cancel(pal3_game_t *game)
{
    pal3_npc_t *npc;
    if (!game)
        return;
    npc = pal3_game_find_npc(
        game, game->script_path_role_id
    );
    if (npc) {
        npc->moving = 0u;
        npc->script_moving = 0u;
    } else if (pal3_game_role_is_player(
                   game, game->script_path_role_id
               )) {
        game->player.moving = 0u;
    }
    pal3_game_script_path_clear(game);
}

static int pal3_game_script_path_build(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 nav_x,
    s32 nav_z,
    s32 mode
)
{
    static const s32 direction_x[4] = {1, -1, 0, 0};
    static const s32 direction_z[4] = {0, 0, 1, -1};
    const pal3_nav_layer_disk_t *layer;
    s32 *world_x_q16;
    s32 *world_z_q16;
    s16 *world_y;
    s16 *facing_x_q15;
    s16 *facing_z_q15;
    u16 *nav_distance;
    u16 nav_layer;
    u32 start_x;
    u32 start_z;
    u32 start_index;
    u32 target_index;
    u32 cell_count;
    u32 region_min_x;
    u32 region_min_z;
    u32 region_max_x;
    u32 region_max_z;
    u32 region_width;
    u32 region_height;
    u32 region_cell_count;
    u8 *parents = 0;
    u16 *queue = 0;
    u32 queue_read = 0u;
    u32 queue_write = 0u;
    u32 current;
    u32 path_count = 0u;
    u32 index;
    u32 x;
    u32 z;
    int result = -1;
    if (!game || !assets ||
        pal3_game_role_position(
            game,
            role_id,
            &world_x_q16,
            &world_z_q16,
            &world_y,
            &facing_x_q15,
            &facing_z_q15,
            &nav_distance,
            &nav_layer
        ) != 0 ||
        nav_layer >= assets->scene.nav_layer_count)
        return -1;
    layer = &assets->scene.nav_layers[nav_layer];
    if (nav_x < 0 || nav_z < 0 ||
        (u32)nav_x >= layer->width ||
        (u32)nav_z >= layer->height ||
        layer->width == 0u ||
        layer->height == 0u ||
        layer->height > 0xffffffffu / layer->width)
        return -2;
    cell_count = layer->width * layer->height;
    if (layer->first_cell > assets->scene.nav_cell_count ||
        cell_count >
            assets->scene.nav_cell_count - layer->first_cell ||
        pal3_nav_world_to_cell(
            &assets->scene,
            nav_layer,
            *world_x_q16,
            *world_z_q16,
            &start_x,
            &start_z
        ) != PAL3_NAV_OK)
        return -3;
    if (assets->scene.nav_cells[
            layer->first_cell +
            (u32)nav_z * layer->width + (u32)nav_x
        ].distance_to_border == 0u)
        return -4;
    /*
     * Retail cutscenes use many short unobstructed row/column moves.  Build
     * those directly in the persistent path buffer instead of allocating a
     * BFS workspace.  Q01/yn09a/1001 first reveals Xue Jian at (16,12) and
     * immediately sends her to (14,12); failure to allocate the generic
     * workspace must never stop that two-cell story move.
     */
    if (start_x == (u32)nav_x || start_z == (u32)nav_z) {
        x = start_x;
        z = start_z;
        while (x != (u32)nav_x || z != (u32)nav_z) {
            if (x < (u32)nav_x)
                ++x;
            else if (x > (u32)nav_x)
                --x;
            else if (z < (u32)nav_z)
                ++z;
            else
                --z;
            if (assets->scene.nav_cells[
                    layer->first_cell + z * layer->width + x
                ].distance_to_border == 0u) {
                path_count = 0u;
                break;
            }
            if (path_count >= PAL3_SCRIPT_PATH_CAPACITY)
                return -7;
            game->script_path_x[path_count] = (u16)x;
            game->script_path_z[path_count] = (u16)z;
            ++path_count;
        }
        if (x == (u32)nav_x && z == (u32)nav_z)
            goto path_ready;
    }
    region_min_x = start_x < (u32)nav_x
        ? start_x : (u32)nav_x;
    region_max_x = start_x > (u32)nav_x
        ? start_x : (u32)nav_x;
    region_min_z = start_z < (u32)nav_z
        ? start_z : (u32)nav_z;
    region_max_z = start_z > (u32)nav_z
        ? start_z : (u32)nav_z;
    region_min_x = region_min_x > 32u
        ? region_min_x - 32u : 0u;
    region_min_z = region_min_z > 32u
        ? region_min_z - 32u : 0u;
    region_max_x = region_max_x + 32u < layer->width
        ? region_max_x + 32u : layer->width - 1u;
    region_max_z = region_max_z + 32u < layer->height
        ? region_max_z + 32u : layer->height - 1u;
    region_width = region_max_x - region_min_x + 1u;
    region_height = region_max_z - region_min_z + 1u;
    if (region_width == 0u ||
        region_height > 0xffffu / region_width) {
        region_min_x = start_x < (u32)nav_x
            ? start_x : (u32)nav_x;
        region_max_x = start_x > (u32)nav_x
            ? start_x : (u32)nav_x;
        region_min_z = start_z < (u32)nav_z
            ? start_z : (u32)nav_z;
        region_max_z = start_z > (u32)nav_z
            ? start_z : (u32)nav_z;
        region_width = region_max_x - region_min_x + 1u;
        region_height = region_max_z - region_min_z + 1u;
    }
    if (region_width == 0u ||
        region_height > 0xffffu / region_width)
        return -5;
    region_cell_count = region_width * region_height;
    start_index =
        (start_z - region_min_z) * region_width +
        start_x - region_min_x;
    target_index =
        ((u32)nav_z - region_min_z) * region_width +
        (u32)nav_x - region_min_x;
    parents = (u8 *)pal3_memory_alloc(region_cell_count);
    queue = (u16 *)pal3_memory_alloc(
        region_cell_count * (u32)sizeof(*queue)
    );
    if (!parents || !queue) {
        result = -5;
        goto cleanup;
    }
    bda_memset(parents, 0, region_cell_count);
    parents[start_index] = 0xffu;
    queue[queue_write++] = (u16)start_index;
    while (queue_read < queue_write &&
           parents[target_index] == 0u) {
        u32 current_x;
        u32 current_z;
        u32 direction;
        current = queue[queue_read++];
        current_x = current % region_width;
        current_z = current / region_width;
        for (direction = 0u; direction < 4u; ++direction) {
            s32 next_x = (s32)current_x +
                direction_x[direction];
            s32 next_z = (s32)current_z +
                direction_z[direction];
            u32 next;
            if (next_x < 0 || next_z < 0 ||
                (u32)next_x >= region_width ||
                (u32)next_z >= region_height)
                continue;
            next = (u32)next_z * region_width +
                (u32)next_x;
            if (parents[next] != 0u ||
                assets->scene.nav_cells[
                    layer->first_cell +
                    (region_min_z + (u32)next_z) *
                        layer->width +
                    region_min_x + (u32)next_x
                ].distance_to_border == 0u)
                continue;
            parents[next] = (u8)(direction + 1u);
            queue[queue_write++] = (u16)next;
        }
    }
    if (start_index != target_index &&
        parents[target_index] == 0u) {
        result = -6;
        goto cleanup;
    }
    current = target_index;
    while (current != start_index) {
        u32 direction;
        u32 current_x;
        u32 current_z;
        if (path_count >= PAL3_SCRIPT_PATH_CAPACITY) {
            result = -7;
            goto cleanup;
        }
        queue[path_count++] = current;
        direction = (u32)parents[current] - 1u;
        if (direction >= 4u) {
            result = -8;
            goto cleanup;
        }
        current_x = current % region_width;
        current_z = current / region_width;
        current_x = (u32)(
            (s32)current_x - direction_x[direction]
        );
        current_z = (u32)(
            (s32)current_z - direction_z[direction]
        );
        current = current_z * region_width + current_x;
    }
    for (index = 0u; index < path_count; ++index) {
        u32 cell = queue[path_count - index - 1u];
        game->script_path_x[index] =
            (u16)(region_min_x + cell % region_width);
        game->script_path_z[index] =
            (u16)(region_min_z + cell / region_width);
    }
path_ready:
    game->script_path_role_id = role_id;
    game->script_path_target_x = nav_x;
    game->script_path_target_z = nav_z;
    game->script_path_mode = mode;
    game->script_path_count = (u16)path_count;
    game->script_path_index = 0u;
    game->script_path_active = path_count != 0u ? 1u : 0u;
    result = path_count == 0u ? 1 : 0;

cleanup:
    if (queue)
        pal3_memory_free(queue);
    if (parents)
        pal3_memory_free(parents);
    return result;
}

int pal3_game_role_path_step(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 nav_x,
    s32 nav_z,
    s32 mode
)
{
    const pal3_nav_layer_disk_t *layer;
    s32 *world_x_q16;
    s32 *world_z_q16;
    s16 *world_y;
    s16 *facing_x_q15;
    s16 *facing_z_q15;
    u16 *nav_distance;
    u16 nav_layer;
    s32 target_x;
    s32 target_z;
    s32 delta_x;
    s32 delta_z;
    s32 maximum;
    s32 step;
    s32 step_x;
    s32 step_z;
    s32 candidate_x;
    s32 candidate_z;
    s16 height;
    u16 distance;
    pal3_nav_result_t result;
    pal3_npc_t *npc = 0;
    int path_result;
    if (!assets || pal3_game_role_position(
            game,
            role_id,
            &world_x_q16,
            &world_z_q16,
            &world_y,
            &facing_x_q15,
            &facing_z_q15,
            &nav_distance,
            &nav_layer
        ) != 0 ||
        nav_layer >= assets->scene.nav_layer_count)
        return -1;
    layer = &assets->scene.nav_layers[nav_layer];
    if (!game->script_path_active ||
        game->script_path_role_id != role_id ||
        game->script_path_target_x != nav_x ||
        game->script_path_target_z != nav_z ||
        game->script_path_mode != mode) {
        pal3_game_script_path_clear(game);
        path_result = pal3_game_script_path_build(
            game, assets, role_id, nav_x, nav_z, mode
        );
        if (path_result != 0)
            return path_result;
    }
    if (game->script_path_index >= game->script_path_count) {
        pal3_game_script_path_clear(game);
        return 1;
    }
    target_x = layer->origin_x_q16 +
        (s32)game->script_path_x[
            game->script_path_index
        ] * layer->step_x_q16;
    target_z = layer->origin_z_q16 +
        (s32)game->script_path_z[
            game->script_path_index
        ] * layer->step_z_q16;
    delta_x = target_x - *world_x_q16;
    delta_z = target_z - *world_z_q16;
    maximum = pal3_max_abs_s32(delta_x, delta_z);
    step = mode == 1
        ? PAL3_SCRIPT_RUN_Q16_PER_TICK
        : PAL3_SCRIPT_WALK_Q16_PER_TICK;
    npc = pal3_game_find_npc(game, role_id);
    if (npc)
        npc->script_moving = 1u;
    if (maximum <= step) {
        candidate_x = target_x;
        candidate_z = target_z;
    } else {
        step_x = pal3_div_s64_s32(
            (long long)delta_x * step, maximum
        );
        step_z = pal3_div_s64_s32(
            (long long)delta_z * step, maximum
        );
        candidate_x = *world_x_q16 + step_x;
        candidate_z = *world_z_q16 + step_z;
    }
    height = *world_y;
    distance = *nav_distance;
    result = pal3_nav_sample(
        &assets->scene,
        nav_layer,
        candidate_x,
        candidate_z,
        &height,
        &distance
    );
    if (result != PAL3_NAV_OK && candidate_x != *world_x_q16) {
        candidate_z = *world_z_q16;
        result = pal3_nav_sample(
            &assets->scene,
            nav_layer,
            candidate_x,
            candidate_z,
            &height,
            &distance
        );
    }
    if (result != PAL3_NAV_OK && candidate_z != target_z) {
        candidate_x = *world_x_q16;
        candidate_z = *world_z_q16 + (
            maximum <= step
                ? delta_z
                : pal3_div_s64_s32(
                    (long long)delta_z * step, maximum
                )
        );
        result = pal3_nav_sample(
            &assets->scene,
            nav_layer,
            candidate_x,
            candidate_z,
            &height,
            &distance
        );
    }
    if (result != PAL3_NAV_OK) {
        if (npc)
            npc->script_moving = 0u;
        pal3_game_script_path_clear(game);
        return -3;
    }
    *world_x_q16 = candidate_x;
    *world_z_q16 = candidate_z;
    *world_y = height;
    *nav_distance = distance;
    maximum = pal3_max_abs_s32(delta_x, delta_z);
    if (maximum != 0) {
        s32 facing_sign = mode == 2 ? -1 : 1;
        *facing_x_q15 = (s16)(pal3_div_s64_s32(
            (long long)delta_x * 32767, maximum
        ) * facing_sign);
        *facing_z_q15 = (s16)(pal3_div_s64_s32(
            (long long)delta_z * 32767, maximum
        ) * facing_sign);
    }
    if (candidate_x == target_x && candidate_z == target_z) {
        ++game->script_path_index;
        if (game->script_path_index >=
            game->script_path_count) {
            if (npc) {
                npc->moving = 0u;
                npc->script_moving = 0u;
            } else {
                game->player.moving = 0u;
            }
            pal3_game_script_path_clear(game);
            return 1;
        }
    }
    if (pal3_game_role_is_player(game, role_id)) {
        if (!game->player.moving)
            game->player.movement_ticks = 0u;
        game->player.movement_mode = (u8)mode;
        game->player.moving = 1u;
        ++game->player.movement_ticks;
    } else if (npc) {
        if (!npc->moving)
            npc->movement_ticks = 0u;
        npc->movement_mode = (u8)mode;
        npc->moving = 1u;
        ++npc->movement_ticks;
    }
    return 0;
}

int pal3_game_role_move_to_start(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 nav_x,
    s32 nav_z,
    s32 mode
)
{
    int result;
    if (!game || !assets)
        return -1;
    pal3_game_role_path_cancel(game);
    if (pal3_game_role_movement_begin(
            game, assets, role_id, mode
        ) != 0)
        return -2;
    result = pal3_game_role_path_step(
        game, assets, role_id, nav_x, nav_z, mode
    );
    if (result == 0)
        game->script_path_async_active = 1u;
    return result;
}

int pal3_game_role_move_back_target(
    pal3_game_t *game,
    s32 role_id,
    s32 distance_q16,
    s32 *target_x_q16,
    s32 *target_z_q16
)
{
    s32 *world_x_q16;
    s32 *world_z_q16;
    s16 *world_y;
    s16 *facing_x_q15;
    s16 *facing_z_q15;
    u16 *nav_distance;
    u16 nav_layer;
    long long target_x;
    long long target_z;
    if (!game || !target_x_q16 || !target_z_q16 ||
        distance_q16 < 0 ||
        pal3_game_role_position(
            game,
            role_id,
            &world_x_q16,
            &world_z_q16,
            &world_y,
            &facing_x_q15,
            &facing_z_q15,
            &nav_distance,
            &nav_layer
        ) != 0)
        return -1;
    target_x = (long long)*world_x_q16 - pal3_div_s64_s32(
        (long long)*facing_x_q15 * distance_q16, 32767
    );
    target_z = (long long)*world_z_q16 - pal3_div_s64_s32(
        (long long)*facing_z_q15 * distance_q16, 32767
    );
    if (target_x < -2147483647LL - 1LL ||
        target_x > 2147483647LL ||
        target_z < -2147483647LL - 1LL ||
        target_z > 2147483647LL)
        return -2;
    *target_x_q16 = (s32)target_x;
    *target_z_q16 = (s32)target_z;
    pal3_game_script_path_clear(game);
    return 0;
}

int pal3_game_role_move_back_step(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 target_x_q16,
    s32 target_z_q16
)
{
    s32 *world_x_q16;
    s32 *world_z_q16;
    s16 *world_y;
    s16 *facing_x_q15;
    s16 *facing_z_q15;
    u16 *nav_distance;
    u16 nav_layer;
    s32 delta_x;
    s32 delta_z;
    s32 maximum;
    s32 candidate_x;
    s32 candidate_z;
    s16 height;
    u16 distance;
    pal3_nav_result_t result;
    pal3_npc_t *npc;
    if (!game || !assets ||
        pal3_game_role_position(
            game,
            role_id,
            &world_x_q16,
            &world_z_q16,
            &world_y,
            &facing_x_q15,
            &facing_z_q15,
            &nav_distance,
            &nav_layer
        ) != 0 ||
        nav_layer >= assets->scene.nav_layer_count)
        return -1;
    delta_x = target_x_q16 - *world_x_q16;
    delta_z = target_z_q16 - *world_z_q16;
    maximum = pal3_max_abs_s32(delta_x, delta_z);
    npc = pal3_game_find_npc(game, role_id);
    if (maximum <= PAL3_SCRIPT_WALK_Q16_PER_TICK) {
        candidate_x = target_x_q16;
        candidate_z = target_z_q16;
    } else {
        candidate_x = *world_x_q16 + pal3_div_s64_s32(
            (long long)delta_x * PAL3_SCRIPT_WALK_Q16_PER_TICK,
            maximum
        );
        candidate_z = *world_z_q16 + pal3_div_s64_s32(
            (long long)delta_z * PAL3_SCRIPT_WALK_Q16_PER_TICK,
            maximum
        );
    }
    height = *world_y;
    distance = *nav_distance;
    result = pal3_nav_sample(
        &assets->scene,
        nav_layer,
        candidate_x,
        candidate_z,
        &height,
        &distance
    );
    if (result != PAL3_NAV_OK) {
        if (npc) {
            npc->moving = 0u;
            npc->script_moving = 0u;
        } else {
            game->player.moving = 0u;
        }
        return -2;
    }
    *world_x_q16 = candidate_x;
    *world_z_q16 = candidate_z;
    *world_y = height;
    *nav_distance = distance;
    if (candidate_x == target_x_q16 &&
        candidate_z == target_z_q16) {
        if (npc) {
            npc->moving = 0u;
            npc->script_moving = 0u;
        } else {
            game->player.moving = 0u;
        }
        return 1;
    }
    if (npc) {
        if (!npc->moving)
            npc->movement_ticks = 0u;
        npc->movement_mode = 2u;
        npc->moving = 1u;
        npc->script_moving = 1u;
        ++npc->movement_ticks;
    } else {
        if (!game->player.moving)
            game->player.movement_ticks = 0u;
        game->player.movement_mode = 2u;
        game->player.moving = 1u;
        ++game->player.movement_ticks;
    }
    return 0;
}

int pal3_game_role_face_role(
    pal3_game_t *game,
    s32 role_id,
    s32 target_role_id
)
{
    s32 *world_x_q16;
    s32 *world_z_q16;
    s16 *world_y;
    s16 *facing_x_q15;
    s16 *facing_z_q15;
    u16 *nav_distance;
    u16 nav_layer;
    s32 *target_x_q16;
    s32 *target_z_q16;
    s16 *target_y;
    s16 *target_facing_x;
    s16 *target_facing_z;
    u16 *target_distance;
    u16 target_layer;
    s32 delta_x;
    s32 delta_z;
    s32 maximum;
    if (role_id == target_role_id ||
        pal3_game_role_position(
            game, role_id,
            &world_x_q16, &world_z_q16, &world_y,
            &facing_x_q15, &facing_z_q15,
            &nav_distance, &nav_layer
        ) != 0 ||
        pal3_game_role_position(
            game, target_role_id,
            &target_x_q16, &target_z_q16, &target_y,
            &target_facing_x, &target_facing_z,
            &target_distance, &target_layer
        ) != 0)
        return -1;
    delta_x = *target_x_q16 - *world_x_q16;
    delta_z = *target_z_q16 - *world_z_q16;
    maximum = pal3_max_abs_s32(delta_x, delta_z);
    if (maximum == 0)
        return -2;
    *facing_x_q15 = (s16)pal3_div_s64_s32(
        (long long)delta_x * 32767, maximum
    );
    *facing_z_q15 = (s16)pal3_div_s64_s32(
        (long long)delta_z * 32767, maximum
    );
    return 0;
}

int pal3_game_role_turn_face(
    pal3_game_t *game, s32 role_id, s32 degrees
)
{
    s32 *world_x_q16;
    s32 *world_z_q16;
    s16 *world_y;
    s16 *facing_x_q15;
    s16 *facing_z_q15;
    u16 *nav_distance;
    u16 nav_layer;
    s16 sine;
    s16 cosine;
    s16 rotated_x;
    s16 rotated_z;
    if (degrees < -360 || degrees > 360 ||
        pal3_game_role_position(
            game, role_id,
            &world_x_q16, &world_z_q16, &world_y,
            &facing_x_q15, &facing_z_q15,
            &nav_distance, &nav_layer
        ) != 0)
        return -1;
    sine = pal3_sine_degrees_q15(-degrees);
    cosine = pal3_sine_degrees_q15(-degrees + 90);
    pal3_rotate_q15_yaw(
        *facing_x_q15,
        *facing_z_q15,
        cosine,
        sine,
        &rotated_x,
        &rotated_z
    );
    *facing_x_q15 = rotated_x;
    *facing_z_q15 = rotated_z;
    return 0;
}

int pal3_game_role_path_out_step(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 nav_x,
    s32 nav_z,
    s32 mode
)
{
    const pal3_nav_layer_disk_t *layer;
    pal3_npc_t *npc;
    s32 path_x = nav_x;
    s32 path_z = nav_z;
    u32 best_distance = 0xffffffffu;
    u32 x;
    u32 z;
    int result;
    s32 delta_x;
    s32 delta_z;
    s32 *world_x_q16;
    s32 *world_z_q16;
    s16 *world_y;
    s16 *facing_x_q15;
    s16 *facing_z_q15;
    u16 *nav_distance;
    u16 nav_layer;
    int is_player;
    if (!game || !assets)
        return -1;
    is_player = pal3_game_role_is_player(game, role_id);
    npc = pal3_game_find_npc(game, role_id);
    if (pal3_game_role_position(
            game, role_id, &world_x_q16, &world_z_q16, &world_y,
            &facing_x_q15, &facing_z_q15, &nav_distance, &nav_layer
        ) != 0 || nav_layer >= assets->scene.nav_layer_count)
        return -1;
    layer = &assets->scene.nav_layers[nav_layer];
    if (layer->width == 0u || layer->height == 0u ||
        layer->first_cell > assets->scene.nav_cell_count ||
        layer->width > 0xffffffffu / layer->height ||
        layer->width * layer->height >
            assets->scene.nav_cell_count - layer->first_cell)
        return -1;
    if (path_x < 0)
        path_x = 0;
    else if ((u32)path_x >= layer->width)
        path_x = (s32)layer->width - 1;
    if (path_z < 0)
        path_z = 0;
    else if ((u32)path_z >= layer->height)
        path_z = (s32)layer->height - 1;
    /*
     * Retail RolePathOut targets are allowed to sit beyond the NAV bounds.
     * Q01/yn09a, for example, sends Xue Jian to (24,14) on a 21x23 grid.
     * Resolve that authored outside point to the nearest walkable border
     * cell, then let the normal path follower move there before hiding the
     * role. This applies to the controlled main role too: Q14/1003 sends
     * the player to (170,-27). Ordinary RolePathTo stays strict.
     */
    if (assets->scene.nav_cells[
            layer->first_cell +
            (u32)path_z * layer->width + (u32)path_x
        ].distance_to_border == 0u) {
        s32 target_x = path_x;
        s32 target_z = path_z;
        for (z = 0u; z < layer->height; ++z) {
            for (x = 0u; x < layer->width; ++x) {
                u32 distance;
                if (assets->scene.nav_cells[
                        layer->first_cell + z * layer->width + x
                    ].distance_to_border == 0u)
                    continue;
                distance = (u32)pal3_abs_s32((s32)x - target_x) +
                    (u32)pal3_abs_s32((s32)z - target_z);
                if (distance < best_distance) {
                    best_distance = distance;
                    path_x = (s32)x;
                    path_z = (s32)z;
                }
            }
        }
        if (best_distance == 0xffffffffu)
            return -2;
    }
    result = pal3_game_role_path_step(
        game, assets, role_id, path_x, path_z, mode
    );
    if (result < 0)
        return result;
    if (is_player) {
        if (result != 0) {
            game->player.visible = 0u;
            game->player.moving = 0u;
        }
        return result;
    }
    delta_x = pal3_abs_s32(
        (npc->world_x_q16 - game->player.world_x_q16) / 65536
    );
    delta_z = pal3_abs_s32(
        (npc->world_z_q16 - game->player.world_z_q16) / 65536
    );
    if (result != 0 || delta_x > 650 || delta_z > 650) {
        npc->visible = 0u;
        npc->moving = 0u;
        npc->script_moving = 0u;
        return 1;
    }
    return 0;
}

int pal3_game_role_preload_action(
    pal3_game_t *game, pal3_asset_bundle_t *assets,
    s32 role_id, const char *action
)
{
    const pal3_npc_t *npc;
    u16 actor_id = 0u;
    if (!game || !assets || !action || !action[0])
        return -1;
    role_id = pal3_game_resolve_role_id(game, role_id);
    if (role_id == 0)
        actor_id = 101u;
    else if ((npc = pal3_game_find_npc(game, role_id)) != 0)
        actor_id = npc->actor_id;
    else if (role_id > 0 && role_id <= 5)
        actor_id = pal3_party_actor_model(game, (u32)role_id);
    else {
        for (u32 i = 0u; i < assets->scene.role_count; ++i)
            if (assets->scene.roles[i].index == role_id) {
                actor_id = pal3_role_actor_id(
                    &assets->scene, assets->scene.roles + i
                );
                break;
            }
    }
    if (!actor_id)
        return -2;
    if (pal3_asset_find_actor_clip(assets, actor_id, action))
        return 0;
    return pal3_asset_bundle_load_actor_clip(
        assets, actor_id, action
    ) == PAL3_ASSET_OK ? 0 : -3;
}

int pal3_game_role_action_start(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    const char *action,
    s32 loop_count
)
{
    const pal3_actor_asset_t *clip;
    u32 duration_ticks;
    u32 loops;
    u16 actor_id;
    u32 *ticks;
    u32 *duration;
    s32 *stored_loop_count;
    u8 *active;
    u8 *hold;
    char *action_name;
    char *texture_action;
    int is_player;
    pal3_npc_t *npc = 0;
    if (!game || !assets || !action || action[0] == '\0')
        return -1;
    is_player = pal3_game_role_is_player(game, role_id);
    if (is_player) {
        actor_id = 101u;
        ticks = &game->player.action_ticks;
        duration = &game->player.action_duration_ticks;
        stored_loop_count = &game->player.action_loop_count;
        active = &game->player.action_active;
        hold = &game->player.action_hold;
        action_name = game->player.action_name;
        texture_action = game->player.texture_action;
    } else {
        npc = pal3_game_find_npc(game, role_id);
        if (!npc)
            return -2;
        actor_id = npc->actor_id;
        ticks = &npc->action_ticks;
        duration = &npc->action_duration_ticks;
        stored_loop_count = &npc->action_loop_count;
        active = &npc->action_active;
        hold = &npc->action_hold;
        action_name = npc->action_name;
        texture_action = npc->texture_action;
    }
    /*
     * These exact retail requests have no clip in any shipped CPK. Q15 asks
     * for 107/J14; Q01's late-night Zhao branch asks 211/J04 after reusing a
     * Jing Tian procedure; and Q01's unclothed Long Kui model asks 298/03.
     * The chapter sweep also found b10/14 (M10), b06/15 and b15/15
     * (Q05), and 101/J10 and J16 (Q09/Q08). None exists in retail CPK.
     * The original data continues from the current pose, so retain that
     * bounded behavior instead of inventing an unrelated animation alias.
     */
    if ((actor_id == 107u &&
         pal3_action_name_equal(action, "J14")) ||
        (actor_id == 211u &&
         pal3_action_name_equal(action, "J04")) ||
        (actor_id == 298u &&
         pal3_action_name_equal(action, "03")) ||
        (actor_id == 0xb00au &&
         pal3_action_name_equal(action, "14")) ||
        ((actor_id == 0xb006u || actor_id == 0xb00fu) &&
         pal3_action_name_equal(action, "15")) ||
        (actor_id == 101u &&
         (pal3_action_name_equal(action, "J10") ||
          pal3_action_name_equal(action, "J16")))) {
        pal3_log_text(PAL3_LOG_SCE "RETAIL_ACTION_NOOP");
        pal3_log_u32(PAL3_LOG_SCE "RETAIL_ACTION_ACTOR=", actor_id);
        return 0;
    }
    if (!pal3_action_name_equal(action_name, action))
        pal3_game_release_action_clip(
            game, assets, actor_id, action_name, texture_action,
            is_player, npc
        );
    clip = pal3_asset_find_actor_clip(assets, actor_id, action);
    if (!clip &&
        pal3_asset_bundle_load_actor_clip(
            assets, actor_id, action
        ) == PAL3_ASSET_OK)
        clip = pal3_asset_find_actor_clip(
            assets, actor_id, action
        );
    if (!clip || !clip->info || clip->info->frame_count == 0u)
        return -3;
    loops = loop_count > 0 ? (u32)loop_count : 1u;
    if (clip->duration_ticks == 0u ||
        clip->duration_ticks > 0xffffffffu / loops)
        return -4;
    duration_ticks = clip->duration_ticks * loops;
    pal3_copy_action(action_name, action);
    *ticks = 0u;
    *duration = loop_count == -1 ? 0u : duration_ticks;
    *stored_loop_count = loop_count;
    *active = 1u;
    *hold = 0u;
    return loop_count == -1 ? 0 : (int)duration_ticks;
}

int pal3_game_role_action_stop(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    int hold
)
{
    pal3_npc_t *npc;
    if (!game || !assets)
        return -1;
    if (pal3_game_role_is_player(game, role_id)) {
        if (!hold)
            pal3_game_release_action_clip(
                game, assets, 101u, game->player.action_name,
                game->player.texture_action, 1, 0
            );
        game->player.action_hold = hold ? 1u : 0u;
        game->player.action_active = hold ? 1u : 0u;
        if (!hold) {
            game->player.action_ticks = 0u;
            pal3_copy_action(game->player.action_name, "J01");
        }
        return 0;
    }
    npc = pal3_game_find_npc(game, role_id);
    if (!npc)
        return -2;
    if (!hold)
        pal3_game_release_action_clip(
            game, assets, npc->actor_id, npc->action_name,
            npc->texture_action, 0, npc
        );
    npc->action_hold = hold ? 1u : 0u;
    npc->action_active = hold ? 1u : 0u;
    if (!hold) {
        npc->action_ticks = 0u;
        pal3_copy_action(
            npc->action_name, pal3_default_action(npc->actor_id)
        );
    }
    return 0;
}

int pal3_game_role_stop(
    pal3_game_t *game, pal3_asset_bundle_t *assets, s32 role_id
)
{
    s32 resolved;
    pal3_npc_t *npc;
    int result;
    if (!game || !assets)
        return -1;
    resolved = pal3_game_resolve_role_id(game, role_id);
    result = pal3_game_role_action_stop(
        game, assets, role_id, 0
    );
    if (result != 0)
        return result;
    if (game->script_path_active &&
        pal3_game_resolve_role_id(
            game, game->script_path_role_id
        ) == resolved)
        pal3_game_role_path_cancel(game);
    if (resolved == 0) {
        game->player.moving = 0u;
        return 0;
    }
    npc = pal3_game_find_npc(game, resolved);
    if (!npc)
        return -2;
    npc->moving = 0u;
    npc->script_moving = 0u;
    return 0;
}

int pal3_game_role_auto_stand(
    pal3_game_t *game, s32 role_id, int auto_stand
)
{
    pal3_npc_t *npc;
    if (!game)
        return -1;
    if (pal3_game_role_is_player(game, role_id)) {
        game->player.action_auto_stand =
            auto_stand ? 1u : 0u;
        return 0;
    }
    npc = pal3_game_find_npc(game, role_id);
    if (!npc)
        return -2;
    npc->action_auto_stand = auto_stand ? 1u : 0u;
    return 0;
}

int pal3_game_role_scale(
    pal3_game_t *game, s32 role_id, s32 scale_q16
)
{
    pal3_npc_t *npc;
    u16 scale_q8;
    if (!game || scale_q16 <= 0 || scale_q16 > 16 * 65536)
        return -1;
    scale_q8 = (u16)((scale_q16 + 128) / 256);
    if (scale_q8 == 0u)
        scale_q8 = 1u;
    if (pal3_game_role_is_player(game, role_id)) {
        game->player.scale_q8 = scale_q8;
        return 0;
    }
    npc = pal3_game_find_npc(game, role_id);
    if (!npc)
        return -2;
    npc->scale_q8 = scale_q8;
    return 0;
}

int pal3_game_role_set_overlap(
    pal3_game_t *game, s32 role_id, int overlap
)
{
    pal3_npc_t *npc;
    if (!game || (overlap != 0 && overlap != 1))
        return -1;
    if (pal3_game_role_is_player(game, role_id)) {
        game->player.collision_disabled = (u8)overlap;
        return 0;
    }
    npc = pal3_game_find_npc(game, role_id);
    if (!npc)
        return -2;
    npc->collision_disabled = (u8)overlap;
    return 0;
}

int pal3_game_role_set_active(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    int active
)
{
    pal3_npc_t *npc;
    pal3_asset_result_t load_result;
    if (!game || !assets)
        return -1;
    role_id = pal3_game_resolve_role_id(game, role_id);
    if (role_id == 0) {
        game->player.visible = active ? 1u : 0u;
        game->player.opacity = 255u;
        game->player.fade_elapsed_ticks = 0u;
        game->player.fade_duration_ticks = 0u;
        return 0;
    }
    npc = pal3_game_find_npc(game, role_id);
    if (!npc && active && role_id >= 1 && role_id <= 5) {
        if (pal3_game_ensure_main_role(
                game, assets, role_id
            ) != 0)
            return -2;
        npc = pal3_game_find_npc(game, role_id);
    }
    /*
     * Retail story procedures use RoleActive(id, 0) as an idempotent hide
     * for every optional party role after TeamOpen, even when that role was
     * not in the current party and therefore has no scene NPC.  M06/1201,
     * for example, is gated only on Zi Xuan but hides Xue Jian, Long Kui,
     * and Chang Qing before staging Zi Xuan.  Keep missing authored scene
     * NPCs strict while accepting the five dynamic main-role slots.
     */
    if (!npc && !active && role_id >= 1 && role_id <= 5)
        return 0;
    if (!npc)
        return -3;
    if (!active && game->script_path_active &&
        pal3_game_resolve_role_id(
            game, game->script_path_role_id
        ) == role_id)
        pal3_game_role_path_cancel(game);
    if (active && npc->action_name[0] != '\0') {
        load_result = pal3_asset_bundle_load_actor_clip(
            assets, npc->actor_id, npc->action_name
        );
        if (load_result == PAL3_ASSET_ERR_OPEN) {
            pal3_log_u32(
                PAL3_LOG_ROLE "ACTOR_MISSING_ID=", npc->actor_id
            );
            pal3_log_text(PAL3_LOG_ROLE "ACTOR_MISSING_ACTION=");
            pal3_log_text(npc->action_name);
        } else if (load_result != PAL3_ASSET_OK) {
            return -4;
        }
    }
    npc->visible = active ? 1u : 0u;
    if (active)
        npc->movement_clip_checked = 0u;
    npc->opacity = 255u;
    npc->fade_elapsed_ticks = 0u;
    npc->fade_duration_ticks = 0u;
    return 0;
}

int pal3_game_role_fade_out(
    pal3_game_t *game, s32 role_id
)
{
    u8 *opacity;
    u8 *start_opacity;
    u8 *target_opacity;
    u16 *elapsed_ticks;
    u16 *duration_ticks;
    pal3_npc_t *npc;
    if (!game)
        return -1;
    role_id = pal3_game_resolve_role_id(game, role_id);
    if (role_id == 0) {
        if (!game->player.visible)
            return -2;
        opacity = &game->player.opacity;
        start_opacity = &game->player.fade_start_opacity;
        target_opacity = &game->player.fade_target_opacity;
        elapsed_ticks = &game->player.fade_elapsed_ticks;
        duration_ticks = &game->player.fade_duration_ticks;
    } else {
        npc = pal3_game_find_npc(game, role_id);
        if (!npc || !npc->visible)
            return -3;
        opacity = &npc->opacity;
        start_opacity = &npc->fade_start_opacity;
        target_opacity = &npc->fade_target_opacity;
        elapsed_ticks = &npc->fade_elapsed_ticks;
        duration_ticks = &npc->fade_duration_ticks;
    }
    *start_opacity = *opacity;
    *target_opacity = 0u;
    *elapsed_ticks = 0u;
    *duration_ticks = PAL3_ROLE_FADE_DURATION_TICKS;
    return 0;
}

int pal3_game_role_fade_in(
    pal3_game_t *game, s32 role_id
)
{
    u8 *opacity;
    u8 *start_opacity;
    u8 *target_opacity;
    u16 *elapsed_ticks;
    u16 *duration_ticks;
    pal3_npc_t *npc;
    if (!game)
        return -1;
    role_id = pal3_game_resolve_role_id(game, role_id);
    if (role_id == 0) {
        if (!game->player.visible)
            return -2;
        opacity = &game->player.opacity;
        start_opacity = &game->player.fade_start_opacity;
        target_opacity = &game->player.fade_target_opacity;
        elapsed_ticks = &game->player.fade_elapsed_ticks;
        duration_ticks = &game->player.fade_duration_ticks;
    } else {
        npc = pal3_game_find_npc(game, role_id);
        if (!npc || !npc->visible)
            return -3;
        opacity = &npc->opacity;
        start_opacity = &npc->fade_start_opacity;
        target_opacity = &npc->fade_target_opacity;
        elapsed_ticks = &npc->fade_elapsed_ticks;
        duration_ticks = &npc->fade_duration_ticks;
    }
    *opacity = 0u;
    *start_opacity = 0u;
    *target_opacity = 255u;
    *elapsed_ticks = 0u;
    *duration_ticks = PAL3_ROLE_FADE_DURATION_TICKS;
    return 0;
}

int pal3_game_role_set_script(
    pal3_game_t *game, pal3_asset_bundle_t *assets,
    s32 role_id, u32 procedure_id
)
{
    pal3_npc_t *npc;
    role_id = pal3_game_resolve_role_id(game, role_id);
    if (!game || !assets || role_id <= 0 || procedure_id == 0u)
        return -1;
    npc = pal3_game_find_npc(game, role_id);
    /* Scene initializers may bind a main actor's dialogue before that actor
     * is shown or TeamOpen creates its scene instance (Q08/hn01, 90300).
     * Materialize the role without making this script assignment show it. */
    if (!npc && role_id >= 1 && role_id <= 5) {
        if (pal3_game_prepare_main_role(game, assets, role_id) != 0)
            return -2;
        npc = pal3_game_find_npc(game, role_id);
    }
    if (!npc)
        return -2;
    npc->sce_proc_id = procedure_id;
    return 0;
}

int pal3_game_role_set_texture(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    const char *texture_name
)
{
    char normalized[PAL3_ACTION_NAME_CAPACITY];
    char *destination;
    u16 actor_id;
    pal3_npc_t *npc;
    if (!game || !assets ||
        pal3_copy_texture_action(
            normalized, texture_name
        ) != 0)
        return -1;
    if (pal3_game_role_is_player(game, role_id)) {
        actor_id = 101u;
        destination = game->player.texture_action;
    } else {
        npc = pal3_game_find_npc(game, role_id);
        if (!npc)
            return -2;
        actor_id = npc->actor_id;
        destination = npc->texture_action;
    }
    if (!pal3_asset_find_actor_clip(
            assets, actor_id, normalized
        ) &&
        pal3_asset_bundle_load_actor_clip(
            assets, actor_id, normalized
        ) != PAL3_ASSET_OK)
        return -3;
    pal3_copy_action(destination, normalized);
    return 0;
}

int pal3_game_hua_ying_set_mode(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 mode
)
{
    pal3_npc_t *npc;
    if (!game || !assets || mode < 0 || mode > 2)
        return -1;
    if (mode != 0) {
        if (pal3_game_role_set_active(
                game, assets, 5, 1
            ) != 0)
            return -2;
    }
    npc = pal3_game_find_npc(game, 5);
    if (npc) {
        npc->visible = mode != 0 ? 1u : 0u;
        if (mode != 2)
            npc->script_moving = 0u;
    }
    game->hua_ying_mode = (u8)mode;
    return 0;
}

int pal3_game_longkui_set_ghost(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 enabled
)
{
    pal3_npc_t *npc;
    u16 actor_id;
    const char *action;
    if (!game || !assets || (enabled != 0 && enabled != 1))
        return -1;
    actor_id = enabled ? 106u : 105u;
    action = pal3_default_action(actor_id);
    if (!pal3_asset_find_actor_clip(assets, actor_id, action) &&
        pal3_asset_bundle_load_actor_clip(
            assets, actor_id, action
        ) != PAL3_ASSET_OK)
        return -2;
    game->longkui_ghost = enabled ? 1u : 0u;
    npc = pal3_game_find_npc(game, 2);
    if (!npc)
        return 0;
    npc->actor_id = actor_id;
    npc->action_ticks = 0u;
    npc->action_duration_ticks = 0u;
    npc->action_loop_count = 0;
    npc->action_active = 0u;
    npc->action_hold = 0u;
    npc->action_auto_stand = 1u;
    npc->texture_action[0] = '\0';
    pal3_copy_action(npc->action_name, action);
    return 0;
}

int pal3_game_role_emote(
    pal3_game_t *game, s32 role_id, u16 emoji_id
)
{
    pal3_npc_t *npc;
    if (!game)
        return -1;
    if (pal3_game_role_is_player(game, role_id)) {
        game->player.emoji_id = emoji_id;
        game->player.emoji_ticks = pal3_emote_duration(emoji_id);
        return 0;
    }
    npc = pal3_game_find_npc(game, role_id);
    if (!npc)
        return -2;
    npc->emoji_id = emoji_id;
    npc->emoji_ticks = pal3_emote_duration(emoji_id);
    return 0;
}

int pal3_game_object_set_active(
    pal3_game_t *game, u16 object_id, int active
)
{
    if (!game || object_id >= PAL3_MAX_SCENE_OBJECTS)
        return -1;
    game->objects[object_id].disabled = active ? 0u : 1u;
    return 0;
}

int pal3_game_object_not_load_next(
    pal3_game_t *game, u16 object_id
)
{
    if (!game || object_id >= PAL3_MAX_SCENE_OBJECTS)
        return -1;
    game->object_load_hints[object_id] = 1u;
    return 0;
}

int pal3_game_object_is_active(
    const pal3_game_t *game, u16 object_id
)
{
    if (!game || object_id >= PAL3_MAX_SCENE_OBJECTS)
        return 0;
    return game->objects[object_id].disabled == 0u;
}

int pal3_game_object_move(
    pal3_game_t *game,
    u16 object_id,
    s32 offset_x_q16,
    s32 offset_y_q16,
    s32 offset_z_q16,
    u32 duration_ticks
)
{
    pal3_object_state_t *object;
    if (!game || object_id >= PAL3_MAX_SCENE_OBJECTS ||
        duration_ticks > 1800u)
        return -1;
    if (duration_ticks == 0u)
        duration_ticks = 1u;
    object = &game->objects[object_id];
    object->move_start_x_q16 = object->offset_x_q16;
    object->move_start_y_q16 = object->offset_y_q16;
    object->move_start_z_q16 = object->offset_z_q16;
    object->move_target_x_q16 = offset_x_q16;
    object->move_target_y_q16 = offset_y_q16;
    object->move_target_z_q16 = offset_z_q16;
    object->move_elapsed_ticks = 0u;
    object->move_duration_ticks = (u16)duration_ticks;
    return 0;
}

void pal3_game_object_offset(
    const pal3_game_t *game,
    u16 object_id,
    s32 *offset_x,
    s32 *offset_y,
    s32 *offset_z
)
{
    if (offset_x)
        *offset_x = 0;
    if (offset_y)
        *offset_y = 0;
    if (offset_z)
        *offset_z = 0;
    if (!game || object_id >= PAL3_MAX_SCENE_OBJECTS)
        return;
    if (offset_x)
        *offset_x = game->objects[object_id].offset_x_q16 >> 16;
    if (offset_y)
        *offset_y = game->objects[object_id].offset_y_q16 >> 16;
    if (offset_z)
        *offset_z = game->objects[object_id].offset_z_q16 >> 16;
}

int pal3_game_maze_switch_set_key(
    pal3_game_t *game,
    u32 scene_key,
    u16 object_id,
    int value
)
{
    u32 index;
    pal3_maze_switch_t *entry;
    if (!game || scene_key == 0u)
        return -1;
    for (index = 0u; index < game->maze_switch_count; ++index) {
        entry = &game->maze_switches[index];
        if (entry->used && entry->object_id == object_id &&
            entry->scene_key == scene_key) {
            entry->value = value ? 1u : 0u;
            return 0;
        }
    }
    if (game->maze_switch_count >= PAL3_MAZE_SWITCH_CAPACITY)
        return -2;
    entry = &game->maze_switches[game->maze_switch_count];
    bda_memset(entry, 0, sizeof(*entry));
    entry->scene_key = scene_key;
    entry->object_id = object_id;
    entry->value = value ? 1u : 0u;
    entry->used = 1u;
    ++game->maze_switch_count;
    return 0;
}

int pal3_game_maze_switch_set(
    pal3_game_t *game,
    const char *scene,
    const char *subscene,
    u16 object_id,
    int value
)
{
    return pal3_game_maze_switch_set_key(
        game,
        pal3_scene_key(scene, subscene),
        object_id,
        value
    );
}

int pal3_game_maze_switch_get(
    const pal3_game_t *game,
    const char *scene,
    const char *subscene,
    u16 object_id
)
{
    u32 scene_key = pal3_scene_key(scene, subscene);
    u32 index;
    if (!game || scene_key == 0u)
        return 0;
    for (index = 0u; index < game->maze_switch_count; ++index) {
        const pal3_maze_switch_t *entry =
            &game->maze_switches[index];
        if (entry->used && entry->object_id == object_id &&
            entry->scene_key == scene_key)
            return entry->value != 0u;
    }
    return 0;
}

static int pal3_game_maze_switch_exists(
    const pal3_game_t *game,
    const char *scene,
    const char *subscene,
    u16 object_id
)
{
    u32 scene_key = pal3_scene_key(scene, subscene);
    u32 index;
    if (!game || scene_key == 0u)
        return 0;
    for (index = 0u; index < game->maze_switch_count; ++index) {
        const pal3_maze_switch_t *entry =
            &game->maze_switches[index];
        if (entry->used && entry->object_id == object_id &&
            entry->scene_key == scene_key)
            return 1;
    }
    return 0;
}

int pal3_game_object_trigger(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u16 object_id
)
{
    const pal3_scn_node_disk_t *node;
    pal3_object_state_t *object;
    s32 target_y_q16;
    if (!game || !assets ||
        object_id >= PAL3_MAX_SCENE_OBJECTS)
        return -1;
    node = pal3_scene_node_by_id(&assets->scene, object_id);
    if (!node)
        return -1;
    object = &game->objects[object_id];
    if (node->node_type == 22u) {
        object->triggered ^= 1u;
        target_y_q16 = object->triggered
            ? node->parameters[0] * 65536 - node->position_y_q16
            : 0;
        pal3_game_object_move_to(
            object,
            object->offset_x_q16,
            target_y_q16,
            object->offset_z_q16
        );
        object->move_duration_ticks = PAL3_LIFT_DURATION_TICKS;
        pal3_log_u32("LIFT_OBJECT=", object_id);
    } else if (node->node_type == 28u) {
        (void)pal3_game_object_open_door(game, assets, object_id);
    } else {
        s32 lift_q16;
        target_y_q16 = object->offset_y_q16;
        lift_q16 = (
            node->aabb_max_y_q16 - node->aabb_min_y_q16
        ) / 2;
        if (lift_q16 < 40 * 65536)
            lift_q16 = 40 * 65536;
        if (lift_q16 > 120 * 65536)
            lift_q16 = 120 * 65536;
        object->offset_y_q16 = target_y_q16 - lift_q16;
        object->move_start_x_q16 = object->offset_x_q16;
        object->move_start_y_q16 = object->offset_y_q16;
        object->move_start_z_q16 = object->offset_z_q16;
        object->move_target_x_q16 = object->offset_x_q16;
        object->move_target_y_q16 = target_y_q16;
        object->move_target_z_q16 = object->offset_z_q16;
        object->move_elapsed_ticks = 0u;
        object->move_duration_ticks = 30u;
        object->triggered = 1u;
    }
    game->effect_x_q16 = node->position_x_q16;
    game->effect_y_q16 = node->position_y_q16;
    game->effect_z_q16 = node->position_z_q16;
    game->effect_start_x_q16 = game->effect_x_q16;
    game->effect_start_y_q16 = game->effect_y_q16;
    game->effect_start_z_q16 = game->effect_z_q16;
    game->effect_group_id = object_id;
    game->effect_ticks = PAL3_EFFECT_DURATION_TICKS;
    game->effect_duration_ticks = PAL3_EFFECT_DURATION_TICKS;
    game->effect_position_valid = 1u;
    game->effect_active = 1u;
    game->trigger_flash_ticks = 30u;
    if (node->node_type == 23u &&
        node->parameters[0] == 1 &&
        node->parameters[1] == 2 &&
        assets->scene.nav_layer_count >= 2u) {
        game->player.nav_layer = 1u;
        if (pal3_game_snap_player_to_nav(
                &game->player, &assets->scene, game->objects
            ) != 0)
            return -3;
    }
    if (object_id != 0xffffu &&
        pal3_game_maze_switch_set_key(
            game,
            pal3_scene_key(
                assets->current_scene,
                assets->current_subscene
            ),
            node->node_type == 22u
                ? object_id : (u16)(object_id + 1u),
            node->node_type == 22u ? object->triggered : 1
        ) != 0)
        return -2;
    return 0;
}

int pal3_game_object_open_door(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u16 object_id
)
{
    const pal3_scene_object_animation_disk_t *animation;
    pal3_object_state_t *object;
    if (!game || !assets ||
        object_id >= PAL3_MAX_SCENE_OBJECTS)
        return -1;
    animation = pal3_asset_find_object_animation(
        &assets->scene, object_id
    );
    if (!animation)
        return -2;
    object = &game->objects[object_id];
    object->animation_elapsed_ticks = 0u;
    object->animation_duration_ticks =
        animation->duration_ticks;
    object->animation_active = 1u;
    object->triggered = 1u;
    return 0;
}

int pal3_game_navigation_hint(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 nav_layer,
    u32 tile_x,
    u32 tile_z
)
{
    const pal3_nav_layer_disk_t *layer;
    const pal3_nav_cell_disk_t *cell;
    u32 cell_index;
    if (!game || !assets ||
        nav_layer >= assets->scene.nav_layer_count)
        return -1;
    layer = &assets->scene.nav_layers[nav_layer];
    if (tile_x >= layer->width || tile_z >= layer->height ||
        tile_z > 0xffffffffu / layer->width)
        return -2;
    cell_index = layer->first_cell + tile_z * layer->width + tile_x;
    if (cell_index >= assets->scene.nav_cell_count)
        return -3;
    cell = &assets->scene.nav_cells[cell_index];
    game->effect_start_x_q16 = game->player.world_x_q16;
    game->effect_start_y_q16 =
        ((s32)game->player.world_y + 100) * 65536;
    game->effect_start_z_q16 = game->player.world_z_q16;
    game->effect_x_q16 = layer->origin_x_q16 +
        (s32)tile_x * layer->step_x_q16 +
        layer->step_x_q16 / 2;
    game->effect_y_q16 = (s32)cell->height * 65536;
    game->effect_z_q16 = layer->origin_z_q16 +
        (s32)tile_z * layer->step_z_q16 +
        layer->step_z_q16 / 2;
    game->effect_group_id = 154u;
    game->effect_ticks = 180u;
    game->effect_duration_ticks = 180u;
    game->effect_position_valid = 1u;
    game->effect_active = 1u;
    pal3_log_text(PAL3_LOG_SCE "NAV_BEE=FLYING");
    pal3_log_u32(PAL3_LOG_SCE "NAV_BEE_LAYER=", nav_layer);
    pal3_log_u32(PAL3_LOG_SCE "NAV_BEE_TILE_X=", tile_x);
    pal3_log_u32(PAL3_LOG_SCE "NAV_BEE_TILE_Z=", tile_z);
    pal3_log_u32(
        PAL3_LOG_SCE "NAV_BEE_DURATION_TICKS=",
        game->effect_duration_ticks
    );
    return 0;
}

void pal3_game_effect_set_position(
    pal3_game_t *game, s32 x_q16, s32 y_q16, s32 z_q16
)
{
    if (!game)
        return;
    game->effect_x_q16 = x_q16;
    game->effect_y_q16 = y_q16;
    game->effect_z_q16 = z_q16;
    game->effect_position_valid = 1u;
}

int pal3_game_effect_attach_role(
    pal3_game_t *game, s32 role_id
)
{
    s32 *world_x_q16;
    s32 *world_z_q16;
    s16 *world_y;
    s16 *facing_x_q15;
    s16 *facing_z_q15;
    u16 *nav_distance;
    u16 nav_layer;
    if (pal3_game_role_position(
            game, role_id,
            &world_x_q16, &world_z_q16, &world_y,
            &facing_x_q15, &facing_z_q15,
            &nav_distance, &nav_layer
        ) != 0)
        return -1;
    game->effect_x_q16 = *world_x_q16;
    game->effect_y_q16 = (s32)*world_y * 65536;
    game->effect_z_q16 = *world_z_q16;
    game->effect_position_valid = 1u;
    return 0;
}

void pal3_game_effect_play(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 effect_group_id
)
{
    const pal3_combat_effect_group_disk_t *effect_group;
    u16 duration_ticks = PAL3_EFFECT_DURATION_TICKS;
    if (!game)
        return;
    effect_group = pal3_asset_find_effect_group(
        assets, effect_group_id
    );
    if (effect_group)
        duration_ticks = effect_group->duration_ticks;
    game->effect_group_id = effect_group_id;
    if (!game->effect_position_valid) {
        game->effect_x_q16 = game->player.world_x_q16;
        game->effect_y_q16 = ((s32)game->player.world_y + 60) * 65536;
        game->effect_z_q16 = game->player.world_z_q16;
    }
    game->effect_start_x_q16 = game->effect_x_q16;
    game->effect_start_y_q16 = game->effect_y_q16;
    game->effect_start_z_q16 = game->effect_z_q16;
    game->effect_ticks = duration_ticks;
    game->effect_duration_ticks = duration_ticks;
    game->effect_active = 1u;
}

int pal3_game_climb_start(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    u16 object_id,
    int climb_up
)
{
    const pal3_scn_node_disk_t *node;
    s16 object_forward_x;
    s16 object_forward_z;
    s32 minimum_y = 32767;
    s32 maximum_y = -32768;
    s32 height;
    s32 target_y;
    u32 sector_index;
    u32 duration_ticks;
    int action_result;
    if (!game || !assets || (climb_up != 0 && climb_up != 1) ||
        object_id >= PAL3_MAX_SCENE_OBJECTS ||
        game->climb_active)
        return -1;
    node = pal3_scene_node_by_id(&assets->scene, object_id);
    if (!node)
        return -1;
    for (sector_index = 0u;
         sector_index < assets->scene.sector_count;
         ++sector_index) {
        const pal3_scene_sector_disk_t *sector =
            &assets->scene.sectors[sector_index];
        if (sector->object_id != object_id)
            continue;
        if (sector->minimum_y < minimum_y)
            minimum_y = sector->minimum_y;
        if (sector->maximum_y > maximum_y)
            maximum_y = sector->maximum_y;
    }
    height = maximum_y >= minimum_y
        ? (maximum_y - minimum_y) / 2
        : (node->aabb_max_y_q16 - node->aabb_min_y_q16) /
            (2 * 65536);
    if (height < PAL3_CLIMB_MIN_HEIGHT)
        height = PAL3_CLIMB_MIN_HEIGHT;
    if (height > PAL3_CLIMB_MAX_HEIGHT)
        height = PAL3_CLIMB_MAX_HEIGHT;
    target_y = (s32)game->player.world_y +
        (climb_up ? height : -height);
    if (target_y < -32768 || target_y > 32767)
        return -2;
    action_result = pal3_game_role_action_start(
        game,
        assets,
        -1,
        climb_up ? "C05" : "C052",
        -1
    );
    if (action_result < 0)
        return -3;
    pal3_facing_from_degrees(
        node->rotation_degrees_q16,
        &object_forward_x,
        &object_forward_z
    );
    game->player.world_x_q16 = node->position_x_q16 +
        (climb_up ? 1 : -1) * (s32)object_forward_x * 20;
    game->player.world_z_q16 = node->position_z_q16 +
        (climb_up ? 1 : -1) * (s32)object_forward_z * 20;
    game->player.facing_x_q15 = (s16)-object_forward_x;
    game->player.facing_z_q15 = (s16)-object_forward_z;
    duration_ticks = (
        (u32)height * 30u +
        PAL3_CLIMB_SPEED_UNITS_PER_SECOND - 1u
    ) / PAL3_CLIMB_SPEED_UNITS_PER_SECOND;
    if (duration_ticks == 0u)
        duration_ticks = 1u;
    game->climb_start_y = game->player.world_y;
    game->climb_target_y = (s16)target_y;
    game->climb_elapsed_ticks = 0u;
    game->climb_duration_ticks = (u16)duration_ticks;
    game->climb_object_id = object_id;
    game->climb_up = climb_up ? 1u : 0u;
    game->climb_active = 1u;
    game->player.moving = 0u;
    return 0;
}

int pal3_game_climb_active(const pal3_game_t *game)
{
    return game && game->climb_active;
}

static u16 pal3_party_actor_model(
    const pal3_game_t *game, u32 actor_id
)
{
    static const u16 models[6] = {
        101u, 104u, 105u, 107u, 102u, 109u
    };
    if (actor_id == 2u && game && game->longkui_ghost)
        return 106u;
    return actor_id < 6u ? models[actor_id] : 0u;
}

static int pal3_game_npc_is_party_follower(
    const pal3_game_t *game, const pal3_npc_t *npc
)
{
    u32 actor_id;
    if (!game || !npc || !game->party_open)
        return 0;
    actor_id = npc->source_role_index;
    return actor_id > 0u &&
        actor_id <= PAL3_PARTY_FOLLOWER_CAPACITY &&
        (game->party_mask & (1u << actor_id)) != 0u;
}

static void pal3_game_party_trail_store(
    pal3_party_trail_point_t *point, const pal3_player_t *player
)
{
    if (!point || !player)
        return;
    point->world_x_q16 = player->world_x_q16;
    point->world_z_q16 = player->world_z_q16;
    point->world_y = player->world_y;
    point->nav_distance = player->nav_distance;
    point->nav_layer = player->nav_layer;
    point->reserved = 0u;
}

static void pal3_game_party_trail_reset(pal3_game_t *game)
{
    if (!game)
        return;
    game->party_trail_count = 1u;
    game->party_trail_sequence = 0u;
    bda_memset(
        game->party_follow_sequence,
        0,
        sizeof(game->party_follow_sequence)
    );
    pal3_game_party_trail_store(
        &game->party_trail[0], &game->player
    );
}

static int pal3_game_party_trail_record(pal3_game_t *game)
{
    pal3_party_trail_point_t *last;
    s32 delta_x;
    s32 delta_z;
    s32 maximum;
    u32 index;
    if (!game)
        return 0;
    if (game->party_trail_count == 0u) {
        pal3_game_party_trail_reset(game);
        return 1;
    }
    index = game->party_trail_sequence %
        PAL3_PARTY_TRAIL_CAPACITY;
    last = &game->party_trail[index];
    delta_x = (game->player.world_x_q16 - last->world_x_q16) /
        65536;
    delta_z = (game->player.world_z_q16 - last->world_z_q16) /
        65536;
    maximum = pal3_max_abs_s32(delta_x, delta_z);
    if (last->nav_layer != game->player.nav_layer ||
        maximum > PAL3_PARTY_FOLLOW_WARP_UNITS) {
        pal3_game_party_trail_reset(game);
        return 1;
    }
    if (maximum < PAL3_PARTY_TRAIL_SAMPLE_UNITS)
        return 0;
    ++game->party_trail_sequence;
    index = game->party_trail_sequence %
        PAL3_PARTY_TRAIL_CAPACITY;
    pal3_game_party_trail_store(
        &game->party_trail[index], &game->player
    );
    if (game->party_trail_count < PAL3_PARTY_TRAIL_CAPACITY)
        ++game->party_trail_count;
    return 0;
}

static const pal3_party_trail_point_t *pal3_game_party_trail_at(
    const pal3_game_t *game, u32 sequence
)
{
    return &game->party_trail[
        sequence % PAL3_PARTY_TRAIL_CAPACITY
    ];
}

static void pal3_game_party_follower_snap(
    pal3_npc_t *npc,
    const pal3_party_trail_point_t *point
)
{
    if (!npc || !point)
        return;
    npc->world_x_q16 = point->world_x_q16;
    npc->world_z_q16 = point->world_z_q16;
    npc->world_y = point->world_y;
    npc->nav_distance = point->nav_distance;
    npc->nav_layer = point->nav_layer;
    npc->moving = 0u;
}

static void pal3_game_party_follow_resync(pal3_game_t *game)
{
    const pal3_party_trail_point_t *point;
    u32 actor_id;
    if (!game || game->party_trail_count == 0u)
        return;
    point = pal3_game_party_trail_at(
        game, game->party_trail_sequence
    );
    for (actor_id = 1u;
         actor_id <= PAL3_PARTY_FOLLOWER_CAPACITY;
         ++actor_id) {
        pal3_npc_t *npc;
        if (!(game->party_mask & (1u << actor_id)))
            continue;
        npc = pal3_game_find_npc(game, (s32)actor_id);
        if (!npc || !npc->visible || npc->script_moving)
            continue;
        pal3_game_party_follower_snap(npc, point);
        game->party_follow_sequence[actor_id - 1u] =
            game->party_trail_sequence;
    }
}

static void pal3_game_party_follower_step(
    pal3_npc_t *npc,
    const pal3_party_trail_point_t *target,
    const pal3_scene_asset_t *scene
)
{
    s32 delta_x;
    s32 delta_z;
    s32 maximum;
    s32 next_x;
    s32 next_z;
    s16 height;
    u16 distance;
    if (!npc || !target || !scene)
        return;
    if (npc->nav_layer != target->nav_layer) {
        pal3_game_party_follower_snap(npc, target);
        return;
    }
    delta_x = (target->world_x_q16 - npc->world_x_q16) / 65536;
    delta_z = (target->world_z_q16 - npc->world_z_q16) / 65536;
    maximum = pal3_max_abs_s32(delta_x, delta_z);
    if (maximum <= PAL3_PARTY_FOLLOW_REACHED_UNITS ||
        maximum > PAL3_PARTY_FOLLOW_WARP_UNITS) {
        pal3_game_party_follower_snap(npc, target);
        return;
    }
    next_x = npc->world_x_q16 +
        delta_x * PAL3_PARTY_FOLLOW_STEP_Q16 / maximum;
    next_z = npc->world_z_q16 +
        delta_z * PAL3_PARTY_FOLLOW_STEP_Q16 / maximum;
    if (pal3_nav_sample(
            scene,
            npc->nav_layer,
            next_x,
            next_z,
            &height,
            &distance
        ) != PAL3_NAV_OK) {
        npc->moving = 0u;
        return;
    }
    npc->world_x_q16 = next_x;
    npc->world_z_q16 = next_z;
    npc->world_y = height;
    npc->nav_distance = distance;
    npc->facing_x_q15 = (s16)(delta_x * 32767 / maximum);
    npc->facing_z_q15 = (s16)(delta_z * 32767 / maximum);
    if (!npc->moving)
        npc->movement_ticks = 0u;
    npc->movement_mode = 1u;
    npc->moving = 1u;
    ++npc->movement_ticks;
}

static void pal3_game_party_follow_update(
    pal3_game_t *game, const pal3_scene_asset_t *scene
)
{
    u32 newest;
    u32 oldest;
    u32 rank = 0u;
    u32 actor_id;
    if (!game || !scene || !game->party_open)
        return;
    if (pal3_game_party_trail_record(game)) {
        pal3_game_party_follow_resync(game);
        return;
    }
    newest = game->party_trail_sequence;
    oldest = newest + 1u - game->party_trail_count;
    for (actor_id = 1u;
         actor_id <= PAL3_PARTY_FOLLOWER_CAPACITY;
         ++actor_id) {
        pal3_npc_t *npc;
        u32 delay;
        u32 desired;
        u32 *cursor;
        const pal3_party_trail_point_t *target;
        s32 delta_x;
        s32 delta_z;
        if (!(game->party_mask & (1u << actor_id)) ||
            (actor_id == 5u && game->hua_ying_mode == 1u))
            continue;
        npc = pal3_game_find_npc(game, (s32)actor_id);
        if (!npc || !npc->visible || npc->script_moving)
            continue;
        ++rank;
        delay = rank * PAL3_PARTY_FOLLOW_GAP_SAMPLES;
        desired = newest - oldest >= delay
            ? newest - delay : oldest;
        cursor = &game->party_follow_sequence[actor_id - 1u];
        if (*cursor < oldest || *cursor > desired)
            *cursor = oldest;
        while (*cursor < desired) {
            target = pal3_game_party_trail_at(game, *cursor);
            delta_x = (target->world_x_q16 - npc->world_x_q16) /
                65536;
            delta_z = (target->world_z_q16 - npc->world_z_q16) /
                65536;
            if (target->nav_layer != npc->nav_layer ||
                pal3_max_abs_s32(delta_x, delta_z) >
                    PAL3_PARTY_FOLLOW_REACHED_UNITS)
                break;
            ++*cursor;
        }
        target = pal3_game_party_trail_at(game, *cursor);
        pal3_game_party_follower_step(npc, target, scene);
    }
}

int pal3_game_team_set_member(
    pal3_game_t *game, u32 actor_id, int in_team
)
{
    pal3_npc_t *npc;
    if (!game || actor_id >= 6u)
        return -1;
    if (in_team)
        game->party_mask |= (u8)(1u << actor_id);
    else
        game->party_mask &= (u8)~(1u << actor_id);
    npc = pal3_game_find_npc(game, (s32)actor_id);
    if (npc && !in_team)
        npc->visible = 0u;
    return 0;
}

int pal3_game_team_set_mask(pal3_game_t *game, u32 party_mask)
{
    u32 actor_id;
    if (!game || (party_mask & ~0x3fu) != 0u)
        return -1;
    game->party_mask = (u8)party_mask;
    for (actor_id = 1u; actor_id < 6u; ++actor_id) {
        pal3_npc_t *npc =
            pal3_game_find_npc(game, (s32)actor_id);
        if (npc && !(party_mask & (1u << actor_id)))
            npc->visible = 0u;
    }
    return 0;
}

int pal3_game_team_member_in_team(
    const pal3_game_t *game, u32 actor_id
)
{
    if (!game || actor_id >= 6u)
        return 0;
    if (actor_id == 0u)
        return 1;
    return (game->party_mask & (1u << actor_id)) != 0u;
}

int pal3_game_actor_in_team(
    const pal3_game_t *game, u32 combat_actor_id
)
{
    u8 party_bit;
    if (!game)
        return 0;
    switch (combat_actor_id) {
    case 101u:
        return 1;
    case 104u:
        party_bit = 1u;
        break;
    case 106u:
        party_bit = 2u;
        break;
    case 107u:
        party_bit = 3u;
        break;
    case 102u:
        party_bit = 4u;
        break;
    default:
        return 0;
    }
    return (game->party_mask & (1u << party_bit)) != 0u;
}

int pal3_game_full_team_attributes(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    u32 index;
    u32 restored = 0u;
    if (!game || !assets)
        return -1;
    for (index = 0u;
         index < PAL3_PARTY_MEMBER_CAPACITY;
         ++index) {
        pal3_party_member_state_t *member =
            &game->party_members[index];
        if (member->actor_id == 0u ||
            !pal3_game_actor_in_team(game, member->actor_id))
            continue;
        member->current_hp = pal3_game_party_attribute_effective(
            game, assets, (u8)index, 0u
        );
        member->current_sp = pal3_game_party_attribute_effective(
            game, assets, (u8)index, 1u
        );
        member->current_mp = pal3_game_party_attribute_effective(
            game, assets, (u8)index, 2u
        );
        member->persistent_status_mask = 0u;
        ++restored;
    }
    return (int)restored;
}

static u32 pal3_party_combat_actor(u32 role_id)
{
    static const u32 actors[5] = {
        101u, 104u, 106u, 107u, 102u
    };
    return role_id < 5u ? actors[role_id] : 0u;
}

static int pal3_game_full_member_attribute(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 member_index,
    s32 attribute_type
)
{
    pal3_party_member_state_t *member;
    s32 maximum;
    if (!game || !assets ||
        member_index >= PAL3_PARTY_MEMBER_CAPACITY ||
        attribute_type < 0 || attribute_type > 2)
        return -1;
    member = &game->party_members[member_index];
    maximum = pal3_game_party_attribute_effective(
        game, assets, member_index, (u8)attribute_type
    );
    if (attribute_type == 0) {
        member->current_hp = maximum > 0 ? maximum : 1;
    } else if (attribute_type == 1) {
        member->current_sp = maximum > 0 ? maximum : 0;
    } else {
        member->current_mp = maximum > 0 ? maximum : 0;
    }
    return 0;
}

int pal3_game_full_role_attribute(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 attribute_type
)
{
    u32 index;
    u32 restored = 0u;
    if (!game || !assets ||
        attribute_type < 0 || attribute_type > 2 ||
        role_id < 0 || role_id > 6)
        return -1;
    if (role_id == 6) {
        for (index = 0u;
             index < PAL3_PARTY_MEMBER_CAPACITY;
             ++index) {
            pal3_party_member_state_t *member =
                &game->party_members[index];
            if (member->actor_id == 0u ||
                !pal3_game_actor_in_team(
                    game, member->actor_id
                ))
                continue;
            if (pal3_game_full_member_attribute(
                    game, assets, (u8)index, attribute_type
                ) == 0)
                ++restored;
        }
        return (int)restored;
    }
    {
        u32 actor_id = pal3_party_combat_actor((u32)role_id);
        pal3_party_member_state_t *member =
            pal3_game_party_member(game, actor_id);
        if (!member ||
            pal3_game_full_member_attribute(
                game,
                assets,
                (u8)(member - game->party_members),
                attribute_type
            ) != 0)
            return -2;
    }
    return 1;
}

int pal3_game_set_role_attribute(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 attribute_type,
    s32 value
)
{
    pal3_party_member_state_t *member;
    s32 maximum;
    if (!game || !assets || role_id < 0 || role_id >= 5 ||
        attribute_type < 0 || attribute_type > 2)
        return -1;
    member = pal3_game_party_member(
        game, pal3_party_combat_actor((u32)role_id)
    );
    if (!member)
        return -2;
    maximum = pal3_game_party_attribute_effective(
        game,
        assets,
        (u8)(member - game->party_members),
        (u8)attribute_type
    );
    if (value < 0 || value > maximum)
        return -3;
    (&member->current_hp)[attribute_type] = value;
    return 0;
}

int pal3_game_encamp_apply(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 recovery_percent,
    s32 matched_role_id
)
{
    u32 index;
    u32 restored = 0u;
    if (!game || !assets || recovery_percent > 100u ||
        matched_role_id < -1 || matched_role_id > 4)
        return -1;
    if (matched_role_id >= 0 &&
        !pal3_game_team_member_in_team(
            game, (u32)matched_role_id
        ))
        return -2;
    for (index = 0u;
         index < PAL3_PARTY_MEMBER_CAPACITY;
         ++index) {
        pal3_party_member_state_t *member =
            &game->party_members[index];
        s32 maximum;
        s32 current;
        u32 amount;
        if (member->actor_id == 0u ||
            !pal3_game_actor_in_team(game, member->actor_id))
            continue;
        maximum = pal3_game_party_attribute_effective(
            game, assets, (u8)index, 0u
        );
        current = member->current_hp > 0
            ? member->current_hp : 0;
        if (current > maximum)
            current = maximum;
        /* Retail 0x52d456 uses binary32 0.01 with x87 precision, then
         * truncates to an integer. The rational constant also preserves
         * boundary cases such as 200 * 50% -> 99, without soft floats. */
        amount = (u32)(((unsigned long long)(u32)maximum *
            recovery_percent * 10737418u) >> 30);
        /* Original 0x52d309..0x52d41c gives a matched girl one extra
         * recovery before the ordinary party recovery, plus favor below. */
        if(matched_role_id>0 && matched_role_id<4 &&
            member->actor_id==pal3_party_combat_actor((u32)matched_role_id))
            amount*=2u;
        if (amount >= (u32)(maximum - current))
            member->current_hp = maximum;
        else
            member->current_hp = current + (s32)amount;
        ++restored;
    }
    if (matched_role_id == 0 || matched_role_id == 4) {
        for (index = 0u; index < 3u; ++index) {
            if (pal3_game_full_role_attribute(
                    game,
                    assets,
                    matched_role_id,
                    (s32)index
                ) < 0)
                return -3;
        }
    } else if (matched_role_id > 0) {
        if (pal3_game_favor_add(
                game, (u32)matched_role_id, 10
            ) != 0)
            return -4;
    }
    return (int)restored;
}

u32 pal3_game_formation_actor(
    const pal3_game_t *game, u8 formation_slot, int active_only
)
{
    u32 index;
    if (!game ||
        formation_slot >= PAL3_FORMATION_POSITION_COUNT)
        return 0u;
    for (index = 0u;
         index < PAL3_PARTY_MEMBER_CAPACITY;
         ++index) {
        const pal3_party_member_state_t *member =
            &game->party_members[index];
        if (member->formation_slot == formation_slot &&
            (!active_only ||
             pal3_game_actor_in_team(game, member->actor_id)))
            return member->actor_id;
    }
    return 0u;
}

int pal3_game_formation_swap(
    pal3_game_t *game, u8 first_slot, u8 second_slot
)
{
    pal3_party_member_state_t *first = 0;
    pal3_party_member_state_t *second = 0;
    int first_active = 0;
    int second_active = 0;
    u32 index;
    if (!game ||
        first_slot >= PAL3_FORMATION_POSITION_COUNT ||
        second_slot >= PAL3_FORMATION_POSITION_COUNT)
        return -1;
    if (first_slot == second_slot)
        return 0;
    for (index = 0u;
         index < PAL3_PARTY_MEMBER_CAPACITY;
         ++index) {
        pal3_party_member_state_t *member =
            &game->party_members[index];
        if (member->formation_slot == first_slot) {
            if (first)
                return -2;
            first = member;
            first_active = pal3_game_actor_in_team(
                game, member->actor_id
            );
        } else if (member->formation_slot == second_slot) {
            if (second)
                return -2;
            second = member;
            second_active = pal3_game_actor_in_team(
                game, member->actor_id
            );
        }
    }
    if (!first_active && !second_active)
        return 0;
    if (first)
        first->formation_slot = second_slot;
    if (second)
        second->formation_slot = first_slot;
    return 1;
}

pal3_party_member_state_t *pal3_game_party_member(
    pal3_game_t *game, u32 actor_id
)
{
    u32 index;
    if (!game || actor_id == 0u)
        return 0;
    for (index = 0u;
         index < PAL3_PARTY_MEMBER_CAPACITY;
         ++index) {
        if (game->party_members[index].actor_id == actor_id)
            return &game->party_members[index];
    }
    return 0;
}

const pal3_party_member_state_t *pal3_game_party_member_const(
    const pal3_game_t *game, u32 actor_id
)
{
    u32 index;
    if (!game || actor_id == 0u)
        return 0;
    for (index = 0u;
         index < PAL3_PARTY_MEMBER_CAPACITY;
         ++index) {
        if (game->party_members[index].actor_id == actor_id)
            return &game->party_members[index];
    }
    return 0;
}

u32 pal3_game_inventory_count(
    const pal3_game_t *game, u32 item_id
)
{
    u32 index;
    if (!game || item_id == 0u)
        return 0u;
    for (index = 0u; index < game->inventory_count; ++index) {
        if (game->inventory[index].item_id == item_id)
            return game->inventory[index].count;
    }
    return 0u;
}

int pal3_game_equipment_slot_accepts(
    u8 slot, const pal3_game_item_disk_t *item
)
{
    static const u8 item_types[PAL3_EQUIPMENT_SLOT_CAPACITY] = {
        11u, 7u, 8u, 9u, 10u, 10u
    };
    return item && slot < PAL3_EQUIPMENT_SLOT_CAPACITY &&
        item->item_type == item_types[slot];
}

int pal3_game_equipment_item_applicable(
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 member_index,
    u8 slot,
    u32 item_id
)
{
    const pal3_game_item_disk_t *item;
    if (!game || !assets ||
        member_index >= PAL3_PARTY_MEMBER_CAPACITY ||
        slot >= PAL3_EQUIPMENT_SLOT_CAPACITY || item_id == 0u ||
        game->party_members[member_index].actor_id == 0u)
        return 0;
    item = pal3_asset_find_game_item(assets, item_id);
    return pal3_game_equipment_slot_accepts(slot, item) &&
        item->applicable_actors[member_index] != 0u;
}

static s32 pal3_party_attribute_effective_member(
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 member_index,
    u8 attribute_index,
    const pal3_party_member_state_t *override
)
{
    const pal3_party_member_state_t *member;
    s32 value;
    s32 percentage = 0;
    u32 slot;
    if (!game || !assets ||
        member_index >= PAL3_PARTY_MEMBER_CAPACITY ||
        attribute_index >= 12u)
        return 0;
    member = override ? override : &game->party_members[member_index];
    value = member->attributes[attribute_index];
    for (slot = 0u; slot < PAL3_EQUIPMENT_SLOT_CAPACITY; ++slot) {
        const pal3_game_item_disk_t *item;
        s32 amount;
        if (!pal3_game_equipment_item_applicable(
                game, assets, member_index, (u8)slot,
                member->equipment_item_ids[slot]
            ))
            continue;
        item = pal3_asset_find_game_item(
            assets, member->equipment_item_ids[slot]
        );
        amount = item->attribute_impact_values[attribute_index];
        if (item->item_id == PAL3_SWORD_ITEM_ID && attribute_index == 3u)
            amount = pal3_sword_current(game).attack;
        if (item->attribute_impact_types[attribute_index] == 1u) {
            percentage += amount;
        } else if (
            item->attribute_impact_types[attribute_index] == 0u
        ) {
            if (amount > 0 && value > 2147483647 - amount)
                value = 2147483647;
            else if (amount < 0 &&
                     value < (-2147483647 - 1) - amount)
                value = -2147483647 - 1;
            else
                value += amount;
        }
    }
    if (percentage != 0) {
        s32 base = member->attributes[attribute_index];
        s32 amount = (base / 100) * percentage +
            ((base % 100) * percentage) / 100;
        if (amount > 0 && value > 2147483647 - amount)
            value = 2147483647;
        else if (amount < 0 &&
                 value < (-2147483647 - 1) - amount)
            value = -2147483647 - 1;
        else
            value += amount;
    }
    if (attribute_index == 0u && value < 1)
        value = 1;
    if ((attribute_index == 1u || attribute_index == 2u) &&
        value < 0)
        value = 0;
    return value;
}

s32 pal3_game_party_attribute_effective(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,u8 member_index,u8 attribute_index)
{return pal3_party_attribute_effective_member(game,assets,member_index,attribute_index,0);}

s32 pal3_game_equipment_modifier(
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 member_index,
    u8 modifier_index
)
{
    const pal3_party_member_state_t *member;
    s32 total = 0;
    u32 slot;
    u32 end;
    if (!game || !assets ||
        member_index >= PAL3_PARTY_MEMBER_CAPACITY ||
        modifier_index > PAL3_EQUIPMENT_COMBO_COUNT)
        return 0;
    member = &game->party_members[member_index];
    /*
     * PAL3 v1.04 function 0x4EDF10 accumulates these four passive
     * percentages from the five non-weapon slots.  The weapon's
     * combo count is read separately at 0x4EF835/0x50E968.
     */
    slot = modifier_index == PAL3_EQUIPMENT_COMBO_COUNT
        ? PAL3_EQUIPMENT_WEAPON : PAL3_EQUIPMENT_CLOTH;
    end = modifier_index == PAL3_EQUIPMENT_COMBO_COUNT
        ? PAL3_EQUIPMENT_CLOTH : PAL3_EQUIPMENT_SLOT_CAPACITY;
    for (; slot < end; ++slot) {
        const pal3_game_item_disk_t *item;
        if (!pal3_game_equipment_item_applicable(
                game, assets, member_index, (u8)slot,
                member->equipment_item_ids[slot]
            ))
            continue;
        item = pal3_asset_find_game_item(
            assets, member->equipment_item_ids[slot]
        );
        if (modifier_index < PAL3_EQUIPMENT_COMBO_COUNT) {
            const u8 *field = (const u8 *)item +
                __builtin_offsetof(
                    pal3_game_item_disk_t, sp_saving_percentage
                ) + modifier_index * 2u;
            total += (s16)((u16)field[0] |
                           ((u16)field[1] << 8));
        } else {
            total += item->combo_count;
        }
    }
    return total;
}

static u16 pal3_game_equipment_special_modifiers(
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 member_index
)
{
    const pal3_party_member_state_t *member;
    u32 slot;
    u16 modifiers = 0u;
    if (!game || !assets ||
        member_index >= PAL3_PARTY_MEMBER_CAPACITY)
        return 0u;
    member = &game->party_members[member_index];
    for (slot = PAL3_EQUIPMENT_CLOTH;
         slot < PAL3_EQUIPMENT_SLOT_CAPACITY;
         ++slot) {
        const pal3_game_item_disk_t *item;
        if (!pal3_game_equipment_item_applicable(
                game, assets, member_index, (u8)slot,
                member->equipment_item_ids[slot]
            ))
            continue;
        item = pal3_asset_find_game_item(
            assets, member->equipment_item_ids[slot]
        );
        /*
         * 0x4EE430 packs the non-weapon special types as units:
         * EXP/5 in bits 0..3, money/5 in 4..5,
         * recovery-item/10 in 6..7 and attack-steal/5 in 8..9.
         */
        switch (item->special_type) {
        case 20u:
            modifiers += 0x001u;
            break;
        case 21u:
            modifiers += 0x053u;
            break;
        case 22u:
            modifiers += 0x040u;
            break;
        case 23u:
            modifiers += 0x100u;
            break;
        case 24u:
            modifiers += 0x004u;
            break;
        default:
            break;
        }
    }
    return modifiers;
}

pal3_equipment_result_t pal3_game_equipment_set(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 member_index,
    u8 slot,
    u32 item_id
)
{
    pal3_party_member_state_t *member;
    u32 previous;
    u32 attribute;
    if (!game || !assets ||
        member_index >= PAL3_PARTY_MEMBER_CAPACITY ||
        slot >= PAL3_EQUIPMENT_SLOT_CAPACITY)
        return PAL3_EQUIPMENT_INVALID;
    member = &game->party_members[member_index];
    previous = member->equipment_item_ids[slot];
    if (previous == item_id)
        return PAL3_EQUIPMENT_OK;
    if (item_id != 0u) {
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(assets, item_id);
        if (!pal3_game_equipment_slot_accepts(slot, item))
            return PAL3_EQUIPMENT_WRONG_TYPE;
        if (item->applicable_actors[member_index] == 0u)
            return PAL3_EQUIPMENT_WRONG_ACTOR;
        if (pal3_game_inventory_count(game, item_id) == 0u)
            return PAL3_EQUIPMENT_NOT_OWNED;
        if (pal3_game_inventory_remove(game, item_id, 1u) != 0)
            return PAL3_EQUIPMENT_NOT_OWNED;
    }
    if (previous != 0u &&
        pal3_game_inventory_add(game, previous, 1u) != 0) {
        if (item_id != 0u)
            (void)pal3_game_inventory_add(game, item_id, 1u);
        return PAL3_EQUIPMENT_INVENTORY_FULL;
    }
    member->equipment_item_ids[slot] = item_id;
    for (attribute = 0u; attribute < 3u; ++attribute) {
        s32 maximum = pal3_game_party_attribute_effective(
            game, assets, member_index, (u8)attribute
        );
        s32 *current = attribute == 0u
            ? &member->current_hp
            : attribute == 1u
            ? &member->current_sp : &member->current_mp;
        if (*current > maximum)
            *current = maximum;
    }
    return PAL3_EQUIPMENT_OK;
}

int pal3_game_inventory_add(
    pal3_game_t *game, u32 item_id, u32 count
)
{
    u32 index;
    if (!game || item_id == 0u || count == 0u ||
        count > 0xffffu)
        return -1;
    for (index = 0u; index < game->inventory_count; ++index) {
        pal3_inventory_entry_t *entry = &game->inventory[index];
        if (entry->item_id != item_id)
            continue;
        if (count > 0xffffu - entry->count)
            return -2;
        entry->count = (u16)(entry->count + count);
        return 0;
    }
    if (game->inventory_count >= PAL3_INVENTORY_CAPACITY)
        return -3;
    index = game->inventory_count++;
    game->inventory[index].item_id = item_id;
    game->inventory[index].count = (u16)count;
    game->inventory[index].reserved = 0u;
    return 0;
}

int pal3_game_inventory_remove(
    pal3_game_t *game, u32 item_id, u32 count
)
{
    u32 index;
    if (!game || item_id == 0u || count == 0u ||
        count > 0xffffu)
        return -1;
    for (index = 0u; index < game->inventory_count; ++index) {
        pal3_inventory_entry_t *entry = &game->inventory[index];
        u32 move_index;
        if (entry->item_id != item_id)
            continue;
        if (entry->count < count)
            return -2;
        entry->count = (u16)(entry->count - count);
        if (entry->count != 0u)
            return 0;
        for (move_index = index + 1u;
             move_index < game->inventory_count;
             ++move_index)
            game->inventory[move_index - 1u] =
                game->inventory[move_index];
        --game->inventory_count;
        bda_memset(
            &game->inventory[game->inventory_count],
            0,
            sizeof(game->inventory[0])
        );
        return 0;
    }
    return -2;
}

int pal3_game_money_add(pal3_game_t *game, s32 amount)
{
    if (!game)
        return -1;
    if (amount >= 0) {
        u32 add = (u32)amount;
        if (game->money > 0xffffffffu - add)
            return -2;
        game->money += add;
    } else {
        u32 subtract = 0u - (u32)amount;
        if (game->money < subtract)
            return -2;
        game->money -= subtract;
    }
    return 0;
}

int pal3_game_favor_add(
    pal3_game_t *game, u32 role_id, s32 amount
)
{
    long long value;
    if (!game || role_id == 0u ||
        role_id >= PAL3_FAVOR_CAPACITY)
        return -1;
    value = (long long)game->favor[role_id] +
        (long long)amount;
    if (value > 32767)
        value = 32767;
    else if (value < -32768)
        value = -32768;
    game->favor[role_id] = (s32)value;
    return 0;
}

s32 pal3_game_favor_get(
    const pal3_game_t *game, u32 role_id
)
{
    if (!game || role_id == 0u ||
        role_id >= PAL3_FAVOR_CAPACITY)
        return 0;
    return game->favor[role_id];
}

s32 pal3_game_favorite_get(const pal3_game_t *game)
{
    u32 role_id;
    u32 favorite = 1u;
    if (!game)
        return -1;
    for (role_id = 2u;
         role_id < PAL3_FAVOR_CAPACITY;
         ++role_id) {
        if (game->favor[role_id] > game->favor[favorite])
            favorite = role_id;
    }
    return (s32)favorite;
}

static u32 pal3_game_sp_growth_value(u32 level)
{
    u32 value = level * 81u;
    u32 root = 0u;
    while ((root + 1u) * (root + 1u) <= value)
        ++root;
    if (value * 4u > (root * 2u + 1u) * (root * 2u + 1u))
        ++root;
    return root;
}

static u32 pal3_game_half_growth_value(u32 rate, u32 level)
{
    u32 value = rate * level;
    return (value >> 1u) + ((value & 3u) == 3u);
}

static u32 pal3_game_defense_growth_value(u32 role, u32 level)
{
    if (role == 0u) {
        u32 value = level * 33u;
        u32 result = value / 10u;
        u32 remainder = value % 10u;
        if (remainder > 5u ||
            (remainder == 5u && ((result + 17u) & 1u)))
            ++result;
        return result;
    }
    if (role == 2u)
        return pal3_game_half_growth_value(7u, level);
    return level * 3u;
}

static __attribute__((noinline, optimize("Oz"))) void
pal3_game_apply_level_growth(
    pal3_party_member_state_t *member, u32 role, u8 new_level,
    const pal3_asset_bundle_t *assets
)
{
    static const u8 hp_rates[5] = {8u, 7u, 9u, 7u, 9u};
    static const u8 mp_rates[5] = {4u, 5u, 4u, 6u, 4u};
    static const u8 attack_twice_rates[5] = {9u, 8u, 9u, 8u, 10u};
    u32 old_level;
    u32 levels;
    if (!member || role >= 5u || new_level <= member->level)
        return;
    old_level = member->level != 0u ? member->level : 1u;
    levels = (u32)new_level - old_level;
    member->attributes[0] += (s32)(levels * hp_rates[role]);
    member->attributes[1] += (s32)(
        pal3_game_sp_growth_value(new_level) -
        pal3_game_sp_growth_value(old_level)
    );
    member->attributes[2] += (s32)(levels * mp_rates[role]);
    member->attributes[3] += (s32)(
        pal3_game_half_growth_value(
            attack_twice_rates[role], new_level
        ) - pal3_game_half_growth_value(
            attack_twice_rates[role], old_level
        )
    );
    member->attributes[4] += (s32)(
        pal3_game_defense_growth_value(role, new_level) -
        pal3_game_defense_growth_value(role, old_level)
    );
    member->current_hp = member->attributes[0];
    member->current_sp = member->attributes[1];
    member->current_mp = member->attributes[2];
    member->level = new_level;
    {
        int result = pal3_game_member_refresh_skills(member, assets);
        if (result < 0)
            pal3_log_u32(PAL3_LOG_SKILL "REFRESH_RESULT=", (u32)(-result));
    }
}

int pal3_game_average_level(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 role_id,
    s32 bonus_levels
)
{
    pal3_party_member_state_t *target;
    u32 target_actor;
    u32 level_total = 0u;
    u32 level_count = 0u;
    u32 index;
    u32 target_level;
    if (!game || !assets || role_id > 4u ||
        bonus_levels < -99 || bonus_levels > 99 ||
        !assets->combat.level_experience ||
        assets->combat.level_count == 0u)
        return -1;
    target_actor = pal3_party_combat_actor(role_id);
    target = pal3_game_party_member(game, target_actor);
    if (!target)
        return -2;
    for (index = 0u;
         index < PAL3_PARTY_MEMBER_CAPACITY;
         ++index) {
        const pal3_party_member_state_t *member =
            &game->party_members[index];
        if (member->actor_id == 0u ||
            member->actor_id == target_actor ||
            !pal3_game_actor_in_team(game, member->actor_id))
            continue;
        level_total += member->level != 0u ? member->level : 1u;
        ++level_count;
    }
    target_level = level_count != 0u
        ? (level_total + level_count / 2u) / level_count
        : (target->level != 0u ? target->level : 1u);
    if (bonus_levels < 0 &&
        (u32)(-bonus_levels) >= target_level)
        target_level = 1u;
    else
        target_level = (u32)((s32)target_level + bonus_levels);
    if (target_level < 1u)
        target_level = 1u;
    if (target_level > assets->combat.level_count)
        target_level = assets->combat.level_count;
    if (target_level < target->level)
        target_level = target->level;
    pal3_game_apply_level_growth(
        target, (u32)(target - game->party_members), (u8)target_level, assets
    );
    if (target->experience <
        assets->combat.level_experience[target_level - 1u])
        target->experience =
            assets->combat.level_experience[target_level - 1u];
    return (int)target_level;
}

int pal3_game_screen_effect_set(
    pal3_game_t *game, s32 mode
)
{
    if (!game || mode < -1 || mode > 1)
        return -1;
    game->screen_effect_mode = (u8)(mode + 1);
    if (mode < 0)
        game->xuejian_picture_ticks = 0u;
    return 0;
}

int pal3_game_xuejian_picture_show(pal3_game_t *game)
{
    if (!game)
        return -1;
    /*
     * The original opcode is also called from callbacks whose ScrEft state
     * was established by an earlier procedure.  Make the visual semantic
     * self-contained so save restores and direct procedure entry still show
     * the picture instead of turning a missing transient effect into a VM
     * error.
     */
    if (game->screen_effect_mode == 0u)
        game->screen_effect_mode = 2u;
    game->xuejian_picture_ticks = 90u;
    return 0;
}

int pal3_game_compose_learn(
    pal3_game_t *game, u32 item_id
)
{
    u32 index;
    if (!game || item_id == 0u || item_id > 0xffffu)
        return -1;
    for (index = 0u;
         index < game->compose_count &&
         index < PAL3_COMPOSE_CAPACITY;
         ++index) {
        if (game->learned_compose_ids[index] == item_id)
            return 0;
    }
    if (game->compose_count >= PAL3_COMPOSE_CAPACITY)
        return -2;
    game->learned_compose_ids[game->compose_count++] =
        (u16)item_id;
    return 1;
}

int pal3_game_compose_known(
    const pal3_game_t *game, u32 item_id
)
{
    u32 index;
    if (!game || item_id == 0u || item_id > 0xffffu)
        return 0;
    for (index = 0u;
         index < game->compose_count &&
         index < PAL3_COMPOSE_CAPACITY;
         ++index) {
        if (game->learned_compose_ids[index] == item_id)
            return 1;
    }
    return 0;
}

int pal3_game_sword_enable(
    pal3_game_t *game, s32 enabled
)
{
    if (!game || (enabled != 0 && enabled != 1))
        return -1;
    game->sword_enabled = enabled ? 1u : 0u;
    return 0;
}

int pal3_game_sword_skill_enable(
    pal3_game_t *game, s32 enabled
)
{
    if (!game || (enabled != 0 && enabled != 1))
        return -1;
    game->sword_skill_enabled = enabled ? 1u : 0u;
    return 0;
}

int pal3_game_justice_book_enable(
    pal3_game_t *game, s32 enabled
)
{
    if (!game || (enabled != 0 && enabled != 1))
        return -1;
    game->justice_book_enabled = enabled ? 1u : 0u;
    return 0;
}

int pal3_game_world_map_region_set(
    pal3_game_t *game, u32 region, s32 enablement
)
{
    if (!game || region >= PAL3_WORLD_MAP_REGION_COUNT ||
        enablement < 0 || enablement > 2)
        return -1;
    game->world_map_regions[region] = (u8)enablement;
    return 0;
}

u8 pal3_game_world_map_region_get(
    const pal3_game_t *game, u32 region
)
{
    if (!game || region >= PAL3_WORLD_MAP_REGION_COUNT)
        return 0u;
    return game->world_map_regions[region];
}

u32 pal3_game_world_map_selectable_count(
    const pal3_game_t *game
)
{
    u32 region;
    u32 count = 0u;
    if (!game)
        return 0u;
    for (region = 0u;
         region < PAL3_WORLD_MAP_REGION_COUNT;
         ++region) {
        if (game->world_map_regions[region] == 2u)
            ++count;
    }
    return count;
}

static int pal3_game_team_spawn_member(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 actor_id,
    u32 spawn_index
)
{
    static const s32 offset_x[8] = {
        1, -1, 0, 0, 1, -1, 1, -1
    };
    static const s32 offset_z[8] = {
        0, 0, 1, -1, 1, 1, -1, -1
    };
    const pal3_nav_layer_disk_t *layer;
    pal3_npc_t *npc;
    u16 model;
    u32 player_cell_x;
    u32 player_cell_z;
    u32 attempt;
    s32 world_x;
    s32 world_z;
    s16 height;
    u16 distance;
    if (!game || !assets || actor_id == 0u || actor_id >= 6u ||
        game->player.nav_layer >= assets->scene.nav_layer_count)
        return -1;
    npc = pal3_game_find_npc(game, (s32)actor_id);
    if (npc) {
        npc->visible = 1u;
        npc->opacity = 255u;
        npc->fade_elapsed_ticks = 0u;
        npc->fade_duration_ticks = 0u;
        return 0;
    }
    model = pal3_party_actor_model(game, actor_id);
    if (model == 0u ||
        !pal3_asset_default_actor_clip(assets, model) ||
        game->npc_count >= PAL3_MAX_SCENE_NPCS ||
        pal3_nav_world_to_cell(
            &assets->scene,
            game->player.nav_layer,
            game->player.world_x_q16,
            game->player.world_z_q16,
            &player_cell_x,
            &player_cell_z
        ) != PAL3_NAV_OK)
        return -2;
    layer = &assets->scene.nav_layers[game->player.nav_layer];
    world_x = game->player.world_x_q16;
    world_z = game->player.world_z_q16;
    height = game->player.world_y;
    distance = game->player.nav_distance;
    for (attempt = 0u; attempt < 8u; ++attempt) {
        u32 direction = (spawn_index + attempt) & 7u;
        s32 cell_x = (s32)player_cell_x + offset_x[direction];
        s32 cell_z = (s32)player_cell_z + offset_z[direction];
        s32 candidate_x;
        s32 candidate_z;
        if (cell_x < 0 || cell_z < 0 ||
            (u32)cell_x >= layer->width ||
            (u32)cell_z >= layer->height)
            continue;
        candidate_x = layer->origin_x_q16 +
            cell_x * layer->step_x_q16;
        candidate_z = layer->origin_z_q16 +
            cell_z * layer->step_z_q16;
        if (pal3_nav_sample(
                &assets->scene,
                game->player.nav_layer,
                candidate_x,
                candidate_z,
                &height,
                &distance
            ) == PAL3_NAV_OK) {
            world_x = candidate_x;
            world_z = candidate_z;
            break;
        }
    }
    npc = &game->npcs[game->npc_count++];
    bda_memset(npc, 0, sizeof(*npc));
    npc->world_x_q16 = world_x;
    npc->world_z_q16 = world_z;
    npc->world_y = height;
    npc->facing_x_q15 = game->player.facing_x_q15;
    npc->facing_z_q15 = game->player.facing_z_q15;
    npc->scale_q8 = 256u;
    npc->nav_distance = distance;
    npc->source_role_index = (u16)actor_id;
    npc->actor_id = model;
    npc->nav_layer = game->player.nav_layer;
    npc->visible = 1u;
    npc->opacity = 255u;
    npc->action_auto_stand = 1u;
    pal3_copy_action(npc->action_name, pal3_default_action(model));
    return 0;
}

int pal3_game_team_open(
    pal3_game_t *game, pal3_asset_bundle_t *assets
)
{
    u32 actor_id;
    if (!game || !assets)
        return -1;
    for (actor_id = 1u; actor_id < 6u; ++actor_id) {
        if (!(game->party_mask & (1u << actor_id)))
            continue;
        if (pal3_game_ensure_main_role(
                game, assets, (s32)actor_id
            ) != 0)
            return -2;
        {
            pal3_npc_t *npc =
                pal3_game_find_npc(game, (s32)actor_id);
            if (npc) {
                npc->visible = 1u;
                npc->opacity = 255u;
                npc->fade_elapsed_ticks = 0u;
                npc->fade_duration_ticks = 0u;
                npc->waypoint_count = 0u;
                npc->waypoint_index = 0u;
                npc->moving = 0u;
            }
        }
    }
    game->party_open = 1u;
    pal3_game_party_trail_reset(game);
    return 0;
}

void pal3_game_team_close(pal3_game_t *game)
{
    u32 actor_id;
    if (!game)
        return;
    for (actor_id = 1u; actor_id < 6u; ++actor_id) {
        pal3_npc_t *npc =
            pal3_game_find_npc(game, (s32)actor_id);
        if (npc && (game->party_mask & (1u << actor_id)))
            npc->visible = 0u;
    }
    game->party_open = 0u;
    pal3_game_party_trail_reset(game);
}

void pal3_game_combat_request(
    pal3_game_t *game, const u32 monster_ids[6]
)
{
    u32 index;
    if (!game)
        return;
    game->combat_pending = 1u;
    for (index = 0u; index < 6u; ++index)
        game->combat_monster_ids[index] =
            monster_ids ? monster_ids[index] : 0u;
}

int pal3_game_combat_set_max_round(
    pal3_game_t *game, s32 max_round
)
{
    if (!game || max_round < 0 || max_round > 0xffff)
        return -1;
    game->combat_max_round = (u16)max_round;
    return 0;
}

void pal3_game_combat_set_unbeatable(
    pal3_game_t *game, int enabled
)
{
    if (game)
        game->combat_unbeatable = enabled ? 1u : 0u;
}

void pal3_game_combat_set_no_game_over(
    pal3_game_t *game, int enabled
)
{
    if (game)
        game->combat_no_game_over = enabled ? 1u : 0u;
}

static u16 pal3_combat_model_actor_id(
    const pal3_asset_bundle_t *assets,
    const pal3_combat_actor_disk_t *actor
)
{
    const char *model;
    u32 value = 0u;
    u32 index = 0u;
    if (!assets || !actor)
        return 0u;
    if (actor->actor_type == 0u &&
        actor->actor_id <= 0xffffu)
        return (u16)actor->actor_id;
    model = pal3_asset_combat_string(
        assets, actor->model_offset
    );
    if (!model || model[0] == '\0')
        return 0u;
    if ((model[0] == 'B' || model[0] == 'b') &&
        model[1] >= '0' && model[1] <= '9' &&
        model[2] >= '0' && model[2] <= '9' &&
        model[3] == '\0')
        return (u16)(
            0xb000u +
            (u16)(model[1] - '0') * 10u +
            (u16)(model[2] - '0')
        );
    while (model[index] >= '0' && model[index] <= '9') {
        value = value * 10u + (u32)(model[index] - '0');
        if (value > 0xffffu)
            return 0u;
        ++index;
    }
    return index != 0u && model[index] == '\0'
        ? (u16)value : 0u;
}

static u32 pal3_combat_state_mask_from_impacts(
    const u8 impact_types[PAL3_COMBAT_STATE_COUNT]
)
{
    u32 mask = 0u;
    u32 index;
    if (!impact_types)
        return 0u;
    for (index = 0u; index < PAL3_COMBAT_STATE_COUNT; ++index) {
        if (impact_types[index] == 1u)
            mask |= PAL3_COMBAT_STATE_BIT(index);
    }
    return mask;
}

static int pal3_combat_has_state(
    const pal3_combatant_t *combatant,
    pal3_combat_state_t state
)
{
    return combatant &&
        (u32)state < PAL3_COMBAT_STATE_COUNT &&
        (combatant->status_mask &
         PAL3_COMBAT_STATE_BIT(state)) != 0u;
}

static u32 pal3_combat_random_u32(pal3_combat_t *combat);
static u32 pal3_combat_random_15(pal3_combat_t *combat);

static int pal3_combat_is_ally(
    const pal3_combat_t *combat,
    const pal3_combatant_t *combatant
)
{
    u32 index;
    if (!combat || !combatant)
        return 0;
    for (index = 0u; index < PAL3_COMBAT_ALLY_CAPACITY; ++index) {
        if (combatant == &combat->allies[index])
            return 1;
    }
    return 0;
}

static u16 pal3_combat_state_duration(
    pal3_combat_t *combat,
    const pal3_combatant_t *combatant,
    u32 state_index
)
{
    if (state_index <= PAL3_COMBAT_STATE_POISON_EARTH) {
        static const u16 poison_durations[5] = {
            5u, 2u, 5u, 0x7fffu, 0x7fffu
        };
        return poison_durations[state_index];
    }
    if (state_index >= PAL3_COMBAT_STATE_ATTACK_INCREASE &&
        state_index <= PAL3_COMBAT_STATE_SPEED_DECREASE)
        return 5u;
    switch ((pal3_combat_state_t)state_index) {
    case PAL3_COMBAT_STATE_PARALYSIS:
        return 4u;
    case PAL3_COMBAT_STATE_SEAL:
    case PAL3_COMBAT_STATE_FORBIDDEN:
    case PAL3_COMBAT_STATE_CHAOS:
    case PAL3_COMBAT_STATE_MADNESS:
        return 0x7fffu;
    case PAL3_COMBAT_STATE_SLEEP:
        return combat
            ? (u16)(2u + pal3_combat_random_u32(combat) % 7u)
            : 5u;
    case PAL3_COMBAT_STATE_REFLECTION:
        return pal3_combat_is_ally(combat, combatant) ? 3u : 5u;
    case PAL3_COMBAT_STATE_WALL:
    case PAL3_COMBAT_STATE_WARD:
        return 4u;
    case PAL3_COMBAT_STATE_INVISIBLE:
        return 5u;
    case PAL3_COMBAT_STATE_POISON_RESIST:
    case PAL3_COMBAT_STATE_POISON_ANY:
    case PAL3_COMBAT_STATE_EVIL_RESIST:
    case PAL3_COMBAT_STATE_DEMON_RESIST:
    case PAL3_COMBAT_STATE_GODS_EYE:
    case PAL3_COMBAT_STATE_EXP_INCREASE:
        return 0x7fffu;
    default:
        return 0u;
    }
}

static void pal3_combat_clear_state(
    pal3_combatant_t *combatant, u32 state_index
)
{
    if (!combatant || state_index >= PAL3_COMBAT_STATE_COUNT)
        return;
    combatant->status_mask &= ~PAL3_COMBAT_STATE_BIT(state_index);
    combatant->status_delay_actions[state_index] = 0u;
    combatant->status_remaining_actions[state_index] = 0u;
    if (state_index == PAL3_COMBAT_STATE_POISON_EARTH)
        combatant->earth_poison_damage_q16 = 0u;
}

static void pal3_combat_set_state_timing(
    pal3_combat_t *combat,
    pal3_combatant_t *combatant,
    u32 state_index
)
{
    if (!combatant || state_index >= PAL3_COMBAT_STATE_COUNT)
        return;
    combatant->status_delay_actions[state_index] =
        state_index == PAL3_COMBAT_STATE_POISON_WIND ||
        state_index == PAL3_COMBAT_STATE_POISON_THUNDER
            ? 3u : 0u;
    combatant->status_remaining_actions[state_index] =
        pal3_combat_state_duration(combat, combatant, state_index);
    if (state_index == PAL3_COMBAT_STATE_POISON_EARTH) {
        u32 maximum = combatant->max_hp > 0
            ? (u32)combatant->max_hp : 0u;
        combatant->earth_poison_damage_q16 =
            (maximum / 50u) * 65536u +
            ((maximum % 50u) * 65536u + 25u) / 50u;
    }
}

static void pal3_combat_initialize_state_timing(
    pal3_combatant_t *combatant, int is_ally
)
{
    u32 index;
    if (!combatant)
        return;
    for (index = 0u; index < PAL3_COMBAT_STATE_COUNT; ++index) {
        if ((combatant->status_mask & PAL3_COMBAT_STATE_BIT(index)) != 0u)
            pal3_combat_set_state_timing(0, combatant, index);
    }
    if (is_ally && pal3_combat_has_state(
            combatant, PAL3_COMBAT_STATE_REFLECTION
        ))
        combatant->status_remaining_actions[
            PAL3_COMBAT_STATE_REFLECTION
        ] = 3u;
}

static s32 pal3_combat_effective_stat(
    const pal3_combatant_t *combatant,
    s32 base_value,
    pal3_combat_state_t increase_state,
    pal3_combat_state_t decrease_state
)
{
    s32 adjustment;
    if (!combatant)
        return base_value;
    adjustment = base_value >= 0
        ? (base_value + 5) / 10
        : (base_value - 5) / 10;
    if (pal3_combat_has_state(combatant, increase_state))
        base_value += adjustment;
    if (pal3_combat_has_state(combatant, decrease_state))
        base_value -= adjustment;
    return base_value;
}

static void pal3_combat_clear_opposite_state(
    pal3_combatant_t *combatant, u32 state_index
)
{
    static const u8 opposites[13] = {
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        PAL3_COMBAT_STATE_ATTACK_DECREASE,
        PAL3_COMBAT_STATE_ATTACK_INCREASE,
        PAL3_COMBAT_STATE_DEFENSE_DECREASE,
        PAL3_COMBAT_STATE_DEFENSE_INCREASE,
        PAL3_COMBAT_STATE_LUCK_DECREASE,
        PAL3_COMBAT_STATE_LUCK_INCREASE,
        PAL3_COMBAT_STATE_SPEED_DECREASE,
        PAL3_COMBAT_STATE_SPEED_INCREASE
    };
    u8 opposite;
    if (!combatant || state_index >= 13u)
        return;
    opposite = opposites[state_index];
    if (opposite != 0xffu)
        pal3_combat_clear_state(combatant, opposite);
}

static void pal3_combat_clear_special_states(
    pal3_combatant_t *combatant
)
{
    u32 index;
    if (!combatant)
        return;
    /*
     * Retail 0x4F3EAF removes every one-based state 14..23 before
     * installing a new state from that same group.
     */
    for (index = PAL3_COMBAT_STATE_PARALYSIS;
         index <= PAL3_COMBAT_STATE_INVISIBLE;
         ++index)
        pal3_combat_clear_state(combatant, index);
}

static int pal3_combat_apply_state_impact(
    pal3_combat_t *combat,
    pal3_combatant_t *combatant,
    u32 state_index,
    u8 impact_type
)
{
    u32 bit;
    if (!combatant ||
        state_index >= PAL3_COMBAT_STATE_COUNT ||
        (impact_type != 1u && impact_type != 2u))
        return 0;
    bit = PAL3_COMBAT_STATE_BIT(state_index);
    /*
     * Retail 0x4F3E2B..0x4F3E40 makes one-based state 23 ("invisible")
     * a lock around the complete state entry: while it is active, neither
     * adding nor removing any other state is permitted.  Removing or
     * refreshing invisible itself remains valid.
     */
    if (state_index != PAL3_COMBAT_STATE_INVISIBLE &&
        pal3_combat_has_state(
            combatant, PAL3_COMBAT_STATE_INVISIBLE
        )) {
        return 0;
    }
    if (impact_type == 1u) {
        /* 0x4F3E46..0x4F3E66 permits only one of the five poisons. */
        if (state_index <= PAL3_COMBAT_STATE_POISON_EARTH &&
            (combatant->status_mask &
             PAL3_PERSISTENT_STATUS_MASK) != 0u) {
            return 0;
        }
        pal3_combat_clear_opposite_state(combatant, state_index);
        if (state_index >= PAL3_COMBAT_STATE_PARALYSIS &&
            state_index <= PAL3_COMBAT_STATE_INVISIBLE)
            pal3_combat_clear_special_states(combatant);
        combatant->status_mask |= bit;
        pal3_combat_set_state_timing(
            combat, combatant, state_index
        );
        if (state_index == PAL3_COMBAT_STATE_PARALYSIS ||
            state_index == PAL3_COMBAT_STATE_SLEEP ||
            state_index == PAL3_COMBAT_STATE_CHAOS ||
            state_index == PAL3_COMBAT_STATE_MADNESS) {
            combatant->casting = 0u;
            combatant->cast_ticks = 0u;
            combatant->cast_total_ticks = 0u;
        }
        if (state_index == PAL3_COMBAT_STATE_DYING &&
            combatant->hp > combatant->max_hp / 10)
            combatant->hp = combatant->max_hp / 10;
        if (state_index == PAL3_COMBAT_STATE_DEATH) {
            combatant->hp = 0;
            combatant->alive = 0u;
            combatant->time_gauge = 0u;
            combatant->casting = 0u;
            combatant->cast_ticks = 0u;
            combatant->cast_total_ticks = 0u;
        }
        return 1;
    }
    pal3_combat_clear_state(combatant, state_index);
    return 1;
}

static void pal3_combat_apply_skill_states(
    pal3_combat_t *combat,
    pal3_combatant_t *target,
    const pal3_combat_skill_disk_t *skill
)
{
    u32 index;
    if (!target || !skill)
        return;
    /* Retail 0x4EF50F..0x4EF591 scans one-based states 1..25. */
    for (index = 0u; index <= PAL3_COMBAT_STATE_DEATH; ++index)
        (void)pal3_combat_apply_state_impact(
            combat,
            target,
            index,
            skill->combat_state_impact_types[index]
        );
}

static u8 pal3_combat_item_state_impact(
    const pal3_game_item_disk_t *item, u32 state_index
)
{
    s16 value;
    if (!item || state_index > PAL3_COMBAT_STATE_DEATH)
        return 0u;
    /*
     * The item branch at 0x4EF513..0x4EF524 reads the signed state-value
     * words at item+0x2BC.  The parallel type bytes belong to equipment
     * proc eligibility and are not the consumable add/remove selector.
     */
    value = item->combat_state_impact_values[state_index];
    return value == 1 || value == 2 ? (u8)value : 0u;
}

static void pal3_combat_apply_item_states(
    pal3_combat_t *combat,
    pal3_combatant_t *target,
    const pal3_game_item_disk_t *item
)
{
    u32 index;
    if (!target || !item)
        return;
    for (index = 0u; index <= PAL3_COMBAT_STATE_DEATH; ++index)
        (void)pal3_combat_apply_state_impact(
            combat,
            target,
            index,
            pal3_combat_item_state_impact(item, index)
        );
}

static u32 pal3_combat_equipment_passive_state_mask(
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 member_index
)
{
    const pal3_party_member_state_t *member;
    u32 slot;
    if (!game || !assets ||
        member_index >= PAL3_PARTY_MEMBER_CAPACITY)
        return 0u;
    member = &game->party_members[member_index];
    for (slot = PAL3_EQUIPMENT_CLOTH;
         slot < PAL3_EQUIPMENT_SLOT_CAPACITY;
         ++slot) {
        const pal3_game_item_disk_t *item;
        if (!pal3_game_equipment_item_applicable(
                game, assets, member_index, (u8)slot,
                member->equipment_item_ids[slot]
            ))
            continue;
        item = pal3_asset_find_game_item(
            assets, member->equipment_item_ids[slot]
        );
        /*
         * The retail equipment refresh at 0x4EDF10 tests word
         * item+0x2EE, state-value slot 25, and enables the poison
         * resistance state for the whole battle when it is non-zero.
         */
        if (item && item->combat_state_impact_values[
                PAL3_COMBAT_STATE_POISON_RESIST
            ] != 0) {
            return PAL3_COMBAT_STATE_BIT(
                PAL3_COMBAT_STATE_POISON_RESIST
            );
        }
    }
    return 0u;
}

static int pal3_combatant_init(
    pal3_combatant_t *combatant,
    int is_ally,
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 actor_id,
    const pal3_party_member_state_t *party_member,
    u16 slot,
    const pal3_combat_position_disk_t *position,
    s16 facing_q15
)
{
    const pal3_combat_actor_disk_t *actor;
    u8 member_index = PAL3_PARTY_MEMBER_CAPACITY;
    u16 model_actor_id;
    if (!combatant || !assets || !position)
        return -1;
    actor = pal3_asset_find_combat_actor(assets, actor_id);
    if (!actor)
        return -2;
    model_actor_id = pal3_combat_model_actor_id(assets, actor);
    if (model_actor_id == 0u ||
        !pal3_asset_default_actor_clip(assets, model_actor_id))
        return -3;
    bda_memset(combatant, 0, sizeof(*combatant));
    combatant->protect_target = 0xffu;
    combatant->actor_id = actor_id;
    combatant->model_actor_id = model_actor_id;
    combatant->slot = slot;
    combatant->world_x_q16 = position->x_q16;
    combatant->world_z_q16 = position->z_q16;
    combatant->world_y = 0;
    combatant->facing_x_q15 = facing_q15;
    combatant->facing_z_q15 = facing_q15;
    if (party_member && party_member->actor_id == actor_id) {
        u32 index;
        for (index = 0u;
             game && index < PAL3_PARTY_MEMBER_CAPACITY;
             ++index) {
            if (&game->party_members[index] == party_member) {
                member_index = (u8)index;
                break;
            }
        }
        if (member_index >= PAL3_PARTY_MEMBER_CAPACITY)
            return -4;
        combatant->level_before = party_member->level != 0u
            ? party_member->level : 1u;
        combatant->reward_level = combatant->level_before;
        combatant->max_hp = pal3_game_party_attribute_effective(
            game, assets, member_index, 0u
        );
        combatant->max_sp = pal3_game_party_attribute_effective(
            game, assets, member_index, 1u
        );
        combatant->max_mp = pal3_game_party_attribute_effective(
            game, assets, member_index, 2u
        );
        combatant->hp = party_member->current_hp;
        combatant->sp = party_member->current_sp;
        combatant->mp = party_member->current_mp;
        if (combatant->hp < 0)
            combatant->hp = 0;
        if (combatant->hp > combatant->max_hp)
            combatant->hp = combatant->max_hp;
        if (combatant->sp < 0)
            combatant->sp = 0;
        if (combatant->sp > combatant->max_sp)
            combatant->sp = combatant->max_sp;
        if (combatant->mp < 0)
            combatant->mp = 0;
        if (combatant->mp > combatant->max_mp)
            combatant->mp = combatant->max_mp;
        combatant->attack = pal3_game_party_attribute_effective(
            game, assets, member_index, 3u
        );
        combatant->defense = pal3_game_party_attribute_effective(
            game, assets, member_index, 4u
        );
        combatant->speed = pal3_game_party_attribute_effective(
            game, assets, member_index, 5u
        );
        combatant->luck = pal3_game_party_attribute_effective(
            game, assets, member_index, 6u
        );
        {
            u32 element_index;
            for (element_index = 0u;
                 element_index < 5u;
                 ++element_index)
                combatant->element_attributes[element_index] =
                    pal3_game_party_attribute_effective(
                        game, assets, member_index,
                        (u8)(7u + element_index)
                    );
        }
        combatant->sp_saving_percentage = (s16)
            pal3_game_equipment_modifier(
                game, assets, member_index,
                PAL3_EQUIPMENT_SP_SAVING
            );
        combatant->mp_saving_percentage = (s16)
            pal3_game_equipment_modifier(
                game, assets, member_index,
                PAL3_EQUIPMENT_MP_SAVING
            );
        combatant->critical_amplification_percentage = (s16)
            pal3_game_equipment_modifier(
                game, assets, member_index,
                PAL3_EQUIPMENT_CRITICAL_AMPLIFICATION
            );
        combatant->special_success_rate = (s16)
            pal3_game_equipment_modifier(
                game, assets, member_index,
                PAL3_EQUIPMENT_SPECIAL_SUCCESS
            );
        {
            s32 combo = pal3_game_equipment_modifier(
                game, assets, member_index,
                PAL3_EQUIPMENT_COMBO_COUNT
            );
            combatant->combo_count = (u8)(
                combo < 0 ? 0 : combo > 255 ? 255 : combo
            );
        }
        combatant->status_mask =
            pal3_combat_state_mask_from_impacts(
                actor->combat_state_impact_types
            ) |
            (party_member->persistent_status_mask &
             PAL3_PERSISTENT_STATUS_MASK) |
            pal3_combat_equipment_passive_state_mask(
                game, assets, member_index
            );
        combatant->equipment_special_modifiers =
            pal3_game_equipment_special_modifiers(
                game, assets, member_index
            );
        /* Retail 0x4ED297 adds 20.0 to this battle's XP percentage slot. */
        combatant->field_experience_bonus =
            (game->field_effects_mask & PAL3_FIELD_EXPERIENCE) ? 20u : 0u;
        combatant->alive = combatant->hp > 0 ? 1u : 0u;
    } else {
        combatant->level_before = (u8)(
            actor->level < 1 ? 1 :
            actor->level > 255 ? 255 : actor->level
        );
        combatant->reward_level = combatant->level_before;
        combatant->hp = actor->hp > 0 ? actor->hp : 1;
        combatant->max_hp = combatant->hp;
        combatant->sp = actor->sp;
        combatant->max_sp = combatant->sp;
        combatant->mp = actor->mp;
        combatant->max_mp = combatant->mp;
        combatant->attack = actor->attack;
        combatant->defense = actor->defense;
        combatant->speed = actor->speed;
        combatant->luck = actor->luck;
        {
            u32 element_index;
            for (element_index = 0u;
                 element_index < 5u;
                 ++element_index)
                combatant->element_attributes[element_index] =
                    actor->element_attributes[element_index];
        }
        combatant->status_mask =
            pal3_combat_state_mask_from_impacts(
                actor->combat_state_impact_types
            );
        combatant->stealable_money_amount =
            actor->stealable_money_amount;
        combatant->stealable_item_id =
            actor->stealable_item_id;
        combatant->stealable_item_count =
            actor->stealable_item_count;
        combatant->escape_rate = actor->escape_rate;
        combatant->alive = 1u;
    }
    if (!combatant->alive) {
        combatant->status_mask |=
            PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_DEATH);
        combatant->motion = PAL3_COMBAT_MOTION_DEAD;
    }
    pal3_combat_initialize_state_timing(combatant, is_ally);
    return 0;
}

static u16 pal3_combat_load_enemy_clips(
    pal3_asset_bundle_t *assets,
    const pal3_combat_actor_disk_t *actor
)
{
    u16 model_actor_id = pal3_combat_model_actor_id(assets, actor);
    if (model_actor_id == 0u ||
        pal3_asset_bundle_load_actor_clip(
            assets, model_actor_id, "Z1"
        ) != PAL3_ASSET_OK)
        return 0u;
    return model_actor_id;
}

static void pal3_combat_begin_motion(
    pal3_combatant_t *combatant, pal3_combat_motion_t motion
)
{
    if (!combatant)
        return;
    combatant->motion = (u8)motion;
    combatant->action_ticks = 0u;
}

static void pal3_combat_tick_motion(pal3_combatant_t *combatant)
{
    if (!combatant)
        return;
    if (combatant->motion == PAL3_COMBAT_MOTION_IDLE &&
        combatant->action_ticks == 0xffffu)
        combatant->action_ticks = 0u;
    else if (combatant->action_ticks != 0xffffu)
        ++combatant->action_ticks;
    if (combatant->motion != PAL3_COMBAT_MOTION_IDLE &&
        combatant->motion != PAL3_COMBAT_MOTION_DEAD &&
        combatant->motion != PAL3_COMBAT_MOTION_VICTORY &&
        !(combatant->motion == PAL3_COMBAT_MOTION_CAST &&
          combatant->casting) &&
        combatant->action_ticks >= PAL3_COMBAT_MOTION_DURATION_TICKS) {
        combatant->motion = PAL3_COMBAT_MOTION_IDLE;
        combatant->action_ticks = 0u;
    }
}

static pal3_combat_motion_t pal3_combat_command_motion(
    pal3_combat_command_t command
)
{
    switch (command) {
    case PAL3_COMBAT_COMMAND_ATTACK:
        return PAL3_COMBAT_MOTION_ATTACK;
    case PAL3_COMBAT_COMMAND_SKILL:
        return PAL3_COMBAT_MOTION_CAST;
    case PAL3_COMBAT_COMMAND_ITEM:
        return PAL3_COMBAT_MOTION_ITEM;
    case PAL3_COMBAT_COMMAND_DEFEND:
        return PAL3_COMBAT_MOTION_DEFEND;
    case PAL3_COMBAT_COMMAND_FLEE:
        return PAL3_COMBAT_MOTION_FLEE;
    default:
        return PAL3_COMBAT_MOTION_IDLE;
    }
}

static void pal3_combat_ensure_motion_clip(
    pal3_asset_bundle_t *assets,
    const pal3_combatant_t *combatant,
    int is_ally
)
{
    const char *action;
    pal3_combat_motion_t motion;
    if (!assets || !combatant || combatant->model_actor_id == 0u)
        return;
    motion = combatant->alive
        ? (pal3_combat_motion_t)combatant->motion
        : PAL3_COMBAT_MOTION_DEAD;
    if (is_ally) {
        switch (motion) {
        case PAL3_COMBAT_MOTION_ATTACK:
            action = "Z01";
            break;
        case PAL3_COMBAT_MOTION_CAST:
            action = "Z06";
            break;
        case PAL3_COMBAT_MOTION_ITEM:
            action = "Z12";
            break;
        case PAL3_COMBAT_MOTION_HIT:
            action = "Z05";
            break;
        case PAL3_COMBAT_MOTION_DEFEND:
            action = "Z15";
            break;
        case PAL3_COMBAT_MOTION_FLEE:
            action = "Z20";
            break;
        case PAL3_COMBAT_MOTION_VICTORY:
            action = "Z19";
            break;
        case PAL3_COMBAT_MOTION_DEAD:
            action = "Z18";
            break;
        case PAL3_COMBAT_MOTION_IDLE:
        default:
            action =
                ((combatant->status_mask & PAL3_COMBAT_STATE_BIT(
                    PAL3_COMBAT_STATE_DYING
                 )) != 0u ||
                 (combatant->max_hp > 0 && combatant->hp > 0 &&
                  combatant->hp <= combatant->max_hp / 10))
                ? "Z17" : "Z04";
            break;
        }
        if (pal3_asset_bundle_load_actor_clip(
                assets, combatant->model_actor_id, action
            ) != PAL3_ASSET_OK &&
            motion == PAL3_COMBAT_MOTION_HIT) {
            (void)pal3_asset_bundle_load_actor_clip(
                assets, combatant->model_actor_id, "Z142"
            );
        }
        return;
    }
    action = motion == PAL3_COMBAT_MOTION_ATTACK
        ? "G"
        : (motion == PAL3_COMBAT_MOTION_CAST
            ? "X1"
            : ((motion == PAL3_COMBAT_MOTION_HIT ||
                motion == PAL3_COMBAT_MOTION_DEAD)
                ? "B" : "Z1"));
    if (pal3_asset_bundle_load_actor_clip(
            assets, combatant->model_actor_id, action
        ) == PAL3_ASSET_OK || motion != PAL3_COMBAT_MOTION_CAST)
        return;
    if (pal3_asset_bundle_load_actor_clip(
            assets, combatant->model_actor_id, "X2"
        ) == PAL3_ASSET_OK)
        return;
    if (pal3_asset_bundle_load_actor_clip(
            assets, combatant->model_actor_id, "X3"
        ) == PAL3_ASSET_OK)
        return;
    (void)pal3_asset_bundle_load_actor_clip(
        assets, combatant->model_actor_id, "G"
    );
}

static int pal3_combat_side_defeated(
    const pal3_combatant_t *combatants, u32 count
)
{
    u32 index;
    for (index = 0u; index < count; ++index) {
        if (combatants[index].alive)
            return 0;
    }
    return 1;
}

static u8 pal3_combat_alive_enemy_mask(const pal3_combat_t *combat)
{
    u32 index;
    u8 mask = 0u;
    for (index = 0u; index < combat->enemy_count; ++index) {
        if (combat->enemies[index].alive)
            mask |= (u8)(1u << index);
    }
    return mask;
}

static void pal3_combat_record_ally_kills(
    pal3_combat_t *combat,
    const pal3_asset_bundle_t *assets,
    u8 alive_before,
    u32 ally_index
)
{
    u32 index;
    u32 reward = 0u;
    u8 killed = 0u;
    for (index = 0u; index < combat->enemy_count; ++index) {
        const pal3_combat_actor_disk_t *actor;
        if (!(alive_before & (u8)(1u << index)) ||
            combat->enemies[index].alive)
            continue;
        killed = 1u;
        actor = pal3_asset_find_combat_actor(
            assets, combat->enemies[index].actor_id
        );
        if (actor && actor->experience > 0)
            reward += (u32)actor->experience;
    }
    if (!killed || ally_index >= combat->ally_count)
        return;
    for (index = 0u; index < combat->ally_count; ++index)
        combat->allies[index].reward_experience = 0u;
    combat->allies[ally_index].reward_experience = reward * 3u / 10u;
}

static int pal3_combat_transform_final_boss(
    pal3_combat_t *combat,
    const pal3_asset_bundle_t *assets
)
{
    u32 index;
    for (index = 0u; index < combat->enemy_count; ++index) {
        pal3_combatant_t *enemy = &combat->enemies[index];
        pal3_combat_position_disk_t position;
        u16 slot;
        if (enemy->alive || enemy->actor_id != 738u)
            continue;
        position.x_q16 = enemy->world_x_q16;
        position.z_q16 = enemy->world_z_q16;
        slot = enemy->slot;
        if (pal3_combatant_init(
                enemy, 0, 0, assets, 739u, 0, slot,
                &position, -23170
            ) != 0)
            return 0;
        pal3_log_u32(PAL3_LOG_COMBAT "BOSS_TRANSFORM=", 739u);
        return 1;
    }
    return 0;
}

static u8 pal3_combat_first_alive(
    const pal3_combatant_t *combatants, u32 count
)
{
    u32 index;
    for (index = 0u; index < count; ++index) {
        if (combatants[index].alive)
            return (u8)index;
    }
    return 0u;
}

static u8 pal3_combat_next_alive(
    const pal3_combatant_t *combatants,
    u32 count,
    u32 current,
    int direction
)
{
    u32 step;
    if (!combatants || count == 0u)
        return 0u;
    for (step = 1u; step <= count; ++step) {
        u32 index = direction < 0
            ? (current + count - (step % count)) % count
            : (current + step) % count;
        if (combatants[index].alive)
            return (u8)index;
    }
    return (u8)current;
}

/* Fit complete idle loops at occupied retail formation positions. Individual
 * camera-space corners retain the correlation between height and depth;
 * fitting one combined 3D box needlessly makes all the characters tiny. */
static u32 pal3_combat_camera_points(
    const pal3_game_t *game, const pal3_asset_bundle_t *assets,
    u16 model, const pal3_combatant_t *actor, int ally, s32 points[][3], u32 count)
{
    const pal3_actor_asset_t *clip = pal3_asset_find_actor_clip(
        assets, model, ally ? "Z04" : "Z1");
    const pal3_combat_position_disk_t *positions = ally
        ? assets->combat.formation->ally : assets->combat.formation->enemy;
    s32 low[3] = {-24, 0, -24}, high[3] = {24, 160, 24};
    s32 fx=actor->facing_x_q15,fz=actor->facing_z_q15;
    u32 slot=actor->slot;
    u32 i, axis, corner;
    if (slot>=PAL3_FORMATION_POSITION_COUNT)return count;
    if (!clip) clip = pal3_asset_default_actor_clip(assets, model);
    if (clip && clip->info && clip->frames &&
        clip->info->vertex_count && clip->info->frame_count) {
        low[0]=low[1]=low[2]=32767;
        high[0]=high[1]=high[2]=-32768;
        for (i=0u; i<clip->info->vertex_count*clip->info->frame_count; ++i) {
            const pal3_vec3_disk_t *v=&clip->frames[i];
            const s32 p[3]={v->x,v->y,v->z};
            for (axis=0u;axis<3u;++axis) {
                if (p[axis]<low[axis]) low[axis]=p[axis];
                if (p[axis]>high[axis]) high[axis]=p[axis];
            }
        }
        /* Target/feedback anchors follow the real head, not a 160-unit
         * placeholder taller than most actors on the H1. */
        high[1]+=8;
        if (low[1]>0) low[1]=0;
    }
    for (axis=0u;axis<3u;++axis) { low[axis]-=4;high[axis]+=4; }
    /* Fit this occupied slot only; empty positions must not zoom a
     * one-on-one fight out to the full six-position formation. */
    {
        for (corner=0u;corner<8u;++corner) {
            s32 x=corner&1u?high[0]:low[0];
            s32 y=corner&2u?high[1]:low[1];
            s32 z=corner&4u?high[2]:low[2];
            s32 wx=(positions[slot].x_q16>>16)+(x*fz+z*fx)/32768;
            s32 wz=(positions[slot].z_q16>>16)+(-x*fx+z*fz)/32768;
            wx-=game->camera_eye_x_q16>>16;
            y-=game->camera_eye_y_q16>>16;
            wz-=game->camera_eye_z_q16>>16;
            points[count][0]=pal3_div_s64_s32(
                (long long)wx*game->camera_right_x_q15+
                (long long)y*game->camera_right_y_q15+
                (long long)wz*game->camera_right_z_q15,32768);
            points[count][1]=pal3_div_s64_s32(
                (long long)wx*game->camera_up_x_q15+
                (long long)y*game->camera_up_y_q15+
                (long long)wz*game->camera_up_z_q15,32768);
            points[count][2]=pal3_div_s64_s32(
                (long long)wx*game->camera_forward_x_q15+
                (long long)y*game->camera_forward_y_q15+
                (long long)wz*game->camera_forward_z_q15,32768);
            ++count;
        }
    }
    return count;
}

/* Intersect the permissible projection centres for every corner. Projection,
 * culling, effects and touch picking all use this same overview focal length. */
static int pal3_combat_camera_fit(
    const s32 points[][3], u32 count, s32 focal, s32 center[2])
{
    s32 low_x=-32768,low_y=-32768,high_x=32767,high_y=32767;
    const s32 left=124*(s32)PAL3_LOGICAL_WIDTH/480;
    const s32 right=468*(s32)PAL3_LOGICAL_WIDTH/480;
    const s32 top=56*(s32)PAL3_LOGICAL_HEIGHT/272;
    const s32 bottom=216*(s32)PAL3_LOGICAL_HEIGHT/272;
    u32 i;
    for (i=0u;i<count;++i) {
        s32 z=points[i][2];
        s32 a,b,c,d;
        if (z<=32) return 0;
        a=left-points[i][0]*focal/z;
        b=right-points[i][0]*focal/z;
        c=top+points[i][1]*focal/z;
        d=bottom+points[i][1]*focal/z;
        if (a>low_x) low_x=a;
        if (b<high_x) high_x=b;
        if (c>low_y) low_y=c;
        if (d<high_y) high_y=d;
        if (low_x>high_x || low_y>high_y) return 0;
    }
    center[0]=(low_x+high_x)/2;
    center[1]=(low_y+high_y)/2;
    return 1;
}

s32 pal3_game_combat_head_height(const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *actor)
{
    const pal3_actor_asset_t *clip;
    s32 height=96;
    if (!assets || !actor)return height;
    clip=pal3_asset_find_actor_clip(assets,actor->model_actor_id,"Z04");
    if (!clip)clip=pal3_asset_find_actor_clip(assets,actor->model_actor_id,"Z1");
    if (!clip)clip=pal3_asset_default_actor_clip(assets,actor->model_actor_id);
    if (!clip || !clip->info || !clip->frames)return height;
#if PAL3_ACTOR_LOD
    height=clip->lod_high[1];
#else
    height=0;
    for (u32 i=0u;i<clip->info->frame_count*clip->info->vertex_count;++i)
        if (clip->frames[i].y>height)height=clip->frames[i].y;
#endif
    return height>16 ? height+8 : 24;
}

static u32 pal3_combat_roster_key(const pal3_combat_t *combat)
{
    u32 key=2166136261u;
    for (u32 side=0u;side<2u;++side) {
        const pal3_combatant_t *actors=side ? combat->enemies:combat->allies;
        u32 count=side ? combat->enemy_count:combat->ally_count;
        key=(key^count)*16777619u;
        for (u32 i=0u;i<count;++i) {
            key=(key^actors[i].model_actor_id)*16777619u;
            key=(key^actors[i].slot)*16777619u;
        }
    }
    return key;
}

static void pal3_combat_set_camera(pal3_game_t *game,
    const pal3_asset_bundle_t *assets)
{
    s32 points[(PAL3_COMBAT_ALLY_CAPACITY+PAL3_COMBAT_ENEMY_CAPACITY+1u)*
        8u][3];
    s32 center[2],candidate[2];
    s32 low=1,high,best=1;
    u32 count=0u,i;
    int second_form=0;
    if (!game) return;
    game->camera_eye_x_q16 = -70 * 65536;
    game->camera_eye_y_q16 = 337 * 65536;
    game->camera_eye_z_q16 = -534 * 65536;
    game->camera_right_x_q15 = 32487;
    game->camera_right_y_q15 = 0;
    game->camera_right_z_q15 = -4286;
    game->camera_up_x_q15 = 2274;
    game->camera_up_y_q15 = 27775;
    game->camera_up_z_q15 = 17237;
    game->camera_forward_x_q15 = 3633;
    game->camera_forward_y_q15 = -17387;
    game->camera_forward_z_q15 = 27536;
    game->camera_mode = PAL3_CAMERA_SCRIPT;
    if (!assets || !assets->scene.info || !assets->combat.formation) return;
    for (i=0u;i<game->combat.ally_count;++i)
        count=pal3_combat_camera_points(game,assets,
            game->combat.allies[i].model_actor_id,&game->combat.allies[i],1,points,count);
    for (i=0u;i<game->combat.enemy_count;++i) {
        const pal3_combatant_t *enemy=&game->combat.enemies[i];
        count=pal3_combat_camera_points(game,assets,
            enemy->model_actor_id,enemy,0,points,count);
        if (enemy->actor_id==738u && !second_form) {
            const pal3_combat_actor_disk_t *form=pal3_asset_find_combat_actor(assets,739u);
            u16 model=pal3_combat_model_actor_id(assets,form);
            if (model) count=pal3_combat_camera_points(game,assets,model,enemy,0,points,count);
            second_form=1;
        }
    }
    if (!count) return;
    /* A huge dolly through Z08's enclosing sky shell obscures the actors.
     * Keep the overview inside the arena and fit its lens independently of
     * field exploration and the authored combo camera timelines. */
    high=pal3_scene_focal_length(assets->scene.info);
    while (low<=high) {
        s32 focal=(low+high)/2;
        if (pal3_combat_camera_fit(points,count,focal,candidate)) {
            best=focal;low=focal+1;
        } else high=focal-1;
    }
    /* Leave a guard for integer-rounded axes and animation extrema. */
    if (best>8) best-=8;
    if (!pal3_combat_camera_fit(points,count,best,center)) return;
    game->combat.overview_focal_length=(u16)best;
    game->combat.overview_center_x=(s16)center[0];
    game->combat.overview_center_y=(s16)center[1];
    game->combat_overview_roster=pal3_combat_roster_key(&game->combat);
}

int pal3_game_combat_begin(
    pal3_game_t *game, pal3_asset_bundle_t *assets
)
{
    static const u32 party_actor_ids[
        PAL3_COMBAT_ALLY_CAPACITY
    ] = {
        101u, 104u, 107u, 106u, 102u
    };
    pal3_combat_t *combat;
    const pal3_combat_formation_disk_t *formation;
    pal3_asset_result_t scene_result;
    u32 party_index;
    u32 monster_index;
    if (!game || !assets || !game->combat_pending)
        return -1;
#if !PAL3_DEFER_COMBO_DATA
    formation = assets->combat.formation;
    if (!formation)
        return -1;
#endif
    combat = &game->combat;
    bda_memset(combat, 0, sizeof(*combat));
    combat->max_round = game->combat_max_round;
    combat->unbeatable = game->combat_unbeatable;
    combat->no_game_over = game->combat_no_game_over;
    combat->flee_disabled = game->combat_flee_disabled;
    pal3_camera_state_save(game, &combat->saved_camera);
    scene_result = pal3_asset_bundle_enter_combat_scene(
        assets, "Z08"
    );
    if (scene_result != PAL3_ASSET_OK)
        return -(100 + (int)scene_result);
#if PAL3_DEFER_COMBO_DATA
    /* enter may replace the compact core allocation; acquire after ensure. */
    formation=assets->combat.formation;
    if(!formation)goto fail;
#endif
    for (party_index = 0u;
         party_index < PAL3_COMBAT_ALLY_CAPACITY;
         ++party_index) {
        u32 actor_id = party_actor_ids[party_index];
        const pal3_combat_actor_disk_t *actor;
        const pal3_party_member_state_t *member;
        u16 model_actor_id;
        u8 slot;
        const pal3_combat_position_disk_t *position;
        if (!pal3_game_actor_in_team(game, actor_id))
            continue;
        actor = pal3_asset_find_combat_actor(assets, actor_id);
        model_actor_id = pal3_combat_model_actor_id(
            assets, actor
        );
        if (!actor || model_actor_id == 0u)
            goto fail;
        if (!pal3_asset_default_actor_clip(
                assets, model_actor_id
            ) &&
            pal3_asset_bundle_load_actor_clip(
                assets,
                model_actor_id,
                model_actor_id == 106u ? "Z04" : "J01"
            ) != PAL3_ASSET_OK)
            goto fail;
        (void)pal3_asset_bundle_load_actor_clip(
            assets,
            model_actor_id,
            "Z04"
        );
        (void)pal3_asset_bundle_load_actor_clip(
            assets, model_actor_id, "Z17"
        );
        (void)pal3_asset_bundle_load_actor_clip(
            assets, model_actor_id, "Z18"
        );
        member = pal3_game_party_member_const(game, actor_id);
        if (!member ||
            member->formation_slot >=
                PAL3_FORMATION_POSITION_COUNT)
            goto fail;
        slot = member->formation_slot;
        position = &formation->ally[slot];
        if (pal3_combatant_init(
                &combat->allies[combat->ally_count],
                1,
                game,
                assets,
                actor_id,
                member,
                slot,
                position,
                23170
            ) != 0)
            goto fail;
        combat->ui_member_before[combat->ally_count]=*member;
        ++combat->ally_count;
    }
    if (pal3_combat_side_defeated(
            combat->allies, combat->ally_count
        ))
        goto fail;
    for (monster_index = 0u;
         monster_index < PAL3_COMBAT_ENEMY_CAPACITY;
         ++monster_index) {
        u32 actor_id = game->combat_monster_ids[monster_index];
        const pal3_combat_actor_disk_t *actor;
        u16 model_actor_id;
        if (actor_id == 0u)
            continue;
        actor = pal3_asset_find_combat_actor(assets, actor_id);
        model_actor_id = pal3_combat_load_enemy_clips(
            assets, actor
        );
        if (!actor || model_actor_id == 0u)
            goto fail;
        if (actor_id == 738u &&
            pal3_combat_load_enemy_clips(
                assets,
                pal3_asset_find_combat_actor(assets, 739u)
            ) == 0u)
            goto fail;
        if (combat->enemy_count >= PAL3_COMBAT_ENEMY_CAPACITY ||
            pal3_combatant_init(
                &combat->enemies[combat->enemy_count],
                0,
                game,
                assets,
                actor_id,
                0,
                (u16)monster_index,
                &formation->enemy[monster_index],
                -23170
            ) != 0)
            goto fail;
        ++combat->enemy_count;
    }
    if (combat->enemy_count == 0u)
        goto fail;
    combat->rng_state = game->logic_ticks ^ 0x50414c33u;
    for (monster_index = 0u;
         monster_index < combat->enemy_count;
         ++monster_index) {
        combat->rng_state ^=
            combat->enemies[monster_index].actor_id;
        combat->rng_state *= 16777619u;
    }
    if (combat->rng_state == 0u)
        combat->rng_state = 0x6d2b79f5u;
    combat->active = 1u;
    combat->phase = PAL3_COMBAT_PHASE_TIME;
    combat->selected_enemy = pal3_combat_first_alive(
        combat->enemies, combat->enemy_count
    );
    combat->command_ally_index = pal3_combat_first_alive(
        combat->allies, combat->ally_count
    );
    combat->round = 1u;
    game->combat_max_round = 0u;
    game->combat_unbeatable = 0u;
    game->combat_no_game_over = 0u;
    game->combat_flee_disabled = 0u;
    game->fade_alpha = 0u;
    game->fade_start_alpha = 0u;
    game->fade_target_alpha = 0u;
    game->fade_elapsed_ticks = 0u;
    game->fade_duration_ticks = 0u;
    pal3_combat_set_camera(game,assets);
    pal3_log_text("COMBAT=BEGIN");
    pal3_log_u32(PAL3_LOG_COMBAT "ALLIES=", combat->ally_count);
    pal3_log_u32(PAL3_LOG_COMBAT "ENEMIES=", combat->enemy_count);
    pal3_log_flush();
    return 0;

fail:
    (void)pal3_asset_bundle_exit_combat_scene(assets);
    pal3_camera_state_restore(game, &combat->saved_camera);
    bda_memset(combat, 0, sizeof(*combat));
    return -2;
}

static s32 pal3_combat_round_ratio_nearest_even(
    long long numerator, s32 denominator
)
{
    s32 quotient;
    long long remainder;
    long long magnitude;
    if (denominator <= 0)
        return 0;
    quotient = pal3_div_s64_s32(numerator, denominator);
    remainder = numerator - (long long)quotient * denominator;
    magnitude = remainder < 0 ? -remainder : remainder;
    if (magnitude * 2 > denominator ||
        (magnitude * 2 == denominator && quotient % 2 != 0))
        quotient += numerator < 0 ? -1 : 1;
    return quotient;
}

static int pal3_combat_normal_attack_is_area(u32 mode_id)
{
    switch (mode_id) {
    case 916u:
    case 917u:
    case 918u:
    case 919u:
    case 920u:
    case 921u:
    case 922u:
    case 923u:
    case 926u:
    case 927u:
    case 928u:
        return 1;
    default:
        return 0;
    }
}

static s32 pal3_combat_normal_attack_element_relation(
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *attacker,
    const pal3_combatant_t *target
)
{
    static const u8 element_overcomes[PAL3_ELEMENT_COUNT] = {
        PAL3_ELEMENT_FIRE,
        PAL3_ELEMENT_THUNDER,
        PAL3_ELEMENT_EARTH,
        PAL3_ELEMENT_WIND,
        PAL3_ELEMENT_WATER
    };
    static const u8 element_overcome_by[PAL3_ELEMENT_COUNT] = {
        PAL3_ELEMENT_EARTH,
        PAL3_ELEMENT_WATER,
        PAL3_ELEMENT_THUNDER,
        PAL3_ELEMENT_FIRE,
        PAL3_ELEMENT_WIND
    };
    const pal3_combat_actor_disk_t *actor;
    u32 primary;
    s32 relation = 0;
    if (!assets || !attacker || !target)
        return 0;
    actor = pal3_asset_find_combat_actor(assets, attacker->actor_id);
    if (!actor)
        return 0;
    for (primary = 0u; primary < PAL3_ELEMENT_COUNT; ++primary) {
        if (actor->element_attributes[primary] != 0)
            break;
    }
    if (primary >= PAL3_ELEMENT_COUNT)
        return 0;
    if (target->element_attributes[element_overcome_by[primary]] != 0)
        ++relation;
    if (target->element_attributes[element_overcomes[primary]] != 0)
        --relation;
    return relation;
}

static s32 pal3_combat_normal_attack_delta(
    pal3_combat_t *combat,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *attacker,
    const pal3_combatant_t *target
)
{
    const pal3_combat_actor_disk_t *actor;
    s32 attack;
    s32 defense;
    s32 result;
    s32 spread;
    s32 percentage;
    s32 relation;
    u32 level;
    u32 offset;
    if (!combat || !attacker || !target)
        return 0;
    attack = pal3_combat_effective_stat(
        attacker,
        attacker->attack,
        PAL3_COMBAT_STATE_ATTACK_INCREASE,
        PAL3_COMBAT_STATE_ATTACK_DECREASE
    );
    defense = pal3_combat_effective_stat(
        target,
        target->defense,
        PAL3_COMBAT_STATE_DEFENSE_INCREASE,
        PAL3_COMBAT_STATE_DEFENSE_DECREASE
    );
    level = attacker->level_before != 0u
        ? attacker->level_before : 1u;
    /*
     * Retail v1.04 0x4F98B0(case 7):
     *   -(attack-defense)*(1+level*0.005), rounded to nearest-even.
     */
    result = -pal3_combat_round_ratio_nearest_even(
        ((long long)attack - (long long)defense) * (200u + level), 200
    );
    spread = pal3_abs_s32(
        pal3_combat_round_ratio_nearest_even(result, 10)
    );
    if (spread != 0) {
        offset = pal3_combat_random_15(combat) % (u32)spread;
        if ((pal3_combat_random_15(combat) & 1023u) >= 512u)
            result += (s32)offset;
        else
            result -= (s32)offset;
    }
    actor = pal3_asset_find_combat_actor(assets, attacker->actor_id);
    if (actor && pal3_combat_normal_attack_is_area(
            actor->normal_attack_mode_id
        )) {
        offset = pal3_combat_random_15(combat) % 5u;
        percentage = (pal3_combat_random_15(combat) & 1023u) >= 512u
            ? 100 + (s32)offset
            : 100 - (s32)offset;
        result = pal3_div_s64_s32(
            (long long)(percentage - 45) * result, 100
        );
    }
    relation = pal3_combat_normal_attack_element_relation(
        assets, attacker, target
    );
    return pal3_combat_round_ratio_nearest_even(
        (long long)result * (100 - relation * 5), 100
    );
}

static void pal3_combat_apply_damage(
    pal3_combatant_t *target, s32 damage
)
{
    if (!target || !target->alive)
        return;
    /* Retail 0x4F2CDA rejects every HP write while “隐” is active. */
    if (pal3_combat_has_state(
            target, PAL3_COMBAT_STATE_INVISIBLE
        ))
        return;
    if (damage < 1)
        damage = 1;
    /* Retail HP application removes one-based state 17 on damage. */
    if (pal3_combat_has_state(target, PAL3_COMBAT_STATE_SLEEP))
        pal3_combat_clear_state(target, PAL3_COMBAT_STATE_SLEEP);
    target->hp -= damage;
    if (target->hp <= 0) {
        target->hp = 0;
        target->alive = 0u;
        target->status_mask |=
            PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_DEATH);
        target->time_gauge = 0u;
        target->casting = 0u;
        target->cast_ticks = 0u;
        target->cast_total_ticks = 0u;
    }
}

static int pal3_combat_basic_attack_blocked(
    const pal3_combatant_t *target
)
{
    return pal3_combat_has_state(
            target, PAL3_COMBAT_STATE_WALL
        ) || pal3_combat_has_state(
            target, PAL3_COMBAT_STATE_INVISIBLE
        );
}

static s32 pal3_combat_basic_attack_damage(
    pal3_combat_t *combat,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *attacker,
    const pal3_combatant_t *target,
    u32 combo_count
)
{
    s32 delta = pal3_combat_normal_attack_delta(
        combat, assets, attacker, target
    );
    s32 damage;
    if (combo_count > 1u)
        delta /= (s32)combo_count;
    /* Retail 0x4EF7E0 doubles the signed result under “狂”. */
    if (pal3_combat_has_state(
            attacker, PAL3_COMBAT_STATE_MADNESS
        )) {
        if (delta < -1073741823)
            delta = -2147483647;
        else if (delta > 1073741823)
            delta = 2147483647;
        else
            delta *= 2;
    }
    if (delta >= 0)
        damage = (s32)(pal3_combat_random_15(combat) % 5u + 1u);
    else
        damage = -delta;
    /* Defend is a compact-runtime command state outside retail case 7. */
    if (target && target->defending)
        damage = (damage + 1) / 2;
    return damage > 0 ? damage : 1;
}

static int pal3_combat_action_blocked(
    const pal3_combatant_t *combatant
)
{
    return pal3_combat_has_state(
            combatant, PAL3_COMBAT_STATE_PARALYSIS
        ) ||
        pal3_combat_has_state(
            combatant, PAL3_COMBAT_STATE_SLEEP
        );
}

static void pal3_combat_tick_states(
    pal3_combatant_t *combatant
)
{
    u32 index;
    if (!combatant)
        return;
    /* Retail 0x4F48C0 advances states 1..23 after this actor acts. */
    for (index = PAL3_COMBAT_STATE_POISON_WIND;
         index <= PAL3_COMBAT_STATE_INVISIBLE;
         ++index) {
        u16 *delay;
        u16 *remaining;
        s32 damage = 0;
        if ((combatant->status_mask &
             PAL3_COMBAT_STATE_BIT(index)) == 0u)
            continue;
        delay = &combatant->status_delay_actions[index];
        remaining = &combatant->status_remaining_actions[index];
        if (*delay != 0u) {
            --*delay;
            continue;
        }
        if (*remaining == 0u) {
            pal3_combat_clear_state(combatant, index);
            continue;
        }
        if (index == PAL3_COMBAT_STATE_POISON_WIND)
            damage = (combatant->max_hp / 4) * 3 +
                ((combatant->max_hp % 4) * 3) / 4;
        else if (index == PAL3_COMBAT_STATE_POISON_THUNDER)
            damage = combatant->max_hp / 2;
        else if (index == PAL3_COMBAT_STATE_POISON_WATER)
            damage = combatant->hp / 2;
        else if (index == PAL3_COMBAT_STATE_POISON_FIRE)
            damage = combatant->max_hp / 20;
        else if (index == PAL3_COMBAT_STATE_POISON_EARTH) {
            u32 scaled = combatant->earth_poison_damage_q16;
            damage = scaled >= 0xffff8000u
                ? 65536 : (s32)((scaled + 32768u) >> 16u);
            combatant->earth_poison_damage_q16 =
                scaled <= 0x55555555u
                    ? (scaled * 3u + 1u) / 2u
                    : 0xffffffffu;
        }
        if (damage > 0 && combatant->alive)
            pal3_combat_apply_damage(combatant, damage);
        --*remaining;
        if (*remaining == 0u)
            pal3_combat_clear_state(combatant, index);
    }
}

static void pal3_combat_tick_gu(pal3_combat_t *combat,
    pal3_combatant_t *target)
{
    u32 i;
    s32 amount;
    if (!combat || !target || !target->gu_turn) return;
    if (target->gu_turn > 3u) { target->gu_turn = 0u; return; }
    /* Retail 0x4ECB9B: after the affected actor's own turn, drain its
     * max HP by 5%, 10%, then 15%. The fixed recipient is Zi Xuan,
     * even when confusion selected a friendly target. Recasting resets. */
    amount = (s32)((long long)target->max_hp * target->gu_turn / 20);
    ++target->gu_turn;
    if (amount <= 0) return;
    pal3_combat_apply_damage(target, amount);
    for (i = 0u; i < combat->ally_count; ++i) {
        pal3_combatant_t *recipient = &combat->allies[i];
        if (recipient->actor_id != 107u || !recipient->alive ||
            pal3_combat_has_state(recipient, PAL3_COMBAT_STATE_INVISIBLE))
            continue;
        /* 0x4ECC2C heals the nominal amount, not the capped HP loss. */
        if (amount > recipient->max_hp - recipient->hp)
            recipient->hp = recipient->max_hp;
        else recipient->hp += amount;
        break;
    }
}

static u16 pal3_combat_time_step(s32 speed)
{
    u32 step;
    if (speed < 1)
        speed = 1;
    step = (u32)speed * 10u;
    return (u16)(
        step > PAL3_COMBAT_TIME_READY
            ? PAL3_COMBAT_TIME_READY : step
    );
}

static void pal3_combat_clear_ally_command(
    pal3_combat_t *combat, u32 ally_index
)
{
    if (!combat || ally_index >= PAL3_COMBAT_ALLY_CAPACITY)
        return;
    combat->ally_commands[ally_index] =
        PAL3_COMBAT_COMMAND_NONE;
    combat->ally_targets[ally_index] = 0u;
    combat->ally_skill_ids[ally_index] = 0u;
    combat->ally_item_ids[ally_index] = 0u;
}

static void pal3_combat_interrupt_ally_cast(
    pal3_combat_t *combat,
    u32 ally_index,
    int was_casting
)
{
    pal3_combatant_t *ally;
    if (!combat || !was_casting ||
        ally_index >= combat->ally_count)
        return;
    ally = &combat->allies[ally_index];
    ally->casting = 0u;
    ally->cast_ticks = 0u;
    ally->cast_total_ticks = 0u;
    ally->time_gauge = ally->alive
        ? PAL3_COMBAT_TIME_READY / 2u : 0u;
    pal3_combat_begin_motion(ally, PAL3_COMBAT_MOTION_IDLE);
    pal3_combat_clear_ally_command(combat, ally_index);
}

static void pal3_combat_add_loot(
    pal3_combat_t *combat, u32 item_id, s32 item_count
)
{
    u32 index;
    u32 count;
    if (!combat || item_id == 0u || item_count <= 0)
        return;
    count = (u32)item_count;
    for (index = 0u; index < combat->loot_count; ++index) {
        u32 total;
        if (combat->loot_item_ids[index] != item_id)
            continue;
        total = (u32)combat->loot_item_counts[index] + count;
        combat->loot_item_counts[index] = (u16)(
            total > 0xffffu ? 0xffffu : total
        );
        return;
    }
    if (combat->loot_count >= PAL3_COMBAT_LOOT_CAPACITY) {
        return;
    }
    index = combat->loot_count++;
    combat->loot_item_ids[index] = item_id;
    combat->loot_item_counts[index] = (u16)(
        count > 0xffffu ? 0xffffu : count
    );
}

static u32 pal3_combat_experience_after_reward(
    u32 experience, u32 reward
)
{
    if (experience > 0xffffffffu - reward)
        return 0xffffffffu;
    return experience + reward;
}

static u32 pal3_combat_reward_with_percentage(
    u32 reward, u32 percentage
)
{
    u32 fractional = (reward % 100u) * percentage;
    u32 bonus = reward / 100u * percentage + fractional / 100u;
    fractional %= 100u;
    if (fractional > 50u ||
        (fractional == 50u && ((reward + bonus) & 1u)))
        ++bonus;
    return pal3_combat_experience_after_reward(reward, bonus);
}

static u8 pal3_combat_reward_level(
    const pal3_asset_bundle_t *assets,
    const pal3_party_member_state_t *member,
    u32 experience
)
{
    u8 level;
    if (!assets || !member)
        return 1u;
    level = pal3_asset_combat_level_for_experience(
        assets, experience
    );
    if (member->level > level)
        level = member->level;
    return level;
}

static void pal3_combat_collect_enemy_reward(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *enemy
)
{
    const pal3_combat_actor_disk_t *actor;
    if (!combat || !game || !assets || !enemy || enemy->escaped)
        return;
    actor = pal3_asset_find_combat_actor(assets, enemy->actor_id);
    if (!actor)
        return;
    if (actor->actor_type != 0u) {
        u32 actor_index = (u32)(actor - assets->combat.actors);
        if (actor_index < PAL3_JUSTICE_BOOK_ENTRY_CAPACITY)
            game->justice_book_entries[actor_index / 16u] |=
                (u16)(1u << (actor_index % 16u));
    }
    combat->earned_experience += (u32)(
        actor->experience > 0 ? actor->experience : 0
    );
    combat->earned_money += actor->money_when_killed;
    if (pal3_asset_find_game_item(assets, actor->normal_loot))
        pal3_combat_add_loot(
            combat, actor->normal_loot, actor->normal_loot_count
        );
}

static void pal3_combat_begin_victory(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    int grant_rewards
)
{
    u32 index;
    u32 survivor_count = 0u;
    u32 level_up_count = 0u;
    if (!combat || !game || !assets)
        return;
    combat->phase = PAL3_COMBAT_PHASE_VICTORY;
    combat->phase_ticks = 45u;
    for (index = 0u; index < combat->ally_count; ++index) {
        if (combat->allies[index].alive)
            pal3_combat_begin_motion(
                &combat->allies[index],
                PAL3_COMBAT_MOTION_VICTORY
            );
    }
    if (grant_rewards) {
        for (index = 0u; index < combat->enemy_count; ++index)
            pal3_combat_collect_enemy_reward(
                combat, game, assets, &combat->enemies[index]
            );
        {
            u32 money_units = 0u;
            for (index = 0u; index < combat->ally_count; ++index)
                money_units +=
                    (combat->allies[index].equipment_special_modifiers >>
                     4u) & 3u;
            combat->earned_money =
                pal3_combat_reward_with_percentage(
                    combat->earned_money, money_units * 5u
                );
        }
    } else {
        /*
         * CombatMaxRound completes the scripted fight successfully but
         * does not grant combat rewards.  Kill-credit experience is
         * accumulated before this boundary, so clear every reward source
         * here instead of merely skipping the enemy-table collection.
         */
        combat->earned_experience = 0u;
        combat->earned_money = 0u;
        combat->loot_count = 0u;
        for (index = 0u; index < combat->ally_count; ++index)
            combat->allies[index].reward_experience = 0u;
    }
    pal3_log_text("COMBAT=VICTORY");
    pal3_log_u32(
        PAL3_LOG_COMBAT "EXPERIENCE=", combat->earned_experience
    );
    pal3_log_u32(PAL3_LOG_COMBAT "MONEY=", combat->earned_money);
    pal3_log_u32(PAL3_LOG_COMBAT "LOOT_COUNT=", combat->loot_count);
    for (index = 0u; index < combat->ally_count; ++index) {
        if (combat->allies[index].alive)
            ++survivor_count;
    }
    for (index = 0u; index < combat->ally_count; ++index) {
        pal3_combatant_t *ally = &combat->allies[index];
        const pal3_party_member_state_t *member =
            pal3_game_party_member_const(game, ally->actor_id);
        u32 experience;
        u32 reward = ally->reward_experience;
        if (!member)
            continue;
        if (ally->alive && survivor_count != 0u)
            reward = pal3_combat_experience_after_reward(
                reward, combat->earned_experience / survivor_count
            );
        else
            reward = 0u;
        ally->reward_experience = pal3_combat_reward_with_percentage(
            reward,
            (ally->equipment_special_modifiers & 15u) * 5u +
                ally->field_experience_bonus
        );
        experience = pal3_combat_experience_after_reward(
            member->experience, ally->reward_experience
        );
        ally->level_before = member->level != 0u
            ? member->level : 1u;
        ally->reward_level = pal3_combat_reward_level(
            assets, member, experience
        );
        if (ally->reward_level > ally->level_before)
            ++level_up_count;
    }
    combat->result_page = 0u;
    combat->result_page_count = (u8)(
        1u +
        (level_up_count != 0u ? 1u : 0u) +
        (combat->loot_count + 3u) / 4u
    );
#ifdef H1PAL3_NATIVE
    combat->result_page_count=(u8)pal3_game_combat_result_pages(game,assets);
#endif
}

int pal3_game_combat_result_preview(const pal3_game_t *g,
    const pal3_asset_bundle_t *a,u32 index,pal3_party_member_state_t *result)
{
    const pal3_combatant_t *ally;const pal3_party_member_state_t *member;u8 level;
    if(!g || !a || !result || index>=g->combat.ally_count)return 0;
    ally=&g->combat.allies[index];member=pal3_game_party_member_const(g,ally->actor_id);if(!member)return 0;
    *result=*member;result->current_hp=ally->hp;result->current_sp=ally->sp;result->current_mp=ally->mp;
    result->experience=pal3_combat_experience_after_reward(member->experience,ally->reward_experience);
    level=pal3_combat_reward_level(a,member,result->experience);
    pal3_game_apply_level_growth(result,(u32)(member-g->party_members),level,a);
    return 1;
}
int pal3_game_combat_result_stats(const pal3_game_t *g,const pal3_asset_bundle_t *a,u32 index,s32 out[7])
{
    pal3_party_member_state_t preview;const pal3_party_member_state_t *member;u32 i;
    if(!pal3_game_combat_result_preview(g,a,index,&preview))return 0;
    member=pal3_game_party_member_const(g,preview.actor_id);
    for(i=0;i<7u;++i)out[i]=pal3_party_attribute_effective_member(g,a,(u8)(member-g->party_members),(u8)i,&preview);
    return 1;
}
u32 pal3_game_combat_result_pages(const pal3_game_t *g,const pal3_asset_bundle_t *a)
{
    u32 i,j,k,n,pages=1u+(g->combat.loot_count+3u)/4u;
    pal3_party_member_state_t after;
    for(i=0;i<g->combat.ally_count;++i){const pal3_party_member_state_t *before=&g->combat.ui_member_before[i];
        if(!pal3_game_combat_result_preview(g,a,i,&after))continue;
        if(after.level>before->level)++pages;
        n=0u;
        for(j=0;j<after.skill_count;++j){for(k=0;k<before->skill_count;++k)if(before->skill_ids[k]==after.skill_ids[j])break;
            if(k==before->skill_count || after.skill_levels[j]>before->skill_levels[k])++n;
        }
        pages+=(n+5u)/6u;
    }
    return pages;
}

static int pal3_combat_complete_action(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets
)
{
    if (!combat || !game || !assets)
        return 0;
    if (combat->max_round != 0u &&
        combat->round >= combat->max_round) {
        pal3_combat_begin_victory(
            combat, game, assets, 0
        );
        return 1;
    }
    if (combat->round != 0xffffu)
        ++combat->round;
    combat->phase = PAL3_COMBAT_PHASE_TIME;
    return 0;
}

static void pal3_combat_keep_unbeatable_enemy(
    pal3_combat_t *combat
)
{
    pal3_combatant_t *enemy;
    if (!combat || combat->enemy_count == 0u)
        return;
    enemy = &combat->enemies[0];
    enemy->hp = 1;
    enemy->alive = 1u;
}

static u8 pal3_combat_load_skill_options(
    pal3_combat_t *combat,
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *combatant,
    int technique
)
{
    const pal3_party_member_state_t *member;
    u32 index;
    u32 count = 0u;
    if (!combat || !game || !assets || !combatant)
        return 0u;
    combat->skill_option_count = 0u;
    for (index = 0u;
         index < PAL3_COMBAT_SKILL_OPTION_CAPACITY;
         ++index)
        combat->skill_option_ids[index] = 0u;
    member = pal3_game_party_member_const(
        game, combatant->actor_id
    );
    if (!member)
        return 0u;
    for (index = 0u;
         index < member->skill_count &&
         index < PAL3_LEARNED_SKILL_CAPACITY &&
         count < PAL3_COMBAT_SKILL_OPTION_CAPACITY;
         ++index) {
        u32 skill_id = member->skill_ids[index];
        const pal3_combat_skill_disk_t *skill = skill_id != 0u
            ? pal3_asset_find_combat_skill(assets, skill_id)
            : 0;
        if (skill && skill->skill_type != 4u &&
            ((skill->skill_type == 0u) == (technique != 0)))
            combat->skill_option_ids[count++] = skill_id;
    }
    if (technique && pal3_sword_ready(game, combatant->actor_id)) {
        pal3_combat_skill_disk_t sword_skill;
        if (count < PAL3_COMBAT_SKILL_OPTION_CAPACITY &&
            pal3_sword_build_skill(game, assets, &sword_skill) == 0)
            combat->skill_option_ids[count++] = sword_skill.skill_id;
    }
    combat->skill_option_count = (u8)count;
    return combat->skill_option_count;
}

static u8 pal3_combat_skill_level(
    const pal3_game_t *game,
    u32 actor_id,
    u32 skill_id
)
{
    const pal3_party_member_state_t *member =
        pal3_game_party_member_const(game, actor_id);
    u32 index;
    if (!member || skill_id == 0u)
        return 1u;
    for (index = 0u;
         index < member->skill_count &&
         index < PAL3_LEARNED_SKILL_CAPACITY;
         ++index) {
        if (member->skill_ids[index] == skill_id) {
            u8 level = member->skill_levels[index];
            if (level < 1u)
                return 1u;
            return level > 4u ? 4u : level;
        }
    }
    return 1u;
}

static u8 pal3_combat_ui_magic_category(const pal3_combat_skill_disk_t *s)
{
    static const u8 elements[5]={2,3,0,1,4},blocks[5]={0,3,1,2,4};u32 i,count=0,element=0;
    for(i=0;i<5u;++i)if(s->element_attributes[i]){++count;element=i;}
    if(count>1u || (s->skill_id>=326u && s->skill_id<=333u))return 5u;
    if(!count && s->skill_id>=301u && s->skill_id<=325u)return blocks[(s->skill_id-301u)/5u];
    for(i=0;i<5u;++i)if(elements[i]==element)return (u8)i;
    return 0u;
}
static void pal3_game_skill_record_use(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 actor_id,
    const pal3_combat_skill_disk_t *skill
)
{
    pal3_party_member_state_t *member;
    u32 index;
    u8 usage_count;
    u8 level;
    if (!game || !assets || !skill)
        return;
    member = pal3_game_party_member(game, actor_id);
    if (!member)
        return;
    for (index = 0u;
         index < member->skill_count &&
         index < PAL3_LEARNED_SKILL_CAPACITY;
         ++index) {
        if (member->skill_ids[index] == skill->skill_id)
            break;
    }
    if (index >= member->skill_count ||
        index >= PAL3_LEARNED_SKILL_CAPACITY)
        return;
    if(game->combat.active && skill->skill_type!=0u && skill->skill_type!=4u){
        u32 ally;u8 element=pal3_combat_ui_magic_category(skill);
        for(ally=0;ally<game->combat.ally_count;++ally)if(game->combat.allies[ally].actor_id==actor_id){
            if(game->combat.ui_spell_experience[ally][element]!=0xffffu)++game->combat.ui_spell_experience[ally][element];
            break;
        }
    }
    usage_count = member->skill_usage_counts[index];
    if (usage_count != 0xffu)
        ++usage_count;
    member->skill_usage_counts[index] = usage_count;
    level = member->skill_levels[index];
    if (level < 1u)
        level = 1u;
    if (level > 4u)
        level = 4u;
    while (level < 4u) {
        u8 threshold = skill->times_before_level_up[level];
        if (threshold == 0u || usage_count < threshold)
            break;
        ++level;
    }
    if (level != member->skill_levels[index]) {
        member->skill_levels[index] = level;
    }
    {
        int result = pal3_game_member_refresh_skills(member, assets);
        if (result < 0)
            pal3_log_u32(PAL3_LOG_SKILL "REFRESH_RESULT=", (u32)(-result));
    }
}

static u16 pal3_combat_skill_cast_ticks(
    const pal3_game_t *game,
    const pal3_combatant_t *caster,
    const pal3_combat_skill_disk_t *skill
)
{
    u8 level;
    if (!game || !caster || !skill)
        return 0u;
    /*
     * GDB skill type 0 is a character technique ("技"), while types
     * 1..4 are elemental arts.  Techniques execute immediately and do
     * not enter the chant/interruption path.
     */
    if (skill->skill_type == 0u)
        return 0u;
    level = pal3_combat_skill_level(
        game, caster->actor_id, skill->skill_id
    );
    return (u16)((4u - level) * 10u);
}

static int pal3_combat_skill_revives(
    const pal3_combat_skill_disk_t *skill
)
{
    return skill &&
        skill->combat_state_impact_types[24] == 2u &&
        skill->attribute_impact_values[0] > 0;
}

static int pal3_combat_skill_ally_target_valid(
    const pal3_combat_skill_disk_t *skill,
    const pal3_combatant_t *ally
)
{
    if (!skill || !ally)
        return 0;
    return ally->alive || pal3_combat_skill_revives(skill);
}

static u8 pal3_combat_next_skill_ally(
    const pal3_combat_t *combat,
    const pal3_combat_skill_disk_t *skill,
    u32 current,
    int direction
)
{
    u32 step;
    if (!combat || combat->ally_count == 0u)
        return 0u;
    for (step = 1u; step <= combat->ally_count; ++step) {
        u32 index = direction < 0
            ? (current + combat->ally_count -
               (step % combat->ally_count)) %
                combat->ally_count
            : (current + step) % combat->ally_count;
        if (pal3_combat_skill_ally_target_valid(
                skill, &combat->allies[index]
            ))
            return (u8)index;
    }
    return (u8)current;
}

static int pal3_combat_item_has_direct_effect(
    const pal3_game_item_disk_t *item
)
{
    u32 index;
    if (!item)
        return 0;
    if (item->special_type == 2u)
        return 1;
    for (index = 0u; index < 3u; ++index) {
        if (item->attribute_impact_values[index] != 0)
            return 1;
    }
    for (index = 0u; index < PAL3_COMBAT_STATE_COUNT; ++index) {
        if (pal3_combat_item_state_impact(item, index) != 0u)
            return 1;
    }
    return 0;
}

static u32 pal3_combat_item_reserved_count(
    const pal3_combat_t *combat, u32 item_id
)
{
    u32 index;
    u32 count = 0u;
    if (!combat || item_id == 0u)
        return 0u;
    for (index = 0u;
         index < PAL3_COMBAT_ALLY_CAPACITY;
         ++index) {
        if (combat->ally_commands[index] ==
                PAL3_COMBAT_COMMAND_ITEM &&
            combat->ally_item_ids[index] == item_id)
            ++count;
    }
    return count;
}

static u16 pal3_combat_load_item_options(
    pal3_combat_t *combat,
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets
)
{
    u32 inventory_index;
    u32 count = 0u;
    if (!combat || !game || !assets)
        return 0u;
    combat->item_option_count = 0u;
    for (inventory_index = 0u;
         inventory_index < PAL3_COMBAT_ITEM_OPTION_CAPACITY;
         ++inventory_index)
        combat->item_option_ids[inventory_index] = 0u;
    for (inventory_index = 0u;
         inventory_index < game->inventory_count &&
         count < PAL3_COMBAT_ITEM_OPTION_CAPACITY;
         ++inventory_index) {
        const pal3_inventory_entry_t *entry =
            &game->inventory[inventory_index];
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(assets, entry->item_id);
        u32 reserved = pal3_combat_item_reserved_count(
            combat, entry->item_id
        );
        if (!item || item->place_of_use == 0u ||
            item->place_of_use == 2u ||
            entry->count <= reserved ||
            !pal3_combat_item_has_direct_effect(item))
            continue;
        combat->item_option_ids[count++] = entry->item_id;
    }
    combat->item_option_count = (u16)count;
    return combat->item_option_count;
}

static int pal3_combat_item_revives(
    const pal3_game_item_disk_t *item
)
{
    return item &&
        pal3_combat_item_state_impact(
            item, PAL3_COMBAT_STATE_DEATH
        ) == 2u;
}

static int pal3_combat_item_ally_target_valid(
    const pal3_game_item_disk_t *item,
    const pal3_combatant_t *ally
)
{
    if (!item || !ally)
        return 0;
    return ally->alive || pal3_combat_item_revives(item);
}

static u8 pal3_combat_next_item_ally(
    const pal3_combat_t *combat,
    const pal3_game_item_disk_t *item,
    u32 current,
    int direction
)
{
    u32 step;
    if (!combat || combat->ally_count == 0u)
        return 0u;
    for (step = 1u; step <= combat->ally_count; ++step) {
        u32 index = direction < 0
            ? (current + combat->ally_count -
               (step % combat->ally_count)) %
                combat->ally_count
            : (current + step) % combat->ally_count;
        if (pal3_combat_item_ally_target_valid(
                item, &combat->allies[index]
            ))
            return (u8)index;
    }
    return (u8)current;
}

static s32 pal3_combat_resource_cost(
    s32 impact_type, s32 value, s32 maximum, s32 saving_percentage
)
{
    s32 cost;
    if (value <= 0)
        return 0;
    if (impact_type == 1 && maximum > 0) {
        cost =
            (maximum / 100) * value +
            ((maximum % 100) * value + 99) / 100;
        if (cost <= 0)
            cost = 1;
    } else {
        cost = value;
    }
    if (saving_percentage <= 0)
        return cost;
    if (saving_percentage >= 100)
        return 0;
    value = 100 - saving_percentage;
    return (cost / 100) * value +
        ((cost % 100) * value + 99) / 100;
}

static int pal3_combat_skill_has_resources(
    const pal3_combatant_t *combatant,
    const pal3_combat_skill_disk_t *skill
)
{
    s32 sp_cost;
    s32 mp_cost;
    if (!combatant || !skill)
        return 0;
    sp_cost = pal3_combat_resource_cost(
        skill->sp_consume_impact_type,
        skill->sp_consume_value,
        combatant->max_sp,
        combatant->sp_saving_percentage
    );
    mp_cost = pal3_combat_resource_cost(
        skill->mp_consume_impact_type,
        skill->mp_consume_value,
        combatant->max_mp,
        combatant->mp_saving_percentage
    );
    return combatant->sp >= sp_cost &&
        combatant->mp >= mp_cost;
}

static int pal3_combat_skill_has_special_resources(
    const pal3_combat_t *combat, const pal3_game_t *game,
    const pal3_combatant_t *caster, const pal3_combat_skill_disk_t *skill)
{
    u32 required, i;
    if (!combat || !game || !caster || !skill) return 0;
    /* Complete retail player set: type 10 = 4102/4305 money;
     * type 16 = 4401..4405, one inventory Gu (6113). */
    if (skill->special_consume_type == 16)
        return pal3_game_inventory_count(game, 6113u) != 0u;
    if (skill->special_consume_type != 10) return 1;
    required = skill->special_consume_value > 0
        ? (u32)skill->special_consume_value : 0u;
    if (skill->skill_id == 4102u) {
        u32 alive = 0u;
        u32 level = caster->level_before ? caster->level_before : 1u;
        for (i = 0u; i < combat->ally_count; ++i)
            if (combat->allies[i].alive) ++alive;
        /* 0x4F73DF counts living party members for the affordability gate. */
        i = (level + 20u) * 2u * alive;
        if (required < i) required = i;
    }
    return game->money >= required;
}

static void pal3_combat_consume_special_resources(pal3_game_t *game,
    const pal3_combat_skill_disk_t *skill, u32 last_hp_result)
{
    u32 cost;
    if (skill->special_consume_type == 16) {
        (void)pal3_game_inventory_remove(game, 6113u, 1u);
    } else if (skill->special_consume_type == 10) {
        /* Retail 0x4F1420 keeps the last processed target's HP result,
         * passed through 0x4F17A9 to the special 4102 branch at 0x4F2A5E.
         * 0x4F2FEF returns the nominal positive healing amount even when
         * capped by max HP. It does not sum the party's healing. */
        cost = skill->skill_id == 4102u ? last_hp_result :
            skill->special_consume_value > 0 ? (u32)skill->special_consume_value : 0u;
        game->money = game->money > cost ? game->money - cost : 0u;
    }
}

static void pal3_combat_consume_skill_resources(
    pal3_combatant_t *combatant,
    const pal3_combat_skill_disk_t *skill
)
{
    s32 sp_cost;
    s32 mp_cost;
    if (!combatant || !skill)
        return;
    sp_cost = pal3_combat_resource_cost(
        skill->sp_consume_impact_type,
        skill->sp_consume_value,
        combatant->max_sp,
        combatant->sp_saving_percentage
    );
    mp_cost = pal3_combat_resource_cost(
        skill->mp_consume_impact_type,
        skill->mp_consume_value,
        combatant->max_mp,
        combatant->mp_saving_percentage
    );
    combatant->sp -= sp_cost;
    combatant->mp -= mp_cost;
}

static u32 pal3_combat_random_u32(pal3_combat_t *combat)
{
    u32 value;
    if (!combat)
        return 0u;
    value = combat->rng_state;
    if (value == 0u)
        value = 0x6d2b79f5u;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    combat->rng_state = value;
    return value;
}

static s32 pal3_combat_scale_percentage_round(
    s32 value, s32 percentage
)
{
    s32 product = value * percentage;
    return (product + (product >= 0 ? 50 : -50)) / 100;
}

static int pal3_combat_percentage_roll(
    pal3_combat_t *combat, s32 percentage
)
{
    if (!combat || percentage <= 0)
        return 0;
    if (percentage >= 100)
        return 1;
    /* Retail converts percent to the 0..1023 RNG domain with 10.24. */
    return (pal3_combat_random_u32(combat) & 1023u) <
        ((u32)percentage * 1024u + 50u) / 100u;
}

static void pal3_combat_feedback_snapshot(
    pal3_combat_feedback_t *feedback,
    const pal3_combatant_t *combatant
)
{
    feedback->hp_delta = combatant->hp;
    feedback->sp_delta = combatant->sp;
    feedback->mp_delta = combatant->mp;
    feedback->status_added = combatant->status_mask;
    feedback->status_removed = 0u;
    feedback->ticks = 0u;
    feedback->flags = 0u;
    feedback->snapshot_valid = 1u;
}

static void pal3_combat_feedback_begin(
    pal3_combat_t *combat,
    pal3_combat_event_kind_t kind,
    u32 event_id,
    u8 source_side,
    u8 source_index
)
{
    u32 index;
    if (!combat)
        return;
    bda_memset(
        combat->ally_feedback, 0,
        sizeof(combat->ally_feedback)
    );
    bda_memset(
        combat->enemy_feedback, 0,
        sizeof(combat->enemy_feedback)
    );
    for (index = 0u; index < combat->ally_count; ++index)
        pal3_combat_feedback_snapshot(
            &combat->ally_feedback[index], &combat->allies[index]
        );
    for (index = 0u; index < combat->enemy_count; ++index)
        pal3_combat_feedback_snapshot(
            &combat->enemy_feedback[index], &combat->enemies[index]
        );
    combat->event_id = event_id;
    ++combat->event_serial;
    combat->event_ticks = PAL3_COMBAT_FEEDBACK_DURATION;
    combat->event_kind = (u8)kind;
    combat->event_source_side = source_side;
    combat->event_source_index = source_index;
    combat->event_sound = PAL3_COMBAT_RESULT_SOUND_NONE;
    combat->event_effect_ticks = 0u;
    combat->skill_visual_pending = 0u;
    combat->event_effect_age = 0u;
    combat->event_ally_target_mask = 0u;
    combat->event_enemy_target_mask = 0u;
}

static void pal3_combat_feedback_finish_one(
    pal3_combat_feedback_t *feedback,
    const pal3_combatant_t *combatant
)
{
    s32 hp_before;
    s32 sp_before;
    s32 mp_before;
    u32 status_before;
    if (!feedback->snapshot_valid)
        return;
    hp_before = feedback->hp_delta;
    sp_before = feedback->sp_delta;
    mp_before = feedback->mp_delta;
    status_before = feedback->status_added;
    feedback->hp_delta = combatant->hp - hp_before;
    feedback->sp_delta = combatant->sp - sp_before;
    feedback->mp_delta = combatant->mp - mp_before;
    feedback->status_added =
        combatant->status_mask & ~status_before;
    feedback->status_removed =
        status_before & ~combatant->status_mask;
    feedback->snapshot_valid = 0u;
    if (feedback->hp_delta != 0 || feedback->sp_delta != 0 ||
        feedback->mp_delta != 0 || feedback->status_added != 0u ||
        feedback->status_removed != 0u || feedback->flags != 0u)
        feedback->ticks = PAL3_COMBAT_FEEDBACK_DURATION;
}

static void pal3_combat_feedback_finish(
    pal3_combat_t *combat, const pal3_asset_bundle_t *assets
)
{
    const pal3_combat_effect_disk_t *effect;
    u32 index;
    int hp_changed = 0;
    int mp_changed = 0;
    if (!combat)
        return;
    for (index = 0u; index < combat->ally_count; ++index)
        pal3_combat_feedback_finish_one(
            &combat->ally_feedback[index], &combat->allies[index]
        );
    for (index = 0u; index < combat->enemy_count; ++index)
        pal3_combat_feedback_finish_one(
            &combat->enemy_feedback[index], &combat->enemies[index]
        );
    for (index = 0u; index < combat->ally_count; ++index) {
        int source_cost_only =
            combat->event_source_side == 0u &&
            combat->event_source_index == index &&
            combat->ally_feedback[index].hp_delta == 0 &&
            combat->ally_feedback[index].status_added == 0u &&
            combat->ally_feedback[index].status_removed == 0u &&
            combat->ally_feedback[index].flags == 0u;
        hp_changed |= combat->ally_feedback[index].hp_delta != 0;
        mp_changed |= combat->ally_feedback[index].mp_delta != 0;
        if (combat->ally_feedback[index].ticks != 0u &&
            !source_cost_only)
            combat->event_ally_target_mask |= (u8)(1u << index);
        if (!combat->allies[index].alive &&
            combat->allies[index].motion !=
                PAL3_COMBAT_MOTION_DEAD) {
            pal3_combat_begin_motion(
                &combat->allies[index], PAL3_COMBAT_MOTION_DEAD
            );
        } else if (combat->ally_feedback[index].hp_delta < 0 &&
                   !source_cost_only) {
            pal3_combat_begin_motion(
                &combat->allies[index], PAL3_COMBAT_MOTION_HIT
            );
        } else if (combat->allies[index].alive &&
                   combat->allies[index].motion ==
                   PAL3_COMBAT_MOTION_DEAD) {
            pal3_combat_begin_motion(
                &combat->allies[index], PAL3_COMBAT_MOTION_IDLE
            );
        }
    }
    for (index = 0u; index < combat->enemy_count; ++index) {
        int source_cost_only =
            combat->event_source_side != 0u &&
            combat->event_source_index == index &&
            combat->enemy_feedback[index].hp_delta == 0 &&
            combat->enemy_feedback[index].status_added == 0u &&
            combat->enemy_feedback[index].status_removed == 0u &&
            combat->enemy_feedback[index].flags == 0u;
        hp_changed |= combat->enemy_feedback[index].hp_delta != 0;
        mp_changed |= combat->enemy_feedback[index].mp_delta != 0;
        if (combat->enemy_feedback[index].ticks != 0u &&
            !source_cost_only)
            combat->event_enemy_target_mask |= (u8)(1u << index);
        if (!combat->enemies[index].alive &&
            combat->enemies[index].motion !=
                PAL3_COMBAT_MOTION_DEAD) {
            pal3_combat_begin_motion(
                &combat->enemies[index], PAL3_COMBAT_MOTION_DEAD
            );
        } else if (combat->enemy_feedback[index].hp_delta < 0 &&
                   !source_cost_only) {
            pal3_combat_begin_motion(
                &combat->enemies[index], PAL3_COMBAT_MOTION_HIT
            );
        } else if (combat->enemies[index].alive &&
                   combat->enemies[index].motion ==
                   PAL3_COMBAT_MOTION_DEAD) {
            pal3_combat_begin_motion(
                &combat->enemies[index], PAL3_COMBAT_MOTION_IDLE
            );
        }
    }
    combat->event_sound = (u8)(
        hp_changed
            ? (mp_changed
                ? PAL3_COMBAT_RESULT_SOUND_HP_MP
                : PAL3_COMBAT_RESULT_SOUND_HP)
            : (mp_changed
                ? PAL3_COMBAT_RESULT_SOUND_MP
                : PAL3_COMBAT_RESULT_SOUND_NONE)
    );
    /* A retail combo was already presented before its damage was resolved. */
    if (combat->event_kind == PAL3_COMBAT_EVENT_ALLY_COMBO &&
        combat->combo_pending == 2u)
        return;
    effect = pal3_asset_find_combat_effect(assets, combat->event_id);
    if (effect &&
        (combat->event_ally_target_mask != 0u ||
         combat->event_enemy_target_mask != 0u)) {
        for (index = 0u; index < 2u; ++index) {
            u32 wait_ticks;
            u32 duration_ticks;
            u32 total_ticks;
            if (effect->effect_ids[index] == 0xffffu)
                continue;
            wait_ticks =
                ((u32)effect->wait_q4[index] * 30u + 8u) / 16u;
            duration_ticks =
                ((u32)effect->duration_q4[index] * 30u + 8u) / 16u;
            if (duration_ticks == 0u)
                duration_ticks = 1u;
            total_ticks = wait_ticks + duration_ticks;
            if (total_ticks > combat->event_effect_ticks)
                combat->event_effect_ticks = (u16)total_ticks;
        }
    }
}

static void pal3_combat_feedback_flag_target(
    pal3_combat_t *combat,
    const pal3_combatant_t *target,
    u8 flag
)
{
    u32 index;
    if (!combat || !target)
        return;
    for (index = 0u; index < combat->ally_count; ++index) {
        if (target == &combat->allies[index]) {
            combat->ally_feedback[index].flags |= flag;
            return;
        }
    }
    for (index = 0u; index < combat->enemy_count; ++index) {
        if (target == &combat->enemies[index]) {
            combat->enemy_feedback[index].flags |= flag;
            return;
        }
    }
}

static void pal3_combat_feedback_tick(pal3_combat_t *combat)
{
    u32 index;
    if (combat->event_ticks != 0u)
        --combat->event_ticks;
    if (combat->event_effect_ticks != 0u) {
        --combat->event_effect_ticks;
        if (combat->event_effect_age != 0xffffu)
            ++combat->event_effect_age;
    }
    for (index = 0u; index < PAL3_COMBAT_ALLY_CAPACITY; ++index) {
        if (combat->ally_feedback[index].ticks != 0u)
            --combat->ally_feedback[index].ticks;
    }
    for (index = 0u; index < PAL3_COMBAT_ENEMY_CAPACITY; ++index) {
        if (combat->enemy_feedback[index].ticks != 0u)
            --combat->enemy_feedback[index].ticks;
    }
}

static int pal3_combat_spawn_enemy_clone(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 actor_id,
    int reuse_dead
)
{
    pal3_combatant_t clone;
    u32 slot;
    u32 destination = PAL3_COMBAT_ENEMY_CAPACITY;
    if (!combat || !game || !assets || !assets->combat.formation)
        return 0;
    for (slot = 0u; slot < PAL3_COMBAT_ENEMY_CAPACITY; ++slot) {
        u32 index;
        int used = 0;
        for (index = 0u; index < combat->enemy_count; ++index) {
            if (combat->enemies[index].slot != slot)
                continue;
            used = 1;
            if (reuse_dead && !combat->enemies[index].alive)
                destination = index;
            break;
        }
        if (destination < PAL3_COMBAT_ENEMY_CAPACITY)
            break;
        if (!used) {
            destination = combat->enemy_count;
            break;
        }
    }
    if (destination >= PAL3_COMBAT_ENEMY_CAPACITY ||
        pal3_combatant_init(
            &clone, 0, 0, assets, actor_id, 0, (u16)slot,
            &assets->combat.formation->enemy[slot], -23170
        ) != 0)
        return 0;
    if (destination < combat->enemy_count) {
        pal3_combat_collect_enemy_reward(
            combat, game, assets, &combat->enemies[destination]
        );
    } else {
        ++combat->enemy_count;
    }
    combat->enemies[destination] = clone;
    pal3_log_u32(PAL3_LOG_COMBAT "ENEMY_CLONE=", actor_id);
    return 1;
}

static void pal3_combat_enemy_action_tick_special(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets
)
{
    pal3_combatant_t *enemy;
    s32 clone_chance = 0;
    int reuse_dead = 0;
    u32 frame;
    if (!combat || !game || !assets ||
        combat->acting_index >= combat->enemy_count ||
        combat->phase_ticks == 0u ||
        combat->phase_ticks > PAL3_COMBAT_ACTION_DURATION_TICKS)
        return;
    enemy = &combat->enemies[combat->acting_index];
    if (!enemy->alive)
        return;
    frame = PAL3_COMBAT_ACTION_DURATION_TICKS -
        combat->phase_ticks + 1u;
    if (enemy->actor_id == 7372u && frame == 3u) {
        (void)pal3_combat_apply_state_impact(
            combat, enemy,
            PAL3_COMBAT_STATE_ATTACK_INCREASE, 1u
        );
    } else if (enemy->actor_id == 7378u && frame >= 3u) {
        clone_chance = 5;
        reuse_dead = 1;
    } else if (enemy->actor_id == 7395u && frame == 2u) {
        clone_chance = 20;
    }
    if (clone_chance != 0 &&
        pal3_combat_percentage_roll(combat, clone_chance)) {
        (void)pal3_combat_spawn_enemy_clone(
            combat, game, assets, enemy->actor_id, reuse_dead
        );
    }
}

static void pal3_combat_try_corpse_loot(
    pal3_combat_t *combat,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *target,
    const pal3_combat_skill_disk_t *skill
)
{
    const pal3_combat_actor_disk_t *actor;
    u32 index;
    if (!combat || !assets || !target || !skill || target->alive)
        return;
    /* Retail 0x4F1286 -> 0x4FA8B0 rejects a filled position 6. */
    for (index = 0u; index < combat->ally_count; ++index) {
        if (combat->allies[index].slot == 5u)
            return;
    }
    actor = pal3_asset_find_combat_actor(assets, target->actor_id);
    if (!actor || actor->corpse_id == 0u ||
        actor->corpse_skill_id != skill->skill_id ||
        actor->corpse_success_rate <= 0 ||
        !pal3_combat_percentage_roll(
            combat, actor->corpse_success_rate
        ))
        return;
    pal3_combat_add_loot(combat, actor->corpse_id, 1);
}

static s32 pal3_combat_critical_chance(s32 luck)
{
    u32 value;
    u32 root;
    u32 lower_delta;
    u32 upper_delta;
    if (luck <= 0)
        return 0;
    if (luck >= 200)
        return 100;
    /* PAL3 v1.04 case 6 at 0x4F9F7B: round(10*sqrt(luck/2)). */
    value = (u32)luck * 50u;
    root = 0u;
    while ((root + 1u) * (root + 1u) <= value)
        ++root;
    lower_delta = value - root * root;
    upper_delta = (root + 1u) * (root + 1u) - value;
    if (upper_delta < lower_delta)
        ++root;
    return (s32)root;
}

static s32 pal3_combat_critical_damage(
    s32 damage, s32 amplification_percentage
)
{
    s32 critical;
    s32 bonus;
    if (damage < 1)
        damage = 1;
    /* 0x4F0C19 first applies 1.3, then the equipment percentage. */
    if (damage > 1651910498)
        return 2147483647;
    critical = (damage / 10) * 13 +
        ((damage % 10) * 13 + 5) / 10;
    bonus = pal3_combat_scale_percentage_round(
        critical, amplification_percentage
    );
    if (bonus > 2147483647 - critical)
        return 2147483647;
    critical += bonus;
    if (critical < 1)
        return 1;
    return critical;
}

static int pal3_combat_special_attack_succeeds(
    pal3_combat_t *combat,
    const pal3_combatant_t *caster,
    const pal3_combatant_t *target,
    const pal3_combat_skill_disk_t *skill
)
{
    s32 caster_luck;
    s32 target_luck;
    s32 chance;
    s32 spread;
    u32 offset;
    if (!combat || !caster || !target || !skill)
        return 0;
    if (skill->skill_type != 0u || skill->success_rate == 100u)
        return 1;
    if (skill->success_rate > 1u)
        return 0;
    caster_luck = pal3_combat_effective_stat(
        caster, caster->luck,
        PAL3_COMBAT_STATE_LUCK_INCREASE,
        PAL3_COMBAT_STATE_LUCK_DECREASE
    );
    target_luck = pal3_combat_effective_stat(
        target, target->luck,
        PAL3_COMBAT_STATE_LUCK_INCREASE,
        PAL3_COMBAT_STATE_LUCK_DECREASE
    );
    /* 0x4F98D9: 10*(8+source luck-target luck), then gear %. */
    chance = (8 + caster_luck - target_luck) * 10;
    chance += pal3_combat_scale_percentage_round(
        chance, caster->special_success_rate
    );
    if (chance <= 0)
        return 0;
    /* chance is positive here; this is exactly round(chance * 20%). */
    spread = (chance + 2) / 5;
    if (spread > 0) {
        offset = pal3_combat_random_u32(combat) % (u32)spread;
        if ((pal3_combat_random_u32(combat) & 1023u) >= 512u)
            chance += (s32)offset;
        else
            chance -= (s32)offset;
    }
    return pal3_combat_percentage_roll(combat, chance);
}

static const pal3_game_item_disk_t *pal3_combat_equipped_weapon(
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 actor_id
)
{
    const pal3_party_member_state_t *member =
        pal3_game_party_member_const(game, actor_id);
    const pal3_game_item_disk_t *item;
    if (!member || !assets)
        return 0;
    item = pal3_asset_find_game_item(
        assets,
        member->equipment_item_ids[PAL3_EQUIPMENT_WEAPON]
    );
    return item && item->item_type == 11u ? item : 0;
}

static void pal3_combat_apply_weapon_state(
    pal3_combat_t *combat,
    pal3_combatant_t *target,
    const pal3_game_item_disk_t *weapon
)
{
    u32 index;
    if (!combat || !target || !target->alive || !weapon)
        return;
    /* 0x4F25B5..0x4F2637 scans only one-based states 1..23. */
    for (index = 0u; index <= PAL3_COMBAT_STATE_INVISIBLE; ++index) {
        s32 chance = weapon->combat_state_impact_values[index];
        if (weapon->combat_state_impact_types[index] == 0u ||
            chance <= 0)
            continue;
        /* 0x4F2560 tries states in order and stops at the first proc. */
        if (pal3_combat_percentage_roll(combat, chance)) {
            (void)pal3_combat_apply_state_impact(
                combat, target, index, 1u
            );
            return;
        }
    }
}

static void pal3_combat_apply_steal(
    pal3_combat_t *combat,
    pal3_game_t *game,
    pal3_combatant_t *target
);

static void pal3_combat_apply_ally_attack(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    pal3_combatant_t *ally,
    pal3_combatant_t *enemy
)
{
    const pal3_game_item_disk_t *weapon;
    pal3_combatant_t *receiver;
    u32 hit_count;
    u32 hit;
    s32 damage;
    s32 critical_chance;
    s32 luck;
    if (!combat || !game || !assets || !ally || !enemy)
        return;
    if (pal3_combat_basic_attack_blocked(enemy))
        return;
    receiver = pal3_combat_has_state(
            enemy, PAL3_COMBAT_STATE_REFLECTION
        ) ? ally : enemy;
    hit_count = ally->combo_count > 1u
        ? ally->combo_count : 1u;
    damage = pal3_combat_basic_attack_damage(
        combat, assets, ally, enemy, hit_count
    );
    luck = pal3_combat_effective_stat(
        ally, ally->luck,
        PAL3_COMBAT_STATE_LUCK_INCREASE,
        PAL3_COMBAT_STATE_LUCK_DECREASE
    );
    critical_chance = pal3_combat_critical_chance(luck);
    weapon = pal3_combat_equipped_weapon(
        game, assets, ally->actor_id
    );
    for (hit = 0u;
         hit < hit_count && enemy->alive && receiver->alive;
         ++hit) {
        s32 hp_before = receiver->hp;
        s32 hit_damage = damage;
        if (receiver == enemy && pal3_combat_percentage_roll(
                combat, critical_chance
            )) {
            hit_damage = pal3_combat_critical_damage(
                hit_damage,
                ally->critical_amplification_percentage
            );
            pal3_combat_feedback_flag_target(
                combat, receiver, PAL3_COMBAT_FEEDBACK_CRITICAL
            );
        }
        pal3_combat_apply_damage(receiver, hit_damage);
        if (receiver != enemy || receiver->hp >= hp_before)
            continue;
        pal3_combat_apply_weapon_state(combat, receiver, weapon);
        if (pal3_combat_percentage_roll(
                combat,
                ((ally->equipment_special_modifiers >> 8u) & 3u) *
                    5u
            ))
            pal3_combat_apply_steal(combat, game, receiver);
    }
}

static void pal3_combat_apply_random_poison(
    pal3_combat_t *combat,
    pal3_combatant_t *target,
    const pal3_combat_skill_disk_t *skill
)
{
    u32 poison_state;
    if (!combat || !target || !skill || !target->alive ||
        (target->status_mask & PAL3_PERSISTENT_STATUS_MASK) != 0u ||
        pal3_combat_has_state(
            target, PAL3_COMBAT_STATE_POISON_RESIST
        ) ||
        skill->special_skill_id !=
            PAL3_SPECIAL_SKILL_RANDOM_POISON)
        return;
    poison_state =
        pal3_combat_random_u32(combat) % 5u;
    (void)pal3_combat_apply_state_impact(
        combat, target, poison_state, 1u
    );
}

static int pal3_combat_target_in_area(
    u8 target_range, u8 center_slot, u8 candidate_slot
)
{
    static const u8 groups[2][PAL3_FORMATION_POSITION_COUNT] = {
        {0u, 2u, 0u, 1u, 1u, 0u},
        {0u, 1u, 2u, 0u, 2u, 1u}
    };
    if (target_range < 5u)
        return target_range == 4u || center_slot == candidate_slot;
    /* Combatants are initialized from the six-slot formation table. */
    return groups[target_range - 5u][center_slot] ==
        groups[target_range - 5u][candidate_slot];
}

static int pal3_combat_item_is_recovery(
    const pal3_game_item_disk_t *item
)
{
    /* The licensed v1.04 GDB's complete type-1 recovery set is contiguous. */
    return item && item->item_id >= 6201u && item->item_id <= 6213u;
}

static void pal3_combat_enemy_steal_recovery_item(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets
)
{
    u32 index;
    u32 count = 0u;
    u32 selected;
    for (index = 0u; index < game->inventory_count; ++index) {
        if (pal3_combat_item_is_recovery(
                pal3_asset_find_game_item(
                    assets, game->inventory[index].item_id
                )
            ))
            ++count;
    }
    if (count == 0u)
        return;
    selected = pal3_combat_random_u32(combat) % count;
    for (index = 0u; index < game->inventory_count; ++index) {
        u32 item_id = game->inventory[index].item_id;
        if (!pal3_combat_item_is_recovery(
                pal3_asset_find_game_item(assets, item_id)
            ))
            continue;
        if (selected-- == 0u) {
            (void)pal3_game_inventory_remove(game, item_id, 1u);
            return;
        }
    }
}

static void pal3_combat_apply_enemy_normal_effect(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    pal3_combatant_t *enemy,
    pal3_combatant_t *ally,
    const pal3_combat_skill_disk_t *mode
)
{
    s32 chance;
    if (!mode || !ally->alive)
        return;
    chance = 5 + pal3_combat_effective_stat(
        enemy, enemy->luck,
        PAL3_COMBAT_STATE_LUCK_INCREASE,
        PAL3_COMBAT_STATE_LUCK_DECREASE
    ) - pal3_combat_effective_stat(
        ally, ally->luck,
        PAL3_COMBAT_STATE_LUCK_INCREASE,
        PAL3_COMBAT_STATE_LUCK_DECREASE
    );
    if (!pal3_combat_percentage_roll(combat, chance))
        return;
    pal3_combat_apply_skill_states(combat, ally, mode);
    if (mode->special_skill_id ==
            PAL3_SPECIAL_SKILL_RANDOM_POISON) {
        pal3_combat_apply_random_poison(combat, ally, mode);
    } else if (mode->special_skill_id ==
            PAL3_SPECIAL_SKILL_ENEMY_STEAL_RECOVERY_ITEM) {
        pal3_combat_enemy_steal_recovery_item(
            combat, game, assets
        );
    }
    /*
     * Retail 0x1B computes money/200 - money/100 and therefore never
     * removes non-negative money.  Preserve that shipped no-op.
     */
}

static u8 pal3_combat_protected_target(
    pal3_combat_t *combat, u8 target_index
)
{
    u32 index;
    for (index = 0u; index < combat->ally_count; ++index) {
        pal3_combatant_t *protector = &combat->allies[index];
        if (index == target_index || !protector->alive ||
            protector->slot != PAL3_FORMATION_POSITION_COUNT - 1u ||
            protector->protect_target != target_index)
            continue;
        combat->protector_ally = (u8)index;
        combat->protect_ticks = 24u;
        return (u8)index;
    }
    return target_index;
}

static void pal3_combat_apply_enemy_attack_target(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    pal3_combatant_t *enemy,
    pal3_combatant_t *target,
    const pal3_combat_skill_disk_t *mode,
    u8 ally_index
)
{
    pal3_combatant_t *receiver;
    s32 hp_before;
    int interrupted_cast;
    if (!combat || !game || !assets || !enemy || !target ||
        !enemy->alive || !target->alive ||
        pal3_combat_basic_attack_blocked(target))
        return;
    receiver = pal3_combat_has_state(
            target, PAL3_COMBAT_STATE_REFLECTION
        ) ? enemy : target;
    hp_before = receiver->hp;
    interrupted_cast = target->casting != 0u;
    pal3_combat_apply_damage(
        receiver,
        pal3_combat_basic_attack_damage(
            combat, assets, enemy, target, 1u
        )
    );
    if (receiver != target || receiver->hp >= hp_before)
        return;
    pal3_combat_apply_enemy_normal_effect(
        combat, game, assets, enemy, target, mode
    );
    if (ally_index < combat->ally_count)
        pal3_combat_interrupt_ally_cast(
            combat, ally_index, interrupted_cast
        );
}

static void pal3_combat_apply_enemy_attack(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    pal3_combatant_t *enemy,
    u8 target_index
)
{
    const pal3_combat_actor_disk_t *actor;
    const pal3_combat_skill_disk_t *mode = 0;
    u32 index;
    if (target_index >= combat->ally_count)
        return;
    actor = pal3_asset_find_combat_actor(assets, enemy->actor_id);
    if (actor)
        mode = pal3_asset_find_combat_skill(
            assets, actor->normal_attack_mode_id
);
    if (!mode || mode->target_range < 4u)
        target_index = pal3_combat_protected_target(
            combat, target_index
        );
    for (index = 0u; index < combat->ally_count; ++index) {
        pal3_combatant_t *ally = &combat->allies[index];
        if (!ally->alive ||
            (mode && !pal3_combat_target_in_area(
                mode->target_range,
                combat->allies[target_index].slot,
                ally->slot
            )))
            continue;
        pal3_combat_apply_enemy_attack_target(
            combat, game, assets, enemy, ally, mode, (u8)index
        );
        if (!enemy->alive)
            return;
        if (!mode || mode->target_range < 4u)
            return;
    }
}

static u8 pal3_combat_random_alive(
    pal3_combat_t *combat,
    const pal3_combatant_t *combatants,
    u32 count
)
{
    u32 alive_count = 0u;
    u32 selected;
    u32 index;
    if (!combat || !combatants || count == 0u)
        return 0u;
    for (index = 0u; index < count; ++index) {
        if (combatants[index].alive)
            ++alive_count;
    }
    if (alive_count == 0u)
        return 0u;
    selected = pal3_combat_random_u32(combat) % alive_count;
    for (index = 0u; index < count; ++index) {
        if (!combatants[index].alive)
            continue;
        if (selected == 0u)
            return (u8)index;
        --selected;
    }
    return pal3_combat_first_alive(combatants, count);
}

static u8 pal3_combat_ally_ai_settings(
    const pal3_game_t *game,
    const pal3_combatant_t *combatant
)
{
    const pal3_party_member_state_t *member;
    if (!game || !combatant)
        return 0u;
    member = pal3_game_party_member_const(
        game, combatant->actor_id
    );
    return member
        ? (u8)(member->ai_settings & PAL3_COMBAT_AI_SETTING_MASK)
        : 0u;
}

static int pal3_combat_autonomous(
    const pal3_game_t *game,
    const pal3_combatant_t *combatant
)
{
    return (pal3_combat_ally_ai_settings(game, combatant) &
            PAL3_COMBAT_AI_CONTROL) != 0u ||
        pal3_combat_has_state(
            combatant, PAL3_COMBAT_STATE_CHAOS
        ) || pal3_combat_has_state(
            combatant, PAL3_COMBAT_STATE_MADNESS
        );
}

static u8 pal3_combat_random_chaos_target(
    pal3_combat_t *combat, const pal3_combatant_t *actor
)
{
    u32 count = 0u;
    u32 selected;
    u32 index;
    if (!combat || !actor)
        return PAL3_COMBAT_AUTO_TARGET_NONE;
    /* Retail's 11-slot AI pool is five allies followed by six enemies. */
    for (index = 0u; index < combat->ally_count; ++index) {
        if (combat->allies[index].alive &&
            &combat->allies[index] != actor)
            ++count;
    }
    for (index = 0u; index < combat->enemy_count; ++index) {
        if (combat->enemies[index].alive &&
            &combat->enemies[index] != actor)
            ++count;
    }
    if (count == 0u)
        return PAL3_COMBAT_AUTO_TARGET_NONE;
    selected = pal3_combat_random_u32(combat) % count;
    for (index = 0u; index < combat->ally_count; ++index) {
        if (!combat->allies[index].alive ||
            &combat->allies[index] == actor)
            continue;
        if (selected-- == 0u)
            return (u8)(PAL3_COMBAT_AUTO_TARGET_ALLY | index);
    }
    for (index = 0u; index < combat->enemy_count; ++index) {
        if (!combat->enemies[index].alive ||
            &combat->enemies[index] == actor)
            continue;
        if (selected-- == 0u)
            return (u8)index;
    }
    return PAL3_COMBAT_AUTO_TARGET_NONE;
}

static pal3_combatant_t *pal3_combat_chaos_target(
    pal3_combat_t *combat, u8 encoded_target
)
{
    u8 index;
    if (!combat || encoded_target == PAL3_COMBAT_AUTO_TARGET_NONE)
        return 0;
    index = (u8)(
        encoded_target & PAL3_COMBAT_AUTO_TARGET_INDEX_MASK
    );
    if ((encoded_target & PAL3_COMBAT_AUTO_TARGET_ALLY) != 0u)
        return index < combat->ally_count
            ? &combat->allies[index] : 0;
    return index < combat->enemy_count
        ? &combat->enemies[index] : 0;
}

typedef enum pal3_combat_chaos_action {
    PAL3_COMBAT_CHAOS_TECHNIQUE = 0,
    PAL3_COMBAT_CHAOS_ART = 1,
    PAL3_COMBAT_CHAOS_ITEM = 2,
    PAL3_COMBAT_CHAOS_ATTACK = 3
} pal3_combat_chaos_action_t;

static pal3_combat_chaos_action_t pal3_combat_random_chaos_action(
    pal3_combat_t *combat, int *targeted
)
{
    static const u8 actions[11] = {
        PAL3_COMBAT_CHAOS_ART,
        PAL3_COMBAT_CHAOS_TECHNIQUE,
        PAL3_COMBAT_CHAOS_ITEM,
        PAL3_COMBAT_CHAOS_ART,
        PAL3_COMBAT_CHAOS_TECHNIQUE,
        PAL3_COMBAT_CHAOS_ITEM,
        PAL3_COMBAT_CHAOS_ITEM,
        PAL3_COMBAT_CHAOS_ART,
        PAL3_COMBAT_CHAOS_TECHNIQUE,
        PAL3_COMBAT_CHAOS_ITEM,
        PAL3_COMBAT_CHAOS_ATTACK
    };
    u32 choice = pal3_combat_random_u32(combat) % 11u;
    if (targeted)
        *targeted = choice >= 3u;
    return (pal3_combat_chaos_action_t)actions[choice];
}

static u32 pal3_combat_chaos_fixed_threshold(
    pal3_combat_t *combat,
    int actor_is_ally,
    int targeted,
    u8 encoded_target
)
{
    u32 total = 0u;
    u32 count = 0u;
    u32 index;
    pal3_combatant_t *target;
    if (!combat)
        return 0u;
    if (targeted) {
        target = pal3_combat_chaos_target(combat, encoded_target);
        return target && target->hp > 0 ? (u32)target->hp : 0u;
    }
    if (actor_is_ally) {
        for (index = 0u; index < combat->enemy_count; ++index) {
            if (combat->enemies[index].alive &&
                combat->enemies[index].hp > 0) {
                total += (u32)combat->enemies[index].hp;
                ++count;
            }
        }
    } else {
        for (index = 0u; index < combat->ally_count; ++index) {
            if (combat->allies[index].alive &&
                combat->allies[index].hp > 0) {
                total += (u32)combat->allies[index].hp;
                ++count;
            }
        }
    }
    return count != 0u ? total / count : 0u;
}

static u32 pal3_combat_chaos_skill_hp_magnitude(
    const pal3_combat_skill_disk_t *skill
)
{
    s32 value;
    if (!skill)
        return 0u;
    value = skill->attribute_impact_values[0];
    if (value >= 0)
        return (u32)value;
    if (value == (-2147483647 - 1))
        return 2147483647u;
    return (u32)(-value);
}

static int pal3_combat_chaos_random_threshold(
    pal3_combat_t *combat,
    int actor_is_ally,
    int targeted,
    u8 encoded_target,
    s32 *threshold
)
{
    u32 total = 0u;
    u32 count = 0u;
    u32 baseline;
    u32 index;
    pal3_combatant_t *target;
    if (!combat || !threshold)
        return 0;
    if (targeted) {
        target = pal3_combat_chaos_target(combat, encoded_target);
        if (!target || !target->alive || target->hp <= 0)
            return 0;
        baseline = (u32)target->hp;
    } else {
        if (actor_is_ally) {
            for (index = 0u; index < combat->enemy_count; ++index) {
                if (combat->enemies[index].alive &&
                    combat->enemies[index].hp > 0) {
                    total += (u32)combat->enemies[index].max_hp;
                    ++count;
                }
            }
        } else {
            for (index = 0u; index < combat->ally_count; ++index) {
                if (combat->allies[index].alive &&
                    combat->allies[index].hp > 0) {
                    total += (u32)combat->allies[index].max_hp;
                    ++count;
                }
            }
        }
        if (count == 0u)
            return 0;
        baseline = total / count;
        if (baseline == 0u)
            return 0;
    }
    *threshold = (s32)(
        pal3_combat_random_u32(combat) % baseline
    );
    return 1;
}

static s32 pal3_combat_chaos_art_compare_delta(
    s32 hp_impact, s32 threshold
)
{
    return pal3_abs_s32(hp_impact - threshold);
}

static s32 pal3_combat_chaos_art_saved_delta(
    s32 hp_impact, s32 threshold
)
{
    return pal3_abs_s32(
        pal3_abs_s32(hp_impact) - pal3_abs_s32(threshold)
    );
}

static const pal3_combat_skill_disk_t *
pal3_combat_ally_chaos_skill(
    pal3_combat_t *combat,
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *ally,
    pal3_combat_chaos_action_t action,
    int targeted,
    u8 encoded_target
)
{
    const pal3_party_member_state_t *member;
    const pal3_combat_skill_disk_t *best = 0;
    u32 best_delta = 0xffffffffu;
    u32 threshold = 0u;
    s32 art_threshold = 0;
    s32 art_best_delta = 2147483647;
    u32 index;
    if (!combat || !game || !assets || !ally ||
        (action != PAL3_COMBAT_CHAOS_TECHNIQUE &&
         action != PAL3_COMBAT_CHAOS_ART) ||
        pal3_combat_has_state(ally, PAL3_COMBAT_STATE_SEAL))
        return 0;
    if (action == PAL3_COMBAT_CHAOS_ART) {
        threshold = pal3_combat_chaos_fixed_threshold(
            combat, 1, targeted, encoded_target
        );
    } else if (!pal3_combat_chaos_random_threshold(
            combat, 1, targeted, encoded_target, &art_threshold
        )) {
        return 0;
    }
    member = pal3_game_party_member_const(game, ally->actor_id);
    if (!member)
        return 0;
    for (index = 0u;
         index < member->skill_count &&
         index < PAL3_LEARNED_SKILL_CAPACITY;
         ++index) {
        const pal3_combat_skill_disk_t *skill =
            pal3_asset_find_combat_skill(
                assets, member->skill_ids[index]
            );
        if (!skill ||
            (action == PAL3_COMBAT_CHAOS_TECHNIQUE) !=
                (skill->skill_type == 0u) ||
            !pal3_combat_skill_has_resources(ally, skill) ||
            !pal3_combat_skill_has_special_resources(combat, game, ally, skill) ||
            skill->target_range != (targeted ? 3u : 4u))
            continue;
        if (action == PAL3_COMBAT_CHAOS_ART) {
            u32 magnitude = pal3_combat_chaos_skill_hp_magnitude(
                skill
            );
            u32 delta = magnitude >= threshold
                ? magnitude - threshold : threshold - magnitude;
            if (delta < best_delta) {
                best = skill;
                best_delta = delta;
            }
        } else {
            s32 compare_delta = pal3_combat_chaos_art_compare_delta(
                skill->attribute_impact_values[0], art_threshold
            );
            if (compare_delta < art_best_delta) {
                best = skill;
                art_best_delta = pal3_combat_chaos_art_saved_delta(
                    skill->attribute_impact_values[0], art_threshold
                );
            }
        }
    }
    return best;
}

static const pal3_game_item_disk_t *pal3_combat_ally_chaos_item(
    pal3_combat_t *combat,
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *ally,
    int targeted,
    u8 encoded_target
)
{
    const pal3_game_item_disk_t *best = 0;
    pal3_combatant_t *target;
    s32 threshold;
    s32 best_delta = 2147483647;
    u32 index;
    if (!combat || !game || !assets || !ally ||
        pal3_combat_has_state(
            ally, PAL3_COMBAT_STATE_FORBIDDEN
        ))
        return 0;
    if (targeted) {
        target = pal3_combat_chaos_target(combat, encoded_target);
        if (!target || !target->alive || target->hp <= 0)
            return 0;
        threshold = (s32)(
            pal3_combat_random_u32(combat) % (u32)target->hp
        );
    } else {
        threshold = (s32)pal3_combat_chaos_fixed_threshold(
            combat, 1, 0, encoded_target
        );
    }
    for (index = 0u; index < game->inventory_count; ++index) {
        const pal3_inventory_entry_t *entry =
            &game->inventory[index];
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(assets, entry->item_id);
        if (!item || item->place_of_use == 0u ||
            item->place_of_use == 2u ||
            entry->count <= pal3_combat_item_reserved_count(
                combat, entry->item_id
            ) || !pal3_combat_item_has_direct_effect(item) ||
            (targeted
                ? item->target_range != 1u && item->target_range != 3u
                : item->target_range != 2u && item->target_range != 4u))
            continue;
        {
            s32 impact;
            s32 magnitude;
            s32 delta;
            if (item->attribute_impact_types[0] == 1u) {
                impact =
                    (ally->max_hp / 100) *
                        item->attribute_impact_values[0] +
                    ((ally->max_hp % 100) *
                        item->attribute_impact_values[0]) / 100;
            } else if (item->attribute_impact_types[0] == 0u) {
                impact = item->attribute_impact_values[0];
            } else {
                impact = 0;
            }
            magnitude = pal3_abs_s32(impact);
            delta = pal3_abs_s32(magnitude - threshold);
            if (delta < best_delta) {
                best = item;
                best_delta = delta;
            }
        }
    }
    return best;
}

static const pal3_combat_skill_disk_t *
pal3_combat_enemy_chaos_skill(
    pal3_combat_t *combat,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *enemy,
    pal3_combat_chaos_action_t action,
    int targeted,
    u8 encoded_target,
    u8 *skill_level
)
{
    const pal3_combat_actor_disk_t *actor;
    const pal3_combat_skill_disk_t *best = 0;
    u8 best_level = 0u;
    u32 best_delta = 0xffffffffu;
    u32 threshold = 0u;
    s32 art_threshold = 0;
    s32 art_best_delta = 2147483647;
    u32 index;
    if (!combat || !assets || !enemy || !skill_level ||
        (action != PAL3_COMBAT_CHAOS_TECHNIQUE &&
         action != PAL3_COMBAT_CHAOS_ART) ||
        pal3_combat_has_state(enemy, PAL3_COMBAT_STATE_SEAL))
        return 0;
    if (action == PAL3_COMBAT_CHAOS_ART) {
        threshold = pal3_combat_chaos_fixed_threshold(
            combat, 0, targeted, encoded_target
        );
    } else if (!pal3_combat_chaos_random_threshold(
            combat, 0, targeted, encoded_target, &art_threshold
        )) {
        return 0;
    }
    actor = pal3_asset_find_combat_actor(assets, enemy->actor_id);
    if (!actor)
        return 0;
    for (index = 0u; index < 4u; ++index) {
        const pal3_combat_skill_disk_t *skill =
            pal3_asset_find_combat_skill(
                assets, actor->skill_ids[index]
            );
        if (!skill ||
            (action == PAL3_COMBAT_CHAOS_TECHNIQUE) !=
                (skill->skill_type == 0u) ||
            !pal3_combat_skill_has_resources(enemy, skill) ||
            skill->target_range != (targeted ? 3u : 4u))
            continue;
        if (action == PAL3_COMBAT_CHAOS_ART) {
            u32 magnitude = pal3_combat_chaos_skill_hp_magnitude(
                skill
            );
            u32 delta = magnitude >= threshold
                ? magnitude - threshold : threshold - magnitude;
            if (delta < best_delta) {
                best = skill;
                best_level = actor->skill_levels[index];
                best_delta = delta;
            }
        } else {
            s32 compare_delta = pal3_combat_chaos_art_compare_delta(
                skill->attribute_impact_values[0], art_threshold
            );
            if (compare_delta < art_best_delta) {
                best = skill;
                best_level = actor->skill_levels[index];
                art_best_delta = pal3_combat_chaos_art_saved_delta(
                    skill->attribute_impact_values[0], art_threshold
                );
            }
        }
    }
    if (best)
        *skill_level = best_level;
    return best;
}

static int pal3_combat_summon_ready(
    const pal3_combat_t *combat
)
{
    return combat && !combat->enemies[1].alive &&
        !combat->enemies[2].alive;
}

static int pal3_combat_summon_monsters(
    pal3_combat_t *combat,
    pal3_asset_bundle_t *assets
)
{
    pal3_combatant_t summoned[2];
    u32 pair;
    u32 first;
    u32 second;
    u32 index;
    if (!combat || !assets || !assets->combat.formation)
        return -1;
    /*
     * PAL3 v1.04 selects two different actors from this hard-coded set
     * and places them in global combat slots 5 and 7. Those are enemy
     * formation positions 0 and 2 after the five ally slots.
     */
    pair = pal3_combat_random_u32(combat) % 6u;
    first = pair >> 1u;
    second = pair & 1u;
    if (second >= first)
        ++second;
    for (index = 0u; index < 2u; ++index) {
        u32 actor_id = 7368u +
            (index == 0u ? first : second);
        const pal3_combat_actor_disk_t *actor =
            pal3_asset_find_combat_actor(assets, actor_id);
        u16 model_actor_id = pal3_combat_model_actor_id(assets, actor);
        u16 slot = (u16)(index * 2u);
        if (!actor || model_actor_id == 0u ||
            pal3_asset_bundle_load_actor_clip(
                assets, model_actor_id, "Z1"
            ) != PAL3_ASSET_OK ||
            pal3_combatant_init(
                &summoned[index],
                0,
                0,
                assets,
                actor_id,
                0,
                slot,
                &assets->combat.formation->enemy[slot],
                -23170
            ) != 0)
            return -2;
    }
    combat->enemy_count = 3u;
    combat->enemies[1] = summoned[0];
    combat->enemies[2] = summoned[1];
    return 0;
}

static void pal3_combat_randomize_ally_formation(
    pal3_combat_t *combat,
    const pal3_asset_bundle_t *assets,
    const pal3_combat_skill_disk_t *skill
)
{
    u8 slots[PAL3_FORMATION_POSITION_COUNT];
    u32 index;
    int changed = 0;
    if (!combat || !assets || !assets->combat.formation ||
        !skill ||
        skill->special_skill_id !=
            PAL3_SPECIAL_SKILL_RANDOM_FORMATION)
        return;
    for (index = 0u;
         index < PAL3_FORMATION_POSITION_COUNT;
         ++index)
        slots[index] = (u8)index;
    for (index = PAL3_FORMATION_POSITION_COUNT - 1u;
         index > 0u;
         --index) {
        u32 selected =
            pal3_combat_random_u32(combat) % (index + 1u);
        u8 temporary = slots[index];
        slots[index] = slots[selected];
        slots[selected] = temporary;
    }
    for (index = 0u; index < combat->ally_count; ++index) {
        if (combat->allies[index].slot != slots[index]) {
            changed = 1;
            break;
        }
    }
    if (!changed && combat->ally_count != 0u) {
        u32 replacement =
            combat->ally_count < PAL3_FORMATION_POSITION_COUNT
                ? combat->ally_count : 1u;
        u8 temporary = slots[0];
        slots[0] = slots[replacement];
        slots[replacement] = temporary;
    }
    for (index = 0u; index < combat->ally_count; ++index) {
        pal3_combatant_t *ally = &combat->allies[index];
        u8 new_slot = slots[index];
        ally->slot = new_slot;
        ally->world_x_q16 =
            assets->combat.formation->ally[new_slot].x_q16;
        ally->world_z_q16 =
            assets->combat.formation->ally[new_slot].z_q16;
    }
}

static int pal3_combat_skill_benefits_target(
    const pal3_combat_skill_disk_t *skill,
    const pal3_combatant_t *target
)
{
    const s32 current[3] = {
        target ? target->hp : 0,
        target ? target->sp : 0,
        target ? target->mp : 0
    };
    const s32 maximum[3] = {
        target ? target->max_hp : 0,
        target ? target->max_sp : 0,
        target ? target->max_mp : 0
    };
    u32 index;
    if (!skill || !target)
        return 0;
    if (!target->alive)
        return pal3_combat_skill_revives(skill);
    for (index = 0u; index < 3u; ++index) {
        if ((skill->attribute_impact_values[index] > 0 ||
             skill->attribute_impact_types[index] == 2u) &&
            current[index] < maximum[index])
            return 1;
    }
    for (index = 0u; index < PAL3_COMBAT_STATE_COUNT; ++index) {
        u8 impact = skill->combat_state_impact_types[index];
        u32 bit = PAL3_COMBAT_STATE_BIT(index);
        if ((impact == 1u && !(target->status_mask & bit)) ||
            (impact == 2u && (target->status_mask & bit)))
            return 1;
    }
    return 0;
}

static u8 pal3_combat_enemy_support_target(
    const pal3_combat_t *combat,
    const pal3_combat_skill_disk_t *skill
)
{
    u32 index;
    u8 selected = PAL3_COMBAT_ENEMY_CAPACITY;
    if (!combat || !skill)
        return PAL3_COMBAT_ENEMY_CAPACITY;
    for (index = 0u; index < combat->enemy_count; ++index) {
        const pal3_combatant_t *target = &combat->enemies[index];
        if (!pal3_combat_skill_benefits_target(skill, target))
            continue;
        if (!target->alive &&
            pal3_combat_skill_revives(skill))
            return (u8)index;
        if (selected == PAL3_COMBAT_ENEMY_CAPACITY ||
            target->hp < combat->enemies[selected].hp)
            selected = (u8)index;
    }
    return selected;
}

static int pal3_combat_enemy_skill_target(
    pal3_combat_t *combat,
    const pal3_combat_skill_disk_t *skill,
    u8 *target_index
)
{
    u8 selected;
    u32 index;
    if (!combat || !skill || !target_index)
        return 0;
    if (skill->special_skill_id ==
            PAL3_SPECIAL_SKILL_SUMMON_MONSTERS)
        return pal3_combat_summon_ready(combat);
    if (skill->target_range == 1u) {
        selected = pal3_combat_enemy_support_target(
            combat, skill
        );
        if (selected >= combat->enemy_count)
            return 0;
        *target_index = selected;
        return 1;
    }
    if (skill->target_range == 2u) {
        for (index = 0u; index < combat->enemy_count; ++index) {
            if (pal3_combat_skill_benefits_target(
                    skill, &combat->enemies[index]
                )) {
                *target_index = 0u;
                return 1;
            }
        }
        return 0;
    }
    if (skill->target_range == 3u) {
        if (pal3_combat_side_defeated(
                combat->allies, combat->ally_count
            ))
            return 0;
        *target_index = pal3_combat_first_alive(
            combat->allies, combat->ally_count
        );
        return 1;
    }
    if (skill->target_range >= 4u &&
        skill->target_range <= 6u &&
        !pal3_combat_side_defeated(
            combat->allies, combat->ally_count
        )) {
        *target_index = 0u;
        return 1;
    }
    return 0;
}

static const pal3_combat_skill_disk_t *
pal3_combat_enemy_select_skill(
    pal3_combat_t *combat,
    const pal3_asset_bundle_t *assets,
    pal3_combatant_t *enemy,
    u8 *skill_level,
    u8 *target_index
)
{
    const pal3_combat_actor_disk_t *actor;
    u8 candidate_slots[4];
    u8 candidate_count = 0u;
    u8 index;
    u8 choice;
    if (!combat || !assets || !enemy ||
        !skill_level || !target_index)
        return 0;
    actor = pal3_asset_find_combat_actor(
        assets, enemy->actor_id
    );
    if (!actor)
        return 0;
    if (pal3_combat_has_state(enemy, PAL3_COMBAT_STATE_SEAL)) {
        return 0;
    }
    if (enemy->actor_id == 739u && enemy->mp == enemy->max_mp) {
        const pal3_combat_skill_disk_t *skill =
            pal3_asset_find_combat_skill(assets, 7709u);
        if (skill && pal3_combat_skill_has_resources(enemy, skill) &&
            pal3_combat_enemy_skill_target(
                combat, skill, target_index
            )) {
            *skill_level = 1u;
            return skill;
        }
    }
    for (index = 0u; index < 4u; ++index) {
        const pal3_combat_skill_disk_t *skill;
        u8 ignored_target;
        if (actor->skill_ids[index] == 0u ||
            actor->skill_levels[index] == 0u)
            continue;
        skill = pal3_asset_find_combat_skill(
            assets, actor->skill_ids[index]
        );
        if (!skill)
            continue;
        if (!pal3_combat_skill_has_resources(enemy, skill))
            continue;
        if (!pal3_combat_enemy_skill_target(
                combat, skill, &ignored_target
            ))
            continue;
        candidate_slots[candidate_count++] = index;
    }
    if (candidate_count == 0u)
        return 0;
    /*
     * PAL3 v1.04 function 0x4F5330 collects the currently valid
     * skills and selects RNG % candidate_count. Normal attack is the
     * fallback when that skill path has no valid candidate.
     */
    choice = (u8)(
        pal3_combat_random_u32(combat) %
        candidate_count
    );
    index = candidate_slots[choice];
    {
        const pal3_combat_skill_disk_t *skill =
            pal3_asset_find_combat_skill(
                assets, actor->skill_ids[index]
            );
        if (!skill ||
            !pal3_combat_enemy_skill_target(
                combat, skill, target_index
            ))
            return 0;
        if (skill->target_range == 3u ||
            skill->target_range == 5u ||
            skill->target_range == 6u)
            *target_index = pal3_combat_random_alive(
                combat, combat->allies, combat->ally_count
            );
        *skill_level = actor->skill_levels[index];
        return skill;
    }
}

static u32 pal3_combat_random_15(pal3_combat_t *combat)
{
    return (pal3_combat_random_u32(combat) >> 16u) & 0x7fffu;
}

static u8 pal3_combat_position_element(
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *combatant
)
{
    if (!combatant)
        return PAL3_ELEMENT_NONE;
    if (combatant->slot < PAL3_ELEMENT_COUNT)
        return (u8)combatant->slot;
    if (combatant->slot == PAL3_FORMATION_POSITION_COUNT - 1u &&
        assets && assets->combat.formation)
        return assets->combat.formation->scene_element;
    return PAL3_ELEMENT_NONE;
}

static int pal3_combat_art_hp_coefficient(
    pal3_combat_t *combat,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *caster,
    const pal3_combatant_t *target,
    const pal3_combat_skill_disk_t *skill,
    s32 *impact_out
)
{
    static const u8 element_overcomes[PAL3_ELEMENT_COUNT] = {
        PAL3_ELEMENT_FIRE,
        PAL3_ELEMENT_THUNDER,
        PAL3_ELEMENT_EARTH,
        PAL3_ELEMENT_WIND,
        PAL3_ELEMENT_WATER
    };
    u8 skill_elements[2];
    u32 skill_element_count = 0u;
    u32 actor_level;
    s32 coefficient;
    u32 base_value;
    u32 numerator;
    u32 value;
    u32 spread;
    u32 offset;
    u32 element_index;
    u8 position_element = PAL3_ELEMENT_NONE;
    int caster_is_ally;
    if (!combat || !assets || !caster || !target || !skill ||
        !impact_out || skill->skill_type == 0u ||
        skill->attribute_impact_values[0] == 0)
        return 0;
    for (element_index = 0u;
         element_index < PAL3_ELEMENT_COUNT;
         ++element_index) {
        if (skill->element_attributes[element_index] == 1 &&
            skill_element_count < 2u)
            skill_elements[skill_element_count++] = (u8)element_index;
    }
    caster_is_ally = pal3_combat_is_ally(combat, caster);
    actor_level = caster->level_before != 0u
        ? caster->level_before : 1u;
    coefficient = (s32)skill->attribute_impact_values[0];
    base_value = (u32)(
        coefficient < 0 ? -coefficient : coefficient
    );
    numerator = base_value * (
        actor_level + (caster_is_ally ? 20u : 2u)
    );
    value = numerator / 20u;
    /*
     * Retail action 0x105 covers skill types 1..4.  Its caller at
     * 0x4EEFDF..0x4EEFF1 sends every non-zero HP coefficient through
     * 0x4F98B0(case 2), including percentage impacts; it does not require
     * a five-element attribute or a negative coefficient.  0x4F99E7 uses
     * the actor level and absolute GDB coefficient.  Its player factor is
     * level*0.05+1.0; the enemy factor is level*0.05+0.1.  The x87 result
     * is truncated toward zero, while the coefficient sign is restored
     * before the formation modifiers.
     */
    spread = (value + 5u) / 10u;
    if (spread != 0u) {
        offset = pal3_combat_random_15(combat) % spread;
        if ((pal3_combat_random_15(combat) & 1023u) >= 512u)
            value += offset;
        else
            value -= offset;
    }
    if (caster_is_ally) {
        position_element = pal3_combat_position_element(
            assets, caster
        );
        if (position_element < PAL3_ELEMENT_COUNT) {
            for (element_index = 0u;
                 element_index < skill_element_count;
                 ++element_index) {
                if (skill_elements[element_index] == position_element) {
                    value += value / 2u;
                    break;
                }
            }
            for (element_index = 0u;
                 element_index < skill_element_count;
                 ++element_index) {
                if (element_overcomes[position_element] ==
                    skill_elements[element_index])
                    value -= value / 2u;
            }
        }
    } else if (pal3_combat_is_ally(combat, target)) {
        position_element = pal3_combat_position_element(
            assets, target
        );
        if (position_element < PAL3_ELEMENT_COUNT) {
            for (element_index = 0u;
                 element_index < skill_element_count;
                 ++element_index) {
                if (element_overcomes[skill_elements[element_index]] ==
                    position_element)
                    value += value / 10u;
            }
            for (element_index = 0u;
                 element_index < skill_element_count;
                ++element_index) {
                if (element_overcomes[position_element] ==
                    skill_elements[element_index])
                    value -= value / 2u;
            }
        }
    } else {
        value = 0u;
    }
    *impact_out = coefficient > 0
        ? (s32)value : -(s32)value;
    return 1;
}

static int pal3_combat_technique_hp_coefficient(
    pal3_combat_t *combat,
    const pal3_combatant_t *caster,
    const pal3_combatant_t *target,
    const pal3_combat_skill_disk_t *skill,
    s32 *impact_out,
    u8 *impact_type_out
)
{
    s32 coefficient;
    u32 magnitude;
    u32 spread;
    u32 offset;
    u32 actor_level;
    if (!combat || !caster || !target || !skill || !impact_out ||
        !impact_type_out || skill->skill_type != 0u ||
        skill->attribute_impact_values[0] == 0)
        return 0;
    coefficient = (s32)skill->attribute_impact_values[0];
    if (!pal3_combat_is_ally(combat, caster)) {
        *impact_out = coefficient;
        return 1;
    }
    /*
     * Player character techniques use retail action 0x104. Single-target
     * ally skills force HP impact type 1; group healing remains direct.
     * enemy slots keep a direct impact and take two high-15 RNG samples
     * for the signed +/-10-percent layer at 0x4EF020..0x4EF0DD.
     */
    if (pal3_combat_is_ally(combat, target) && skill->target_range == 1u) {
        *impact_type_out = 1u;
    } else if (!pal3_combat_is_ally(combat, target)) {
        magnitude = (u32)(
            coefficient < 0 ? -coefficient : coefficient
        );
        spread = (magnitude + 5u) / 10u;
        if (spread != 0u) {
            offset = pal3_combat_random_15(combat) % spread;
            if ((pal3_combat_random_15(combat) & 1023u) >= 512u)
                coefficient += (s32)offset;
            else
                coefficient -= (s32)offset;
        }
    }
    /* 4102 / 洒金笺 replaces its GDB coefficient after that branch. */
    if (skill->skill_id == 4102u) {
        actor_level = caster->level_before != 0u
            ? caster->level_before : 1u;
        coefficient = (s32)(actor_level * 2u + 40u);
    }
    *impact_out = coefficient;
    return 1;
}

static s32 pal3_combat_skill_hp_impact(
    pal3_combat_t *combat,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *caster,
    const pal3_combatant_t *target,
    const pal3_combat_skill_disk_t *skill,
    u8 *impact_type_out
)
{
    s32 coefficient;
    if (!skill || !impact_type_out)
        return 0;
    *impact_type_out = skill->attribute_impact_types[0];
    if (pal3_combat_technique_hp_coefficient(
            combat, caster, target, skill, &coefficient,
            impact_type_out
        ))
        return coefficient;
    if (pal3_combat_art_hp_coefficient(
            combat, assets, caster, target, skill,
            &coefficient
        ))
        return coefficient;
    return skill->attribute_impact_values[0];
}

static s32 pal3_combat_apply_hp_impact(
    pal3_combatant_t *target,
    u8 impact_type,
    s32 impact_value
)
{
    s32 amount;
    if (!target || !target->alive || impact_value == 0 ||
        pal3_combat_has_state(
            target, PAL3_COMBAT_STATE_INVISIBLE
        ))
        return 0;
    if (impact_type == 2u) {
        amount = target->max_hp - target->hp;
        target->hp = target->max_hp;
        return -amount;
    }
    amount = impact_value;
    if (impact_type == 1u)
        amount = (target->max_hp / 100) * impact_value +
            ((target->max_hp % 100) * impact_value) / 100;
    if (amount < 0) {
        s32 damage = -amount;
        pal3_combat_apply_damage(target, damage);
        return damage;
    }
    target->hp += amount;
    if (target->hp > target->max_hp)
        target->hp = target->max_hp;
    return -amount;
}

static s32 pal3_combat_apply_skill_attributes(
    pal3_combat_t *combat,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *caster,
    pal3_combatant_t *target,
    const pal3_combat_skill_disk_t *skill
)
{
    s32 amount;
    s32 hp_impact_value;
    s32 hp_result;
    u8 hp_impact_type;
    if (!combat || !assets || !caster || !target || !skill)
        return 0;
    hp_impact_value = pal3_combat_skill_hp_impact(
        combat, assets, caster, target, skill, &hp_impact_type
    );
    if (!target->alive && pal3_combat_skill_revives(skill)) {
        target->alive = 1u;
        target->hp = 0;
        target->status_mask &=
            ~PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_DEATH);
    }
    if (!target->alive)
        return 0;
    hp_result = pal3_combat_apply_hp_impact(
        target,
        hp_impact_type,
        hp_impact_value
    );
    amount = skill->attribute_impact_values[1];
    if (skill->attribute_impact_types[1] == 1u)
        amount =
            (target->max_sp / 100) * amount +
            ((target->max_sp % 100) * amount) / 100;
    else if (skill->attribute_impact_types[1] == 2u)
        amount = target->max_sp - target->sp;
    target->sp += amount;
    if (target->sp < 0)
        target->sp = 0;
    if (target->sp > target->max_sp)
        target->sp = target->max_sp;
    amount = skill->attribute_impact_values[2];
    if (skill->attribute_impact_types[2] == 1u)
        amount =
            (target->max_mp / 100) * amount +
            ((target->max_mp % 100) * amount) / 100;
    else if (skill->attribute_impact_types[2] == 2u)
        amount = target->max_mp - target->mp;
    target->mp += amount;
    if (target->mp < 0)
        target->mp = 0;
    if (target->mp > target->max_mp)
        target->mp = target->max_mp;
    pal3_combat_apply_skill_states(combat, target, skill);
    if (target->alive)
        target->status_mask &=
            ~PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_DEATH);
    /* Retail HP application returns nominal positive healing, including
     * a full-health target, which is used by the 4102 money charge. */
    return -hp_result;
}

static int __attribute__((noinline, optimize("Oz")))
pal3_combat_apply_skill_target(
    pal3_combat_t *combat,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *caster,
    pal3_combatant_t *target,
    const pal3_combat_skill_disk_t *skill,
    int hostile
)
{
    if (!combat || !assets || !caster || !target || !skill)
        return 0;
    /* “界” suppresses hostile arts, but not type-0 character techniques. */
    if (hostile && skill->skill_type != 0u &&
        pal3_combat_has_state(target, PAL3_COMBAT_STATE_WARD))
        return 1;
    if (hostile && !pal3_combat_special_attack_succeeds(
            combat, caster, target, skill
        ))
        return 0;
    pal3_combat_apply_skill_attributes(
        combat, assets, caster, target, skill
    );
    return 1;
}

static s32 pal3_field_clamp(long long value, s32 minimum, s32 maximum)
{
    if (value < minimum) return minimum;
    if (value > maximum) return maximum;
    return (s32)value;
}

/* The GDB resource impact selectors are absolute, percent, full, permanent.
 * Only the five poisons persist outside battle in the existing save format.
 * A battle-only buff therefore has no field effect and costs nothing. */
static int pal3_field_apply_effects(
    const pal3_game_t *game, const pal3_asset_bundle_t *assets,
    u8 member_index, pal3_party_member_state_t *member,
    const u8 *types, const s16 *values, const u8 *states,
    int permanent
)
{
    u32 index;
    int changed = 0;
    int revive = states[PAL3_COMBAT_STATE_DEATH] == 2u;
    if (member->current_hp <= 0 && !revive)
        return 0;
    for (index = 0u; index < 12u; ++index) {
        s32 before;
        s32 after;
        if (types[index] == 3u && permanent) {
            before = member->attributes[index];
            after = pal3_field_clamp(
                (long long)before + values[index],
                index == 0u ? 1 : 0, 2147483647
            );
            member->attributes[index] = after;
        } else if (index < 3u && types[index] <= 2u) {
            s32 maximum = pal3_game_party_attribute_effective(
                game, assets, member_index, (u8)index
            );
            long long amount = values[index];
            s32 *current = index == 0u ? &member->current_hp
                : index == 1u ? &member->current_sp : &member->current_mp;
            before = *current;
            if (types[index] == 1u)
                amount = (long long)maximum * amount / 100;
            if (types[index] == 2u)
                amount = (long long)maximum - before;
            after = pal3_field_clamp((long long)before + amount, 0, maximum);
            *current = after;
        } else {
            continue;
        }
        if (before != after) changed = 1;
    }
    for (index = 0u; index <= PAL3_COMBAT_STATE_POISON_EARTH; ++index) {
        u32 before = member->persistent_status_mask;
        u32 bit = PAL3_COMBAT_STATE_BIT(index);
        if (states[index] == 1u) member->persistent_status_mask |= bit;
        if (states[index] == 2u) member->persistent_status_mask &= ~bit;
        if (before != member->persistent_status_mask) changed = 1;
    }
    return changed;
}

static int pal3_field_item_actor_allowed(
    const pal3_game_item_disk_t *item, u32 actor_id
)
{
    u32 index;
    int restricted = 0;
    for (index = 0u; index < PAL3_PARTY_MEMBER_CAPACITY; ++index) {
        if (item->applicable_actors[index]) restricted = 1;
        if (pal3_party_combat_actor(index) == actor_id &&
            item->applicable_actors[index]) return 1;
    }
    /* Consumables encode all-zero actor flags; equipment uses an allow list. */
    return !restricted;
}

const pal3_scn_node_disk_t *pal3_game_treasure_hint_node(
    const pal3_game_t *game, const pal3_asset_bundle_t *assets)
{
    const pal3_scn_node_disk_t *node;
    if (!game || !assets || !game->treasure_hint_ticks ||
        !game->treasure_hint_object) return 0;
    node = pal3_scene_node_by_id(&assets->scene, game->treasure_hint_object - 1u);
    if (!node || node->node_type != 24u ||
        game->objects[node->index].disabled ||
        pal3_progress_bit(game->pickup_taken_words,
            pal3_scene_pickup_slot(&assets->scene, node->index))) return 0;
    return node;
}

void pal3_game_field_effects_tick(pal3_game_t *game)
{
    if (!game) return;
    /* Field logic advances by 33 ms. Retail 0x40c541 expires at 60 seconds. */
    if (game->field_effects_mask) {
        game->field_effects_ms = game->field_effects_ms > 33u
            ? game->field_effects_ms - 33u : 0u;
        if (!game->field_effects_ms) game->field_effects_mask=0u;
        game->encounter_lure_ms = (game->field_effects_mask & PAL3_FIELD_LURE)
            ? game->field_effects_ms : 0u;
    } else {
        /* Older save/host callers can still supply the previous lure timer. */
        game->encounter_lure_ms = game->encounter_lure_ms > 33u
            ? game->encounter_lure_ms - 33u : 0u;
    }
    if (game->treasure_hint_ticks) {
        --game->treasure_hint_ticks;
        if(game->treasure_hint_ticks==30u) {
            /* Retail queue: pan to the hidden item, return to the player,
             * wait one second, then release the camera and player controls. */
            pal3_camera_state_restore(game,&game->treasure_hint_camera);
            pal3_game_camera_follow(game,0);
        }
        if(!game->treasure_hint_ticks) {
            pal3_camera_state_restore(game,&game->treasure_hint_camera);
            game->treasure_hint_object=0u;
        }
    }
}

static pal3_outside_item_result_t pal3_field_scene_item(
    pal3_game_t *game, const pal3_asset_bundle_t *assets, u32 item_id)
{
    u32 i;
    if (item_id >= 6402u && item_id <= 6406u) {
        if (game->combat_pending)
            return PAL3_OUTSIDE_ITEM_WRONG_PLACE;
        if (pal3_game_inventory_remove(game, item_id, 1u) != 0)
            return PAL3_OUTSIDE_ITEM_NOT_OWNED;
        /* 0x49D11E..0x49D19A dispatches these exact IDs. 0x410580
         * preserves existing flags and restarts their shared 60s clock;
         * repeated use is allowed even with no enemy in the current scene. */
        if (game->encounter_lure_ms) game->field_effects_mask |= PAL3_FIELD_LURE;
        game->field_effects_mask |= (u8)(1u << (item_id-6402u));
        game->field_effects_ms=60000u;
        game->encounter_lure_ms = (game->field_effects_mask & PAL3_FIELD_LURE) ? 60000u : 0u;
        return PAL3_OUTSIDE_ITEM_OK;
    }
    /* Retail 0x421ea0 selects the first active, uncollected type-24 object.
     * Type 26/41 boxes and script-driven NPC rewards are not mouse targets. */
    for (i = 0u; i < assets->scene.node_count; ++i) {
        const pal3_scn_node_disk_t *node = &assets->scene.nodes[i];
        u16 slot = pal3_scene_pickup_slot(&assets->scene, node->index);
        if (node->node_type != 24u ||
            !slot || game->objects[node->index].disabled ||
            pal3_progress_bit(game->pickup_taken_words, slot)) continue;
        if (game->treasure_hint_ticks || pal3_game_camera_animation_active(game))
            return PAL3_OUTSIDE_ITEM_NO_EFFECT;
        if (pal3_game_inventory_remove(game, item_id, 1u) != 0)
            return PAL3_OUTSIDE_ITEM_NOT_OWNED;
        game->treasure_hint_object = node->index + 1u;
        pal3_camera_state_save(game,&game->treasure_hint_camera);
        pal3_game_camera_follow(game,0);
        s32 focus_x=game->camera_eye_x_q16+pal3_div_s64_s32(
            (long long)game->camera_forward_x_q15*game->camera_distance_q16,32768);
        s32 focus_y=game->camera_eye_y_q16+pal3_div_s64_s32(
            (long long)game->camera_forward_y_q15*game->camera_distance_q16,32768);
        s32 focus_z=game->camera_eye_z_q16+pal3_div_s64_s32(
            (long long)game->camera_forward_z_q15*game->camera_distance_q16,32768);
        s32 dx=(node->position_x_q16-focus_x)>>16;
        s32 dy=(node->position_y_q16-focus_y)>>16;
        s32 dz=(node->position_z_q16-focus_z)>>16;
        u32 distance=pal3_npc_sqrt((unsigned long long)(long long)dx*dx+
            (unsigned long long)(long long)dy*dy+(unsigned long long)(long long)dz*dz);
        u32 ticks=distance*3u/5u;
        if(!ticks)ticks=1u;
        if(ticks>1800u)ticks=1800u;
        pal3_game_camera_move(game,game->camera_eye_x_q16+dx*65536,
            game->camera_eye_y_q16+dy*65536,game->camera_eye_z_q16+dz*65536,ticks,0);
        game->treasure_hint_ticks=(u16)(ticks+30u);
        game->touch_destination_active=0u;
        game->player.moving=0u;
        return PAL3_OUTSIDE_ITEM_OK;
    }
    return PAL3_OUTSIDE_ITEM_NO_EFFECT;
}

pal3_outside_item_result_t pal3_game_item_use_outside(
    pal3_game_t *game, const pal3_asset_bundle_t *assets,
    u32 item_id, u8 target_index
)
{
    const pal3_game_item_disk_t *item;
    pal3_party_member_state_t replacements[PAL3_PARTY_MEMBER_CAPACITY];
    u8 changed[PAL3_PARTY_MEMBER_CAPACITY] = {0};
    u8 states[PAL3_COMBAT_STATE_COUNT];
    s16 values[12];
    u32 index;
    int any_change = 0;
    if (!game || !assets || game->combat.active)
        return PAL3_OUTSIDE_ITEM_INVALID;
    item = pal3_asset_find_game_item(assets, item_id);
    if (!item) return PAL3_OUTSIDE_ITEM_INVALID;
    if (item->place_of_use != 2u && item->place_of_use != 3u)
        return PAL3_OUTSIDE_ITEM_WRONG_PLACE;
    if (pal3_game_inventory_count(game, item_id) == 0u)
        return PAL3_OUTSIDE_ITEM_NOT_OWNED;
    if ((item_id >= 6402u && item_id <= 6406u &&
            (item->special_type == 0u || (item_id == 6405u && item->special_type == 4u))) ||
        (item_id == 6407u && item->special_type == 5u))
        return pal3_field_scene_item(game, assets, item_id);
    if (item->special_type != 0u &&
        (item->special_type < 7u || item->special_type > 15u))
        return PAL3_OUTSIDE_ITEM_SPECIAL;
    if (item->target_range != 1u && item->target_range != 2u)
        return PAL3_OUTSIDE_ITEM_INVALID_TARGET;
    if (item->target_range == 1u &&
        (target_index >= PAL3_PARTY_MEMBER_CAPACITY ||
         !pal3_game_actor_in_team(game, game->party_members[target_index].actor_id) ||
         !pal3_field_item_actor_allowed(item, game->party_members[target_index].actor_id)))
        return PAL3_OUTSIDE_ITEM_INVALID_TARGET;
    for (index = 0u; index < PAL3_COMBAT_STATE_COUNT; ++index)
        states[index] = pal3_combat_item_state_impact(item, index);
    for (index = 0u; index < 12u; ++index)
        values[index] = item->attribute_impact_values[index];
    for (index = 0u; index < PAL3_PARTY_MEMBER_CAPACITY; ++index) {
        pal3_party_member_state_t *member = &game->party_members[index];
        if ((item->target_range == 1u && index != target_index) ||
            !pal3_game_actor_in_team(game, member->actor_id) ||
            !pal3_field_item_actor_allowed(item, member->actor_id)) continue;
        replacements[index] = *member;
        if (item->special_type >= 7u && item->special_type <= 11u) {
            /* Retail GDB: 炎宿/雷觉/风源/水境/土隐 teach the first
             * fire/thunder/wind/water/earth art. The skill table supplies
             * character restrictions and later use-based progression. */
            static const u16 first_skills[5] = {306u, 311u, 301u, 316u, 321u};
            const pal3_combat_skill_disk_t *learn = pal3_asset_find_combat_skill(
                assets, first_skills[item->special_type - 7u]
            );
            int learned;
            if (!learn) return PAL3_OUTSIDE_ITEM_INVALID;
            if (member->current_hp <= 0) continue;
            learned = pal3_game_skill_add_to_member(&replacements[index], learn);
            if (learned == -3) return PAL3_OUTSIDE_ITEM_INVALID_TARGET;
            if (learned < 0) return PAL3_OUTSIDE_ITEM_INVALID;
            if (learned > 0 && pal3_game_member_refresh_skills(
                    &replacements[index], assets
                ) < 0) return PAL3_OUTSIDE_ITEM_INVALID;
            changed[index] = learned > 0;
        } else if (item->special_type == 15u) {
            /* Gold Gu King: the retail item description specifies +1 level.
             * Reuse the same growth and XP table as normal battle rewards. */
            if (member->current_hp <= 0 || !assets->combat.level_experience ||
                member->level == 0u || member->level >= 99u ||
                member->level >= assets->combat.level_count) continue;
            pal3_game_apply_level_growth(&replacements[index], index, member->level + 1u, assets);
            if (replacements[index].experience <
                assets->combat.level_experience[member->level])
                replacements[index].experience =
                    assets->combat.level_experience[member->level];
            changed[index] = 1u;
        } else {
            changed[index] = (u8)pal3_field_apply_effects(
                game, assets, (u8)index, &replacements[index],
                item->attribute_impact_types, values,
                states, 1
            );
        }
        any_change |= changed[index];
    }
    if (!any_change) return PAL3_OUTSIDE_ITEM_NO_EFFECT;
    /* Commit inventory and targets only after every target has been evaluated. */
    if (pal3_game_inventory_remove(game, item_id, 1u) != 0)
        return PAL3_OUTSIDE_ITEM_NOT_OWNED;
    for (index = 0u; index < PAL3_PARTY_MEMBER_CAPACITY; ++index)
        if (changed[index]) game->party_members[index] = replacements[index];
    return PAL3_OUTSIDE_ITEM_OK;
}

static int pal3_game_outside_skill_apply_member(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 member_index,
    const pal3_combat_skill_disk_t *skill,
    int commit
)
{
    pal3_party_member_state_t *member;
    pal3_party_member_state_t replacement;
    s16 values[12];
    u32 index;
    int changed;
    if (!game || !assets || !skill ||
        member_index >= PAL3_PARTY_MEMBER_CAPACITY)
        return 0;
    member = &game->party_members[member_index];
    replacement = *member;
    for (index = 0u; index < 12u; ++index)
        values[index] = skill->attribute_impact_values[index];
    changed = pal3_field_apply_effects(
        game, assets, member_index, &replacement,
        skill->attribute_impact_types, values,
        skill->combat_state_impact_types, 0
    );
    if (commit && changed) *member = replacement;
    return changed;
}

pal3_outside_skill_result_t __attribute__((noinline, optimize("Oz")))
pal3_game_skill_use_outside(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 caster_index,
    u32 skill_id,
    u8 target_index
)
{
    pal3_party_member_state_t *caster;
    const pal3_combat_skill_disk_t *skill;
    s32 sp_cost;
    s32 mp_cost;
    u32 index;
    int learned = 0;
    int changed = 0;
    if (!game || !assets || game->combat.active ||
        caster_index >= PAL3_PARTY_MEMBER_CAPACITY)
        return PAL3_OUTSIDE_SKILL_INVALID;
    caster = &game->party_members[caster_index];
    skill = pal3_asset_find_combat_skill(assets, skill_id);
    if (!skill || caster->current_hp <= 0 ||
        pal3_game_skill_actor_index(caster->actor_id) < 0 ||
        !skill->applicable_actors[pal3_game_skill_actor_index(caster->actor_id)] ||
        !pal3_game_actor_in_team(game, caster->actor_id))
        return PAL3_OUTSIDE_SKILL_INVALID;
    for (index = 0u;
         index < caster->skill_count &&
         index < PAL3_LEARNED_SKILL_CAPACITY;
         ++index) {
        if (caster->skill_ids[index] == skill_id) {
            learned = 1;
            break;
        }
    }
    if (!learned)
        return PAL3_OUTSIDE_SKILL_INVALID;
    if (!skill->usable_outside_combat)
        return PAL3_OUTSIDE_SKILL_COMBAT_ONLY;
    if (skill->target_range != 1u && skill->target_range != 2u)
        return PAL3_OUTSIDE_SKILL_INVALID_TARGET;
    sp_cost = pal3_combat_resource_cost(
        skill->sp_consume_impact_type,
        skill->sp_consume_value,
        pal3_game_party_attribute_effective(
            game, assets, caster_index, 1u
        ),
        pal3_game_equipment_modifier(
            game, assets, caster_index,
            PAL3_EQUIPMENT_SP_SAVING
        )
    );
    mp_cost = pal3_combat_resource_cost(
        skill->mp_consume_impact_type,
        skill->mp_consume_value,
        pal3_game_party_attribute_effective(
            game, assets, caster_index, 2u
        ),
        pal3_game_equipment_modifier(
            game, assets, caster_index,
            PAL3_EQUIPMENT_MP_SAVING
        )
    );
    if (caster->current_sp < sp_cost ||
        caster->current_mp < mp_cost)
        return PAL3_OUTSIDE_SKILL_NO_RESOURCE;
    if (skill->target_range == 1u) {
        pal3_party_member_state_t *target;
        if (target_index >= PAL3_PARTY_MEMBER_CAPACITY)
            return PAL3_OUTSIDE_SKILL_INVALID_TARGET;
        target = &game->party_members[target_index];
        if (!pal3_game_actor_in_team(game, target->actor_id))
            return PAL3_OUTSIDE_SKILL_INVALID_TARGET;
        changed = pal3_game_outside_skill_apply_member(
            game, assets, target_index, skill, 0
        );
        if (!changed)
            return PAL3_OUTSIDE_SKILL_NO_EFFECT;
    } else {
        for (index = 0u;
             index < PAL3_PARTY_MEMBER_CAPACITY;
             ++index) {
            pal3_party_member_state_t *target =
                &game->party_members[index];
            if (pal3_game_actor_in_team(game, target->actor_id) &&
                pal3_game_outside_skill_apply_member(
                    game, assets, (u8)index, skill, 0
                ))
                changed = 1;
        }
        if (!changed)
            return PAL3_OUTSIDE_SKILL_NO_EFFECT;
    }
    caster->current_sp -= sp_cost;
    caster->current_mp -= mp_cost;
    if (skill->target_range == 1u) {
        (void)pal3_game_outside_skill_apply_member(
            game, assets, target_index, skill, 1
        );
    } else {
        for (index = 0u;
             index < PAL3_PARTY_MEMBER_CAPACITY;
             ++index) {
            pal3_party_member_state_t *target =
                &game->party_members[index];
            if (pal3_game_actor_in_team(game, target->actor_id))
                (void)pal3_game_outside_skill_apply_member(
                    game, assets, (u8)index, skill, 1
                );
        }
    }
    pal3_game_skill_record_use(
        game, assets, caster->actor_id, skill
    );
    return PAL3_OUTSIDE_SKILL_OK;
}

static void pal3_combat_apply_steal(
    pal3_combat_t *combat,
    pal3_game_t *game,
    pal3_combatant_t *target
)
{
    u32 amount;
    u32 remaining;
    if (!combat || !game || !target)
        return;
    if (target->stealable_money_amount > 0) {
        remaining = (u32)target->stealable_money_amount;
        /* Retail 0x4F1869..0x4F1886 takes rand % remaining + 1. */
        amount = pal3_combat_random_u32(combat) % remaining + 1u;
        game->money += amount;
        target->stealable_money_amount -= (s32)amount;
    }
    if (target->stealable_item_id != 0u &&
        target->stealable_item_count > 0) {
        remaining = (u32)target->stealable_item_count;
        /* Retail 0x4F1935..0x4F194E repeats the same draw for items. */
        amount = pal3_combat_random_u32(combat) % remaining + 1u;
        if (pal3_game_inventory_add(
                game, target->stealable_item_id, amount
            ) == 0)
            target->stealable_item_count -= (s32)amount;
    }
}

static void pal3_combat_apply_absorption(
    pal3_combatant_t *caster,
    const pal3_combatant_t *target,
    const pal3_combat_skill_disk_t *skill,
    s32 target_hp_before,
    s32 target_mp_before
)
{
    s32 drained;
    s32 restored;
    if (!caster || !target || !skill || !caster->alive)
        return;
    if (skill->special_skill_id ==
        PAL3_SPECIAL_SKILL_DRAIN_HP) {
        drained = target_hp_before - target->hp;
        if (drained < 0)
            drained = 0;
        restored = caster->max_hp - caster->hp;
        if (restored > drained)
            restored = drained;
        if (restored < 0)
            restored = 0;
        caster->hp += restored;
    } else if (
        skill->special_skill_id ==
            PAL3_SPECIAL_SKILL_DRAIN_MP
    ) {
        drained = target_mp_before - target->mp;
        if (drained < 0)
            drained = 0;
        restored = caster->max_mp - caster->mp;
        if (restored > drained)
            restored = drained;
        if (restored < 0)
            restored = 0;
        caster->mp += restored;
    }
}

static void pal3_combat_apply_skill(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    pal3_combatant_t *caster,
    const pal3_combat_skill_disk_t *skill,
    u8 target_index
)
{
    u32 index, last_hp_result = 0u;
    if (!combat || !game || !assets || !caster || !skill)
        return;
    if (!pal3_combat_skill_has_resources(caster, skill) ||
        !pal3_combat_skill_has_special_resources(combat, game, caster, skill))
        return;
    if (skill->target_range == 1u) {
        if (target_index >= combat->ally_count ||
            !pal3_combat_skill_ally_target_valid(
                skill, &combat->allies[target_index]
            ))
            target_index = pal3_combat_next_skill_ally(
                combat, skill, 0u, 1
            );
        pal3_combat_apply_skill_attributes(
            combat, assets, caster,
            &combat->allies[target_index],
            skill
        );
    } else if (skill->target_range == 2u) {
        for (index = 0u; index < combat->ally_count; ++index) {
            if (pal3_combat_skill_ally_target_valid(
                    skill, &combat->allies[index]
                )) {
                s32 hp_result = pal3_combat_apply_skill_attributes(
                    combat, assets, caster,
                    &combat->allies[index],
                    skill
                );
                last_hp_result = hp_result > 0 ? (u32)hp_result : 0u;
            }
        }
    } else if (skill->target_range == 3u) {
        pal3_combatant_t *target;
        int target_is_enemy = 1;
        s32 target_hp_before;
        s32 target_mp_before;
        if ((target_index & PAL3_COMBAT_AUTO_TARGET_ALLY) != 0u) {
            target_index = (u8)(
                target_index & PAL3_COMBAT_AUTO_TARGET_INDEX_MASK
            );
            if (target_index >= combat->ally_count ||
                !combat->allies[target_index].alive)
                return;
            target = &combat->allies[target_index];
            target_is_enemy = 0;
        } else {
            if (target_index >= combat->enemy_count ||
                !combat->enemies[target_index].alive)
                target_index = pal3_combat_first_alive(
                    combat->enemies, combat->enemy_count
                );
            target = &combat->enemies[target_index];
        }
        target_hp_before = target->hp;
        target_mp_before = target->mp;
        if (pal3_combat_apply_skill_target(
                combat, assets, caster, target, skill, 1
            )) {
            if (skill->skill_id == 4402u &&
                skill->special_skill_id == PAL3_SPECIAL_SKILL_DRAIN_GU)
                target->gu_turn = 1u;
            if (target_is_enemy)
                pal3_combat_try_corpse_loot(
                    combat, assets, target, skill
                );
            pal3_combat_apply_absorption(
                caster,
                target,
                skill,
                target_hp_before,
                target_mp_before
            );
            if (target_is_enemy && skill->special_skill_id ==
                PAL3_SPECIAL_SKILL_STEAL)
                pal3_combat_apply_steal(combat, game, target);
        } else
            pal3_combat_feedback_flag_target(
                combat, target, PAL3_COMBAT_FEEDBACK_MISS
            );
    } else if (skill->target_range >= 4u &&
               skill->target_range <= 6u) {
        if (skill->target_range != 4u &&
            (target_index >= combat->enemy_count ||
             !combat->enemies[target_index].alive))
            target_index = pal3_combat_first_alive(
                combat->enemies, combat->enemy_count
            );
        for (index = 0u; index < combat->enemy_count; ++index) {
            if (!combat->enemies[index].alive ||
                !pal3_combat_target_in_area(
                    skill->target_range,
                    combat->enemies[target_index].slot,
                    combat->enemies[index].slot
                ))
                continue;
            if (pal3_combat_apply_skill_target(
                    combat, assets, caster, &combat->enemies[index],
                    skill, 1
                ))
                pal3_combat_try_corpse_loot(
                    combat, assets, &combat->enemies[index], skill
                );
            else
                pal3_combat_feedback_flag_target(
                    combat, &combat->enemies[index],
                    PAL3_COMBAT_FEEDBACK_MISS
                );
        }
    } else {
        pal3_log_text(
            PAL3_LOG_COMBAT PAL3_LOG_SKILL "TARGET=UNIMPLEMENTED"
        );
    }
    /* The retail completion path charges even a missed cast. Selection,
     * target preview and cancellation never consume party resources. */
    pal3_combat_consume_skill_resources(caster, skill);
    pal3_combat_consume_special_resources(game, skill, last_hp_result);
    pal3_game_skill_record_use(
        game, assets, caster->actor_id, skill
    );
}

static int pal3_combat_combo_camera(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
)
{
    pal3_combo_camera_pose_t pose;
    pal3_combat_t *combat = &game->combat;
    if (pal3_combo_camera_sample(assets, (u16)combat->event_id,
            combat->combo_target, combat->event_effect_age, &pose) != 1)
        return 0;
    game->camera_eye_x_q16 = pose.eye_x_q16;
    game->camera_eye_y_q16 = pose.eye_y_q16;
    game->camera_eye_z_q16 = pose.eye_z_q16;
    game->camera_right_x_q15 = pose.right_x_q15;
    game->camera_right_y_q15 = pose.right_y_q15;
    game->camera_right_z_q15 = pose.right_z_q15;
    game->camera_up_x_q15 = pose.up_x_q15;
    game->camera_up_y_q15 = pose.up_y_q15;
    game->camera_up_z_q15 = pose.up_z_q15;
    game->camera_forward_x_q15 = pose.forward_x_q15;
    game->camera_forward_y_q15 = pose.forward_y_q15;
    game->camera_forward_z_q15 = pose.forward_z_q15;
    game->camera_mode = PAL3_CAMERA_SCRIPT;
    return 1;
}

/* Present before committing damage, state ticks, rewards or a victory page.
 * Old resource sets retain their existing short effect playback. */
static int pal3_combat_combo_present(
    pal3_game_t *game, pal3_asset_bundle_t *assets,
    u8 caster_index, u32 trigger_skill, u8 selected_enemy
)
{
    pal3_combat_t *combat = &game->combat;
    const pal3_combo_definition_t *combo;
    u8 participants;
    u32 duration, index;
    if (combat->combo_pending || caster_index >= combat->ally_count ||
        pal3_combat_action_blocked(&combat->allies[caster_index]))
        return 0;
    combo = pal3_combo_match(game, assets, caster_index, trigger_skill, &participants);
    if (!combo || !pal3_combo_targets(combat, combo, selected_enemy) ||
        (trigger_skill && !pal3_asset_find_combat_skill(assets, trigger_skill)))
        return 0;
    duration = pal3_performance_duration(assets, combo->id);
    if (!duration)
        return 0;
    if (duration > 3600u || pal3_performance_prepare(assets, combo->id) != 1) {
        combat->presentation_error = 1u;
        pal3_log_text("COMBAT_PERFORMANCE=RESOURCE_ERROR");
        return -1;
    }
    for (index = 0u; index < combat->ally_count; ++index) {
        const pal3_party_member_state_t *member = pal3_game_party_member_const(
            game, combat->allies[index].actor_id);
        if (member && pal3_combo_weapon_prepare(assets,
                member->equipment_item_ids[PAL3_EQUIPMENT_WEAPON]) < 0) {
            combat->presentation_error = 1u;
            pal3_performance_release();
            pal3_log_text("COMBAT_PERFORMANCE=WEAPON_ERROR");
            return -1;
        }
    }
    pal3_camera_state_save(game, &combat->combo_camera);
    combat->combo_target = selected_enemy < combat->enemy_count
        ? combat->enemies[selected_enemy].slot : 0u;
    pal3_combat_feedback_begin(combat, PAL3_COMBAT_EVENT_ALLY_COMBO,
        combo->id, 0u, caster_index);
    combat->event_effect_ticks = (u16)duration;
    combat->combo_pending = 1u;
    if (!pal3_combat_combo_camera(game, assets)) {
        combat->presentation_error = 1u;
        pal3_performance_release();
        pal3_camera_state_restore(game, &combat->combo_camera);
        pal3_log_text("COMBAT_PERFORMANCE=CAMERA_ERROR");
        return -1;
    }
    pal3_log_u32("COMBAT_PERFORMANCE=", combo->id);
    pal3_log_u32("COMBAT_PERFORMANCE_TICKS=", duration);
    return 1;
}

u32 pal3_game_combat_try_combo(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 caster_index,
    u32 trigger_skill,
    u8 selected_enemy
)
{
    const pal3_combo_definition_t *combo;
    pal3_combat_t *combat;
    const pal3_combat_skill_disk_t *skill = 0;
    u8 participants, targets;
    u32 target_index, member;
    if (!game || !assets)
        return 0u;
    combat = &game->combat;
    if (caster_index >= combat->ally_count ||
        pal3_combat_action_blocked(&combat->allies[caster_index]))
        return 0u;
    combo = pal3_combo_match(game, assets, caster_index,
        trigger_skill, &participants);
    if (!combo)
        return 0u;
    if (trigger_skill) {
        skill = pal3_asset_find_combat_skill(assets, trigger_skill);
        if (!skill)
            return 0u;
    }
    targets = pal3_combo_targets(combat, combo, selected_enemy);
    if (!targets)
        return 0u;
    for (target_index = 0; target_index <
         (combo->range == 1u ? combat->ally_count : combat->enemy_count);
         ++target_index) {
        pal3_combatant_t *target;
        long long sum = 0;
        s32 result;
        if (!(targets & (1u << target_index)))
            continue;
        target = combo->range == 1u
            ? &combat->allies[target_index] : &combat->enemies[target_index];
        /* 0x4F2800 uses 0x4EF7E0 for each participant, including its
         * weapon hit divisor and wall/invisibility checks, without
         * running weapon procs, critical rolls, or consuming their turns. */
        if (pal3_combat_basic_attack_blocked(target))
            continue;
        for (member = 0; member < combat->ally_count; ++member) {
            const pal3_combatant_t *actor = &combat->allies[member];
            s32 delta;
            if (!(participants & (1u << member)))
                continue;
            delta = pal3_combat_normal_attack_delta(combat, assets, actor, target);
            if (actor->combo_count > 1u)
                delta /= actor->combo_count;
            if (pal3_combat_has_state(actor, PAL3_COMBAT_STATE_MADNESS)) {
                if (delta > 1073741823) delta = 1073741823;
                if (delta < -1073741823) delta = -1073741823;
                delta *= 2;
            }
            if (delta >= 0)
                delta = (s32)(pal3_combat_random_15(combat) % 5u + 1u);
            sum += delta;
        }
        if (sum > 536870911) sum = 536870911;
        if (sum < -536870911) sum = -536870911;
        result = pal3_combo_scale(combat, (s32)sum, combo->hp_effect);
        if (result < 0) {
            s32 damage = -result;
            if (target->defending && damage > 1)
                damage /= 2;
            pal3_combat_apply_damage(target, damage);
        } else if (result > 0 && target->max_hp > 0) {
            if (target->hp < 0) target->hp = 0;
            target->hp = result >= target->max_hp - target->hp
                ? target->max_hp : target->hp + result;
            target->alive = target->hp > 0;
            if (target->alive)
                pal3_combat_clear_state(target, PAL3_COMBAT_STATE_DEATH);
        }
    }
    /* 0x514034/0x5148B0 replace the original action with 0x10E.
     * 0x4F1C40 has no 0x4F2910 skill payment; no collaborator cost or
     * readiness gate exists in the retail predicate. Selection still
     * checks availability of the original trigger skill. */
    /* Retail 0x5148c0/0x514dc7 replace action and skill ID with the combo
     * before execution; the original trigger spell is not practiced. */
    combat->event_kind = PAL3_COMBAT_EVENT_ALLY_COMBO;
    combat->event_id = combo->id;
    pal3_log_u32(PAL3_LOG_COMBAT "COMBO=", combo->id);
    return combo->id;
}

static void pal3_combat_apply_enemy_skill(
    pal3_combat_t *combat,
    pal3_asset_bundle_t *assets,
    pal3_combatant_t *caster,
    const pal3_combat_skill_disk_t *skill,
    u8 skill_level,
    u8 target_index,
    int exact_chaos_target
)
{
    s32 ally_hp_before[PAL3_COMBAT_ALLY_CAPACITY];
    u8 ally_was_casting[PAL3_COMBAT_ALLY_CAPACITY];
    u32 index;
    if (!combat || !assets || !caster || !skill)
        return;
    (void)skill_level;
    for (index = 0u; index < combat->ally_count; ++index) {
        ally_hp_before[index] = combat->allies[index].hp;
        ally_was_casting[index] =
            combat->allies[index].casting;
    }
    pal3_combat_consume_skill_resources(caster, skill);
    if (skill->special_skill_id ==
            PAL3_SPECIAL_SKILL_SUMMON_MONSTERS) {
        if (pal3_combat_summon_monsters(combat, assets) != 0)
            pal3_log_text(PAL3_LOG_COMBAT "SUMMON=ASSET_ERROR");
        return;
    }
    pal3_combat_randomize_ally_formation(
        combat, assets, skill
    );
    if (skill->target_range == 1u) {
        if (target_index < combat->enemy_count)
            pal3_combat_apply_skill_attributes(
                combat, assets, caster,
                &combat->enemies[target_index],
                skill
            );
    } else if (skill->target_range == 2u) {
        for (index = 0u; index < combat->enemy_count; ++index) {
            if (pal3_combat_skill_ally_target_valid(
                    skill, &combat->enemies[index]
                ))
                pal3_combat_apply_skill_attributes(
                    combat, assets, caster,
                    &combat->enemies[index],
                    skill
                );
        }
    } else if (skill->target_range == 3u) {
        pal3_combatant_t *target;
        if (exact_chaos_target) {
            target = pal3_combat_chaos_target(combat, target_index);
            if (!target || !target->alive)
                return;
        } else {
            target_index = pal3_combat_protected_target(
                combat, target_index
            );
            if (target_index >= combat->ally_count ||
                !combat->allies[target_index].alive)
                target_index = pal3_combat_first_alive(
                    combat->allies, combat->ally_count
                );
            target = &combat->allies[target_index];
        }
        if (pal3_combat_apply_skill_target(
                combat, assets, caster, target, skill, 1
            )) {
            pal3_combat_apply_random_poison(
                combat, target, skill
            );
        } else
            pal3_combat_feedback_flag_target(
                combat, target,
                PAL3_COMBAT_FEEDBACK_MISS
            );
    } else if (skill->target_range >= 4u &&
               skill->target_range <= 6u) {
        if (skill->target_range != 4u &&
            (target_index >= combat->ally_count ||
             !combat->allies[target_index].alive))
            target_index = pal3_combat_first_alive(
                combat->allies, combat->ally_count
            );
        for (index = 0u; index < combat->ally_count; ++index) {
            if (combat->allies[index].alive &&
                pal3_combat_target_in_area(
                    skill->target_range,
                    combat->allies[target_index].slot,
                    combat->allies[index].slot
                )) {
                if (!pal3_combat_apply_skill_target(
                        combat, assets, caster, &combat->allies[index],
                        skill, 1
                    ))
                    pal3_combat_feedback_flag_target(
                        combat, &combat->allies[index],
                        PAL3_COMBAT_FEEDBACK_MISS
                    );
            }
        }
    }
    for (index = 0u; index < combat->ally_count; ++index) {
        if (combat->allies[index].hp <
            ally_hp_before[index])
            pal3_combat_interrupt_ally_cast(
                combat,
                index,
                ally_was_casting[index] != 0u
            );
    }
    if (caster->actor_id == 7312u && skill->skill_id == 210u)
        pal3_combat_apply_damage(caster, caster->hp);
}

static s32 pal3_combat_item_impact_amount(
    s32 maximum, u8 impact_type, s16 impact_value
)
{
    if (impact_type == 2u)
        return maximum;
    if (impact_type == 1u) {
        return (maximum / 100) * impact_value +
            ((maximum % 100) * impact_value) / 100;
    }
    return impact_value;
}

static void pal3_combat_apply_item_attributes(
    pal3_combat_t *combat,
    pal3_combatant_t *target,
    const pal3_game_item_disk_t *item,
    s32 recovery_percentage
)
{
    u32 index;
    if (!target || !item)
        return;
    if (!target->alive && pal3_combat_item_revives(item))
        target->alive = 1u;
    if (!target->alive)
        return;
    for (index = 0u; index < 3u; ++index) {
        s32 *current;
        s32 maximum;
        s32 amount;
        if (index == 0u) {
            current = &target->hp;
            maximum = target->max_hp;
        } else if (index == 1u) {
            current = &target->sp;
            maximum = target->max_sp;
        } else {
            current = &target->mp;
            maximum = target->max_mp;
        }
        if (index == 0u && pal3_combat_has_state(
                target, PAL3_COMBAT_STATE_INVISIBLE
            ))
            continue;
        amount = pal3_combat_item_impact_amount(
            maximum,
            item->attribute_impact_types[index],
            item->attribute_impact_values[index]
        );
        if (amount > 0 &&
            item->attribute_impact_types[index] != 2u)
            amount += pal3_combat_scale_percentage_round(
                amount, recovery_percentage
            );
        if (item->attribute_impact_types[index] == 2u)
            *current = maximum;
        else
            *current += amount;
        if (*current < 0)
            *current = 0;
        if (*current > maximum)
            *current = maximum;
    }
    target->alive = target->hp > 0 ? 1u : 0u;
    pal3_combat_apply_item_states(combat, target, item);
    if (target->alive)
        target->status_mask &=
            ~PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_DEATH);
    else
        target->status_mask |=
            PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_DEATH);
}

static void pal3_combat_apply_item(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_game_item_disk_t *item,
    u8 target_index
)
{
    u32 index;
    s32 recovery_percentage;
    if (!combat || !game || !item)
        return;
    recovery_percentage = combat->acting_index < combat->ally_count
        ? (s32)(
            (combat->allies[combat->acting_index]
                 .equipment_special_modifiers >> 6u) & 3u
          ) * 10
        : 0;
    if (pal3_game_inventory_remove(
            game, item->item_id, 1u
        ) != 0) {
        return;
    }
    if (item->special_type == 2u) {
        combat->flee_succeeded = (u8)(
            !combat->flee_disabled && !combat->unbeatable
        );
        combat->phase = PAL3_COMBAT_PHASE_FLEE;
        combat->phase_ticks = 45u;
        return;
    }
    if ((target_index & PAL3_COMBAT_AUTO_TARGET_EXACT) != 0u) {
        pal3_combatant_t *target = pal3_combat_chaos_target(
            combat,
            (u8)(target_index & ~PAL3_COMBAT_AUTO_TARGET_EXACT)
        );
        if (target && target->alive)
            pal3_combat_apply_item_attributes(
                combat, target, item, recovery_percentage
            );
    } else if (item->target_range == 1u) {
        if (target_index >= combat->ally_count ||
            !pal3_combat_item_ally_target_valid(
                item, &combat->allies[target_index]
            ))
            target_index = 0u;
        pal3_combat_apply_item_attributes(
            combat,
            &combat->allies[target_index], item,
            recovery_percentage
        );
    } else if (item->target_range == 2u) {
        for (index = 0u; index < combat->ally_count; ++index) {
            if (pal3_combat_item_ally_target_valid(
                    item, &combat->allies[index]
                ))
                pal3_combat_apply_item_attributes(
                    combat,
                    &combat->allies[index], item,
                    recovery_percentage
                );
        }
    } else if (item->target_range == 3u) {
        if (target_index >= combat->enemy_count ||
            !combat->enemies[target_index].alive)
            target_index = pal3_combat_first_alive(
                combat->enemies, combat->enemy_count
            );
        pal3_combat_apply_item_attributes(
            combat,
            &combat->enemies[target_index], item,
            recovery_percentage
        );
    } else if (item->target_range == 4u) {
        for (index = 0u; index < combat->enemy_count; ++index) {
            if (combat->enemies[index].alive)
                pal3_combat_apply_item_attributes(
                    combat,
                    &combat->enemies[index], item,
                    recovery_percentage
                );
        }
    }
}

static void pal3_combat_commit_command(
    pal3_combat_t *combat,
    pal3_combat_command_t command,
    u32 payload_id,
    u8 target_index,
    u16 cast_ticks
)
{
    u8 ally_index;
    pal3_combatant_t *ally;
    if (!combat || combat->command_ally_index >= combat->ally_count)
        return;
    ally_index = combat->command_ally_index;
    ally = &combat->allies[ally_index];
    combat->ally_commands[ally_index] = (u8)command;
    combat->ally_targets[ally_index] = target_index;
    combat->ally_skill_ids[ally_index] =
        command == PAL3_COMBAT_COMMAND_SKILL
            ? payload_id : 0u;
    combat->ally_item_ids[ally_index] =
        command == PAL3_COMBAT_COMMAND_ITEM
            ? payload_id : 0u;
    combat->acting_index = ally_index;
    pal3_combat_begin_motion(
        ally, pal3_combat_command_motion(command)
    );
    if (command == PAL3_COMBAT_COMMAND_DEFEND)
        ally->defending = 1u;
    if (command == PAL3_COMBAT_COMMAND_SKILL &&
        cast_ticks != 0u) {
        ally->casting = 1u;
        ally->cast_ticks = cast_ticks;
        ally->cast_total_ticks = cast_ticks;
        ally->cast_target = target_index;
        ally->time_gauge = PAL3_COMBAT_TIME_READY;
        combat->phase = PAL3_COMBAT_PHASE_TIME;
    } else {
        ally->casting = 0u;
        ally->cast_ticks = 0u;
        ally->cast_total_ticks = 0u;
        combat->phase = PAL3_COMBAT_PHASE_ALLY_ACTION;
        combat->phase_ticks = PAL3_COMBAT_ACTION_DURATION_TICKS;
    }
    combat->selected_action = 0u;
    combat->selected_skill = 0u;
    combat->selected_item = 0u;
    combat->skill_option_count = 0u;
    combat->item_option_count = 0u;
}

static int pal3_combat_item_benefits_target(
    const pal3_game_item_disk_t *item,
    const pal3_combatant_t *target
)
{
    const s32 current[3] = {
        target ? target->hp : 0,
        target ? target->sp : 0,
        target ? target->mp : 0
    };
    const s32 maximum[3] = {
        target ? target->max_hp : 0,
        target ? target->max_sp : 0,
        target ? target->max_mp : 0
    };
    u32 index;
    if (!item || !target)
        return 0;
    if (!target->alive)
        return pal3_combat_item_revives(item);
    for (index = 0u; index < 3u; ++index) {
        if ((item->attribute_impact_values[index] > 0 ||
             item->attribute_impact_types[index] == 2u) &&
            current[index] < maximum[index])
            return 1;
    }
    for (index = 0u; index < PAL3_COMBAT_STATE_COUNT; ++index) {
        u8 impact = pal3_combat_item_state_impact(item, index);
        u32 bit = PAL3_COMBAT_STATE_BIT(index);
        if ((impact == 1u && !(target->status_mask & bit)) ||
            (impact == 2u && (target->status_mask & bit)))
            return 1;
    }
    return 0;
}

static u8 pal3_combat_ai_skill_support_target(
    const pal3_combat_t *combat,
    const pal3_combat_skill_disk_t *skill
)
{
    u8 selected = PAL3_COMBAT_ALLY_CAPACITY;
    u32 index;
    if (!combat || !skill)
        return selected;
    for (index = 0u; index < combat->ally_count; ++index) {
        const pal3_combatant_t *target = &combat->allies[index];
        if (!pal3_combat_skill_benefits_target(skill, target))
            continue;
        if (!target->alive)
            return (u8)index;
        if (selected == PAL3_COMBAT_ALLY_CAPACITY ||
            (long long)target->hp *
                combat->allies[selected].max_hp <
            (long long)combat->allies[selected].hp * target->max_hp)
            selected = (u8)index;
    }
    return selected;
}

static u8 pal3_combat_ai_item_support_target(
    const pal3_combat_t *combat,
    const pal3_game_item_disk_t *item
)
{
    u8 selected = PAL3_COMBAT_ALLY_CAPACITY;
    u32 index;
    if (!combat || !item)
        return selected;
    for (index = 0u; index < combat->ally_count; ++index) {
        const pal3_combatant_t *target = &combat->allies[index];
        if (!pal3_combat_item_benefits_target(item, target))
            continue;
        if (!target->alive)
            return (u8)index;
        if (selected == PAL3_COMBAT_ALLY_CAPACITY ||
            (long long)target->hp *
                combat->allies[selected].max_hp <
            (long long)combat->allies[selected].hp * target->max_hp)
            selected = (u8)index;
    }
    return selected;
}

static const pal3_combat_skill_disk_t *
pal3_combat_ai_select_skill(
    pal3_combat_t *combat,
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *ally,
    int technique,
    int support,
    u8 *target_index
)
{
    const pal3_party_member_state_t *member;
    const pal3_combat_skill_disk_t *selected = 0;
    u32 candidate_count = 0u;
    u32 index;
    if (!combat || !game || !assets || !ally || !target_index ||
        pal3_combat_has_state(ally, PAL3_COMBAT_STATE_SEAL))
        return 0;
    member = pal3_game_party_member_const(game, ally->actor_id);
    if (!member)
        return 0;
    for (index = 0u;
         index < member->skill_count &&
         index < PAL3_LEARNED_SKILL_CAPACITY;
         ++index) {
        const pal3_combat_skill_disk_t *skill =
            pal3_asset_find_combat_skill(
                assets, member->skill_ids[index]
            );
        u8 candidate_target;
        if (!skill ||
            ((skill->skill_type == 0u) != (technique != 0)) ||
            !pal3_combat_skill_has_resources(ally, skill) ||
            !pal3_combat_skill_has_special_resources(combat, game, ally, skill))
            continue;
        if (support) {
            if (skill->target_range != 1u &&
                skill->target_range != 2u)
                continue;
            candidate_target = pal3_combat_ai_skill_support_target(
                combat, skill
            );
            if (candidate_target >= combat->ally_count)
                continue;
        } else {
            if (skill->target_range < 3u ||
                skill->target_range > 6u)
                continue;
            candidate_target = skill->target_range == 4u
                ? 0u : pal3_combat_random_alive(
                    combat, combat->enemies, combat->enemy_count
                );
        }
        ++candidate_count;
        if ((pal3_combat_random_u32(combat) % candidate_count) == 0u) {
            selected = skill;
            *target_index = candidate_target;
        }
    }
    return selected;
}

static const pal3_game_item_disk_t *pal3_combat_ai_select_item(
    pal3_combat_t *combat,
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *ally,
    int support,
    u8 *target_index
)
{
    const pal3_game_item_disk_t *selected = 0;
    u32 candidate_count = 0u;
    u32 index;
    if (!combat || !game || !assets || !ally || !target_index ||
        pal3_combat_has_state(ally, PAL3_COMBAT_STATE_FORBIDDEN))
        return 0;
    for (index = 0u; index < game->inventory_count; ++index) {
        const pal3_inventory_entry_t *entry = &game->inventory[index];
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(assets, entry->item_id);
        u8 candidate_target;
        if (!item || item->place_of_use == 0u ||
            item->place_of_use == 2u ||
            entry->count <= pal3_combat_item_reserved_count(
                combat, entry->item_id
            ) || !pal3_combat_item_has_direct_effect(item))
            continue;
        if (support) {
            if (item->target_range != 1u &&
                item->target_range != 2u)
                continue;
            candidate_target = pal3_combat_ai_item_support_target(
                combat, item
            );
            if (candidate_target >= combat->ally_count)
                continue;
        } else {
            if (item->target_range != 3u &&
                item->target_range != 4u)
                continue;
            if (item->special_type == 2u)
                continue;
            candidate_target = item->target_range == 4u
                ? 0u : pal3_combat_random_alive(
                    combat, combat->enemies, combat->enemy_count
                );
        }
        ++candidate_count;
        if ((pal3_combat_random_u32(combat) % candidate_count) == 0u) {
            selected = item;
            *target_index = candidate_target;
        }
    }
    return selected;
}

static void pal3_combat_prepare_ai_ally_command(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 ally_index,
    u8 settings
)
{
    const pal3_combat_skill_disk_t *magic = 0;
    const pal3_combat_skill_disk_t *technique = 0;
    const pal3_game_item_disk_t *item = 0;
    pal3_combatant_t *ally;
    u8 magic_target = 0u;
    u8 technique_target = 0u;
    u8 item_target = 0u;
    u8 candidates[4];
    u8 candidate_count = 0u;
    u8 choice;
    if (!combat || !game || !assets || ally_index >= combat->ally_count)
        return;
    ally = &combat->allies[ally_index];
    combat->command_ally_index = ally_index;

    if ((settings & PAL3_COMBAT_AI_FULL_POWER) == 0u) {
        if ((settings & PAL3_COMBAT_AI_TECHNIQUE) != 0u)
            technique = pal3_combat_ai_select_skill(
                combat, game, assets, ally, 1, 1,
                &technique_target
            );
        if (!technique &&
            (settings & PAL3_COMBAT_AI_MAGIC) != 0u)
            magic = pal3_combat_ai_select_skill(
                combat, game, assets, ally, 0, 1,
                &magic_target
            );
        if (!technique && !magic &&
            (settings & PAL3_COMBAT_AI_ITEM) != 0u)
            item = pal3_combat_ai_select_item(
                combat, game, assets, ally, 1, &item_target
            );
        if (technique || magic) {
            const pal3_combat_skill_disk_t *skill =
                technique ? technique : magic;
            pal3_combat_commit_command(
                combat, PAL3_COMBAT_COMMAND_SKILL,
                skill->skill_id,
                technique ? technique_target : magic_target,
                pal3_combat_skill_cast_ticks(game, ally, skill)
            );
            return;
        }
        if (item) {
            pal3_combat_commit_command(
                combat, PAL3_COMBAT_COMMAND_ITEM,
                item->item_id, item_target, 0u
            );
            return;
        }
    }

    if ((settings & PAL3_COMBAT_AI_MAGIC) != 0u)
        magic = pal3_combat_ai_select_skill(
            combat, game, assets, ally, 0, 0, &magic_target
        );
    if ((settings & PAL3_COMBAT_AI_TECHNIQUE) != 0u)
        technique = pal3_combat_ai_select_skill(
            combat, game, assets, ally, 1, 0, &technique_target
        );
    if ((settings & PAL3_COMBAT_AI_ITEM) != 0u)
        item = pal3_combat_ai_select_item(
            combat, game, assets, ally, 0, &item_target
        );
    if ((settings & PAL3_COMBAT_AI_ATTACK) != 0u)
        candidates[candidate_count++] = 0u;
    if (magic)
        candidates[candidate_count++] = 1u;
    if (technique)
        candidates[candidate_count++] = 2u;
    if (item)
        candidates[candidate_count++] = 3u;
    if (candidate_count == 0u) {
        pal3_combat_commit_command(
            combat, PAL3_COMBAT_COMMAND_DEFEND, 0u, 0u, 0u
        );
        return;
    }
    choice = candidates[
        pal3_combat_random_u32(combat) % candidate_count
    ];
    if (choice == 0u) {
        pal3_combat_commit_command(
            combat, PAL3_COMBAT_COMMAND_ATTACK, 0u,
            pal3_combat_random_alive(
                combat, combat->enemies, combat->enemy_count
            ),
            0u
        );
    } else if (choice == 3u) {
        pal3_combat_commit_command(
            combat, PAL3_COMBAT_COMMAND_ITEM,
            item->item_id, item_target, 0u
        );
    } else {
        const pal3_combat_skill_disk_t *skill = choice == 1u
            ? magic : technique;
        pal3_combat_commit_command(
            combat, PAL3_COMBAT_COMMAND_SKILL,
            skill->skill_id,
            choice == 1u ? magic_target : technique_target,
            pal3_combat_skill_cast_ticks(game, ally, skill)
        );
    }
}

static void pal3_combat_prepare_autonomous_ally_command(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 ally_index
)
{
    pal3_combatant_t *ally;
    u8 encoded_target;
    u8 target_index;
    int targeted = 1;
    pal3_combat_chaos_action_t action;
    if (!combat || !game || !assets ||
        ally_index >= combat->ally_count)
        return;
    ally = &combat->allies[ally_index];
    combat->command_ally_index = ally_index;
    if (!pal3_combat_has_state(ally, PAL3_COMBAT_STATE_CHAOS) &&
        !pal3_combat_has_state(ally, PAL3_COMBAT_STATE_MADNESS)) {
        pal3_combat_prepare_ai_ally_command(
            combat, game, assets, ally_index,
            pal3_combat_ally_ai_settings(game, ally)
        );
        return;
    }
    if (!pal3_combat_has_state(
            ally, PAL3_COMBAT_STATE_CHAOS
        )) {
        pal3_combat_commit_command(
            combat,
            PAL3_COMBAT_COMMAND_ATTACK,
            0u,
            pal3_combat_random_alive(
                combat, combat->enemies, combat->enemy_count
            ),
            0u
        );
        return;
    }
    /* Retail chooses the 11-slot target before its 11-way action branch. */
    encoded_target = pal3_combat_random_chaos_target(combat, ally);
    action = pal3_combat_random_chaos_action(combat, &targeted);
    target_index = targeted
        ? (u8)(encoded_target & PAL3_COMBAT_AUTO_TARGET_INDEX_MASK)
        : 0u;
    if (encoded_target == PAL3_COMBAT_AUTO_TARGET_NONE) {
        pal3_combat_commit_command(
            combat, PAL3_COMBAT_COMMAND_NONE, 0u, 0u, 0u
        );
    } else if (action == PAL3_COMBAT_CHAOS_ATTACK) {
        pal3_combat_commit_command(
            combat,
            PAL3_COMBAT_COMMAND_ATTACK,
            0u,
            encoded_target,
            0u
        );
    } else if (action == PAL3_COMBAT_CHAOS_ITEM) {
        const pal3_game_item_disk_t *item =
            pal3_combat_ally_chaos_item(
                combat, game, assets, ally,
                targeted, encoded_target
            );
        pal3_combat_commit_command(
            combat,
            item ? PAL3_COMBAT_COMMAND_ITEM
                 : PAL3_COMBAT_COMMAND_NONE,
            item ? item->item_id : 0u,
            targeted
                ? (u8)(PAL3_COMBAT_AUTO_TARGET_EXACT | encoded_target)
                : target_index,
            0u
        );
    } else {
        const pal3_combat_skill_disk_t *skill =
            pal3_combat_ally_chaos_skill(
                combat, game, assets, ally, action,
                targeted, encoded_target
            );
        pal3_combat_commit_command(
            combat,
            skill ? PAL3_COMBAT_COMMAND_SKILL
                  : PAL3_COMBAT_COMMAND_NONE,
            skill ? skill->skill_id : 0u,
            (action == PAL3_COMBAT_CHAOS_TECHNIQUE ||
             action == PAL3_COMBAT_CHAOS_ART) && targeted
                ? encoded_target : target_index,
            skill ? pal3_combat_skill_cast_ticks(
                game, ally, skill
            ) : 0u
        );
    }
}

static int pal3_combat_lineup_slot_occupied(
    const pal3_combat_t *combat, u8 slot
)
{
    u32 index;
    if (!combat)
        return 0;
    for (index = 0u; index < combat->ally_count; ++index) {
        if (combat->allies[index].slot == slot)
            return 1;
    }
    return 0;
}

static int pal3_combat_lineup_swap(
    pal3_combat_t *combat,
    const pal3_asset_bundle_t *assets,
    u8 first_slot,
    u8 second_slot
)
{
    u32 index;
    int changed = 0;
    if (first_slot == second_slot)
        return 0;
    for (index = 0u; index < combat->ally_count; ++index) {
        pal3_combatant_t *ally = &combat->allies[index];
        u8 new_slot;
        if (ally->slot == first_slot)
            new_slot = second_slot;
        else if (ally->slot == second_slot)
            new_slot = first_slot;
        else
            continue;
        ally->slot = new_slot;
        ally->world_x_q16 =
            assets->combat.formation->ally[new_slot].x_q16;
        ally->world_z_q16 =
            assets->combat.formation->ally[new_slot].z_q16;
        changed = 1;
    }
    return changed;
}

static u8 pal3_combat_next_protect_target(
    const pal3_combat_t *combat,
    u8 protector_index,
    u8 current,
    int direction
)
{
    u8 target;
    target = pal3_combat_next_alive(
        combat->allies, combat->ally_count, current, direction
    );
    return target == protector_index
        ? pal3_combat_next_alive(
            combat->allies, combat->ally_count, target, direction
        ) : target;
}

static void pal3_combat_open_command(
    pal3_combat_t *combat, u32 ally_index
)
{
    pal3_combatant_t *ally;
    if (!combat || ally_index >= combat->ally_count)
        return;
    ally = &combat->allies[ally_index];
    pal3_combat_clear_ally_command(combat, ally_index);
    ally->defending = 0u;
    combat->phase = PAL3_COMBAT_PHASE_COMMAND;
    combat->command_ally_index = (u8)ally_index;
    combat->selected_action = 0u;
    combat->selected_skill = 0u;
    combat->selected_item = 0u;
    combat->skill_option_count = 0u;
    combat->item_option_count = 0u;
}

static u8 pal3_combat_move_command(u8 current, u32 pressed)
{
    static const u8 up[PAL3_COMBAT_ACTION_COUNT] = {
        PAL3_COMBAT_ACTION_TECHNIQUE,
        PAL3_COMBAT_ACTION_AI,
        PAL3_COMBAT_ACTION_TECHNIQUE,
        PAL3_COMBAT_ACTION_ATTACK,
        PAL3_COMBAT_ACTION_LINEUP,
        PAL3_COMBAT_ACTION_DEFEND,
        PAL3_COMBAT_ACTION_LINEUP,
        PAL3_COMBAT_ACTION_MAGIC,
        PAL3_COMBAT_ACTION_AI,
    };
    static const u8 down[PAL3_COMBAT_ACTION_COUNT] = {
        PAL3_COMBAT_ACTION_ITEM,
        PAL3_COMBAT_ACTION_PROTECT,
        PAL3_COMBAT_ACTION_ATTACK,
        PAL3_COMBAT_ACTION_ITEM,
        PAL3_COMBAT_ACTION_FLEE,
        PAL3_COMBAT_ACTION_FLEE,
        PAL3_COMBAT_ACTION_DEFEND,
        PAL3_COMBAT_ACTION_PROTECT,
        PAL3_COMBAT_ACTION_MAGIC,
    };
    static const u8 left[PAL3_COMBAT_ACTION_COUNT] = {
        PAL3_COMBAT_ACTION_MAGIC,
        PAL3_COMBAT_ACTION_MAGIC,
        PAL3_COMBAT_ACTION_MAGIC,
        PAL3_COMBAT_ACTION_PROTECT,
        PAL3_COMBAT_ACTION_ATTACK,
        PAL3_COMBAT_ACTION_ITEM,
        PAL3_COMBAT_ACTION_AI,
        PAL3_COMBAT_ACTION_PROTECT,
        PAL3_COMBAT_ACTION_AI,
    };
    static const u8 right[PAL3_COMBAT_ACTION_COUNT] = {
        PAL3_COMBAT_ACTION_DEFEND,
        PAL3_COMBAT_ACTION_ATTACK,
        PAL3_COMBAT_ACTION_LINEUP,
        PAL3_COMBAT_ACTION_FLEE,
        PAL3_COMBAT_ACTION_DEFEND,
        PAL3_COMBAT_ACTION_FLEE,
        PAL3_COMBAT_ACTION_LINEUP,
        PAL3_COMBAT_ACTION_ITEM,
        PAL3_COMBAT_ACTION_LINEUP,
    };
    if (current >= PAL3_COMBAT_ACTION_COUNT)
        current = PAL3_COMBAT_ACTION_ATTACK;
    if (pressed & PAL3_ACTION_UP)
        return up[current];
    if (pressed & PAL3_ACTION_DOWN)
        return down[current];
    if (pressed & PAL3_ACTION_LEFT)
        return left[current];
    if (pressed & PAL3_ACTION_RIGHT)
        return right[current];
    return current;
}

static void pal3_combat_open_ai_config(
    pal3_combat_t *combat,
    const pal3_game_t *game
)
{
    u32 index;
    if (!combat || !game)
        return;
    for (index = 0u; index < PAL3_COMBAT_ALLY_CAPACITY; ++index) {
        combat->ai_settings[index] = index < combat->ally_count
            ? pal3_combat_ally_ai_settings(
                game, &combat->allies[index]
            ) : 0u;
    }
    combat->ai_return_phase = combat->phase;
    combat->selected_ally =
        combat->phase == PAL3_COMBAT_PHASE_COMMAND &&
        combat->command_ally_index < combat->ally_count
        ? combat->command_ally_index : 0u;
    combat->selected_skill = 0u;
    combat->touch_latched = 0u;
    combat->phase = PAL3_COMBAT_PHASE_AI_CONFIG;
}

static void pal3_combat_save_ai_config(
    pal3_combat_t *combat,
    pal3_game_t *game
)
{
    u32 index;
    if (!combat || !game)
        return;
    for (index = 0u; index < combat->ally_count; ++index) {
        pal3_party_member_state_t *member = pal3_game_party_member(
            game, combat->allies[index].actor_id
        );
        if (member)
            member->ai_settings = (u8)(
                combat->ai_settings[index] &
                PAL3_COMBAT_AI_SETTING_MASK
            );
    }
}

static void pal3_combat_cycle_ai_ally(
    pal3_combat_t *combat, int direction
)
{
    if (!combat || combat->ally_count == 0u)
        return;
    combat->selected_ally = direction < 0
        ? (u8)((combat->selected_ally + combat->ally_count - 1u) %
            combat->ally_count)
        : (u8)((combat->selected_ally + 1u) % combat->ally_count);
}

static void pal3_combat_toggle_ai_option(
    pal3_combat_t *combat, u8 option, int direction
)
{
    u8 *settings;
    u8 bit;
    if (!combat || combat->selected_ally >= combat->ally_count)
        return;
    settings = &combat->ai_settings[combat->selected_ally];
    if (option == 0u) {
        pal3_combat_cycle_ai_ally(combat, direction);
        return;
    }
    if (option == 1u) {
        int enable = direction > 0 ||
            (direction == 0 &&
             (*settings & PAL3_COMBAT_AI_CONTROL) == 0u);
        if (enable) {
            *settings = (u8)(
                PAL3_COMBAT_AI_CONTROL | PAL3_COMBAT_AI_ATTACK
            );
        } else {
            *settings = (u8)(
                *settings & ~PAL3_COMBAT_AI_CONTROL
            );
        }
        return;
    }
    if ((*settings & PAL3_COMBAT_AI_CONTROL) == 0u)
        return;
    if (option == 2u) {
        if (direction < 0)
            *settings = (u8)(
                *settings & ~PAL3_COMBAT_AI_FULL_POWER
            );
        else if (direction > 0)
            *settings |= PAL3_COMBAT_AI_FULL_POWER;
        else
            *settings ^= PAL3_COMBAT_AI_FULL_POWER;
        return;
    }
    bit = option == 3u ? PAL3_COMBAT_AI_ATTACK
        : option == 4u ? PAL3_COMBAT_AI_MAGIC
        : option == 5u ? PAL3_COMBAT_AI_TECHNIQUE
        : option == 6u ? PAL3_COMBAT_AI_ITEM : 0u;
    if (bit == 0u)
        return;
    if (direction < 0)
        *settings = (u8)(*settings & ~bit);
    else if (direction > 0)
        *settings |= bit;
    else
        *settings ^= bit;
}

static u8 pal3_combat_ai_touch_option(
    const pal3_input_state_t *input
)
{
    if (!input || input->pointer_x < 85u ||
        input->pointer_x >= 235u || input->pointer_y < 38u ||
        input->pointer_y >= 188u)
        return 0xffu;
    if (input->pointer_y < 68u)
        return 0u;
    if (input->pointer_y < 98u)
        return input->pointer_x < 160u ? 1u : 2u;
    if (input->pointer_y < 126u)
        return input->pointer_x < 160u ? 3u : 4u;
    if (input->pointer_y < 154u)
        return input->pointer_x < 160u ? 5u : 6u;
    return 7u;
}

static void pal3_combat_finish_ai_config(
    pal3_combat_t *combat,
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets
)
{
    u8 ally_index;
    u8 return_phase;
    if (!combat || !game || !assets)
        return;
    ally_index = combat->command_ally_index;
    return_phase = combat->ai_return_phase;
    pal3_combat_save_ai_config(combat, game);
    combat->phase = return_phase == PAL3_COMBAT_PHASE_TIME
        ? PAL3_COMBAT_PHASE_TIME : PAL3_COMBAT_PHASE_COMMAND;
    combat->touch_latched = 0u;
    if (return_phase == PAL3_COMBAT_PHASE_COMMAND &&
        ally_index < combat->ally_count &&
        (pal3_combat_ally_ai_settings(
            game, &combat->allies[ally_index]
        ) & PAL3_COMBAT_AI_CONTROL) != 0u) {
        pal3_combat_prepare_ai_ally_command(
            combat, game, assets, ally_index,
            pal3_combat_ally_ai_settings(
                game, &combat->allies[ally_index]
            )
        );
    }
}

static s32 pal3_combat_flee_percentage(
    const pal3_combat_t *combat, const pal3_combatant_t *ally
)
{
    s32 level_sum = 0;
    s32 minimum_luck = 0x7fffffff;
    u32 alive = 0u;
    u32 index;
    if (!combat || !ally)
        return 0;
    for (index = 0u; index < combat->enemy_count; ++index) {
        const pal3_combatant_t *enemy = &combat->enemies[index];
        s32 luck;
        if (!enemy->alive)
            continue;
        level_sum += enemy->level_before;
        luck = pal3_combat_effective_stat(
            enemy, enemy->luck,
            PAL3_COMBAT_STATE_LUCK_INCREASE,
            PAL3_COMBAT_STATE_LUCK_DECREASE
        );
        if (luck < minimum_luck)
            minimum_luck = luck;
        ++alive;
    }
    if (alive == 0u)
        return 100;
    return ((s32)ally->level_before - level_sum / (s32)alive) *
        (pal3_combat_effective_stat(
            ally, ally->luck,
            PAL3_COMBAT_STATE_LUCK_INCREASE,
            PAL3_COMBAT_STATE_LUCK_DECREASE
        ) - minimum_luck) * 10 + 30;
}

static u8 pal3_combat_ui_category(const pal3_combat_t *c,
    const pal3_asset_bundle_t *a,u32 index,int item)
{
    const pal3_combat_skill_disk_t *s;
    if(item){const pal3_game_item_disk_t *p=pal3_asset_find_game_item(a,c->item_option_ids[index]);return !p?2u:p->item_type==1u?0u:p->item_type==2u?1u:2u;}
    s=pal3_asset_find_combat_skill(a,c->skill_option_ids[index]);if(!s)return 0u;
    if(c->selected_action==PAL3_COMBAT_ACTION_TECHNIQUE)return s->skill_type==4u?1u:0u;
    return pal3_combat_ui_magic_category(s);
}
u32 pal3_game_combat_ui_options(const pal3_game_t *g,
    const pal3_asset_bundle_t *a,u16 *indices,u32 capacity)
{
    const pal3_combat_t *c=&g->combat;int item=c->phase==PAL3_COMBAT_PHASE_ITEM_SELECT;
    u32 i,n=0,total=item?c->item_option_count:c->skill_option_count;
    for(i=0;i<total && n<capacity;++i)if(c->ui_category==255u || pal3_combat_ui_category(c,a,i,item)==c->ui_category)indices[n++]=(u16)i;
    return n;
}
int pal3_game_combat_ui_available(const pal3_game_t *g,
    const pal3_asset_bundle_t *a,u32 index,int item)
{
    const pal3_combat_t *c=&g->combat;const pal3_combatant_t *caster;
    const pal3_combat_skill_disk_t *s;
    if(c->command_ally_index>=c->ally_count)return 0;
    caster=&c->allies[c->command_ally_index];
    if(item)return index<c->item_option_count && pal3_game_inventory_count(g,c->item_option_ids[index])!=0u &&
        !(caster->status_mask&PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_FORBIDDEN));
    if(index>=c->skill_option_count)return 0;
    s=pal3_asset_find_combat_skill(a,c->skill_option_ids[index]);
    return s && !(caster->status_mask&PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_SEAL)) &&
        (s->skill_type!=4u || pal3_sword_ready(g,caster->actor_id)) &&
        pal3_combat_skill_has_resources(caster,s) && pal3_combat_skill_has_special_resources(c,g,caster,s);
}
u32 pal3_game_combat_ui_cost(const pal3_game_t *g,const pal3_combat_skill_disk_t *s,int sp)
{
    const pal3_combatant_t *p=&g->combat.allies[g->combat.command_ally_index];
    return (u32)pal3_combat_resource_cost(sp?s->sp_consume_impact_type:s->mp_consume_impact_type,
        sp?s->sp_consume_value:s->mp_consume_value,sp?p->max_sp:p->max_mp,sp?p->sp_saving_percentage:p->mp_saving_percentage);
}
u32 pal3_game_combat_ui_target_mask(const pal3_game_t *g,const pal3_asset_bundle_t *a,int *enemy)
{
    const pal3_combat_t *c=&g->combat;u32 i,mask=0,selected,count;u8 range=3u;int item=0;
    *enemy=c->phase==PAL3_COMBAT_PHASE_ATTACK_TARGET || c->phase==PAL3_COMBAT_PHASE_SKILL_ENEMY_TARGET || c->phase==PAL3_COMBAT_PHASE_ITEM_ENEMY_TARGET;
    if(c->phase==PAL3_COMBAT_PHASE_SKILL_TARGET || c->phase==PAL3_COMBAT_PHASE_SKILL_ENEMY_TARGET){
        const pal3_combat_skill_disk_t *s=pal3_asset_find_combat_skill(a,c->skill_option_ids[c->selected_skill]);if(s)range=s->target_range;
    }else if(c->phase==PAL3_COMBAT_PHASE_ITEM_TARGET || c->phase==PAL3_COMBAT_PHASE_ITEM_ENEMY_TARGET){
        const pal3_game_item_disk_t *p=pal3_asset_find_game_item(a,c->item_option_ids[c->selected_item]);if(p)range=p->target_range;item=1;
    }else if(c->phase!=PAL3_COMBAT_PHASE_ATTACK_TARGET)return 0u;
    selected=*enemy?c->selected_enemy:c->selected_ally;count=*enemy?c->enemy_count:c->ally_count;if(selected>=count)return 0u;
    for(i=0;i<count;++i){const pal3_combatant_t *p=*enemy?&c->enemies[i]:&c->allies[i];int inside;
        if(p->escaped || (*enemy && !p->alive))continue;
        if(!*enemy && !p->alive){
            if(item){const pal3_game_item_disk_t *obj=pal3_asset_find_game_item(a,c->item_option_ids[c->selected_item]);if(!pal3_combat_item_revives(obj))continue;}
            else{const pal3_combat_skill_disk_t *s=pal3_asset_find_combat_skill(a,c->skill_option_ids[c->selected_skill]);if(!pal3_combat_skill_revives(s))continue;}
        }
        if(*enemy)inside=item?(range==4u || i==selected):pal3_combat_target_in_area(range,(*enemy?c->enemies[selected]:c->allies[selected]).slot,p->slot);
        else inside=range==2u || i==selected;
        if(inside)mask|=1u<<i;
    }
    return mask;
}
#ifdef H1PAL3_NATIVE
static int pal3_battle_hit(s32 x,s32 y,s32 left,s32 top,s32 w,s32 h)
{return x>=left && y>=top && x<left+w && y<top+h;}
static int pal3_battle_retail_hit(s32 x,s32 y,s32 left,s32 top,const s16 rect[4])
{return pal3_battle_hit(x,y,left+PAL3_BATTLE_SCALE(rect[0]),top+PAL3_BATTLE_SCALE(rect[1]),PAL3_BATTLE_SCALE(rect[2]),PAL3_BATTLE_SCALE(rect[3]));}
static u8 pal3_battle_pick(const pal3_game_t *g,const pal3_asset_bundle_t *a,s32 x,s32 y,int enemy)
{
    const pal3_combat_t *c=&g->combat;u32 i,count=enemy?c->enemy_count:c->ally_count;u8 best=255u;s32 distance=0x7fffffff;
    if(!enemy && y>=223){u32 step=c->ally_count>=5u?96u:128u;i=(u32)x/step;if(i<count)return (u8)i;}
    for(i=0;i<count;++i){const pal3_combatant_t *p=enemy?&c->enemies[i]:&c->allies[i];s32 px,py,tx,ty,w,d;
        if(p->escaped || (enemy && !p->alive) || !pal3_game_combat_point(g,a,p,0,&px,&py) || !pal3_game_combat_point(g,a,p,pal3_game_combat_head_height(a,p),&tx,&ty))continue;
        w=(py-ty)/3;if(w<12)w=12;if(w>48)w=48;
        if(!pal3_battle_hit(x,y,px-w,ty-8,w*2,py-ty+16))continue;
        d=(x-px)*(x-px)+(y-(py+ty)/2)*(y-(py+ty)/2);if(d<distance){best=(u8)i;distance=d;}
    }
    return best;
}
static void pal3_battle_native_input(pal3_game_t *g,const pal3_asset_bundle_t *a,pal3_input_state_t *in)
{
    pal3_combat_t *c=&g->combat;u32 i,phase=c->phase;int fresh=in->pointer_down && !c->ui_touch_latched;s32 x=in->pointer_x,y=in->pointer_y;
    u32 directions=in->pressed&(PAL3_ACTION_UP|PAL3_ACTION_DOWN|PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT);
    if(!in->pointer_down)c->ui_touch_latched=0u;else if(fresh)c->ui_touch_latched=1u;
    if(phase==PAL3_COMBAT_PHASE_COMMAND){
        static const u8 moves[4][9]={{2,8,2,0,7,4,1,2,2},{3,6,0,3,5,5,6,4,1},{1,1,8,6,0,3,6,0,8},{4,0,7,5,4,5,3,7,0}};
        if(directions){u32 dir=(directions&PAL3_ACTION_UP)?0u:(directions&PAL3_ACTION_DOWN)?1u:(directions&PAL3_ACTION_LEFT)?2u:3u;c->selected_action=moves[dir][c->selected_action<9u?c->selected_action:0u];in->pressed&=~directions;}
        if(fresh){
            for(i=0;i<9u;++i)if(pal3_battle_retail_hit(x,y,PAL3_BATTLE_WHEEL_X,PAL3_BATTLE_WHEEL_Y,pal3_battle_command_rects[i])){c->selected_action=(u8)i;in->pressed|=PAL3_ACTION_CONFIRM;break;}
            {static const s16 sword[4]={-13,185,84,84};if(pal3_sword_ready(g,c->allies[c->command_ally_index].actor_id) && pal3_battle_retail_hit(x,y,PAL3_BATTLE_WHEEL_X,PAL3_BATTLE_WHEEL_Y,sword)){
                c->selected_action=PAL3_COMBAT_ACTION_TECHNIQUE;c->ui_sword=1u;in->pressed|=PAL3_ACTION_CONFIRM;
            }}
        }
    }else if(phase==PAL3_COMBAT_PHASE_SKILL_SELECT || phase==PAL3_COMBAT_PHASE_ITEM_SELECT){
        u16 rows[PAL3_COMBAT_ITEM_OPTION_CAPACITY];u32 count,ordinal=0,selected,first,categories;
        int item=phase==PAL3_COMBAT_PHASE_ITEM_SELECT;
        selected=item?c->selected_item:c->selected_skill;categories=item?3u:c->selected_action==PAL3_COMBAT_ACTION_MAGIC?6u:2u;
        if(c->ui_phase!=phase && c->ui_phase!=PAL3_COMBAT_PHASE_SKILL_TARGET && c->ui_phase!=PAL3_COMBAT_PHASE_ITEM_TARGET && c->ui_phase!=PAL3_COMBAT_PHASE_SKILL_ENEMY_TARGET && c->ui_phase!=PAL3_COMBAT_PHASE_ITEM_ENEMY_TARGET){
            c->ui_category=c->ui_sword?1u:item?0u:pal3_combat_ui_category(c,a,selected,item);c->ui_sword=0u;c->ui_detail=c->ui_detail_line=0u;
        }
        if(in->pressed&PAL3_ACTION_MENU){c->ui_detail^=1u;in->pressed&=~PAL3_ACTION_MENU;}
        if(fresh && pal3_battle_hit(x,y,203,86,166,84))c->ui_detail^=1u;
        if(c->ui_detail){
            if(in->pressed&PAL3_ACTION_UP){if(c->ui_detail_line)--c->ui_detail_line;}
            if(in->pressed&PAL3_ACTION_DOWN){if(c->ui_detail_line<200u)++c->ui_detail_line;}
            if(in->pressed&PAL3_ACTION_CANCEL)c->ui_detail=0u;
            in->pressed=0u;
        }else{
            if(in->pressed&PAL3_ACTION_LEFT){c->ui_category=(u8)((c->ui_category+categories-1u)%categories);c->ui_detail_line=0u;}
            if(in->pressed&PAL3_ACTION_RIGHT){c->ui_category=(u8)((c->ui_category+1u)%categories);c->ui_detail_line=0u;}
            if(fresh && y>=PAL3_BATTLE_LIST_Y+16 && y<PAL3_BATTLE_LIST_Y+38 && x>=PAL3_BATTLE_LIST_X+8 && x<PAL3_BATTLE_LIST_X+8+(s32)categories*23){c->ui_category=(u8)((x-PAL3_BATTLE_LIST_X-8)/23);c->ui_detail_line=0u;}
            count=pal3_game_combat_ui_options(g,a,rows,PAL3_COMBAT_ITEM_OPTION_CAPACITY);
            for(i=0;i<count;++i)if(rows[i]==selected){ordinal=i;break;}
            if(count){
                if(in->pressed&PAL3_ACTION_UP)ordinal=(ordinal+count-1u)%count;
                if(in->pressed&PAL3_ACTION_DOWN)ordinal=(ordinal+1u)%count;
                first=(ordinal/PAL3_BATTLE_LIST_ROWS)*PAL3_BATTLE_LIST_ROWS;
                if(fresh && pal3_battle_hit(x,y,PAL3_BATTLE_LIST_X+10,PAL3_BATTLE_LIST_ROW_Y-1,134,PAL3_BATTLE_LIST_ROWS*PAL3_BATTLE_LIST_ROW_H)){
                    u32 at=first+(u32)(y-PAL3_BATTLE_LIST_ROW_Y+1)/PAL3_BATTLE_LIST_ROW_H;
                    if(at<count){if(rows[at]==selected)in->pressed|=PAL3_ACTION_CONFIRM;ordinal=at;c->ui_detail_line=0u;}
                }
                if(fresh && pal3_battle_hit(x,y,PAL3_BATTLE_LIST_X+144,PAL3_BATTLE_LIST_ROW_Y-14,16,14))ordinal=ordinal>=PAL3_BATTLE_LIST_ROWS?ordinal-PAL3_BATTLE_LIST_ROWS:0u;
                if(fresh && pal3_battle_hit(x,y,PAL3_BATTLE_LIST_X+144,PAL3_BATTLE_LIST_ROW_Y+66,16,14)){ordinal+=PAL3_BATTLE_LIST_ROWS;if(ordinal>=count)ordinal=count-1u;}
                if(item)c->selected_item=rows[ordinal];else c->selected_skill=(u8)rows[ordinal];
            }else in->pressed&=~PAL3_ACTION_CONFIRM;
            in->pressed&=~(PAL3_ACTION_UP|PAL3_ACTION_DOWN|PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT);
        }
    }else if(phase==PAL3_COMBAT_PHASE_ATTACK_TARGET || phase==PAL3_COMBAT_PHASE_SKILL_TARGET || phase==PAL3_COMBAT_PHASE_ITEM_TARGET || phase==PAL3_COMBAT_PHASE_SKILL_ENEMY_TARGET || phase==PAL3_COMBAT_PHASE_ITEM_ENEMY_TARGET){
        int enemy=phase==PAL3_COMBAT_PHASE_ATTACK_TARGET || phase==PAL3_COMBAT_PHASE_SKILL_ENEMY_TARGET || phase==PAL3_COMBAT_PHASE_ITEM_ENEMY_TARGET;
        if(fresh){u8 target=pal3_battle_pick(g,a,x,y,enemy);if(target!=255u){if(enemy)c->selected_enemy=target;else c->selected_ally=target;in->pressed|=PAL3_ACTION_CONFIRM;}}
    }else if(phase==PAL3_COMBAT_PHASE_AI_CONFIG){
        if(fresh)for(i=0;i<8u;++i)if(pal3_battle_retail_hit(x,y,PAL3_BATTLE_TOOL_X,PAL3_BATTLE_TOOL_Y,pal3_battle_ai_rects[i])){c->selected_skill=(u8)i;in->pressed|=PAL3_ACTION_CONFIRM;break;}
        /* The retail checkbox positions replace the legacy touch rectangles. */
        in->pointer_down=0u;
    }else if(phase==PAL3_COMBAT_PHASE_LINEUP_SELECT){
        if(fresh)for(i=0;i<PAL3_FORMATION_POSITION_COUNT;++i)if(pal3_battle_retail_hit(x,y,PAL3_BATTLE_TOOL_X,PAL3_BATTLE_TOOL_Y,pal3_battle_formation_rects[i])){c->selected_ally=(u8)i;in->pressed|=PAL3_ACTION_CONFIRM;break;}
    }else if(phase==PAL3_COMBAT_PHASE_PROTECT_SELECT){
        if(fresh){u32 n=0,first=pal3_battle_guard_first(c);for(i=0;i<c->ally_count;++i){if(i==c->command_ally_index)continue;if(n>=first && n<first+3u && pal3_battle_hit(x,y,PAL3_BATTLE_TOOL_X+17,PAL3_BATTLE_TOOL_Y+PAL3_BATTLE_SCALE(57+(s32)(n-first)*37),110,24))c->selected_ally=(u8)i;++n;}
            if(pal3_battle_hit(x,y,PAL3_BATTLE_TOOL_X+133,PAL3_BATTLE_TOOL_Y+24,12,14))in->pressed|=PAL3_ACTION_UP;
            if(pal3_battle_hit(x,y,PAL3_BATTLE_TOOL_X+133,PAL3_BATTLE_TOOL_Y+105,12,14))in->pressed|=PAL3_ACTION_DOWN;
            if(pal3_battle_hit(x,y,PAL3_BATTLE_TOOL_X+44,PAL3_BATTLE_TOOL_Y+110,60,18))in->pressed|=PAL3_ACTION_CONFIRM;
        }
    }else if(phase==PAL3_COMBAT_PHASE_VICTORY && fresh){
        if(x<80 && c->result_page)in->pressed|=PAL3_ACTION_UP;else in->pressed|=PAL3_ACTION_CONFIRM;
    }
    c->ui_phase=(u8)phase;
}
#endif

void pal3_game_combat_update(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    const pal3_input_state_t *input
)
{
    pal3_combat_t *combat;
    u32 index;
#ifdef H1PAL3_NATIVE
    pal3_input_state_t native_input;
#endif
    if (!game || !assets || !input)
        return;
    combat = &game->combat;
    if (!combat->active || combat->result != PAL3_COMBAT_RESULT_NONE)
        return;
    if (combat->presentation_error)
        return;
    /* Summons and formation shuffles can change the occupied bounds. Do not
     * interfere with authored combo camera playback or ordinary attack motion. */
    if (combat->combo_pending!=1u &&
        game->combat_overview_roster!=pal3_combat_roster_key(combat))
        pal3_combat_set_camera(game,assets);
#ifdef H1PAL3_NATIVE
    native_input=*input;pal3_battle_native_input(game,assets,&native_input);input=&native_input;
#endif
    if (combat->combo_pending == 1u) {
        ++game->logic_ticks;
        pal3_combat_feedback_tick(combat);
        if (combat->event_effect_ticks != 0u) {
            if (!pal3_combat_combo_camera(game, assets))
                combat->presentation_error = 1u;
            return;
        }
        pal3_camera_state_restore(game, &combat->combo_camera);
        pal3_performance_release();
        combat->combo_pending = 2u;
    }
    for (index = 0u; index < combat->ally_count; ++index)
        pal3_combat_ensure_motion_clip(
            assets, &combat->allies[index], 1
        );
    for (index = 0u; index < combat->enemy_count; ++index)
        pal3_combat_ensure_motion_clip(
            assets, &combat->enemies[index], 0
        );
    if (combat->combo_pending != 2u) {
        ++game->logic_ticks;
        pal3_combat_feedback_tick(combat);
    }
    if (combat->protect_ticks != 0u)
        --combat->protect_ticks;
    for (index = 0u; index < combat->ally_count; ++index)
        pal3_combat_tick_motion(&combat->allies[index]);
    for (index = 0u; index < combat->enemy_count; ++index)
        pal3_combat_tick_motion(&combat->enemies[index]);
    /* A full retail skill occupies the battle stage until its last frame.
     * Advancing ATB here replaced the global event with the next action and
     * cut most particle animations off after only a few displayed frames. */
    if (combat->skill_visual_pending) {
        if (combat->event_effect_ticks != 0u)
            return;
        combat->skill_visual_pending = 0u;
    }
    if(combat->phase==PAL3_COMBAT_PHASE_SKILL_ENEMY_TARGET || combat->phase==PAL3_COMBAT_PHASE_ITEM_ENEMY_TARGET){
        int item=combat->phase==PAL3_COMBAT_PHASE_ITEM_ENEMY_TARGET;
        if(input->pressed&PAL3_ACTION_CANCEL){combat->phase=item?PAL3_COMBAT_PHASE_ITEM_SELECT:PAL3_COMBAT_PHASE_SKILL_SELECT;return;}
        if(input->pressed&(PAL3_ACTION_UP|PAL3_ACTION_LEFT))combat->selected_enemy=pal3_combat_next_alive(combat->enemies,combat->enemy_count,combat->selected_enemy,-1);
        else if(input->pressed&(PAL3_ACTION_DOWN|PAL3_ACTION_RIGHT))combat->selected_enemy=pal3_combat_next_alive(combat->enemies,combat->enemy_count,combat->selected_enemy,1);
        if(input->pressed&PAL3_ACTION_CONFIRM){
            if(!pal3_game_combat_ui_available(game,assets,item?combat->selected_item:combat->selected_skill,item)){
                combat->phase=item?PAL3_COMBAT_PHASE_ITEM_SELECT:PAL3_COMBAT_PHASE_SKILL_SELECT;return;
            }
            if(item)pal3_combat_commit_command(combat,PAL3_COMBAT_COMMAND_ITEM,combat->item_option_ids[combat->selected_item],combat->selected_enemy,0u);
            else{const pal3_combat_skill_disk_t *skill=pal3_asset_find_combat_skill(assets,combat->skill_option_ids[combat->selected_skill]);
                pal3_combat_commit_command(combat,PAL3_COMBAT_COMMAND_SKILL,skill->skill_id,combat->selected_enemy,pal3_combat_skill_cast_ticks(game,&combat->allies[combat->command_ally_index],skill));}
        }
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_TIME &&
        (input->pressed & PAL3_ACTION_CANCEL) != 0u) {
        pal3_combat_open_ai_config(combat, game);
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_TIME) {
        u32 cast_ready = PAL3_COMBAT_ALLY_CAPACITY;
        u32 ready_ally = PAL3_COMBAT_ALLY_CAPACITY;
        u32 ready_enemy = PAL3_COMBAT_ENEMY_CAPACITY;
        u32 ready_value = 0u;
        for (index = 0u; index < combat->ally_count; ++index) {
            pal3_combatant_t *ally = &combat->allies[index];
            u32 next;
            if (!ally->alive)
                continue;
            if (ally->casting) {
                if (ally->cast_ticks != 0u)
                    --ally->cast_ticks;
                if (ally->cast_ticks == 0u &&
                    cast_ready == PAL3_COMBAT_ALLY_CAPACITY)
                    cast_ready = index;
                continue;
            }
            next = (u32)ally->time_gauge +
                pal3_combat_time_step(
                    pal3_combat_effective_stat(
                        ally,
                        ally->speed,
                        PAL3_COMBAT_STATE_SPEED_INCREASE,
                        PAL3_COMBAT_STATE_SPEED_DECREASE
                    )
                );
            ally->time_gauge = (u16)(
                next > 0xffffu ? 0xffffu : next
            );
            if (ally->time_gauge >= PAL3_COMBAT_TIME_READY &&
                (ready_ally == PAL3_COMBAT_ALLY_CAPACITY ||
                 ally->time_gauge > ready_value)) {
                ready_ally = index;
                ready_value = ally->time_gauge;
            }
        }
        for (index = 0u; index < combat->enemy_count; ++index) {
            pal3_combatant_t *enemy = &combat->enemies[index];
            u32 next;
            if (!enemy->alive)
                continue;
            next = (u32)enemy->time_gauge +
                pal3_combat_time_step(
                    pal3_combat_effective_stat(
                        enemy,
                        enemy->speed,
                        PAL3_COMBAT_STATE_SPEED_INCREASE,
                        PAL3_COMBAT_STATE_SPEED_DECREASE
                    )
                );
            enemy->time_gauge = (u16)(
                next > 0xffffu ? 0xffffu : next
            );
            if (enemy->time_gauge >= PAL3_COMBAT_TIME_READY &&
                ((ready_ally == PAL3_COMBAT_ALLY_CAPACITY &&
                  ready_enemy == PAL3_COMBAT_ENEMY_CAPACITY) ||
                 enemy->time_gauge > ready_value)) {
                ready_enemy = index;
                ready_ally = PAL3_COMBAT_ALLY_CAPACITY;
                ready_value = enemy->time_gauge;
            }
        }
        if (cast_ready != PAL3_COMBAT_ALLY_CAPACITY) {
            combat->acting_index = (u8)cast_ready;
            pal3_combat_begin_motion(
                &combat->allies[cast_ready],
                PAL3_COMBAT_MOTION_CAST
            );
            combat->phase = PAL3_COMBAT_PHASE_ALLY_ACTION;
            combat->phase_ticks = PAL3_COMBAT_ACTION_DURATION_TICKS;
            return;
        }
        if (ready_ally < PAL3_COMBAT_ALLY_CAPACITY) {
            if (pal3_combat_action_blocked(
                    &combat->allies[ready_ally]
                )) {
                combat->acting_index = (u8)ready_ally;
                pal3_combat_clear_ally_command(combat, ready_ally);
                combat->phase = PAL3_COMBAT_PHASE_ALLY_ACTION;
                combat->phase_ticks = 0u;
                return;
            }
            if (pal3_combat_autonomous(
                    game,
                    &combat->allies[ready_ally]
                )) {
                pal3_combat_prepare_autonomous_ally_command(
                    combat, game, assets, (u8)ready_ally
                );
                return;
            }
            pal3_combat_open_command(combat, ready_ally);
            return;
        }
        if (ready_enemy != PAL3_COMBAT_ENEMY_CAPACITY) {
            combat->acting_index = (u8)ready_enemy;
            if (combat->enemies[ready_enemy].escape_rate != 0u &&
                pal3_combat_percentage_roll(
                    combat,
                    combat->enemies[ready_enemy].escape_rate
                )) {
                combat->phase = PAL3_COMBAT_PHASE_ENEMY_FLEE;
                combat->phase_ticks = 30u;
                pal3_combat_begin_motion(
                    &combat->enemies[ready_enemy],
                    PAL3_COMBAT_MOTION_FLEE
                );
            } else {
                combat->phase = PAL3_COMBAT_PHASE_ENEMY_ACTION;
                combat->phase_ticks =
                    PAL3_COMBAT_ACTION_DURATION_TICKS;
                pal3_combat_begin_motion(
                    &combat->enemies[ready_enemy],
                    PAL3_COMBAT_MOTION_ATTACK
                );
            }
        }
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_COMMAND) {
        if (input->pressed & PAL3_ACTION_CANCEL)
            return;
        combat->selected_action = pal3_combat_move_command(
            combat->selected_action, input->pressed
        );
        if (!(input->pressed & PAL3_ACTION_CONFIRM))
            return;
        if (combat->selected_action == PAL3_COMBAT_ACTION_ATTACK) {
            combat->phase = PAL3_COMBAT_PHASE_ATTACK_TARGET;
        } else if (
            combat->selected_action == PAL3_COMBAT_ACTION_MAGIC ||
            combat->selected_action == PAL3_COMBAT_ACTION_TECHNIQUE
        ) {
            if (pal3_combat_has_state(
                    &combat->allies[combat->command_ally_index],
                    PAL3_COMBAT_STATE_SEAL
                )) {
                return;
            }
            u8 skill_count = pal3_combat_load_skill_options(
                combat,
                game,
                assets,
                &combat->allies[combat->command_ally_index],
                combat->selected_action ==
                    PAL3_COMBAT_ACTION_TECHNIQUE
            );
            if (skill_count == 0u) {
                return;
            }
            combat->selected_skill = 0u;
            combat->phase = PAL3_COMBAT_PHASE_SKILL_SELECT;
        } else if (combat->selected_action == PAL3_COMBAT_ACTION_ITEM) {
            if (pal3_combat_has_state(
                    &combat->allies[combat->command_ally_index],
                    PAL3_COMBAT_STATE_FORBIDDEN
                )) {
                return;
            }
            u16 item_count = pal3_combat_load_item_options(
                combat, game, assets
            );
            if (item_count == 0u) {
                return;
            }
            combat->selected_item = 0u;
            combat->phase = PAL3_COMBAT_PHASE_ITEM_SELECT;
        } else if (combat->selected_action == PAL3_COMBAT_ACTION_DEFEND) {
            pal3_combat_commit_command(
                combat,
                PAL3_COMBAT_COMMAND_DEFEND,
                0u,
                0u,
                0u
            );
        } else if (combat->selected_action == PAL3_COMBAT_ACTION_FLEE) {
            pal3_combatant_t *ally =
                &combat->allies[combat->command_ally_index];
            s32 chance = pal3_combat_flee_percentage(combat, ally);
            combat->flee_succeeded = (u8)(
                !combat->flee_disabled && !combat->unbeatable &&
                pal3_combat_percentage_roll(combat, chance)
            );
            ally->time_gauge = 0u;
            combat->phase = PAL3_COMBAT_PHASE_FLEE;
            combat->phase_ticks = 45u;
        } else if (combat->selected_action == PAL3_COMBAT_ACTION_LINEUP) {
            combat->selected_ally = (u8)
                combat->allies[combat->command_ally_index].slot;
            combat->selected_skill = 0xffu;
            combat->phase = PAL3_COMBAT_PHASE_LINEUP_SELECT;
        } else if (
            combat->selected_action == PAL3_COMBAT_ACTION_PROTECT
        ) {
            pal3_combatant_t *protector =
                &combat->allies[combat->command_ally_index];
            u8 target;
            if (protector->slot !=
                PAL3_FORMATION_POSITION_COUNT - 1u)
                return;
            target = protector->protect_target;
            if (target >= combat->ally_count ||
                target == combat->command_ally_index ||
                !combat->allies[target].alive)
                target = pal3_combat_next_protect_target(
                    combat,
                    combat->command_ally_index,
                    combat->command_ally_index,
                    1
                );
            if (target == combat->command_ally_index)
                return;
            combat->selected_ally = target;
            combat->phase = PAL3_COMBAT_PHASE_PROTECT_SELECT;
        } else if (
            combat->selected_action == PAL3_COMBAT_ACTION_AI
        ) {
            pal3_combat_open_ai_config(combat, game);
        }
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_AI_CONFIG) {
        u8 touch_option = 0xffu;
        if (!input->pointer_down)
            combat->touch_latched = 0u;
        else if (!combat->touch_latched) {
            touch_option = pal3_combat_ai_touch_option(input);
            if (touch_option != 0xffu)
                combat->touch_latched = 1u;
        }
        if (touch_option == 0xffu &&
            (input->pressed & PAL3_ACTION_CANCEL) != 0u) {
            combat->phase =
                combat->ai_return_phase == PAL3_COMBAT_PHASE_TIME
                ? PAL3_COMBAT_PHASE_TIME
                : PAL3_COMBAT_PHASE_COMMAND;
            combat->touch_latched = 0u;
            return;
        }
        if (touch_option != 0xffu) {
            combat->selected_skill = touch_option;
            if (touch_option == 7u) {
                pal3_combat_finish_ai_config(
                    combat, game, assets
                );
            } else if (touch_option == 0u) {
                pal3_combat_cycle_ai_ally(
                    combat, input->pointer_x < 160u ? -1 : 1
                );
            } else {
                pal3_combat_toggle_ai_option(
                    combat, touch_option, 0
                );
            }
            return;
        }
        if (input->pressed & PAL3_ACTION_UP)
            combat->selected_skill = (u8)(
                (combat->selected_skill + 7u) % 8u
            );
        else if (input->pressed & PAL3_ACTION_DOWN)
            combat->selected_skill = (u8)(
                (combat->selected_skill + 1u) % 8u
            );
        if (input->pressed & PAL3_ACTION_LEFT)
            pal3_combat_toggle_ai_option(
                combat, combat->selected_skill, -1
            );
        else if (input->pressed & PAL3_ACTION_RIGHT)
            pal3_combat_toggle_ai_option(
                combat, combat->selected_skill, 1
            );
        if (!(input->pressed & PAL3_ACTION_CONFIRM))
            return;
        if (combat->selected_skill == 7u)
            pal3_combat_finish_ai_config(combat, game, assets);
        else
            pal3_combat_toggle_ai_option(
                combat, combat->selected_skill,
                combat->selected_skill == 0u ? 1 : 0
            );
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_ATTACK_TARGET) {
        if (input->pressed & PAL3_ACTION_CANCEL) {
            combat->phase = PAL3_COMBAT_PHASE_COMMAND;
            return;
        }
        if (input->pressed & (PAL3_ACTION_UP | PAL3_ACTION_LEFT))
            combat->selected_enemy = pal3_combat_next_alive(
                combat->enemies,
                combat->enemy_count,
                combat->selected_enemy,
                -1
            );
        else if (input->pressed &
                 (PAL3_ACTION_DOWN | PAL3_ACTION_RIGHT))
            combat->selected_enemy = pal3_combat_next_alive(
                combat->enemies,
                combat->enemy_count,
                combat->selected_enemy,
                1
            );
        if (input->pressed & PAL3_ACTION_CONFIRM)
            pal3_combat_commit_command(
                combat,
                PAL3_COMBAT_COMMAND_ATTACK,
                0u,
                combat->selected_enemy,
                0u
            );
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_LINEUP_SELECT) {
        if (input->pressed & PAL3_ACTION_CANCEL) {
            if (combat->selected_skill != 0xffu)
                combat->selected_skill = 0xffu;
            else
                combat->phase = PAL3_COMBAT_PHASE_COMMAND;
            return;
        }
        if (input->pressed & (PAL3_ACTION_UP | PAL3_ACTION_LEFT))
            combat->selected_ally = (u8)(
                (combat->selected_ally +
                 PAL3_FORMATION_POSITION_COUNT - 1u) %
                PAL3_FORMATION_POSITION_COUNT
            );
        else if (input->pressed &
                 (PAL3_ACTION_DOWN | PAL3_ACTION_RIGHT))
            combat->selected_ally = (u8)(
                (combat->selected_ally + 1u) %
                PAL3_FORMATION_POSITION_COUNT
            );
        if (!(input->pressed & PAL3_ACTION_CONFIRM))
            return;
        if (combat->selected_skill == 0xffu) {
            if (pal3_combat_lineup_slot_occupied(
                    combat, combat->selected_ally
                ))
                combat->selected_skill = combat->selected_ally;
            return;
        }
        if (pal3_combat_lineup_swap(
                combat,
                assets,
                combat->selected_skill,
                combat->selected_ally
            )) {
            combat->phase = PAL3_COMBAT_PHASE_COMMAND;
        }
        combat->selected_skill = 0xffu;
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_PROTECT_SELECT) {
        pal3_combatant_t *protector =
            &combat->allies[combat->command_ally_index];
        if (input->pressed & PAL3_ACTION_CANCEL) {
            combat->phase = PAL3_COMBAT_PHASE_COMMAND;
            return;
        }
        if (input->pressed & (PAL3_ACTION_UP | PAL3_ACTION_LEFT))
            combat->selected_ally = pal3_combat_next_protect_target(
                combat,
                combat->command_ally_index,
                combat->selected_ally,
                -1
            );
        else if (input->pressed &
                 (PAL3_ACTION_DOWN | PAL3_ACTION_RIGHT))
            combat->selected_ally = pal3_combat_next_protect_target(
                combat,
                combat->command_ally_index,
                combat->selected_ally,
                1
            );
        if (!(input->pressed & PAL3_ACTION_CONFIRM))
            return;
        protector->protect_target =
            protector->protect_target == combat->selected_ally
                ? 0xffu : combat->selected_ally;
        combat->phase = PAL3_COMBAT_PHASE_COMMAND;
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_SKILL_SELECT) {
        pal3_combatant_t *caster =
            &combat->allies[combat->command_ally_index];
        u8 skill_count = combat->skill_option_count;
        const pal3_combat_skill_disk_t *skill;
        if (skill_count == 0u) {
            combat->phase = PAL3_COMBAT_PHASE_COMMAND;
            return;
        }
        if (input->pressed & PAL3_ACTION_CANCEL) {
            combat->phase = PAL3_COMBAT_PHASE_COMMAND;
            return;
        }
        if (input->pressed & PAL3_ACTION_UP)
            combat->selected_skill = (u8)(
                (combat->selected_skill + skill_count - 1u) %
                skill_count
            );
        else if (input->pressed & PAL3_ACTION_DOWN)
            combat->selected_skill = (u8)(
                (combat->selected_skill + 1u) % skill_count
            );
        if (input->pressed & PAL3_ACTION_LEFT)
            combat->selected_enemy = pal3_combat_next_alive(
                combat->enemies,
                combat->enemy_count,
                combat->selected_enemy,
                -1
            );
        else if (input->pressed & PAL3_ACTION_RIGHT)
            combat->selected_enemy = pal3_combat_next_alive(
                combat->enemies,
                combat->enemy_count,
                combat->selected_enemy,
                1
            );
        if (!(input->pressed & PAL3_ACTION_CONFIRM))
            return;
        skill = pal3_asset_find_combat_skill(
            assets,
            combat->skill_option_ids[combat->selected_skill]
        );
        if (!skill)
            return;
        if (skill->skill_type == 4u &&
            !pal3_sword_ready(game, caster->actor_id))
            return;
        if (skill->target_range < 1u ||
            skill->target_range > 6u) {
            return;
        }
        if (!pal3_combat_skill_has_resources(caster, skill) ||
            !pal3_combat_skill_has_special_resources(combat, game, caster, skill)) {
            return;
        }
        if (skill->target_range == 1u) {
            combat->selected_ally =
                combat->command_ally_index;
            if (!pal3_combat_skill_ally_target_valid(
                    skill,
                    &combat->allies[combat->selected_ally]
                ))
                combat->selected_ally =
                    pal3_combat_next_skill_ally(
                        combat,
                        skill,
                        combat->selected_ally,
                        1
                    );
            if (!pal3_combat_skill_ally_target_valid(
                    skill,
                    &combat->allies[combat->selected_ally]
                )) {
                return;
            }
            combat->phase =
                PAL3_COMBAT_PHASE_SKILL_TARGET;
            return;
        }
#ifdef H1PAL3_NATIVE
        combat->selected_ally=combat->command_ally_index;
        combat->phase=skill->target_range==2u?PAL3_COMBAT_PHASE_SKILL_TARGET:PAL3_COMBAT_PHASE_SKILL_ENEMY_TARGET;
        return;
#endif
        pal3_combat_commit_command(
            combat,
            PAL3_COMBAT_COMMAND_SKILL,
            skill->skill_id,
            combat->selected_enemy,
            pal3_combat_skill_cast_ticks(
                game, caster, skill
            )
        );
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_SKILL_TARGET) {
        pal3_combatant_t *caster =
            &combat->allies[combat->command_ally_index];
        const pal3_combat_skill_disk_t *skill =
            pal3_asset_find_combat_skill(
                assets,
                combat->skill_option_ids[combat->selected_skill]
            );
        if (!skill) {
            combat->phase = PAL3_COMBAT_PHASE_COMMAND;
            return;
        }
        if (skill->skill_type == 4u &&
            !pal3_sword_ready(game, caster->actor_id)) {
            combat->phase = PAL3_COMBAT_PHASE_COMMAND;
            return;
        }
        if (input->pressed & PAL3_ACTION_CANCEL) {
            combat->phase = PAL3_COMBAT_PHASE_SKILL_SELECT;
            return;
        }
        if (input->pressed &
            (PAL3_ACTION_UP | PAL3_ACTION_LEFT))
            combat->selected_ally =
                pal3_combat_next_skill_ally(
                    combat,
                    skill,
                    combat->selected_ally,
                    -1
                );
        else if (input->pressed &
                 (PAL3_ACTION_DOWN | PAL3_ACTION_RIGHT))
            combat->selected_ally =
                pal3_combat_next_skill_ally(
                    combat,
                    skill,
                    combat->selected_ally,
                    1
                );
        if (!(input->pressed & PAL3_ACTION_CONFIRM))
            return;
        if (!pal3_combat_skill_has_resources(caster, skill) ||
            !pal3_combat_skill_has_special_resources(combat, game, caster, skill)) {
            combat->phase = PAL3_COMBAT_PHASE_SKILL_SELECT;
            return;
        }
        if(skill->target_range==1u && !pal3_combat_skill_ally_target_valid(skill,&combat->allies[combat->selected_ally]))return;
        pal3_combat_commit_command(
            combat,
            PAL3_COMBAT_COMMAND_SKILL,
            skill->skill_id,
            combat->selected_ally,
            pal3_combat_skill_cast_ticks(
                game, caster, skill
            )
        );
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_ITEM_SELECT) {
        u16 item_count = combat->item_option_count;
        const pal3_game_item_disk_t *item;
        if (item_count == 0u) {
            combat->phase = PAL3_COMBAT_PHASE_COMMAND;
            return;
        }
        if (input->pressed & PAL3_ACTION_CANCEL) {
            combat->phase = PAL3_COMBAT_PHASE_COMMAND;
            return;
        }
        if (input->pressed & PAL3_ACTION_UP)
            combat->selected_item = (u16)(
                (combat->selected_item + item_count - 1u) %
                item_count
            );
        else if (input->pressed & PAL3_ACTION_DOWN)
            combat->selected_item = (u16)(
                (combat->selected_item + 1u) % item_count
            );
        if (!(input->pressed & PAL3_ACTION_CONFIRM))
            return;
        item = pal3_asset_find_game_item(
            assets,
            combat->item_option_ids[combat->selected_item]
        );
        if (!item)
            return;
        if (item->target_range == 1u
#ifdef H1PAL3_NATIVE
            || item->target_range == 2u
#endif
        ) {
            combat->selected_ally =
                combat->command_ally_index;
            if (!pal3_combat_item_ally_target_valid(
                    item,
                    &combat->allies[combat->selected_ally]
                ))
                combat->selected_ally =
                    pal3_combat_next_item_ally(
                        combat,
                        item,
                        combat->selected_ally,
                        1
                    );
            if (!pal3_combat_item_ally_target_valid(
                    item,
                    &combat->allies[combat->selected_ally]
                )) {
                return;
            }
            combat->phase = PAL3_COMBAT_PHASE_ITEM_TARGET;
            return;
        }
        if (item->target_range != 3u &&
            item->target_range != 4u) {
            return;
        }
#ifdef H1PAL3_NATIVE
        combat->phase=PAL3_COMBAT_PHASE_ITEM_ENEMY_TARGET;
        return;
#endif
        pal3_combat_commit_command(
            combat,
            PAL3_COMBAT_COMMAND_ITEM,
            item->item_id,
            combat->selected_enemy,
            0u
        );
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_ITEM_TARGET) {
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(
                assets,
                combat->item_option_ids[combat->selected_item]
            );
        if (!item) {
            combat->phase = PAL3_COMBAT_PHASE_COMMAND;
            return;
        }
        if (input->pressed & PAL3_ACTION_CANCEL) {
            combat->phase = PAL3_COMBAT_PHASE_ITEM_SELECT;
            return;
        }
        if (input->pressed &
            (PAL3_ACTION_UP | PAL3_ACTION_LEFT))
            combat->selected_ally = pal3_combat_next_item_ally(
                combat, item, combat->selected_ally, -1
            );
        else if (input->pressed &
                 (PAL3_ACTION_DOWN | PAL3_ACTION_RIGHT))
            combat->selected_ally = pal3_combat_next_item_ally(
                combat, item, combat->selected_ally, 1
            );
        if (!(input->pressed & PAL3_ACTION_CONFIRM))
            return;
        if(item->target_range==1u && !pal3_combat_item_ally_target_valid(item,&combat->allies[combat->selected_ally]))return;
        pal3_combat_commit_command(
            combat,
            PAL3_COMBAT_COMMAND_ITEM,
            item->item_id,
            combat->selected_ally,
            0u
        );
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_ALLY_ACTION) {
        pal3_combatant_t *ally;
        pal3_combat_command_t command;
        u8 enemies_alive_before;
        if (combat->phase_ticks != 0u) {
            --combat->phase_ticks;
            return;
        }
        ally = &combat->allies[combat->acting_index];
        command = (pal3_combat_command_t)
            combat->ally_commands[combat->acting_index];
        if (!pal3_combat_action_blocked(ally) &&
            ally->motion != pal3_combat_command_motion(command)) {
            pal3_combat_begin_motion(
                ally, pal3_combat_command_motion(command)
            );
        }
        enemies_alive_before = pal3_combat_alive_enemy_mask(combat);
        if ((command == PAL3_COMBAT_COMMAND_ATTACK ||
             command == PAL3_COMBAT_COMMAND_SKILL) &&
            pal3_combat_combo_present(game, assets, combat->acting_index,
                command == PAL3_COMBAT_COMMAND_ATTACK ? 0u
                    : combat->ally_skill_ids[combat->acting_index],
                combat->ally_targets[combat->acting_index]) != 0)
            return;
        pal3_combat_feedback_begin(
            combat,
            command == PAL3_COMBAT_COMMAND_ATTACK
                ? PAL3_COMBAT_EVENT_ALLY_ATTACK
                : command == PAL3_COMBAT_COMMAND_SKILL
                ? PAL3_COMBAT_EVENT_ALLY_SKILL
                : command == PAL3_COMBAT_COMMAND_ITEM
                ? PAL3_COMBAT_EVENT_ALLY_ITEM
                : PAL3_COMBAT_EVENT_NONE,
            command == PAL3_COMBAT_COMMAND_SKILL
                ? combat->ally_skill_ids[combat->acting_index]
                : command == PAL3_COMBAT_COMMAND_ITEM
                ? combat->ally_item_ids[combat->acting_index] : 0u,
            0u,
            combat->acting_index
        );
        if (pal3_combat_action_blocked(ally)) {
            ally->casting = 0u;
            ally->cast_ticks = 0u;
            ally->cast_total_ticks = 0u;
            pal3_combat_begin_motion(
                ally, PAL3_COMBAT_MOTION_IDLE
            );
        } else if ((command == PAL3_COMBAT_COMMAND_ATTACK ||
                    command == PAL3_COMBAT_COMMAND_SKILL) &&
                   pal3_game_combat_try_combo(game, assets,
                       combat->acting_index,
                       command == PAL3_COMBAT_COMMAND_ATTACK ? 0u
                           : combat->ally_skill_ids[combat->acting_index],
                       combat->ally_targets[combat->acting_index])) {
            pal3_combat_begin_motion(ally, PAL3_COMBAT_MOTION_CAST);
        } else if (command == PAL3_COMBAT_COMMAND_ATTACK) {
            (void)pal3_sword_charge_attack(game, ally->actor_id);
            u8 target_index =
                combat->ally_targets[combat->acting_index];
            if (pal3_combat_has_state(
                    ally, PAL3_COMBAT_STATE_CHAOS
                )) {
                pal3_combatant_t *target = 0;
                u8 index_value = (u8)(
                    target_index &
                    PAL3_COMBAT_AUTO_TARGET_INDEX_MASK
                );
                if ((target_index & PAL3_COMBAT_AUTO_TARGET_ALLY) != 0u) {
                    if (index_value < combat->ally_count &&
                        combat->allies[index_value].alive &&
                        &combat->allies[index_value] != ally)
                        target = &combat->allies[index_value];
                } else if (index_value < combat->enemy_count &&
                           combat->enemies[index_value].alive) {
                    target = &combat->enemies[index_value];
                }
                if (!target) {
                    target_index = pal3_combat_random_chaos_target(
                        combat, ally
                    );
                    index_value = (u8)(
                        target_index &
                        PAL3_COMBAT_AUTO_TARGET_INDEX_MASK
                    );
                    if ((target_index &
                         PAL3_COMBAT_AUTO_TARGET_ALLY) != 0u) {
                        if (index_value < combat->ally_count)
                            target = &combat->allies[index_value];
                    } else if (index_value < combat->enemy_count) {
                        target = &combat->enemies[index_value];
                    }
                }
                if (target)
                    pal3_combat_apply_ally_attack(
                        combat, game, assets, ally, target
                    );
            } else {
                pal3_combatant_t *enemy;
                if (target_index >= combat->enemy_count ||
                    !combat->enemies[target_index].alive)
                    target_index = pal3_combat_first_alive(
                        combat->enemies, combat->enemy_count
                    );
                combat->selected_enemy = target_index;
                enemy = &combat->enemies[target_index];
                pal3_combat_apply_ally_attack(
                    combat, game, assets, ally, enemy
                );
            }
        } else if (command == PAL3_COMBAT_COMMAND_SKILL) {
            pal3_combat_skill_disk_t sword_skill;
            const pal3_combat_skill_disk_t *skill =
                pal3_asset_find_combat_skill(
                    assets,
                    combat->ally_skill_ids[combat->acting_index]
                );
            if (skill && skill->skill_type == 4u) {
                if (!pal3_sword_ready(game, ally->actor_id) ||
                    pal3_sword_build_skill(game, assets, &sword_skill) != 0 ||
                    sword_skill.skill_id != skill->skill_id)
                    skill = 0;
                else
                    skill = &sword_skill;
            }
            if (skill)
                pal3_combat_apply_skill(
                    combat,
                    game,
                    assets,
                    ally,
                    skill,
                    combat->ally_targets[combat->acting_index]
                );
            if (skill && skill->skill_type == 4u)
                game->sword.charge = 0u;
        } else if (command == PAL3_COMBAT_COMMAND_ITEM) {
            const pal3_game_item_disk_t *item =
                pal3_asset_find_game_item(
                    assets,
                    combat->ally_item_ids[combat->acting_index]
                );
            if (item)
                pal3_combat_apply_item(
                    combat,
                    game,
                    item,
                    combat->ally_targets[combat->acting_index]
                );
        }
        pal3_combat_tick_states(ally);
        pal3_combat_tick_gu(combat, ally);
        pal3_combat_feedback_finish(combat, assets);
        combat->combo_pending = 0u;
        ally->time_gauge = 0u;
        ally->casting = 0u;
        ally->cast_ticks = 0u;
        ally->cast_total_ticks = 0u;
        pal3_combat_clear_ally_command(
            combat, combat->acting_index
        );
        if (combat->phase == PAL3_COMBAT_PHASE_FLEE)
            return;
        if (pal3_combat_side_defeated(
                combat->allies, combat->ally_count
            )) {
            combat->phase = PAL3_COMBAT_PHASE_DEFEAT;
            combat->phase_ticks = 45u;
            pal3_log_text("COMBAT=DEFEAT");
            return;
        }
        (void)pal3_combat_transform_final_boss(combat, assets);
        pal3_combat_record_ally_kills(
            combat, assets, enemies_alive_before,
            combat->acting_index
        );
        if (pal3_combat_side_defeated(
                combat->enemies, combat->enemy_count
            )) {
            if (combat->unbeatable) {
                pal3_combat_keep_unbeatable_enemy(combat);
            } else {
                pal3_combat_begin_victory(
                    combat, game, assets, 1
                );
                return;
            }
        }
        combat->selected_enemy = pal3_combat_first_alive(
            combat->enemies, combat->enemy_count
        );
        (void)pal3_combat_complete_action(
            combat, game, assets
        );
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_ENEMY_ACTION) {
        pal3_combatant_t *enemy;
        const pal3_combat_skill_disk_t *skill;
        pal3_combat_chaos_action_t chaos_action =
            PAL3_COMBAT_CHAOS_ATTACK;
        u8 skill_level = 0u;
        u8 target_index = 0u;
        u8 chaos_target = PAL3_COMBAT_AUTO_TARGET_NONE;
        int chaos_targeted = 1;
        int enemy_chaos;
        if (combat->phase_ticks != 0u) {
            pal3_combat_enemy_action_tick_special(
                combat, game, assets
            );
            --combat->phase_ticks;
            return;
        }
        enemy = &combat->enemies[combat->acting_index];
        enemy_chaos = pal3_combat_has_state(
            enemy, PAL3_COMBAT_STATE_CHAOS
        );
        if (enemy_chaos && !pal3_combat_action_blocked(enemy)) {
            chaos_target = pal3_combat_random_chaos_target(
                combat, enemy
            );
            chaos_action = pal3_combat_random_chaos_action(
                combat, &chaos_targeted
            );
            target_index = chaos_targeted
                ? (u8)(chaos_target &
                    PAL3_COMBAT_AUTO_TARGET_INDEX_MASK)
                : 0u;
            skill = pal3_combat_enemy_chaos_skill(
                combat,
                assets,
                enemy,
                chaos_action,
                chaos_targeted,
                chaos_target,
                &skill_level
            );
        } else {
            skill = pal3_combat_action_blocked(enemy) ||
                    pal3_combat_has_state(
                        enemy, PAL3_COMBAT_STATE_MADNESS
                    )
                ? 0
                : pal3_combat_enemy_select_skill(
                combat,
                assets,
                enemy,
                &skill_level,
                &target_index
            );
        }
        pal3_combat_feedback_begin(
            combat,
            pal3_combat_action_blocked(enemy)
                ? PAL3_COMBAT_EVENT_NONE
                : enemy_chaos
                    ? chaos_action == PAL3_COMBAT_CHAOS_ATTACK
                        ? PAL3_COMBAT_EVENT_ENEMY_ATTACK
                        : skill ? PAL3_COMBAT_EVENT_ENEMY_SKILL
                                : PAL3_COMBAT_EVENT_NONE
                    : skill ? PAL3_COMBAT_EVENT_ENEMY_SKILL
                            : PAL3_COMBAT_EVENT_ENEMY_ATTACK,
            skill ? skill->skill_id : 0u,
            1u,
            combat->acting_index
        );
        if (pal3_combat_action_blocked(enemy)) {
            pal3_combat_begin_motion(
                enemy, PAL3_COMBAT_MOTION_IDLE
            );
        } else if (skill) {
            pal3_combat_begin_motion(
                enemy, PAL3_COMBAT_MOTION_CAST
            );
        } else if (enemy->motion != PAL3_COMBAT_MOTION_ATTACK) {
            pal3_combat_begin_motion(
                enemy, PAL3_COMBAT_MOTION_ATTACK
            );
        }
        if (pal3_combat_action_blocked(enemy)) {
            enemy->casting = 0u;
            enemy->cast_ticks = 0u;
            enemy->cast_total_ticks = 0u;
        } else if (enemy_chaos &&
                   chaos_action == PAL3_COMBAT_CHAOS_ATTACK) {
            u8 index_value = (u8)(
                chaos_target & PAL3_COMBAT_AUTO_TARGET_INDEX_MASK
            );
            if ((chaos_target &
                 PAL3_COMBAT_AUTO_TARGET_ALLY) != 0u) {
                if (index_value < combat->ally_count)
                    pal3_combat_apply_enemy_attack(
                        combat, game, assets, enemy, index_value
                    );
            } else if (index_value < combat->enemy_count) {
                const pal3_combat_actor_disk_t *actor =
                    pal3_asset_find_combat_actor(
                        assets, enemy->actor_id
                    );
                const pal3_combat_skill_disk_t *mode = actor
                    ? pal3_asset_find_combat_skill(
                        assets, actor->normal_attack_mode_id
                    ) : 0;
                pal3_combat_apply_enemy_attack_target(
                    combat, game, assets, enemy,
                    &combat->enemies[index_value], mode, 0xffu
                );
            }
        } else if (enemy_chaos && skill) {
            pal3_combat_apply_enemy_skill(
                combat,
                assets,
                enemy,
                skill,
                skill_level,
                (chaos_action == PAL3_COMBAT_CHAOS_TECHNIQUE ||
                 chaos_action == PAL3_COMBAT_CHAOS_ART) &&
                    chaos_targeted ? chaos_target : target_index,
                (chaos_action == PAL3_COMBAT_CHAOS_TECHNIQUE ||
                 chaos_action == PAL3_COMBAT_CHAOS_ART) &&
                    chaos_targeted
            );
        } else if (skill) {
            pal3_combat_apply_enemy_skill(
                combat,
                assets,
                enemy,
                skill,
                skill_level,
                target_index,
                0
            );
        } else {
            target_index = pal3_combat_random_alive(
                combat, combat->allies, combat->ally_count
            );
            pal3_combat_apply_enemy_attack(
                combat, game, assets, enemy, target_index
            );
        }
        pal3_combat_tick_states(enemy);
        pal3_combat_tick_gu(combat, enemy);
        pal3_combat_feedback_finish(combat, assets);
        enemy->time_gauge = 0u;
        if (pal3_combat_side_defeated(
                combat->allies, combat->ally_count
            )) {
            combat->phase = PAL3_COMBAT_PHASE_DEFEAT;
            combat->phase_ticks = 45u;
            pal3_log_text("COMBAT=DEFEAT");
            return;
        }
        if (pal3_combat_side_defeated(
                combat->enemies, combat->enemy_count
            )) {
            if (combat->unbeatable) {
                pal3_combat_keep_unbeatable_enemy(combat);
            } else {
                pal3_combat_begin_victory(
                    combat, game, assets, 1
                );
                return;
            }
        }
        (void)pal3_combat_complete_action(
            combat, game, assets
        );
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_FLEE) {
        if (combat->phase_ticks != 0u) {
            --combat->phase_ticks;
            return;
        }
        if (combat->flee_succeeded)
            combat->result = PAL3_COMBAT_RESULT_FLEE;
        else
            combat->phase = PAL3_COMBAT_PHASE_TIME;
        pal3_log_u32(
            PAL3_LOG_COMBAT PAL3_LOG_RESULT, combat->result
        );
        pal3_log_flush();
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_ENEMY_FLEE) {
        pal3_combatant_t *enemy =
            &combat->enemies[combat->acting_index];
        if (combat->phase_ticks != 0u) {
            --combat->phase_ticks;
            return;
        }
        enemy->escaped = 1u;
        enemy->alive = 0u;
        enemy->time_gauge = 0u;
        if (pal3_combat_side_defeated(
                combat->enemies, combat->enemy_count
            )) {
            pal3_combat_begin_victory(combat, game, assets, 1);
        } else {
            combat->selected_enemy = pal3_combat_first_alive(
                combat->enemies, combat->enemy_count
            );
            combat->phase = PAL3_COMBAT_PHASE_TIME;
        }
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_VICTORY) {
        if (combat->phase_ticks != 0u) {
            --combat->phase_ticks;
            return;
        }
        if (combat->result_page_count == 0u)
            combat->result_page_count = 1u;
        if ((input->pressed &
             (PAL3_ACTION_UP | PAL3_ACTION_LEFT |
              PAL3_ACTION_CANCEL)) != 0u &&
            combat->result_page != 0u) {
            --combat->result_page;
            return;
        }
        if ((input->pressed &
             (PAL3_ACTION_DOWN | PAL3_ACTION_RIGHT)) != 0u &&
            combat->result_page + 1u <
                combat->result_page_count) {
            ++combat->result_page;
            return;
        }
        if (!(input->pressed & PAL3_ACTION_CONFIRM))
            return;
        if (combat->result_page + 1u <
            combat->result_page_count) {
            ++combat->result_page;
            return;
        }
        combat->result = PAL3_COMBAT_RESULT_WIN;
        pal3_log_u32(
            PAL3_LOG_COMBAT PAL3_LOG_RESULT, combat->result
        );
        pal3_log_flush();
        return;
    }
    if (combat->phase == PAL3_COMBAT_PHASE_DEFEAT) {
        if (combat->phase_ticks != 0u) {
            --combat->phase_ticks;
            return;
        }
        combat->result = PAL3_COMBAT_RESULT_LOSE;
        pal3_log_u32(
            PAL3_LOG_COMBAT PAL3_LOG_RESULT, combat->result
        );
        pal3_log_flush();
    }
}

int pal3_game_combat_finished(const pal3_game_t *game)
{
    return game && game->combat.active &&
        game->combat.result != PAL3_COMBAT_RESULT_NONE;
}

pal3_combat_result_t pal3_game_combat_result(
    const pal3_game_t *game
)
{
    return game
        ? (pal3_combat_result_t)game->combat.result
        : PAL3_COMBAT_RESULT_NONE;
}

pal3_asset_result_t pal3_game_combat_end(
    pal3_game_t *game, pal3_asset_bundle_t *assets
)
{
    pal3_asset_result_t result;
    u32 index;
    if (!game || !assets || !game->combat.active)
        return PAL3_ASSET_ERR_LAYOUT;
    pal3_performance_release();
    result = pal3_asset_bundle_exit_combat_scene(assets);
    if (result != PAL3_ASSET_OK)
        return result;
    pal3_camera_state_restore(
        game, &game->combat.saved_camera
    );
    for (index = 0u;
         index < game->combat.ally_count;
         ++index) {
        const pal3_combatant_t *ally =
            &game->combat.allies[index];
        pal3_party_member_state_t *member =
            pal3_game_party_member(game, ally->actor_id);
        if (!member)
            continue;
        member->current_hp = ally->hp;
        member->current_sp = ally->sp;
        member->current_mp = ally->mp;
        member->persistent_status_mask =
            ally->status_mask & PAL3_PERSISTENT_STATUS_MASK;
        if (game->combat.result == PAL3_COMBAT_RESULT_WIN) {
            u8 level_after;
            member->experience =
                pal3_combat_experience_after_reward(
                    member->experience,
                    ally->reward_experience
                );
            level_after = pal3_combat_reward_level(
                assets, member, member->experience
            );
            pal3_game_apply_level_growth(
                member,
                (u32)(member - game->party_members),
                level_after, assets
            );
        }
    }
    if (game->combat.result == PAL3_COMBAT_RESULT_WIN) {
        if (game->money >
            0xffffffffu - game->combat.earned_money)
            game->money = 0xffffffffu;
        else
            game->money += game->combat.earned_money;
        for (index = 0u;
             index < game->combat.loot_count;
             ++index) {
            (void)pal3_game_inventory_add(
                game,
                game->combat.loot_item_ids[index],
                game->combat.loot_item_counts[index]
            );
        }
    }
    pal3_log_u32(PAL3_LOG_COMBAT "PERSIST_MONEY=", game->money);
    pal3_game_encounter_resolve(game,
        (pal3_combat_result_t)game->combat.result);
    game->combat.active = 0u;
    game->combat_pending = 0u;
    game->fade_alpha = 255u;
    game->fade_start_alpha = 255u;
    game->fade_target_alpha = 255u;
    game->fade_elapsed_ticks = 0u;
    game->fade_duration_ticks = 0u;
    pal3_log_text("COMBAT=RETURN_TO_SCENE");
    pal3_log_flush();
    return PAL3_ASSET_OK;
}

void pal3_game_set_triggers_enabled(
    pal3_game_t *game, int enabled
)
{
    if (!game)
        return;
    game->triggers_enabled = enabled ? 1u : 0u;
}

static void pal3_game_hua_ying_follow_update(
    pal3_game_t *game
)
{
    pal3_npc_t *hua_ying;
    pal3_npc_t *xue_jian;
    s32 target_x_q16;
    s32 target_z_q16;
    if (!game || game->hua_ying_mode != 1u)
        return;
    hua_ying = pal3_game_find_npc(game, 5);
    xue_jian = pal3_game_find_npc(game, 1);
    if (!hua_ying || !xue_jian)
        return;
    if (!xue_jian->visible) {
        hua_ying->visible = 0u;
        return;
    }
    hua_ying->visible = 1u;
    target_x_q16 = xue_jian->world_x_q16 +
        (
            -(s32)xue_jian->facing_x_q15 * 100 +
            (s32)xue_jian->facing_z_q15 * 80
        ) * 2;
    target_z_q16 = xue_jian->world_z_q16 +
        (
            -(s32)xue_jian->facing_z_q15 * 100 -
            (s32)xue_jian->facing_x_q15 * 80
        ) * 2;
    (void)pal3_game_role_fly_step(
        game,
        5,
        target_x_q16,
        ((s32)xue_jian->world_y + 80) * 65536,
        target_z_q16
    );
}

static void pal3_game_touch_run_to(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    const pal3_input_state_t *input
)
{
    pal3_npc_t *npc;
    s32 role_id;
    u32 player_cell_x;
    u32 player_cell_z;
    u32 npc_cell_x;
    u32 npc_cell_z;
    s32 target_x;
    s32 target_z;
    s32 delta_x;
    s32 delta_z;
#ifdef H1PAL3_NATIVE
    if (pal3_abs_s32((s32)input->pointer_x-PAL3_COMPASS_CENTER_X)<PAL3_COMPASS_TOUCH_RADIUS &&
        pal3_abs_s32((s32)input->pointer_y-PAL3_COMPASS_CENTER_Y)<PAL3_COMPASS_TOUCH_RADIUS && !game->sailing_active) {
        pal3_game_camera_default(game);
        return;
    }
#endif
#ifndef H1PAL3_NATIVE
    if ((input->pointer_x <= 118u && input->pointer_y >= 124u) ||
        (input->pointer_x >= 198u && input->pointer_y >= 150u) ||
        (input->pointer_x >= 280u && input->pointer_y <= 48u))
        return;
#endif
    role_id = pal3_renderer_pick_role(
        assets, game, input->pointer_x, input->pointer_y
    );
    npc = pal3_game_find_npc(game, role_id);
    if (!npc) {
        if (pal3_renderer_pick_ground(
                assets, game, input->pointer_x, input->pointer_y,
                &target_x, &target_z
            )) {
            if (pal3_game_role_move_to_start(
                    game, assets, 0, target_x, target_z, 1) == 0)
                game->touch_destination_active = 1u;
        }
        return;
    }
    if (pal3_nav_world_to_cell(
            &assets->scene, game->player.nav_layer,
            game->player.world_x_q16, game->player.world_z_q16,
            &player_cell_x, &player_cell_z
        ) != PAL3_NAV_OK ||
        pal3_nav_world_to_cell(
            &assets->scene, game->player.nav_layer,
            npc->world_x_q16, npc->world_z_q16,
            &npc_cell_x, &npc_cell_z
        ) != PAL3_NAV_OK)
        return;
    target_x = (s32)npc_cell_x;
    target_z = (s32)npc_cell_z;
    delta_x = (s32)player_cell_x - target_x;
    delta_z = (s32)player_cell_z - target_z;
    if (pal3_abs_s32(delta_x) >= pal3_abs_s32(delta_z))
        target_x += delta_x < 0 ? -1 : delta_x != 0;
    else
        target_z += delta_z < 0 ? -1 : delta_z != 0;
    if (pal3_game_role_move_to_start(
            game, assets, 0, target_x, target_z, 1
        ) < 0)
        (void)pal3_game_role_move_to_start(
            game, assets, 0, (s32)npc_cell_x, (s32)npc_cell_z, 1
        );
}

void pal3_game_update(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    const pal3_input_state_t *input
)
{
    s32 screen_x = 0;
    s32 screen_y = 0;
    s32 direction_x;
    s32 direction_z;
    s32 delta_x;
    s32 delta_z;
    s32 target_x;
    s32 target_z;

    if (!game || !assets || !input)
        return;
    if(game->treasure_hint_ticks) {
        ++game->logic_ticks;
        pal3_game_advance_script_state(game,assets);
        pal3_game_field_effects_tick(game);
        game->scene_touch_latched=input->pointer_down;
        return;
    }
    if (!input->pointer_down)
        game->scene_touch_latched = 0u;
    else if (!game->triggers_enabled)
        game->scene_touch_latched = 1u;
    else if (!game->scene_touch_latched &&
             input->touch_coordinate_wait_polls == 0u) {
        game->scene_touch_latched = 1u;
        pal3_game_touch_run_to(game, assets, input);
    }
    if (input->held & (
            PAL3_ACTION_LEFT | PAL3_ACTION_RIGHT |
            PAL3_ACTION_UP | PAL3_ACTION_DOWN
        ))
        game->interaction_requires_movement = 0u;
    if (game->script_path_async_active &&
        pal3_game_role_is_player(game, game->script_path_role_id) &&
        (input->held & (
            PAL3_ACTION_LEFT | PAL3_ACTION_RIGHT |
            PAL3_ACTION_UP | PAL3_ACTION_DOWN
        )) != 0u
#ifndef H1PAL3_NATIVE
        &&
        (input->held & (
            PAL3_ACTION_CAMERA_LEFT | PAL3_ACTION_CAMERA_RIGHT |
            PAL3_ACTION_CAMERA_UP | PAL3_ACTION_CAMERA_DOWN
        )) == 0u
#endif
        )
        pal3_game_role_path_cancel(game);
    ++game->logic_ticks;
    if (game->triggers_enabled && !game->combat.active && !game->combat_pending)
        pal3_game_field_effects_tick(game);
    pal3_game_advance_script_state(game, assets);
    if (game->script_path_async_active) {
        s32 role_id = game->script_path_role_id;
        s32 nav_x = game->script_path_target_x;
        s32 nav_z = game->script_path_target_z;
        s32 mode = game->script_path_mode;
        int move_result = pal3_game_role_path_step(
            game, assets, role_id, nav_x, nav_z, mode
        );
        if (move_result < 0) {
            pal3_log_u32(
                "ASYNC_ROLE_PATH_RESULT=", (u32)-move_result
            );
            pal3_game_role_path_cancel(game);
        }
    }
    {
        u32 npc_index;
        for (npc_index = 0u;
             npc_index < game->npc_count;
             ++npc_index)
            pal3_update_npc(
                game, &game->npcs[npc_index], assets
            );
    }
    pal3_game_party_follow_update(game, &assets->scene);
    pal3_game_hua_ying_follow_update(game);
    if (game->sailing_active && game->sailing_segment == 2u) {
        game->interaction_kind = PAL3_INTERACTION_NONE;
        game->interaction_proc_id = 0u;
        pal3_game_ski_update(game, &assets->scene, input);
        return;
    }
    if (game->cave_game_active) {
        game->interaction_kind = PAL3_INTERACTION_NONE;
        game->interaction_proc_id = 0u;
        if (pal3_game_cave_update(game))
            return;
    } else if (game->hide_fight_active) {
        /* Doors and dress chests still accept ordinary interaction while
         * patrol detection replaces ordinary monster encounters. */
        pal3_update_interaction(game, assets, input);
        if (pal3_game_hide_fight_update(
                game, assets
            ))
            return;
    } else {
        pal3_update_interaction(game, assets, input);
        pal3_update_encounters(game, assets);
        if (game->combat_pending)
            return;
    }
    if (game->carrier_active) {
        game->player.moving = 0u;
        return;
    }
    if (pal3_game_sailing_at_exit(game, &assets->scene)) {
        game->sailing_reached_exit = 1u;
        game->player.moving = 0u;
        return;
    }
    if (!game->sailing_active && !game->camera_default_option && (input->held & (
            PAL3_ACTION_CAMERA_LEFT | PAL3_ACTION_CAMERA_RIGHT |
            PAL3_ACTION_CAMERA_UP | PAL3_ACTION_CAMERA_DOWN
        )) != 0u) {
        if (input->held & (
                PAL3_ACTION_CAMERA_LEFT | PAL3_ACTION_CAMERA_RIGHT
            ))
            pal3_game_camera_yaw(
                game,
                (input->held & PAL3_ACTION_CAMERA_LEFT)
                    ? -PAL3_FREE_CAMERA_YAW_Q16_PER_TICK
                    : PAL3_FREE_CAMERA_YAW_Q16_PER_TICK
            );
        if (input->held & (
                PAL3_ACTION_CAMERA_UP | PAL3_ACTION_CAMERA_DOWN
            ))
            pal3_game_camera_pitch(
                game,
                (input->held & PAL3_ACTION_CAMERA_UP)
                    ? PAL3_FREE_CAMERA_PITCH_Q16_PER_TICK
                    : -PAL3_FREE_CAMERA_PITCH_Q16_PER_TICK
            );
    }
#ifndef H1PAL3_NATIVE
    if (game->sailing_active ||
        (input->held & (
            PAL3_ACTION_CAMERA_LEFT | PAL3_ACTION_CAMERA_RIGHT
        )) == 0u)
#endif
    {
        if (input->held & PAL3_ACTION_LEFT)
            --screen_x;
        if (input->held & PAL3_ACTION_RIGHT)
            ++screen_x;
    }
#ifndef H1PAL3_NATIVE
    if (game->sailing_active ||
        (input->held & (
            PAL3_ACTION_CAMERA_UP | PAL3_ACTION_CAMERA_DOWN
        )) == 0u)
#endif
    {
        if (input->held & PAL3_ACTION_UP)
            ++screen_y;
        if (input->held & PAL3_ACTION_DOWN)
            --screen_y;
    }
    if (screen_x == 0 && screen_y == 0) {
        if (!game->script_path_active ||
            !pal3_game_role_is_player(
                game, game->script_path_role_id
            ))
            game->player.moving = 0u;
        return;
    }

    if (game->sailing_active) {
        s32 course_sign =
            game->sailing_segment == 0u ? -1 : 1;
        direction_x = screen_x * 32767 * -course_sign;
        direction_z = screen_y * 32767 * course_sign;
        if (screen_x != 0 && screen_y != 0) {
            direction_x = pal3_scale_diagonal(direction_x);
            direction_z = pal3_scale_diagonal(direction_z);
        }
    } else {
        pal3_game_screen_to_world_direction(
            game,
            screen_x,
            screen_y,
            &direction_x,
            &direction_z
        );
    }
    delta_x = direction_x * (
        (game->sailing_active
            ? PAL3_SAILING_MOVE_Q16_PER_TICK
            : PAL3_MOVE_Q16_PER_TICK) / 32768
    );
    delta_z = direction_z * (
        (game->sailing_active
            ? PAL3_SAILING_MOVE_Q16_PER_TICK
            : PAL3_MOVE_Q16_PER_TICK) / 32768
    );
    target_x = game->player.world_x_q16 + delta_x;
    target_z = game->player.world_z_q16 + delta_z;

    if ((!pal3_game_player_blocked(
             game, assets, target_x, target_z
         ) &&
         pal3_try_position(
             &game->player, &assets->scene, game->objects,
             target_x, target_z
         ) == PAL3_NAV_OK) ||
        (!pal3_game_player_blocked(
             game, assets, target_x, game->player.world_z_q16
         ) && pal3_try_position(
             &game->player,
             &assets->scene,
             game->objects,
             target_x,
             game->player.world_z_q16
         ) == PAL3_NAV_OK) ||
        (!pal3_game_player_blocked(
             game, assets, game->player.world_x_q16, target_z
         ) && pal3_try_position(
             &game->player,
             &assets->scene,
             game->objects,
             game->player.world_x_q16,
             target_z
         ) == PAL3_NAV_OK)) {
        if (!game->player.moving)
            game->player.movement_ticks = 0u;
        if (game->player.action_active)
            (void)pal3_game_role_action_stop(
                game, assets, -1, 0
            );
        game->player.movement_mode = 1u;
        game->player.facing_x_q15 = (s16)direction_x;
        game->player.facing_z_q15 = (s16)direction_z;
        game->player.moving = 1u;
        ++game->player.movement_ticks;
    } else
        game->player.moving = 0u;
    if (pal3_game_sailing_at_exit(game, &assets->scene)) {
        game->sailing_reached_exit = 1u;
        game->player.moving = 0u;
    }
    if (game->hide_fight_active)
        (void)pal3_game_hide_fight_update(
            game, assets
        );
}

u32 pal3_game_animation_frame(
    const pal3_game_t *game, u32 actor_frame_count
)
{
    if (!game || actor_frame_count == 0u || !game->player.moving)
        return 0u;
    return (game->player.movement_ticks / 2u) % actor_frame_count;
}
