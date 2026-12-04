#ifndef PAL3_GAME_H
#define PAL3_GAME_H

#include "pal3_asset.h"
#include "pal3_input.h"
#include "pal3_sword.h"

/* Retail field items 6402..6406 share one 60-second expiration clock. */
#define PAL3_FIELD_REPEL 1u
#define PAL3_FIELD_EYE 2u
#define PAL3_FIELD_FLEE 4u
#define PAL3_FIELD_LURE 8u
#define PAL3_FIELD_EXPERIENCE 16u
#define PAL3_FIELD_EFFECT_MASK 31u

/*
 * Q08/q08p contains 40 authored SCN roles and then creates the five party
 * role slots from SCE.  Keep authored and script-created roles together;
 * truncating either side makes RoleSetPos fail during the M16 -> Q08 handoff.
 */
#ifdef H1PAL3_NATIVE
/* Retail Q01/b has 44 actors with IDs 11..55; five dynamic party actors
 * must fit alongside them (49 total), rather than evicting a civilian. */
#define PAL3_MAX_SCENE_NPCS 64u
#else
#define PAL3_MAX_SCENE_NPCS 48u
#endif
#define PAL3_MAX_SCENE_OBJECTS PAL3_SCENE_OBJECT_CAPACITY
#define PAL3_ACTION_NAME_CAPACITY 12u
#define PAL3_CAMERA_STACK_DEPTH 4u
#define PAL3_MAZE_SWITCH_CAPACITY 256u
#define PAL3_TREASURE_STATE_BITS 512u
#define PAL3_TREASURE_STATE_WORDS (PAL3_TREASURE_STATE_BITS / 32u)
#define PAL3_PICKUP_STATE_BITS 1024u
#define PAL3_PICKUP_STATE_WORDS (PAL3_PICKUP_STATE_BITS / 32u)
#define PAL3_PICKUP_FAILURE_WORDS (PAL3_PICKUP_STATE_BITS / 16u)
#define PAL3_ENCOUNTER_STATE_BITS 1024u
#define PAL3_ENCOUNTER_STATE_WORDS (PAL3_ENCOUNTER_STATE_BITS / 32u)
#define PAL3_SCRIPT_PATH_CAPACITY 1024u
#define PAL3_COMBAT_ALLY_CAPACITY 5u
#define PAL3_COMBAT_ENEMY_CAPACITY 6u
#define PAL3_COMBAT_LOOT_CAPACITY PAL3_COMBAT_ENEMY_CAPACITY
#define PAL3_LEARNED_SKILL_CAPACITY 64u
#define PAL3_COMBAT_SKILL_OPTION_CAPACITY \
    (PAL3_LEARNED_SKILL_CAPACITY + 1u)
#define PAL3_PARTY_MEMBER_CAPACITY 5u
#define PAL3_PARTY_FOLLOWER_CAPACITY 5u
#define PAL3_PARTY_TRAIL_CAPACITY 64u
#define PAL3_EQUIPMENT_SLOT_CAPACITY 6u
#define PAL3_FAVOR_CAPACITY 6u
#define PAL3_COMPOSE_CAPACITY 19u
#define PAL3_PAWNSHOP_MANAGE_COUNT 4u
#define PAL3_PAWNSHOP_CATALOG_CAPACITY 40u
#define PAL3_PAWNSHOP_BOUGHT_BIT_COUNT \
    (PAL3_PAWNSHOP_MANAGE_COUNT * PAL3_PAWNSHOP_CATALOG_CAPACITY)
#define PAL3_PAWNSHOP_BOUGHT_WORD_COUNT \
    (PAL3_PAWNSHOP_BOUGHT_BIT_COUNT / 32u)
#define PAL3_PAWNSHOP_INITIAL_SEED 0x50414c33u
#define PAL3_WORLD_MAP_REGION_COUNT 38u
#define PAL3_JUSTICE_BOOK_ENTRY_CAPACITY 208u
#define PAL3_JUSTICE_BOOK_WORD_COUNT \
    (PAL3_JUSTICE_BOOK_ENTRY_CAPACITY / 16u)
#define PAL3_COLD_WEAPON_DAMAGE 100u
#define PAL3_COLD_WEAPON_DAMAGE_TEXT "-100"
#define PAL3_COLD_WEAPON_FLASH_TICKS 30u
#define PAL3_PLAYER_BODY_HEIGHT_UNITS 76
#define PAL3_SAILING_ACTOR_ID 0xE001u
#define PAL3_SAILING_ACTOR_ACTION "ROW"
#define PAL3_SKI_BOARD_ACTOR_ID 0xE002u
#define PAL3_SKI_BOARD_ACTOR_ACTION "BOARD"
#define PAL3_SKI_ITEM_ACTOR_ID 0xE003u
#define PAL3_SKI_ITEM_ACTOR_ACTION "ITEM"
#define PAL3_SKI_BALL_ACTOR_ID 0xE004u
#define PAL3_SKI_BALL_ACTOR_ACTION "BALL"
#define PAL3_SKI_EVENT_OBSTACLE_FIRST 1u
#define PAL3_SKI_EVENT_OBSTACLE_LAST 6u
#define PAL3_SKI_EVENT_TREASURE_FIRST 0x10u
#define PAL3_SKI_EVENT_TREASURE_LAST 0x17u
#define PAL3_SKI_EVENT_BALL_START 0x20u
#define PAL3_SKI_REWARD_COUNT 3u
#define PAL3_SKI_TIME_LIMIT_SECONDS 59u
#define PAL3_SKI_REWARD_SLOT(seed, index) \
    (((u32)(seed) + (u32)(index) * 3u - \
      ((u32)(index) >> 1u)) & 7u)
#define PAL3_INVENTORY_CAPACITY 512u
#define PAL3_COMBAT_ITEM_OPTION_CAPACITY PAL3_INVENTORY_CAPACITY
#define PAL3_COMBAT_TIME_READY 1000u
#define PAL3_COMBAT_MOTION_DURATION_TICKS 30u
#define PAL3_FORMATION_POSITION_COUNT \
    PAL3_COMBAT_FORMATION_POSITION_COUNT
