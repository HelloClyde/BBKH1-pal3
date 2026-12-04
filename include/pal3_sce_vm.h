#ifndef PAL3_SCE_VM_H
#define PAL3_SCE_VM_H

#include "pal3_asset.h"
#include "pal3_audio.h"
#include "pal3_game.h"
#include "pal3_input.h"
#include "pal3_movie.h"

#define PAL3_SCE_STACK_DEPTH 8u
#define PAL3_SCE_FRAME_LOCALS 16u
#define PAL3_SCE_GLOBAL_CAPACITY 128u
#define PAL3_SCE_SELECTION_VISIBLE 5u
#define PAL3_SCE_SELECTION_LEFT 45u
#define PAL3_SCE_SELECTION_RIGHT 275u
#define PAL3_SCE_SELECTION_TOP 48u
#define PAL3_SCE_SELECTION_ROW_HEIGHT 32u
#define PAL3_SCE_WORLD_MAP_VISIBLE 6u
#define PAL3_SCE_WORLD_MAP_PANEL_LEFT 174u
#define PAL3_SCE_WORLD_MAP_ROW_TOP 38u
#define PAL3_SCE_WORLD_MAP_ROW_HEIGHT 31u
#define PAL3_SCE_SHOP_VISIBLE 5u
#define PAL3_SCE_SHOP_ROW_TOP 68u
#define PAL3_SCE_SHOP_ROW_HEIGHT 24u
#define PAL3_SCE_KILL_FLY_TARGET_CAPACITY 3u
#define PAL3_SCE_SUBGAME_VISIBLE 5u
#define PAL3_SCE_SUBGAME_ROW_TOP 48u
#define PAL3_SCE_SUBGAME_ROW_HEIGHT 28u
#define PAL3_SCE_PAWNSHOP_STOCK_CAPACITY 10u

typedef enum pal3_sce_subgame {
    PAL3_SCE_SUBGAME_NONE = 0,
    PAL3_SCE_SUBGAME_PAWNSHOP = 1,
    PAL3_SCE_SUBGAME_APPRAISE = 2,
    PAL3_SCE_SUBGAME_CLOTH = 3,
    PAL3_SCE_SUBGAME_SMELT = 4
} pal3_sce_subgame_t;

typedef enum pal3_sce_shop_mode {
    PAL3_SCE_SHOP_BUY = 0,
    PAL3_SCE_SHOP_SELL = 1,
    PAL3_SCE_SHOP_TALK = 2
} pal3_sce_shop_mode_t;

typedef enum pal3_sce_pawnshop_mode {
    PAL3_SCE_PAWNSHOP_MAIN = 0,
    PAL3_SCE_PAWNSHOP_SELL = 1,
    PAL3_SCE_PAWNSHOP_BUY = 2,
    PAL3_SCE_PAWNSHOP_EXHIBIT = 3,
    PAL3_SCE_PAWNSHOP_SETTINGS = 4,
    PAL3_SCE_PAWNSHOP_INVEST = 5
} pal3_sce_pawnshop_mode_t;

typedef enum pal3_sce_vm_state {
    PAL3_SCE_VM_IDLE = 0,
    PAL3_SCE_VM_RUNNING = 1,
    PAL3_SCE_VM_WAIT_TICKS = 2,
    PAL3_SCE_VM_WAIT_CONFIRM = 3,
    PAL3_SCE_VM_WAIT_SCENE = 4,
    PAL3_SCE_VM_WAIT_ROLE_MOVE = 5,
    PAL3_SCE_VM_WAIT_ROLE_ACTION = 6,
    PAL3_SCE_VM_WAIT_SELECTION = 7,
    PAL3_SCE_VM_WAIT_FADE = 8,
    PAL3_SCE_VM_WAIT_CAMERA = 9,
    PAL3_SCE_VM_WAIT_CLIMB = 10,
    PAL3_SCE_VM_WAIT_COMBAT = 11,
    PAL3_SCE_VM_WAIT_ROLE_FLY = 12,
    PAL3_SCE_VM_WAIT_ROLE_BACK = 13,
    PAL3_SCE_VM_WAIT_WORLD_MAP = 14,
    PAL3_SCE_VM_ERROR = 15,
    PAL3_SCE_VM_WAIT_SAILING = 16,
    PAL3_SCE_VM_WAIT_ENCAMP = 17,
    PAL3_SCE_VM_WAIT_SHOP = 18,
    PAL3_SCE_VM_WAIT_MOVIE = 19,
    PAL3_SCE_VM_WAIT_CAPTION = 20,
    PAL3_SCE_VM_WAIT_KILL_FLY = 21,
    PAL3_SCE_VM_WAIT_SUBGAME = 22
} pal3_sce_vm_state_t;

typedef enum pal3_sce_movie_degrade_reason {
    PAL3_SCE_MOVIE_DEGRADE_NONE = 0,
    PAL3_SCE_MOVIE_DEGRADE_VIDEO_OPEN = 1,
    PAL3_SCE_MOVIE_DEGRADE_AUDIO_OPEN = 2,
    PAL3_SCE_MOVIE_DEGRADE_VIDEO_DECODE = 3
} pal3_sce_movie_degrade_reason_t;