#define PAL3_ELEMENT_WATER 0u
#define PAL3_ELEMENT_FIRE 1u
#define PAL3_ELEMENT_WIND 2u
#define PAL3_ELEMENT_THUNDER 3u
#define PAL3_ELEMENT_EARTH 4u
#define PAL3_ELEMENT_COUNT 5u
#define PAL3_ELEMENT_NONE PAL3_ELEMENT_COUNT
#define PAL3_COMBAT_STATE_COUNT 31u
#define PAL3_COMBAT_STATE_BIT(state) (1u << (u32)(state))
#define PAL3_SPECIAL_SKILL_RANDOM_POISON 0x01u
#define PAL3_SPECIAL_SKILL_STEAL 0x10u
#define PAL3_SPECIAL_SKILL_DRAIN_HP 0x11u
#define PAL3_SPECIAL_SKILL_DRAIN_MP 0x12u
#define PAL3_SPECIAL_SKILL_DRAIN_GU 0x13u
#define PAL3_SPECIAL_SKILL_RANDOM_FORMATION 0x19u
#define PAL3_SPECIAL_SKILL_ENEMY_STEAL_MONEY 0x1bu
#define PAL3_SPECIAL_SKILL_ENEMY_STEAL_RECOVERY_ITEM 0x1cu
#define PAL3_SPECIAL_SKILL_SUMMON_MONSTERS 0x1du
#define PAL3_NO_OBJECT_ID PAL3_SCENE_SECTOR_NO_OBJECT

typedef enum pal3_interaction_kind {
    PAL3_INTERACTION_NONE = 0,
    PAL3_INTERACTION_NPC = 1,
    PAL3_INTERACTION_NODE = 2
} pal3_interaction_kind_t;

typedef enum pal3_camera_mode {
    PAL3_CAMERA_FOLLOW = 0,
    PAL3_CAMERA_SCRIPT = 1
} pal3_camera_mode_t;

typedef struct pal3_camera_state {
    s32 eye_x_q16;
    s32 eye_y_q16;
    s32 eye_z_q16;
    s32 distance_q16;
    s16 right_x_q15;
    s16 right_y_q15;
    s16 right_z_q15;
    s16 up_x_q15;
    s16 up_y_q15;
    s16 up_z_q15;
    s16 forward_x_q15;
    s16 forward_y_q15;
    s16 forward_z_q15;
    u8 mode;
    u8 reserved;
} pal3_camera_state_t;

typedef struct pal3_object_state {
    s32 offset_x_q16;
    s32 offset_y_q16;
    s32 offset_z_q16;
    s32 move_start_x_q16;
    s32 move_start_y_q16;
    s32 move_start_z_q16;
    s32 move_target_x_q16;
    s32 move_target_y_q16;
    s32 move_target_z_q16;
    u16 move_elapsed_ticks;
    u16 move_duration_ticks;
    u16 animation_elapsed_ticks;
    u16 animation_duration_ticks;
    u8 disabled;
    u8 triggered;
    u8 animation_active;
    u8 reserved;
} pal3_object_state_t;

typedef struct pal3_maze_switch {
    u32 scene_key;
    u16 object_id;
    u8 value;
    u8 used;
} pal3_maze_switch_t;

typedef struct pal3_party_member_state {
    u32 actor_id;
    u32 experience;
    s32 current_hp;
    s32 current_sp;
    s32 current_mp;
    s32 attributes[12];
    u32 skill_ids[PAL3_LEARNED_SKILL_CAPACITY];
    u8 skill_levels[PAL3_LEARNED_SKILL_CAPACITY];
    u8 skill_usage_counts[PAL3_LEARNED_SKILL_CAPACITY];
    u32 equipment_item_ids[PAL3_EQUIPMENT_SLOT_CAPACITY];
    u32 persistent_status_mask;
    u8 level;
    u8 skill_count;
    u8 formation_slot;
    u8 ai_settings;
} pal3_party_member_state_t;

typedef enum pal3_combat_ai_setting {
    PAL3_COMBAT_AI_CONTROL = 1u << 0,
    PAL3_COMBAT_AI_FULL_POWER = 1u << 1,
    PAL3_COMBAT_AI_ATTACK = 1u << 2,
    PAL3_COMBAT_AI_MAGIC = 1u << 3,
    PAL3_COMBAT_AI_TECHNIQUE = 1u << 4,
    PAL3_COMBAT_AI_ITEM = 1u << 5
} pal3_combat_ai_setting_t;

#define PAL3_COMBAT_AI_ACTION_MASK \
    (PAL3_COMBAT_AI_ATTACK | PAL3_COMBAT_AI_MAGIC | \
     PAL3_COMBAT_AI_TECHNIQUE | PAL3_COMBAT_AI_ITEM)
#define PAL3_COMBAT_AI_SETTING_MASK \
    (PAL3_COMBAT_AI_CONTROL | PAL3_COMBAT_AI_FULL_POWER | \
     PAL3_COMBAT_AI_ACTION_MASK)

typedef enum pal3_equipment_slot {
    PAL3_EQUIPMENT_WEAPON = 0,
    PAL3_EQUIPMENT_CLOTH = 1,
    PAL3_EQUIPMENT_HAT = 2,
    PAL3_EQUIPMENT_SHOES = 3,
    PAL3_EQUIPMENT_WEARABLE_1 = 4,
    PAL3_EQUIPMENT_WEARABLE_2 = 5
} pal3_equipment_slot_t;

typedef enum pal3_equipment_result {
    PAL3_EQUIPMENT_OK = 0,
    PAL3_EQUIPMENT_INVALID = 1,
    PAL3_EQUIPMENT_WRONG_TYPE = 2,
    PAL3_EQUIPMENT_WRONG_ACTOR = 3,
    PAL3_EQUIPMENT_NOT_OWNED = 4,
    PAL3_EQUIPMENT_INVENTORY_FULL = 5
} pal3_equipment_result_t;

typedef enum pal3_equipment_modifier_type {
    PAL3_EQUIPMENT_SP_SAVING = 0,
    PAL3_EQUIPMENT_MP_SAVING = 1,
    PAL3_EQUIPMENT_CRITICAL_AMPLIFICATION = 2,
    PAL3_EQUIPMENT_SPECIAL_SUCCESS = 3,
    PAL3_EQUIPMENT_COMBO_COUNT = 4
} pal3_equipment_modifier_type_t;

typedef enum pal3_combat_state {
    PAL3_COMBAT_STATE_POISON_WIND = 0,
    PAL3_COMBAT_STATE_POISON_THUNDER = 1,
    PAL3_COMBAT_STATE_POISON_WATER = 2,
    PAL3_COMBAT_STATE_POISON_FIRE = 3,
    PAL3_COMBAT_STATE_POISON_EARTH = 4,
    PAL3_COMBAT_STATE_ATTACK_INCREASE = 5,
    PAL3_COMBAT_STATE_ATTACK_DECREASE = 6,
    PAL3_COMBAT_STATE_DEFENSE_INCREASE = 7,
    PAL3_COMBAT_STATE_DEFENSE_DECREASE = 8,
    PAL3_COMBAT_STATE_LUCK_INCREASE = 9,
    PAL3_COMBAT_STATE_LUCK_DECREASE = 10,
    PAL3_COMBAT_STATE_SPEED_INCREASE = 11,
    PAL3_COMBAT_STATE_SPEED_DECREASE = 12,
    PAL3_COMBAT_STATE_PARALYSIS = 13,
    PAL3_COMBAT_STATE_SEAL = 14,
    PAL3_COMBAT_STATE_FORBIDDEN = 15,
    PAL3_COMBAT_STATE_SLEEP = 16,
    PAL3_COMBAT_STATE_CHAOS = 17,
    PAL3_COMBAT_STATE_MADNESS = 18,
    PAL3_COMBAT_STATE_REFLECTION = 19,
    /* Retail one-based states 21/22 are “壁”/“界”. */
    PAL3_COMBAT_STATE_WALL = 20,
    PAL3_COMBAT_STATE_WARD = 21,
    /* Compatibility aliases retained for older host-test code. */
    PAL3_COMBAT_STATE_EVADE = PAL3_COMBAT_STATE_WALL,
    PAL3_COMBAT_STATE_BARRIER = PAL3_COMBAT_STATE_WARD,
    PAL3_COMBAT_STATE_INVISIBLE = 22,
    PAL3_COMBAT_STATE_DYING = 23,
    PAL3_COMBAT_STATE_DEATH = 24,
    PAL3_COMBAT_STATE_POISON_RESIST = 25,
    PAL3_COMBAT_STATE_POISON_ANY = 26,
    PAL3_COMBAT_STATE_EVIL_RESIST = 27,
    PAL3_COMBAT_STATE_DEMON_RESIST = 28,
    PAL3_COMBAT_STATE_GODS_EYE = 29,
    PAL3_COMBAT_STATE_EXP_INCREASE = 30
} pal3_combat_state_t;

typedef enum pal3_outside_skill_result {
    PAL3_OUTSIDE_SKILL_OK = 0,
    PAL3_OUTSIDE_SKILL_INVALID = 1,
    PAL3_OUTSIDE_SKILL_COMBAT_ONLY = 2,
    PAL3_OUTSIDE_SKILL_NO_RESOURCE = 3,
    PAL3_OUTSIDE_SKILL_INVALID_TARGET = 4,
    PAL3_OUTSIDE_SKILL_NO_EFFECT = 5,
    PAL3_OUTSIDE_SKILL_STATUS_DEFERRED = 6
} pal3_outside_skill_result_t;

typedef enum pal3_outside_item_result {
    PAL3_OUTSIDE_ITEM_OK = 0,
    PAL3_OUTSIDE_ITEM_INVALID = 1,
    PAL3_OUTSIDE_ITEM_WRONG_PLACE = 2,
    PAL3_OUTSIDE_ITEM_NOT_OWNED = 3,
    PAL3_OUTSIDE_ITEM_INVALID_TARGET = 4,
    PAL3_OUTSIDE_ITEM_NO_EFFECT = 5,
    PAL3_OUTSIDE_ITEM_SPECIAL = 6
} pal3_outside_item_result_t;

#define PAL3_PERSISTENT_STATUS_MASK \
    (PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_POISON_WIND) | \
     PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_POISON_THUNDER) | \
     PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_POISON_WATER) | \
     PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_POISON_FIRE) | \
     PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_POISON_EARTH))

typedef struct pal3_inventory_entry {
    u32 item_id;
    u16 count;
    u16 reserved;
} pal3_inventory_entry_t;

typedef struct pal3_party_trail_point {
    s32 world_x_q16;
    s32 world_z_q16;
    s16 world_y;
    u16 nav_distance;
    u8 nav_layer;
    u8 reserved;
} pal3_party_trail_point_t;

typedef struct pal3_player {
    s32 world_x_q16;
    s32 world_z_q16;
    s16 world_y;
    s16 facing_x_q15;
    s16 facing_z_q15;
    u16 scale_q8;
    u16 nav_distance;
    u8 nav_layer;
    u8 moving;
    u8 movement_mode;
    u32 movement_ticks;
    u32 action_ticks;
    u32 action_duration_ticks;
    s32 action_loop_count;
    u16 emoji_id;
    u16 emoji_ticks;
    u8 visible;
    u8 opacity;
    u8 fade_start_opacity;
    u8 fade_target_opacity;
    u16 fade_elapsed_ticks;
    u16 fade_duration_ticks;
    u8 action_active;
    u8 action_hold;
    u8 action_auto_stand;
    u8 collision_disabled;
    char action_name[PAL3_ACTION_NAME_CAPACITY];
    char texture_action[PAL3_ACTION_NAME_CAPACITY];
} pal3_player_t;

typedef struct pal3_npc {
    s32 world_x_q16;
    s32 world_z_q16;
    s16 world_y;
    s16 facing_x_q15;
    s16 facing_z_q15;
    u16 scale_q8;
    u16 nav_distance;
    u16 source_role_index;
    u16 actor_id;
    u16 waypoint_index;
    u32 first_waypoint;
    u16 waypoint_count;
    u16 nav_layer;
    u8 moving;
    u8 script_moving;
    u8 movement_mode;
    u8 movement_clip_checked;
    u32 path_mode;
    u32 move_speed;
    /* Original field AI owns these only while no SCE movement/action runs. */
    s32 home_x_q16;
    s32 home_z_q16;
    s32 ai_route_x_q16;
    s32 ai_route_z_q16;
    s32 ai_pursuit_x_q16;
    s32 ai_pursuit_z_q16;
    u32 ai_seed;
    u16 ai_elapsed_ms;
    u16 ai_radius;
    u16 ai_walk_speed;
    u16 ai_chase_speed;
    s16 ai_wander_side_q15;
    s16 ai_wander_forward_q15;
    u8 ai_state; /* civilian: 0 stopped, 1 walking, 2 home; enemy: 0/1/2/3 idle/chase/home/flee */
    u8 ai_is_enemy;
    u8 ai_can_wander;
    u8 patrol_reverse;
    u8 initial_hold_frozen;
    u8 ai_route_active;
    u8 ai_idle_enabled;
    u32 sce_proc_id;
    u32 movement_ticks;
    u32 action_ticks;
    u32 action_duration_ticks;
    s32 action_loop_count;
    u16 emoji_id;
    u16 emoji_ticks;
    u8 visible;
    u8 opacity;
    u8 fade_start_opacity;
    u8 fade_target_opacity;
    u16 fade_elapsed_ticks;
    u16 fade_duration_ticks;
    u8 action_active;
    u8 action_hold;
    u8 action_auto_stand;
    u8 collision_disabled;
    char action_name[PAL3_ACTION_NAME_CAPACITY];
    char texture_action[PAL3_ACTION_NAME_CAPACITY];
} pal3_npc_t;