typedef struct pal3_sce_kill_fly_target {
    s16 x;
    s16 y;
    u8 kind;
    s32 world_x_q8,world_y_q8,goal_x_q8,goal_y_q8;
    s16 speed_q8;
    u16 reward;
    u8 retarget,edge_count,fall_fraction;
} pal3_sce_kill_fly_target_t;

/* Transient retail appraisal UI; never written into user saves. */
typedef struct pal3_appraise_state {
    u32 ticks_left;
    u32 yaw;
    s32 pitch;
    s16 drag_x,drag_y;
    u8 phase,zoom,glass_armed,glasses;
    u8 done_mask,correct_mask,genuine_sides,feedback;
    u8 dragging,selected_side,reserved[2];
} pal3_appraise_state_t;

typedef struct pal3_sce_frame {
    const pal3_script_asset_t *script;
    const pal3_script_procedure_disk_t *procedure;
    u32 instruction_index;
    u32 local_count;
    s32 locals[PAL3_SCE_FRAME_LOCALS];
} pal3_sce_frame_t;

typedef struct pal3_sce_global {
    s16 id;
    u16 used;
    s32 value;
} pal3_sce_global_t;

typedef struct pal3_sce_vm {
    const pal3_script_asset_t *script;
    pal3_sce_frame_t stack[PAL3_SCE_STACK_DEPTH];
    pal3_sce_global_t globals[PAL3_SCE_GLOBAL_CAPACITY];
    u32 stack_depth;
    u32 global_count;
    u32 wait_ticks;
    s32 move_role_id;
    s32 move_nav_x;
    s32 move_nav_z;
    s32 move_mode;
    s32 move_world_x_q16;
    s32 move_world_z_q16;
    s32 fly_x_q16;
    s32 fly_y_q16;
    s32 fly_z_q16;
    s32 action_role_id;
    u32 executed_instructions;
    u32 completed_procedures;
    u32 rng_state;
    u32 last_procedure_id;
    u32 last_source_pc;
    u32 dialog_option_offset;
    u32 dialog_option_count;
    u32 dialog_timeout_ticks;
    u32 rest_enough_procedure_id;
    u32 rest_not_enough_procedure_id;
    u32 rest_end_procedure_id;
    u32 rest_base_depth;
    u32 sailing_callback_procedure_id;
    u32 sailing_base_depth;
    u32 encamp_ticks;
    u32 encamp_angle;
    s32 encamp_speed;
    u8 encamp_stopping;
    u32 shop_status_ticks;
    u32 caption_ticks;
    u32 kill_fly_ticks;
    u32 subgame_callback_procedure_id;
    u32 subgame_status_ticks;
    u32 pawnshop_story_progress;
    u32 pawnshop_stock_ids[PAL3_SCE_PAWNSHOP_STOCK_CAPACITY];
    u8 pawnshop_stock_catalog_indices[
        PAL3_SCE_PAWNSHOP_STOCK_CAPACITY
    ];
    u16 last_opcode;
    u16 run_mode;
    u8 state;
    u8 input_enabled;
    u8 fop_mode;
    u8 fop_has_value;
    u8 fop_value;
    u8 dialog_kind;
    u8 dialog_page_index;
    u8 dialog_page_more;
    u8 dialog_face_right;
    u8 dialog_face_pending;
    u8 dialog_selection_index;
    u8 dialog_selection_result;
    u8 dialog_timed_result;
    u8 dialog_touch_latched;
    u8 move_out;
    u8 last_combat_result;
    u8 rest_phase;
    u8 world_map_selection;
    u8 world_map_touch_latched;
    u8 sailing_active;
    u8 sailing_transitioning;
    u8 encamp_direction;
    u8 encamp_phase;
    u8 encamp_pointer_step;
    u8 encamp_recovery_percent;
    u8 encamp_heads[4];
    u8 encamp_match_role;
    u8 encamp_touch_latched;
    u32 kill_fly_hp_cost;
    u8 kill_fly_count;
    u16 kill_fly_reward;
    u16 kill_fly_hits;
    u16 kill_fly_misses;
    s16 kill_fly_cursor_x;
    s16 kill_fly_cursor_y;
    u8 kill_fly_net_ticks;
    u8 kill_fly_touch_latched;
    u8 kill_fly_reserved;
    pal3_sce_kill_fly_target_t kill_fly_targets[
        PAL3_SCE_KILL_FLY_TARGET_CAPACITY
    ];
    u8 shop_mode;
    u8 shop_selection;
    u8 shop_first;
    u8 shop_touch_latched;
    u8 shop_touch_quiet;
    u8 shop_input_guard_ticks;
    u8 movie_touch_latched;
    u8 caption_touch_latched;
    u8 return_to_menu_requested;
    u8 movie_degrade_reason;
    u8 subgame;
    u8 subgame_selection;
    u8 subgame_first;
    u8 subgame_touch_latched;
    u8 subgame_question;
    u8 subgame_correct;
    u8 appraise_result;
    u8 subgame_reserved;
    pal3_appraise_state_t appraise;
    u8 pawnshop_mode;
    u8 trade_confirm,trade_option,trade_category;
    u16 trade_quantity;
    u32 trade_investment;
    u8 pawnshop_stock_count;
    s16 subgame_variable_id;
    u16 subgame_padding;
    s32 dialog_actor_id;
    const pal3_script_asset_t *dialog_script;
    const pal3_script_asset_t *rest_script;
    const pal3_script_asset_t *world_map_script;
    const pal3_script_asset_t *shop_script;
    const pal3_script_asset_t *subgame_script;
    const pal3_script_rest_disk_t *rest;
    const pal3_script_shop_disk_t *shop;
    const char *dialog_text;
    const char *dialog_page;
    const char *dialog_face;
    const char *requested_scene;
    const char *requested_subscene;
    char rest_accept_text[32];
    char shop_status[32];
    char subgame_status[32];
    char item_notice[96];
    char caption_name[PAL3_PORTRAIT_NAME_CAPACITY];
    pal3_movie_t movie;
    u32 floor_up_procedure_id;
    u32 floor_down_procedure_id;
} pal3_sce_vm_t;