typedef enum pal3_combat_phase {
    PAL3_COMBAT_PHASE_NONE = 0,
    PAL3_COMBAT_PHASE_COMMAND = 1,
    PAL3_COMBAT_PHASE_ALLY_ACTION = 2,
    PAL3_COMBAT_PHASE_ENEMY_ACTION = 3,
    PAL3_COMBAT_PHASE_VICTORY = 4,
    PAL3_COMBAT_PHASE_DEFEAT = 5,
    PAL3_COMBAT_PHASE_SKILL_SELECT = 6,
    PAL3_COMBAT_PHASE_ITEM_SELECT = 7,
    PAL3_COMBAT_PHASE_ITEM_TARGET = 8,
    PAL3_COMBAT_PHASE_TIME = 9,
    PAL3_COMBAT_PHASE_SKILL_TARGET = 10,
    PAL3_COMBAT_PHASE_FLEE = 11,
    PAL3_COMBAT_PHASE_ENEMY_FLEE = 12,
    PAL3_COMBAT_PHASE_LINEUP_SELECT = 13,
    PAL3_COMBAT_PHASE_PROTECT_SELECT = 14,
    PAL3_COMBAT_PHASE_ATTACK_TARGET = 15,
    PAL3_COMBAT_PHASE_AI_CONFIG = 16,
    PAL3_COMBAT_PHASE_SKILL_ENEMY_TARGET = 17,
    PAL3_COMBAT_PHASE_ITEM_ENEMY_TARGET = 18
} pal3_combat_phase_t;

typedef enum pal3_combat_action {
    PAL3_COMBAT_ACTION_ATTACK = 0,
    PAL3_COMBAT_ACTION_MAGIC = 1,
    PAL3_COMBAT_ACTION_TECHNIQUE = 2,
    PAL3_COMBAT_ACTION_ITEM = 3,
    PAL3_COMBAT_ACTION_DEFEND = 4,
    PAL3_COMBAT_ACTION_FLEE = 5,
    PAL3_COMBAT_ACTION_LINEUP = 6,
    PAL3_COMBAT_ACTION_PROTECT = 7,
    PAL3_COMBAT_ACTION_AI = 8,
    PAL3_COMBAT_ACTION_COUNT = 9,
    PAL3_COMBAT_ACTION_VISUAL_COUNT = PAL3_COMBAT_ACTION_COUNT
} pal3_combat_action_t;

typedef enum pal3_combat_command {
    PAL3_COMBAT_COMMAND_NONE = 0,
    PAL3_COMBAT_COMMAND_ATTACK = 1,
    PAL3_COMBAT_COMMAND_SKILL = 2,
    PAL3_COMBAT_COMMAND_ITEM = 3,
    PAL3_COMBAT_COMMAND_DEFEND = 4,
    PAL3_COMBAT_COMMAND_FLEE = 5
} pal3_combat_command_t;

typedef enum pal3_combat_result {
    PAL3_COMBAT_RESULT_NONE = 0,
    PAL3_COMBAT_RESULT_WIN = 1,
    PAL3_COMBAT_RESULT_LOSE = 2,
    PAL3_COMBAT_RESULT_FLEE = 3
} pal3_combat_result_t;

typedef enum pal3_combat_feedback_flag {
    PAL3_COMBAT_FEEDBACK_CRITICAL = 1u << 0,
    PAL3_COMBAT_FEEDBACK_MISS = 1u << 1
} pal3_combat_feedback_flag_t;

#define PAL3_COMBAT_FEEDBACK_DURATION 36u

typedef enum pal3_combat_event_kind {
    PAL3_COMBAT_EVENT_NONE = 0,
    PAL3_COMBAT_EVENT_ALLY_ATTACK = 1,
    PAL3_COMBAT_EVENT_ALLY_SKILL = 2,
    PAL3_COMBAT_EVENT_ALLY_ITEM = 3,
    PAL3_COMBAT_EVENT_ENEMY_ATTACK = 4,
    PAL3_COMBAT_EVENT_ENEMY_SKILL = 5,
    PAL3_COMBAT_EVENT_ALLY_COMBO = 6
} pal3_combat_event_kind_t;

typedef enum pal3_combat_motion {
    PAL3_COMBAT_MOTION_IDLE = 0,
    PAL3_COMBAT_MOTION_ATTACK = 1,
    PAL3_COMBAT_MOTION_CAST = 2,
    PAL3_COMBAT_MOTION_ITEM = 3,
    PAL3_COMBAT_MOTION_HIT = 4,
    PAL3_COMBAT_MOTION_DEFEND = 5,
    PAL3_COMBAT_MOTION_FLEE = 6,
    PAL3_COMBAT_MOTION_VICTORY = 7,
    PAL3_COMBAT_MOTION_DEAD = 8
} pal3_combat_motion_t;

typedef enum pal3_combat_result_sound {
    PAL3_COMBAT_RESULT_SOUND_NONE = 0,
    PAL3_COMBAT_RESULT_SOUND_HP = 1,
    PAL3_COMBAT_RESULT_SOUND_MP = 2,
    PAL3_COMBAT_RESULT_SOUND_HP_MP = 3
} pal3_combat_result_sound_t;

typedef struct pal3_combat_feedback {
    s32 hp_delta;
    s32 sp_delta;
    s32 mp_delta;
    u32 status_added;
    u32 status_removed;
    u16 ticks;
    u8 flags;
    u8 snapshot_valid;
} pal3_combat_feedback_t;

typedef struct pal3_combatant {
    u32 actor_id;
    u16 model_actor_id;
    u16 slot;
    s32 world_x_q16;
    s32 world_z_q16;
    s16 world_y;
    s16 facing_x_q15;
    s16 facing_z_q15;
    u16 equipment_special_modifiers;
    s32 hp;
    s32 max_hp;
    s32 sp;
    s32 max_sp;
    s32 mp;
    s32 max_mp;
    s32 attack;
    s32 defense;
    s32 speed;
    s32 luck;
    s32 element_attributes[5];
    u32 status_mask;
    u16 status_delay_actions[PAL3_COMBAT_STATE_COUNT];
    u16 status_remaining_actions[PAL3_COMBAT_STATE_COUNT];
    u32 earth_poison_damage_q16;
    s32 stealable_money_amount;
    u32 stealable_item_id;
    s32 stealable_item_count;
    u16 action_ticks;
    u16 time_gauge;
    u16 cast_ticks;
    u16 cast_total_ticks;
    s16 sp_saving_percentage;
    s16 mp_saving_percentage;
    s16 critical_amplification_percentage;
    s16 special_success_rate;
    u32 reward_experience;
    u8 alive;
    u8 defending;
    u8 casting;
    u8 cast_target;
    u8 level_before;
    u8 reward_level;
    u8 combo_count;
    u8 escape_rate;
    u8 field_experience_bonus;
    u8 escaped;
    u8 protect_target;
    u8 motion;
    u8 gu_turn; /* 0 inactive; 1..3 next max-HP drain, 4 expires. */
} pal3_combatant_t;

typedef struct pal3_combat {
    pal3_combatant_t allies[PAL3_COMBAT_ALLY_CAPACITY];
    pal3_combatant_t enemies[PAL3_COMBAT_ENEMY_CAPACITY];
    pal3_combat_feedback_t ally_feedback[PAL3_COMBAT_ALLY_CAPACITY];
    pal3_combat_feedback_t enemy_feedback[PAL3_COMBAT_ENEMY_CAPACITY];
    pal3_camera_state_t saved_camera;
    pal3_camera_state_t combo_camera;
    pal3_camera_state_t skill_camera;
    u8 skill_camera_active;
    u32 earned_experience;
    u32 earned_money;
    u32 rng_state;
    u32 ally_skill_ids[PAL3_COMBAT_ALLY_CAPACITY];
    u32 ally_item_ids[PAL3_COMBAT_ALLY_CAPACITY];
    u32 loot_item_ids[PAL3_COMBAT_LOOT_CAPACITY];
    u32 skill_option_ids[PAL3_COMBAT_SKILL_OPTION_CAPACITY];
    u32 item_option_ids[PAL3_COMBAT_ITEM_OPTION_CAPACITY];
    u32 event_id;
    u32 event_serial;
    u16 loot_item_counts[PAL3_COMBAT_LOOT_CAPACITY];
    u16 phase_ticks;
    u16 event_ticks;
    u16 event_effect_ticks;
    u16 event_effect_age;
    u16 round;
    u16 max_round;
    u8 ally_commands[PAL3_COMBAT_ALLY_CAPACITY];
    u8 ally_targets[PAL3_COMBAT_ALLY_CAPACITY];
    u8 active;
    u8 phase;
    u8 result;
    u8 selected_action;
    u8 selected_enemy;
    u8 selected_skill;
    u16 selected_item;
    u8 selected_ally;
    u8 skill_option_count;
    u16 item_option_count;
    u8 loot_count;
    u8 command_ally_index;
    u8 ally_count;
    u8 enemy_count;
    u8 acting_index;
    u8 touch_latched;
    u8 unbeatable;
    u8 no_game_over;
    u8 flee_disabled;
    u8 flee_succeeded;
    u8 protector_ally;
    u8 protect_ticks;
    u8 event_kind;
    u8 event_source_side;
    u8 event_source_index;
    u8 event_sound;
    u8 event_ally_target_mask;
    u8 event_enemy_target_mask;
    u8 result_page;
    u8 result_page_count;
    u8 ai_settings[PAL3_COMBAT_ALLY_CAPACITY];
    u8 ai_return_phase;
    u8 combo_pending;
    u8 skill_visual_pending;
    u8 combo_target;
    u8 presentation_error;
    u8 ui_category;
    u8 ui_phase;
    u8 ui_detail;
    u8 ui_detail_line;
    u8 ui_touch_latched;
    u8 ui_sword;
    u16 overview_focal_length;
    s16 overview_center_x;
    s16 overview_center_y;
    u16 ui_spell_experience[PAL3_COMBAT_ALLY_CAPACITY][6];
    pal3_party_member_state_t ui_member_before[PAL3_COMBAT_ALLY_CAPACITY];
} pal3_combat_t;