void pal3_sce_vm_init(
    pal3_sce_vm_t *vm, const pal3_script_asset_t *script
);
void pal3_sce_vm_shutdown(pal3_sce_vm_t *vm);
/* Standalone menu trial: no story frame or save state is executed. */
u32 pal3_sce_vm_appraise_score(const pal3_sce_vm_t *vm);
void pal3_sce_vm_appraise_begin(pal3_sce_vm_t *vm);
int pal3_sce_vm_appraise_step(pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets, pal3_game_t *game,
    const pal3_input_state_t *input);
int pal3_sce_vm_start(pal3_sce_vm_t *vm, u32 procedure_id);
int pal3_sce_vm_open_world_map(pal3_sce_vm_t *vm,
    pal3_asset_bundle_t *assets, const pal3_game_t *game);
int pal3_sce_vm_open_floor(pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets, const pal3_game_t *game, u16 object_id);
int pal3_sce_vm_play_movie(
    pal3_sce_vm_t *vm, pal3_audio_t *audio, const char *name
);
int pal3_sce_vm_set_script(
    pal3_sce_vm_t *vm, const pal3_script_asset_t *script
);
int pal3_sce_vm_request_scene(
    pal3_sce_vm_t *vm,
    const char *scene_name,
    const char *subscene_name
);
int pal3_sce_vm_uses_script(
    const pal3_sce_vm_t *vm,
    const pal3_script_asset_t *script
);
int pal3_sce_vm_set_global(
    pal3_sce_vm_t *vm, s16 id, s32 value
);
s32 pal3_sce_vm_global_value(
    const pal3_sce_vm_t *vm, s16 id
);
void pal3_sce_vm_update(
    pal3_sce_vm_t *vm,
    pal3_asset_bundle_t *assets,
    pal3_game_t *game,
    pal3_audio_t *audio,
    const pal3_input_state_t *input
);
int pal3_sce_vm_blocks_gameplay(const pal3_sce_vm_t *vm);
int pal3_sce_vm_has_scene_request(const pal3_sce_vm_t *vm);
int pal3_sce_vm_has_menu_request(const pal3_sce_vm_t *vm);
int pal3_sce_vm_resume_after_scene(
    pal3_sce_vm_t *vm, u32 initializer_procedure_id
);
int pal3_sce_vm_resume_after_combat(
    pal3_sce_vm_t *vm, pal3_combat_result_t result
);
void pal3_sce_vm_fail_scene(pal3_sce_vm_t *vm);
u32 pal3_sce_vm_selection_first(
    const pal3_sce_vm_t *vm
);
const char *pal3_sce_vm_selection_text(
    const pal3_sce_vm_t *vm,
    u32 index
);
const char *pal3_sce_vm_world_map_region_name(u32 region);
u32 pal3_sce_vm_world_map_first(
    const pal3_sce_vm_t *vm, const pal3_game_t *game
);
u32 pal3_sce_vm_shop_item_count(
    const pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game
);
u32 pal3_sce_vm_shop_item_id(
    const pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u32 index
);
u32 pal3_sce_vm_shop_first(
    const pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game
);
u32 pal3_sce_vm_smelt_recipe_count(
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game
);
const pal3_game_item_disk_t *pal3_sce_vm_smelt_recipe(
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u32 index
);
u32 pal3_sce_vm_cloth_item_count(const pal3_game_t *game);
u32 pal3_sce_vm_cloth_item_id(
    const pal3_game_t *game, u32 index
);
u32 pal3_sce_vm_pawnshop_item_id(
    const pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u32 index
);
u32 pal3_sce_vm_pawnshop_item_price(
    const pal3_sce_vm_t *vm,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u32 index
);
int pal3_sce_vm_pawnshop_item_bought(
    const pal3_sce_vm_t *vm,
    const pal3_game_t *game,
    u32 index
);

#endif