typedef struct pal3_game {
    pal3_player_t player;
    pal3_npc_t npcs[PAL3_MAX_SCENE_NPCS];
    u32 npc_count;
    u32 logic_ticks;
    u32 interaction_proc_id;
    u32 last_trigger_proc_id;
    u32 trigger_count;
    u16 interaction_index;
    u16 interaction_distance;
    u16 active_trigger_node;
    s16 controlled_actor_id;
    u8 interaction_kind;
    u8 sailing_active;
    u8 sailing_segment;
    u8 sailing_subscene;
    u8 sailing_reached_exit;
    u16 ski_path_index;
    u16 ski_elapsed_ticks;
    u16 ski_ball_index;
    u8 ski_jump_ticks;
    u8 ski_boost_ticks;
    u8 ski_treasure_mask;
    u8 ski_obstacle_mask;
    u8 ski_failed;
    u8 ski_stumble_ticks;
    u8 ski_reward_seed;
    u8 trigger_flash_ticks;
    u8 trigger_node_inside;
    u8 interaction_requires_movement;
    u8 scene_touch_latched;
    u8 hide_fight_active;
    u8 cave_game_active;
    u8 cave_game_target_role;
    u8 cave_game_result_ticks;
    u16 cave_game_ticks;
    u8 camera_mode;
    u8 triggers_enabled;
    u8 camera_stack_depth;
    u8 fade_alpha;
    u8 fade_start_alpha;
    u8 fade_target_alpha;
    u8 fade_white;
    u8 camera_move_curve;
    u8 camera_rotate_curve;
    u16 fade_elapsed_ticks;
    u16 fade_duration_ticks;
    u16 camera_move_elapsed_ticks;
    u16 camera_move_duration_ticks;
    u16 camera_rotate_elapsed_ticks;
    u16 camera_rotate_duration_ticks;
    u16 camera_shake_ticks;
    u16 climb_elapsed_ticks;
    u16 climb_duration_ticks;
    u16 climb_object_id;
    u8 climb_active;
    u8 climb_up;
    u8 party_open;
    u8 party_mask;
    u16 party_trail_count;
    u32 party_trail_sequence;
    u32 party_follow_sequence[PAL3_PARTY_FOLLOWER_CAPACITY];
    pal3_party_trail_point_t party_trail[PAL3_PARTY_TRAIL_CAPACITY];
    u8 hua_ying_mode;
    u8 longkui_ghost;
    u8 screen_effect_mode;
    u8 xuejian_picture_ticks;
    u8 world_rotation_active;
    u8 combat_pending;
    u8 combat_unbeatable;
    u8 combat_no_game_over;
    u8 combat_flee_disabled;
    u8 script_path_active;
    u8 script_path_async_active;
    u16 combat_max_round;
    u8 carrier_active;
    u8 snow_active;
    s32 script_path_role_id;
    s32 script_path_target_x;
    s32 script_path_target_z;
    s32 script_path_mode;
    u16 script_path_count;
    u16 script_path_index;
    u16 script_path_x[PAL3_SCRIPT_PATH_CAPACITY];
    u16 script_path_z[PAL3_SCRIPT_PATH_CAPACITY];
    pal3_object_state_t objects[PAL3_MAX_SCENE_OBJECTS];
    u8 object_load_hints[PAL3_MAX_SCENE_OBJECTS];
    pal3_camera_state_t camera_stack[PAL3_CAMERA_STACK_DEPTH];
    pal3_maze_switch_t maze_switches[PAL3_MAZE_SWITCH_CAPACITY];
    u32 maze_switch_count;
    u32 treasure_open_words[PAL3_TREASURE_STATE_WORDS];
    u32 pickup_taken_words[PAL3_PICKUP_STATE_WORDS];
    u32 pickup_failure_words[PAL3_PICKUP_FAILURE_WORDS];
    u16 pending_chest;
    u32 encounter_defeated_words[PAL3_ENCOUNTER_STATE_WORDS];
    u32 encounter_seed;
    u16 encounter_role;
    u16 encounter_slot;
    u16 encounter_cooldown;
    u8 encounter_can_respawn;
    u16 encounter_lure_ms;
    u16 field_effects_ms;
    u8 field_effects_mask;
    u16 treasure_hint_object;
    u16 treasure_hint_ticks;
    pal3_camera_state_t treasure_hint_camera;
    pal3_party_member_state_t party_members[
        PAL3_PARTY_MEMBER_CAPACITY
    ];
    pal3_inventory_entry_t inventory[PAL3_INVENTORY_CAPACITY];
    s32 favor[PAL3_FAVOR_CAPACITY];
    u32 money;
    u32 pawnshop_investment;
    u16 inventory_count;
    u8 compose_count;
    u8 sword_enabled;
    /* Legacy field name: opcode138 enables retail sword flight, not combat. */
    u8 sword_skill_enabled;
    pal3_sword_state_t sword;
    u8 justice_book_enabled;
    u8 cave_game_wins;
    u8 pawnshop_manage_type;
    u8 pawnshop_period_type;
    u8 pawnshop_accrual_type;
    u8 pawnshop_unhock_type;
    u8 pawnshop_dividend_mask;
    /* Legacy v3 equipment-save projection; the P3H extension is canonical. */
    u8 pawnshop_stock_epoch;
    u16 pawnshop_stock_bought_mask;
    u8 pawnshop_stock_level;
    u8 pawnshop_stock_visit;
    u16 pawnshop_stock_reserved;
    u32 pawnshop_stock_seed;
    u32 pawnshop_stock_bought_words[
        PAL3_PAWNSHOP_BOUGHT_WORD_COUNT
    ];
    u16 learned_compose_ids[PAL3_COMPOSE_CAPACITY];
    u8 world_map_regions[PAL3_WORLD_MAP_REGION_COUNT];
    u16 justice_book_entries[PAL3_JUSTICE_BOOK_WORD_COUNT];
    u32 combat_monster_ids[6];
    pal3_combat_t combat;
    s32 camera_eye_x_q16;
    s32 camera_eye_y_q16;
    s32 camera_eye_z_q16;
    s32 camera_move_start_x_q16;
    s32 camera_move_start_y_q16;
    s32 camera_move_start_z_q16;
    s32 camera_move_target_x_q16;
    s32 camera_move_target_y_q16;
    s32 camera_move_target_z_q16;
    s32 camera_shake_amplitude_q16;
    s32 camera_shake_x_q16;
    s32 camera_shake_y_q16;
    s32 camera_shake_z_q16;
    s32 camera_focus_last_x_q16;
    s32 camera_focus_last_y_q16;
    s32 camera_focus_last_z_q16;
    s32 camera_distance_q16;
    u16 camera_focus_object_id;
    u8 camera_focus_object_active;
    u8 hazard_flash_ticks;
    s16 camera_right_x_q15;
    s16 camera_right_y_q15;
    s16 camera_right_z_q15;
    s16 camera_up_x_q15;
    s16 camera_up_y_q15;
    s16 camera_up_z_q15;
    s16 camera_forward_x_q15;
    s16 camera_forward_y_q15;
    s16 camera_forward_z_q15;
    s16 world_rotation_q15[9];
    s16 camera_rotate_start_basis_q15[9];
    s16 camera_rotate_target_basis_q15[9];
    s32 effect_x_q16;
    s32 effect_y_q16;
    s32 effect_z_q16;
    s32 effect_start_x_q16;
    s32 effect_start_y_q16;
    s32 effect_start_z_q16;
    u32 effect_group_id;
    u16 effect_ticks;
    u16 effect_duration_ticks;
    u8 effect_position_valid;
    u8 effect_active;
    s16 climb_start_y;
    s16 climb_target_y;
    /* Presentation-only state; never serialized into saves. */
    s16 ski_camera_ground_y;
    u8 touch_destination_active;
    u32 combat_overview_roster;
    u8 camera_default_option;
    u16 pending_floor; /* Authored type38 cross-floor object +1. */
} pal3_game_t;

extern const s16 g_pal3_sine_q15[16];
extern const s16 g_pal3_cosine_q15[16];

int pal3_game_init(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
);
/* Fresh standalone minigame state; the caller supplies its authored spawn. */
int pal3_game_init_menu_trial(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
);
int pal3_game_pickup(pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u16 object_id);
int pal3_game_pickup_as(pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u16 object_id, u8 member_index);
u8 pal3_game_chest_threshold(u8 element, u8 member_index);
u8 pal3_game_chest_failures(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u16 object_id);
u8 pal3_game_pickup_failures(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u16 object_id);
u8 pal3_game_pickup_threshold(const pal3_asset_bundle_t *assets,
    u16 object_id, u8 member_index);
int pal3_game_encounter_begin(pal3_game_t *game,
    const pal3_asset_bundle_t *assets, u16 role_id);
void pal3_game_encounter_resolve(pal3_game_t *game,
    pal3_combat_result_t result);
const pal3_scn_node_disk_t *pal3_game_treasure_hint_node(
    const pal3_game_t *game, const pal3_asset_bundle_t *assets);
void pal3_game_field_effects_tick(pal3_game_t *game);
void pal3_game_update(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    const pal3_input_state_t *input
);
void pal3_game_scene_changed(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
);
int pal3_game_sailing_begin(
    pal3_game_t *game, u32 segment
);
int pal3_game_hide_fight_begin(pal3_game_t *game);
int pal3_game_cave_begin(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 target_role
);
int pal3_game_world_rotate(
    pal3_game_t *game,
    s32 x_degrees,
    s32 y_degrees,
    s32 z_degrees,
    int inverse
);
void pal3_game_screen_to_world_direction(
    const pal3_game_t *game,
    s32 screen_x,
    s32 screen_y,
    s32 *direction_x,
    s32 *direction_z
);
int pal3_game_restore_player(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 world_x_q16,
    s32 world_z_q16,
    u16 nav_layer,
    s16 facing_x_q15,
    s16 facing_z_q15
);
void pal3_game_camera_default(pal3_game_t *game);
void pal3_game_camera_preset(pal3_game_t *game, s32 option);
void pal3_game_camera_follow(pal3_game_t *game, int follow);
void pal3_game_camera_set(
    pal3_game_t *game,
    s32 yaw_q16,
    s32 pitch_q16,
    s32 distance_q16,
    s32 position_x_q16,
    s32 position_y_q16,
    s32 position_z_q16
);
int pal3_game_camera_focus_object(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u16 object_id
);
int pal3_game_camera_focus_role(
    pal3_game_t *game, s32 role_id
);
int pal3_game_camera_push(pal3_game_t *game);
int pal3_game_camera_pop(pal3_game_t *game);
void pal3_game_camera_yaw(
    pal3_game_t *game, s32 yaw_degrees_q16
);
int pal3_game_camera_rotate(
    pal3_game_t *game,
    s32 yaw_q16,
    s32 pitch_q16,
    u32 duration_ticks,
    s32 curve_type
);
int pal3_game_camera_orbit(
    pal3_game_t *game,
    s32 yaw_q16,
    s32 pitch_q16,
    u32 duration_ticks,
    s32 curve_type
);
int pal3_game_camera_move(
    pal3_game_t *game,
    s32 position_x_q16,
    s32 position_y_q16,
    s32 position_z_q16,
    u32 duration_ticks,
    s32 curve_type
);
int pal3_game_camera_push_to_distance(
    pal3_game_t *game,
    s32 distance_q16,
    u32 duration_ticks,
    s32 curve_type
);
int pal3_game_camera_shake(
    pal3_game_t *game,
    u32 duration_ticks,
    s32 amplitude_q16
);
int pal3_game_camera_animation_active(
    const pal3_game_t *game
);
void pal3_game_fade_start(
    pal3_game_t *game, int fade_in, int white
);
int pal3_game_fade_active(const pal3_game_t *game);
void pal3_game_control_role(pal3_game_t *game, s32 role_id);
int pal3_game_role_set_nav_layer(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 nav_layer
);
int pal3_game_role_set_nav_position(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 nav_x,
    s32 nav_z
);
int pal3_game_role_set_face_direction(
    pal3_game_t *game, s32 role_id, s32 direction
);
int pal3_game_role_path_step(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 nav_x,
    s32 nav_z,
    s32 mode
);

int pal3_game_role_movement_begin(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 mode
);

const char *pal3_game_actor_movement_action(
    u16 actor_id, s32 mode
);
void pal3_game_role_path_cancel(pal3_game_t *game);
int pal3_game_role_move_to_start(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 nav_x,
    s32 nav_z,
    s32 mode
);
int pal3_game_role_path_out_step(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 nav_x,
    s32 nav_z,
    s32 mode
);
int pal3_game_role_move_back_target(
    pal3_game_t *game,
    s32 role_id,
    s32 distance_q16,
    s32 *target_x_q16,
    s32 *target_z_q16
);
int pal3_game_role_move_back_step(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 target_x_q16,
    s32 target_z_q16
);
int pal3_game_role_fly_step(
    pal3_game_t *game,
    s32 role_id,
    s32 position_x_q16,
    s32 position_y_q16,
    s32 position_z_q16
);
int pal3_game_role_face_role(
    pal3_game_t *game,
    s32 role_id,
    s32 target_role_id
);
int pal3_game_role_turn_face(
    pal3_game_t *game, s32 role_id, s32 degrees
);
int pal3_game_role_preload_action(
    pal3_game_t *game, pal3_asset_bundle_t *assets,
    s32 role_id, const char *action
);
int pal3_game_role_action_start(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    const char *action,
    s32 loop_count
);
int pal3_game_role_action_stop(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    int hold
);
int pal3_game_role_stop(
    pal3_game_t *game, pal3_asset_bundle_t *assets, s32 role_id
);
int pal3_game_role_auto_stand(
    pal3_game_t *game, s32 role_id, int auto_stand
);
int pal3_game_role_scale(
    pal3_game_t *game, s32 role_id, s32 scale_q16
);
int pal3_game_role_set_overlap(
    pal3_game_t *game, s32 role_id, int overlap
);
int pal3_game_role_set_active(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    int active
);
int pal3_game_role_fade_out(
    pal3_game_t *game, s32 role_id
);
int pal3_game_role_fade_in(
    pal3_game_t *game, s32 role_id
);
int pal3_game_prepare_main_role(
    pal3_game_t *game, pal3_asset_bundle_t *assets, s32 role_id
);
int pal3_game_role_set_script(
    pal3_game_t *game, pal3_asset_bundle_t *assets,
    s32 role_id, u32 procedure_id
);
int pal3_game_role_set_texture(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 role_id,
    const char *texture_name
);
int pal3_game_hua_ying_set_mode(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 mode
);
int pal3_game_longkui_set_ghost(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    s32 enabled
);
int pal3_game_role_emote(
    pal3_game_t *game, s32 role_id, u16 emoji_id
);
int pal3_game_object_set_active(
    pal3_game_t *game, u16 object_id, int active
);
int pal3_game_object_not_load_next(
    pal3_game_t *game, u16 object_id
);
int pal3_game_object_is_active(
    const pal3_game_t *game, u16 object_id
);
int pal3_game_object_move(
    pal3_game_t *game,
    u16 object_id,
    s32 offset_x_q16,
    s32 offset_y_q16,
    s32 offset_z_q16,
    u32 duration_ticks
);
void pal3_game_object_offset(
    const pal3_game_t *game,
    u16 object_id,
    s32 *offset_x,
    s32 *offset_y,
    s32 *offset_z
);
int pal3_game_object_trigger(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u16 object_id
);
int pal3_game_object_open_door(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u16 object_id
);
int pal3_game_maze_switch_get(
    const pal3_game_t *game,
    const char *scene,
    const char *subscene,
    u16 object_id
);
int pal3_game_maze_switch_set_key(
    pal3_game_t *game,
    u32 scene_key,
    u16 object_id,
    int value
);
int pal3_game_maze_switch_set(
    pal3_game_t *game,
    const char *scene,
    const char *subscene,
    u16 object_id,
    int value
);
int pal3_game_navigation_hint(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 nav_layer,
    u32 tile_x,
    u32 tile_z
);
void pal3_game_effect_set_position(
    pal3_game_t *game, s32 x_q16, s32 y_q16, s32 z_q16
);
int pal3_game_effect_attach_role(
    pal3_game_t *game, s32 role_id
);
void pal3_game_effect_play(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 effect_group_id
);
void pal3_game_set_triggers_enabled(
    pal3_game_t *game, int enabled
);
int pal3_game_climb_start(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    u16 object_id,
    int climb_up
);
int pal3_game_climb_active(const pal3_game_t *game);
int pal3_game_team_set_member(
    pal3_game_t *game, u32 actor_id, int in_team
);
int pal3_game_team_set_mask(pal3_game_t *game, u32 party_mask);
int pal3_game_team_member_in_team(
    const pal3_game_t *game, u32 actor_id
);
int pal3_game_actor_in_team(
    const pal3_game_t *game, u32 combat_actor_id
);
int pal3_game_full_team_attributes(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
);
int pal3_game_full_role_attribute(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 attribute_type
);
int pal3_game_set_role_attribute(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    s32 role_id,
    s32 attribute_type,
    s32 value
);
int pal3_game_encamp_apply(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 recovery_percent,
    s32 matched_role_id
);
u32 pal3_game_formation_actor(
    const pal3_game_t *game, u8 formation_slot, int active_only
);
int pal3_game_formation_swap(
    pal3_game_t *game, u8 first_slot, u8 second_slot
);
int pal3_game_progression_reset(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
);
int pal3_game_skill_add(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 actor_id,
    u32 skill_id
);
int pal3_game_refresh_skills(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
);
int pal3_game_seed_initial_skills(
    pal3_game_t *game, const pal3_asset_bundle_t *assets
);
pal3_outside_item_result_t pal3_game_item_use_outside(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 item_id,
    u8 target_index
);
pal3_outside_skill_result_t pal3_game_skill_use_outside(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 caster_index,
    u32 skill_id,
    u8 target_index
);
pal3_party_member_state_t *pal3_game_party_member(
    pal3_game_t *game, u32 actor_id
);
const pal3_party_member_state_t *pal3_game_party_member_const(
    const pal3_game_t *game, u32 actor_id
);
int pal3_game_inventory_add(
    pal3_game_t *game, u32 item_id, u32 count
);
int pal3_game_inventory_remove(
    pal3_game_t *game, u32 item_id, u32 count
);
u32 pal3_game_inventory_count(
    const pal3_game_t *game, u32 item_id
);
int pal3_game_equipment_slot_accepts(
    u8 slot, const pal3_game_item_disk_t *item
);
int pal3_game_equipment_item_applicable(
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 member_index,
    u8 slot,
    u32 item_id
);
pal3_equipment_result_t pal3_game_equipment_set(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 member_index,
    u8 slot,
    u32 item_id
);
s32 pal3_game_party_attribute_effective(
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 member_index,
    u8 attribute_index
);
s32 pal3_game_equipment_modifier(
    const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u8 member_index,
    u8 modifier_index
);
int pal3_game_money_add(pal3_game_t *game, s32 amount);
int pal3_game_favor_add(
    pal3_game_t *game, u32 role_id, s32 amount
);
s32 pal3_game_favor_get(
    const pal3_game_t *game, u32 role_id
);
s32 pal3_game_favorite_get(const pal3_game_t *game);
int pal3_game_average_level(
    pal3_game_t *game,
    const pal3_asset_bundle_t *assets,
    u32 role_id,
    s32 bonus_levels
);
int pal3_game_screen_effect_set(
    pal3_game_t *game, s32 mode
);
int pal3_game_xuejian_picture_show(pal3_game_t *game);
int pal3_game_compose_learn(
    pal3_game_t *game, u32 item_id
);
int pal3_game_compose_known(
    const pal3_game_t *game, u32 item_id
);
int pal3_game_sword_enable(
    pal3_game_t *game, s32 enabled
);
int pal3_game_sword_skill_enable(
    pal3_game_t *game, s32 enabled
);
int pal3_game_justice_book_enable(
    pal3_game_t *game, s32 enabled
);
int pal3_game_world_map_region_set(
    pal3_game_t *game, u32 region, s32 enablement
);
u8 pal3_game_world_map_region_get(
    const pal3_game_t *game, u32 region
);
u32 pal3_game_world_map_selectable_count(
    const pal3_game_t *game
);
int pal3_game_team_open(
    pal3_game_t *game, pal3_asset_bundle_t *assets
);
void pal3_game_team_close(pal3_game_t *game);
void pal3_game_combat_request(
    pal3_game_t *game, const u32 monster_ids[6]
);
int pal3_game_combat_set_max_round(
    pal3_game_t *game, s32 max_round
);
void pal3_game_combat_set_unbeatable(
    pal3_game_t *game, int enabled
);
void pal3_game_combat_set_no_game_over(
    pal3_game_t *game, int enabled
);
int pal3_game_combat_begin(
    pal3_game_t *game, pal3_asset_bundle_t *assets
);
void pal3_game_combat_update(
    pal3_game_t *game,
    pal3_asset_bundle_t *assets,
    const pal3_input_state_t *input
);
int pal3_game_combat_finished(const pal3_game_t *game);
pal3_combat_result_t pal3_game_combat_result(
    const pal3_game_t *game
);
pal3_asset_result_t pal3_game_combat_end(
    pal3_game_t *game, pal3_asset_bundle_t *assets
);
u32 pal3_game_animation_frame(
    const pal3_game_t *game, u32 actor_frame_count
);
s32 pal3_div_s64_s32(long long numerator, s32 denominator);
void pal3_camera_state_save(const pal3_game_t *game,pal3_camera_state_t *state);
void pal3_camera_state_restore(pal3_game_t *game,const pal3_camera_state_t *state);

#endif
