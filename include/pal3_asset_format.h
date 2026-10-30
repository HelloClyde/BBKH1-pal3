#ifndef PAL3_ASSET_FORMAT_H
#define PAL3_ASSET_FORMAT_H

#include "bda_types.h"

#define PAL3_PACK_VERSION 1u
#define PAL3_PACK_HEADER_SIZE 64u
#define PAL3_PACK_SECTION_SIZE 24u

#define PAL3_FOURCC(a, b, c, d) \
    ((u32)(u8)(a) | ((u32)(u8)(b) << 8) | \
     ((u32)(u8)(c) << 16) | ((u32)(u8)(d) << 24))

#define PAL3_MAGIC_MANIFEST PAL3_FOURCC('P', '3', 'M', '\0')
#define PAL3_MAGIC_SCENE    PAL3_FOURCC('P', '3', 'S', '\0')
#define PAL3_MAGIC_ACTOR    PAL3_FOURCC('P', '3', 'A', '\0')
#define PAL3_MAGIC_SCRIPT   PAL3_FOURCC('P', '3', 'C', '\0')
#define PAL3_MAGIC_FONT     PAL3_FOURCC('P', '3', 'F', '\0')
#define PAL3_MAGIC_IMAGE    PAL3_FOURCC('P', '3', 'I', '\0')
#define PAL3_MAGIC_COMBAT   PAL3_FOURCC('P', '3', 'B', '\0')
#define PAL3_MAGIC_AUDIO    PAL3_FOURCC('P', '3', 'W', '\0')
#define PAL3_MAGIC_MOVIE    PAL3_FOURCC('P', '3', 'V', '\0')
#define PAL3_MAGIC_RESOURCE_BUNDLE PAL3_FOURCC('P', '3', 'R', '1')

#define PAL3_MANIFEST_VERSION 2u
#define PAL3_MANIFEST_ENTRY_SCENE 1u
#define PAL3_MANIFEST_ENTRY_ACTOR 2u
#define PAL3_MANIFEST_ENTRY_SCRIPT 3u
#define PAL3_MANIFEST_ENTRY_FONT 4u
#define PAL3_MANIFEST_ENTRY_AUDIO 5u
#define PAL3_MANIFEST_ENTRY_IMAGE 6u
#define PAL3_MANIFEST_ENTRY_COMBAT 7u
#define PAL3_MANIFEST_ENTRY_MOVIE 8u
#define PAL3_MANIFEST_ACTOR_FLAG_PRELOAD 0x00000001u

#define PAL3_AUDIO_VERSION 2u
#define PAL3_AUDIO_FLAG_LOOP 0x00000001u

#define PAL3_MOVIE_LEGACY_VERSION 2u
#define PAL3_MOVIE_VERSION 3u
#define PAL3_MOVIE_AVC_VERSION 4u
#define PAL3_MOVIE_NATIVE_WIDTH 480u
#define PAL3_MOVIE_NATIVE_HEIGHT 272u
#define PAL3_RESOURCE_BUNDLE_VERSION 1u
#define PAL3_MOVIE_WIDTH 88u
#define PAL3_MOVIE_HEIGHT 50u
#define PAL3_MOVIE_WIDE_WIDTH 320u
#define PAL3_MOVIE_WIDE_HEIGHT 180u
#define PAL3_MOVIE_FULL_WIDTH 320u
#define PAL3_MOVIE_FULL_HEIGHT 240u
#define PAL3_MOVIE_FPS 15u

#define PAL3_SECTION_MANIFEST_INFO    0x00010001u
#define PAL3_SECTION_MANIFEST_ENTRIES 0x00010002u
#define PAL3_SECTION_STRINGS          0x00010003u

#define PAL3_SECTION_SCENE_INFO       0x00020001u
#define PAL3_SECTION_SCENE_TRIANGLES  0x00020002u
#define PAL3_SECTION_SCENE_TEXTURES   0x00020003u
#define PAL3_SECTION_SCENE_NAV_LAYERS 0x00020004u
#define PAL3_SECTION_SCENE_NAV_CELLS  0x00020005u
#define PAL3_SECTION_SCENE_SECTORS    0x00020006u
#define PAL3_SECTION_SCENE_SCN_INFO   0x00020007u
#define PAL3_SECTION_SCENE_ROLES      0x00020008u
#define PAL3_SECTION_SCENE_NODES      0x00020009u
#define PAL3_SECTION_SCENE_WAYPOINTS  0x0002000au
#define PAL3_SECTION_SCENE_STRINGS    0x0002000bu
#define PAL3_SECTION_SCENE_LIGHT_INFO 0x0002000cu
#define PAL3_SECTION_SCENE_LIGHTS     0x0002000du
#define PAL3_SECTION_SCENE_OBJECT_ANIMATIONS 0x0002000eu
#define PAL3_SECTION_SCENE_OBJECT_ANIMATION_VERTICES 0x0002000fu
#define PAL3_SECTION_SCENE_SKI_PATH   0x00020010u
#define PAL3_SECTION_SCENE_SKI_REWARDS 0x00020011u
#define PAL3_SECTION_SCENE_ENCOUNTERS 0x00020012u
#define PAL3_SECTION_SCENE_PICKUPS    0x00020013u

#define PAL3_SCENE_FLAG_WORLD_SPACE   0x00000001u

#define PAL3_SECTION_ACTOR_INFO       0x00030001u
#define PAL3_SECTION_ACTOR_FRAMES     0x00030002u
#define PAL3_SECTION_ACTOR_TRIANGLES  0x00030003u
#define PAL3_SECTION_ACTOR_TEXTURE    0x00030004u
#define PAL3_SECTION_ACTOR_TIMING     0x00030005u

#define PAL3_SECTION_SCRIPT_INFO      0x00040001u
#define PAL3_SECTION_SCRIPT_CODE      0x00040002u
#define PAL3_SECTION_SCRIPT_PROCEDURES 0x00040003u
#define PAL3_SECTION_SCRIPT_CONSTANTS 0x00040004u
#define PAL3_SECTION_SCRIPT_LOCALS    0x00040005u
#define PAL3_SECTION_SCRIPT_RESTS     0x00040006u
#define PAL3_SECTION_SCRIPT_SHOPS     0x00040007u
#define PAL3_SECTION_SCRIPT_SHOP_ITEMS 0x00040008u

#define PAL3_SECTION_FONT_INFO        0x00050001u
#define PAL3_SECTION_FONT_GLYPHS      0x00050002u
#define PAL3_SECTION_FONT_BITMAPS     0x00050003u

#define PAL3_SECTION_IMAGE_INFO       0x00060001u
#define PAL3_SECTION_IMAGE_PIXELS     0x00060002u
#define PAL3_SECTION_IMAGE_ALPHA      0x00060003u
#define PAL3_SECTION_COMBAT_INFO      0x00070001u
#define PAL3_SECTION_COMBAT_ACTORS    0x00070002u
#define PAL3_SECTION_COMBAT_STRINGS   0x00070003u
#define PAL3_SECTION_COMBAT_SKILLS    0x00070004u
#define PAL3_SECTION_COMBAT_ITEMS     0x00070005u
#define PAL3_SECTION_COMBAT_FORMATION 0x00070006u
#define PAL3_SECTION_COMBAT_LEVEL_EXPERIENCE 0x00070007u
#define PAL3_SECTION_COMBAT_EFFECTS   0x00070008u
#define PAL3_SECTION_COMBAT_EFFECT_SFX 0x00070009u
#define PAL3_SECTION_COMBAT_EFFECT_GROUPS 0x0007000au
#define PAL3_SECTION_COMBAT_EFFECT_VISUAL_GROUPS 0x0007000bu
#define PAL3_SECTION_COMBAT_EFFECT_VISUAL_OBJECTS 0x0007000cu
#define PAL3_SECTION_COMBAT_EFFECT_VISUAL_TASKS 0x0007000du
#define PAL3_SECTION_COMBAT_EFFECT_VISUAL_TEXTURES 0x0007000eu
#define PAL3_SECTION_COMBAT_EFFECT_VISUAL_PIXELS 0x0007000fu
#define PAL3_SECTION_COMBAT_EFFECT_VISUAL_ALPHA 0x00070010u
#define PAL3_SCENE_SECTOR_NO_OBJECT   0xffffu

#define PAL3_IMAGE_PIXEL_RGB565 1u
#define PAL3_IMAGE_FLAG_ALPHA   0x00000001u
/* Original UI glow/cloud coverage; legacy portraits retain their 1-bit mask. */
#define PAL3_IMAGE_FLAG_ALPHA8  0x00000002u

#ifdef H1PAL3_NATIVE
#define PAL3_LOGICAL_WIDTH 480u
#define PAL3_LOGICAL_HEIGHT 272u
#define PAL3_UV_FRACTION_BITS 5u
#else
#define PAL3_LOGICAL_WIDTH 320u
#define PAL3_LOGICAL_HEIGHT 240u
#define PAL3_UV_FRACTION_BITS 7u
#endif
#define PAL3_SCENE_OBJECT_CAPACITY 256u
#define PAL3_ALPHA_KEY_RGB565 0xf81fu
/* Actor/model UVs already use the packed texture's top-left origin. */
#define PAL3_MODEL_FLAG_UV_TOP_LEFT 0x00000001u

typedef struct __attribute__((packed)) pal3_pack_header {
    u32 magic;
    u16 format_version;
    u16 header_size;
    u32 flags;
    u32 section_count;
    u32 section_table_offset;
    u32 file_size;
    u32 payload_crc32;
    u8 source_sha256[32];
    u32 reserved;
} pal3_pack_header_t;

typedef struct __attribute__((packed)) pal3_pack_section {
    u32 type;
    u32 flags;
    u32 offset;
    u32 size;
    u32 count;
    u32 stride;
} pal3_pack_section_t;

typedef struct __attribute__((packed)) pal3_manifest_info_disk {
    u32 logical_width;
    u32 logical_height;
    u32 entry_count;
    u32 manifest_version;
} pal3_manifest_info_disk_t;

typedef struct __attribute__((packed)) pal3_manifest_entry_disk {
    u32 kind;
    u32 path_offset;
    u32 path_length;
    u32 file_size;
    u8 sha256[32];
    u32 actor_id;
    u32 action_offset;
    u32 action_length;
    u32 flags;
    u32 actor_vertex_count;
} pal3_manifest_entry_disk_t;

typedef struct __attribute__((packed)) pal3_audio_header {
    u32 magic;
    u16 format_version;
    u16 header_size;
    u32 sample_rate;
    u16 bits_per_sample;
    u16 channels;
    u32 sample_count;
    u32 data_crc32;
    u32 flags;
    u32 reserved;
} pal3_audio_header_t;

typedef struct __attribute__((packed)) pal3_movie_header {
    u32 magic;
    u16 format_version;
    u16 header_size;
    u16 width;
    u16 height;
    u16 fps_numerator;
    u16 fps_denominator;
    u32 frame_count;
    u32 max_frame_size;
    u32 data_crc32;
    u32 reserved;
    u8 source_sha256[32];
} pal3_movie_header_t;

typedef struct __attribute__((packed)) pal3_scene_info {
    u32 logical_width;
    u32 logical_height;
    u32 triangle_count;
    u32 texture_count;
    u32 texture_width;
    u32 texture_height;
    s32 focal_length;
    s32 screen_center_y;
} pal3_scene_info_t;

typedef struct __attribute__((packed)) pal3_map_vertex_disk {
    s16 x;
    s16 y;
    s16 z;
    s32 u;
    s32 v;
} pal3_map_vertex_disk_t;

typedef struct __attribute__((packed)) pal3_map_triangle_disk {
    pal3_map_vertex_disk_t vertex[3];
    u8 texture;
    u8 flags;
} pal3_map_triangle_disk_t;

typedef struct __attribute__((packed)) pal3_nav_layer_disk {
    s32 origin_x_q16;
    s32 origin_z_q16;
    s32 step_x_q16;
    s32 step_z_q16;
    u32 width;
    u32 height;
    u32 first_cell;
    u32 cell_count;
} pal3_nav_layer_disk_t;

typedef struct __attribute__((packed)) pal3_nav_cell_disk {
    s16 height;
    u16 distance_to_border;
} pal3_nav_cell_disk_t;

typedef struct __attribute__((packed)) pal3_scene_sector_disk {
    s16 minimum_x;
    s16 minimum_y;
    s16 minimum_z;
    s16 maximum_x;
    s16 maximum_y;
    s16 maximum_z;
    u32 first_triangle;
    u32 triangle_count;
    u16 object_id;
    u16 flags;
} pal3_scene_sector_disk_t;

typedef struct __attribute__((packed))
pal3_scene_object_animation_disk {
    u16 object_id;
    u16 frame_count;
    u16 duration_ticks;
    u16 reserved;
    u32 first_triangle;
    u32 triangle_count;
    u32 first_vertex;
    u32 vertex_count;
} pal3_scene_object_animation_disk_t;

typedef struct __attribute__((packed))
pal3_scene_object_animation_vertex_disk {
    s16 x;
    s16 y;
    s16 z;
} pal3_scene_object_animation_vertex_disk_t;

typedef struct __attribute__((packed)) pal3_ski_path_point_disk {
    s16 x;
    s16 y;
    s16 z;
    u8 facing_index;
    u8 event;
} pal3_ski_path_point_disk_t;

/* Original SCN +0x72 is a scene type, despite the historical field name.
 * Keep its packed layout and existing PAKs unchanged. */
#define PAL3_SCN_TYPE_INDOOR 1u
typedef struct __attribute__((packed)) pal3_scn_info_disk {
    u32 global_scene_index; /* 0 outdoor, 1 indoor, 2 maze */
    u32 is_night;
    u32 skybox_id;
    u32 role_count;
    u32 node_count;
    u32 waypoint_count;
    u32 strings_size;
    u32 reserved;
} pal3_scn_info_disk_t;

typedef struct __attribute__((packed)) pal3_scn_role_disk {
    u16 index;
    u16 flags;
    u16 nav_layer;
    u16 waypoint_count;
    s32 position_x_q16;
    s32 position_z_q16;
    s32 facing_degrees_q16;
    u32 sce_proc_id;
    u32 path_mode;
    u32 move_speed;
    u32 first_waypoint;
    u32 name_offset;
    u32 action_offset;
    u32 flag_0x54;
    u32 reserved;
} pal3_scn_role_disk_t;

typedef struct __attribute__((packed)) pal3_scene_encounter_disk {
    u16 role_id;
    u16 persistent_slot;
    u32 monster_ids[3];
    u8 monster_count;
    u8 can_respawn;
    u16 reserved;
} pal3_scene_encounter_disk_t;

typedef struct __attribute__((packed)) pal3_scene_pickup_disk {
    u16 object_id;
    u16 persistent_slot;
} pal3_scene_pickup_disk_t;

typedef struct __attribute__((packed)) pal3_scn_node_disk {
    u8 index;
    u8 init_active;
    u8 times;
    u8 switch_state;
    u8 node_type;
    u8 nav_layer;
    u8 trigger_type;
    u8 flags;
    s32 position_x_q16;
    s32 position_y_q16;
    s32 position_z_q16;
    s32 rotation_degrees_q16;
    s32 nav_trigger_min_x;
    s32 nav_trigger_min_z;
    s32 nav_trigger_max_x;
    s32 nav_trigger_max_z;
    s32 parameters[6];
    u32 sce_proc_id;
    u32 name_offset;
    u16 linked_object_id;
    u16 waypoint_count;
    u32 first_waypoint;
    s32 aabb_min_x_q16;
    s32 aabb_min_y_q16;
    s32 aabb_min_z_q16;
    s32 aabb_max_x_q16;
    s32 aabb_max_y_q16;
    s32 aabb_max_z_q16;
} pal3_scn_node_disk_t;

typedef struct __attribute__((packed)) pal3_scn_waypoint_disk {
    s32 x_q16;
    s32 y_q16;
    s32 z_q16;
} pal3_scn_waypoint_disk_t;

typedef struct __attribute__((packed)) pal3_scene_light_info_disk {
    u32 light_count;
    u32 alpha_triangle_count;
    u32 effect_placeholder_count;
    u32 ambient_rgb565;
} pal3_scene_light_info_disk_t;

typedef struct __attribute__((packed)) pal3_scene_light_disk {
    s16 position_x;
    s16 position_y;
    s16 position_z;
    u16 red_q8;
    u16 green_q8;
    u16 blue_q8;
    u16 light_type;
    u16 flags;
} pal3_scene_light_disk_t;

typedef struct __attribute__((packed)) pal3_actor_info {
    u32 frame_count;
    u32 vertex_count;
    u32 triangle_count;
    u32 texture_width;
    u32 texture_height;
    u32 texture_count;
} pal3_actor_info_t;

typedef struct __attribute__((packed)) pal3_vec3_disk {
    s16 x;
    s16 y;
    s16 z;
} pal3_vec3_disk_t;

typedef struct __attribute__((packed)) pal3_actor_corner_disk {
    u16 vertex;
    s32 u;
    s32 v;
} pal3_actor_corner_disk_t;

typedef struct __attribute__((packed)) pal3_actor_triangle_disk {
    pal3_actor_corner_disk_t corner[3];
    u16 texture;
} pal3_actor_triangle_disk_t;

typedef struct __attribute__((packed)) pal3_script_info_disk {
    u32 instruction_count;
    u32 procedure_count;
    u32 local_count;
    u32 constant_count;
    u32 constants_size;
    u32 instruction_stride;
    u32 procedure_stride;
    u32 flags;
} pal3_script_info_disk_t;

typedef struct __attribute__((packed)) pal3_script_procedure_disk {
    u32 procedure_id;
    u32 first_instruction;
    u32 instruction_count;
    u32 first_local;
    u32 local_count;
    u32 name_offset;
    u32 source_offset;
    u32 flags;
} pal3_script_procedure_disk_t;

typedef struct __attribute__((packed)) pal3_script_instruction_disk {
    u16 opcode;
    u16 access_mask;
    u16 operand_count;
    u16 operand_kinds;
    u32 source_pc;
    u32 operands[6];
} pal3_script_instruction_disk_t;

typedef struct __attribute__((packed)) pal3_script_local_disk {
    u32 kind;
    u32 payload_offset;
    u32 payload_size;
    u32 flags;
} pal3_script_local_disk_t;

typedef struct __attribute__((packed)) pal3_script_rest_disk {
    u32 path_offset;
    u32 npc_name_offset;
    u32 prompt_offset;
    u32 enough_offset;
    u32 not_enough_offset;
    u32 end_offset;
    u32 price;
    u32 npc_id;
} pal3_script_rest_disk_t;

typedef struct __attribute__((packed)) pal3_script_shop_disk {
    u32 path_offset;
    u32 merchant_name_offset;
    u32 begin_talk_offset;
    u32 entry_buy_offset;
    u32 entry_sale_offset;
    u32 normal_accept_offset;
    u32 normal_cancel_offset;
    u32 no_money_offset;
    u32 leave_offset;
    u32 first_item;
    u32 item_count;
    u32 merchant_id;
    u32 shop_type;
    u32 bargaining;
    u32 merchant_character;
    u32 reserved;
} pal3_script_shop_disk_t;

typedef struct __attribute__((packed)) pal3_script_shop_item_disk {
    u32 item_id;
} pal3_script_shop_item_disk_t;

/* Optional area coverage for the embedded retail menu glyphs. Legacy P3F
 * resources keep reserved=0 and the original one-bit layout. */
#define PAL3_FONT_ALPHA4 0x00000001u
typedef struct __attribute__((packed)) pal3_font_info_disk {
    u32 glyph_count;
    u32 glyph_width;
    u32 glyph_height;
    u32 row_bytes;
    u32 glyph_size;
    u32 reserved;
} pal3_font_info_disk_t;

typedef struct __attribute__((packed)) pal3_font_glyph_disk {
    u32 codepoint;
    u32 bitmap_offset;
} pal3_font_glyph_disk_t;

typedef struct __attribute__((packed)) pal3_image_info_disk {
    u32 width;
    u32 height;
    u32 row_bytes;
    u32 alpha_row_bytes;
    u32 pixel_format;
    u32 flags;
} pal3_image_info_disk_t;

typedef struct __attribute__((packed)) pal3_combat_info_disk {
    u32 actor_count;
    u32 strings_size;
    u32 actor_stride;
    u32 reserved;
} pal3_combat_info_disk_t;

#define PAL3_COMBAT_FORMATION_POSITION_COUNT 6u
#define PAL3_COMBAT_LEVEL_COUNT 99u
#define PAL3_COMBAT_EFFECT_CENTERED_CASTER   (1u << 0)
#define PAL3_COMBAT_EFFECT_CENTERED_RECEIVER (1u << 1)
#define PAL3_COMBAT_EFFECT_CASTER_ACTOR      (1u << 2)
#define PAL3_COMBAT_EFFECT_RECEIVER_ACTOR    (1u << 3)

typedef struct __attribute__((packed)) pal3_combat_position_disk {
    s32 x_q16;
    s32 z_q16;
} pal3_combat_position_disk_t;

typedef struct __attribute__((packed)) pal3_combat_formation_disk {
    pal3_combat_position_disk_t ally[
        PAL3_COMBAT_FORMATION_POSITION_COUNT
    ];
    pal3_combat_position_disk_t enemy[
        PAL3_COMBAT_FORMATION_POSITION_COUNT
    ];
    s32 ally_radius_q16;
    s32 ally_roll_q16;
    s32 enemy_radius_q16;
    s32 enemy_roll_q16;
    u8 scene_element;
    u8 padding[3];
} pal3_combat_formation_disk_t;

typedef struct __attribute__((packed)) pal3_combat_actor_disk {
    u32 actor_id;
    u32 actor_type;
    u32 model_offset;
    u32 name_offset;
    u32 icon_offset;
    s32 level;
    s32 hp;
    s32 sp;
    s32 mp;
    s32 attack;
    s32 defense;
    s32 speed;
    s32 luck;
    s32 element_attributes[5];
    s32 experience;
    s32 max_round;
    s32 special_action_id;
    u32 normal_attack_mode_id;
    u32 normal_loot;
    u32 skill_ids[4];
    u8 skill_levels[4];
    u8 escape_rate;
    u8 padding[3];
    u32 money_when_killed;
    s32 normal_loot_count;
    s32 corpse_success_rate;
    u32 corpse_id;
    u32 corpse_skill_id;
    u8 combat_state_impact_types[31];
    u8 padding_2;
    s32 stealable_money_amount;
    u32 stealable_item_id;
    s32 stealable_item_count;
} pal3_combat_actor_disk_t;

typedef struct __attribute__((packed)) pal3_combat_skill_disk {
    u32 skill_id;
    u32 name_offset;
    s32 element_attributes[5];
    u8 applicable_actors[5];
    u8 skill_type;
    u8 target_range;
    u8 special_skill_id;
    u8 attribute_impact_types[12];
    s16 attribute_impact_values[12];
    u8 success_rate;
    u8 level;
    u8 required_actor_level;
    u8 magic_level;
    u8 usable_outside_combat;
    u8 can_trigger_combo;
    u8 padding_0[2];
    u8 combat_state_impact_types[31];
    u8 padding_1;
    s32 sp_consume_impact_type;
    s32 mp_consume_impact_type;
    s32 sp_consume_value;
    s32 mp_consume_value;
    s32 special_consume_type;
    s32 special_consume_impact_type;
    s32 special_consume_value;
    u32 next_level_skill_id;
    u8 times_before_level_up[4];
    u32 composite_skill_ids[3];
    u32 composite_required_skill_ids[3];
    u8 composite_required_skill_levels[3];
    u8 composite_required_current_skill_levels[3];
    u8 composite_required_actor_levels[3];
    u8 padding_2[3];
} pal3_combat_skill_disk_t;

typedef struct __attribute__((packed)) pal3_game_item_disk {
    u32 item_id;
    u32 name_offset;
    s32 price;
    u32 ore_id;
    u32 product_id;
    s32 product_price;
    u32 synthesis_material_ids[2];
    u32 synthesis_product_id;
    u8 item_type;
    u8 weapon_type;
    u8 applicable_actors[5];
    u8 element_attributes[5];
    u8 special_type;
    u8 target_range;
    u8 place_of_use;
    u8 attribute_impact_types[12];
    u8 padding_0;
    s16 attribute_impact_values[12];
    u8 combat_state_impact_types[31];
    u8 padding_1;
    s16 combat_state_impact_values[31];
    u8 padding_2[2];
    s32 combo_count;
    s16 sp_saving_percentage;
    s16 mp_saving_percentage;
    s16 critical_hit_amplification_percentage;
    s16 special_attack_success_rate;
    u8 padding_3[4];
} pal3_game_item_disk_t;

typedef struct __attribute__((packed)) pal3_combat_effect_disk {
    u32 action_id;
    u16 effect_ids[2];
    u8 flags[2];
    u8 wait_q4[2];
    u8 duration_q4[2];
} pal3_combat_effect_disk_t;

typedef struct __attribute__((packed)) pal3_combat_effect_sfx_disk {
    u32 effect_group_id;
    u32 name_offset;
} pal3_combat_effect_sfx_disk_t;

typedef struct __attribute__((packed)) pal3_combat_effect_group_disk {
    u32 effect_group_id;
    u16 duration_ticks;
    u8 object_count;
    u8 task_count;
} pal3_combat_effect_group_disk_t;

typedef struct __attribute__((packed))
pal3_combat_effect_visual_group_disk {
    u32 effect_group_id;
    u16 first_object;
    u16 object_count;
} pal3_combat_effect_visual_group_disk_t;

typedef struct __attribute__((packed))
pal3_combat_effect_visual_object_disk {
    u16 texture_index;
    s16 position[3];
    u16 size;
    u16 color_rgb565;
    u8 initial_alpha;
    u8 flags;
    u16 first_task;
    u8 task_count;
    u8 reserved;
} pal3_combat_effect_visual_object_disk_t;

typedef struct __attribute__((packed))
pal3_combat_effect_visual_task_disk {
    u16 start_ticks;
    u16 duration_ticks;
    s16 speed_x;
    s16 speed_y;
    s16 speed_z;
    s16 speed_alpha;
} pal3_combat_effect_visual_task_disk_t;

typedef struct __attribute__((packed))
pal3_combat_effect_visual_texture_disk {
    u16 width;
    u16 height;
    u16 alpha_row_stride;
    u16 reserved;
    u32 first_pixel;
    u32 first_alpha;
} pal3_combat_effect_visual_texture_disk_t;

_Static_assert(sizeof(pal3_pack_header_t) == PAL3_PACK_HEADER_SIZE,
               "PAL3 pack header layout changed");
_Static_assert(sizeof(pal3_pack_section_t) == PAL3_PACK_SECTION_SIZE,
               "PAL3 section layout changed");
_Static_assert(sizeof(pal3_manifest_info_disk_t) == 16u,
               "PAL3 manifest info layout changed");
_Static_assert(sizeof(pal3_manifest_entry_disk_t) == 68u,
               "PAL3 manifest entry layout changed");
_Static_assert(sizeof(pal3_scene_info_t) == 32u,
               "PAL3 scene info layout changed");
_Static_assert(sizeof(pal3_map_triangle_disk_t) == 44u,
               "PAL3 map triangle layout changed");
_Static_assert(sizeof(pal3_nav_layer_disk_t) == 32u,
               "PAL3 NAV layer layout changed");
_Static_assert(sizeof(pal3_nav_cell_disk_t) == 4u,
               "PAL3 NAV cell layout changed");
_Static_assert(sizeof(pal3_scene_sector_disk_t) == 24u,
               "PAL3 scene sector layout changed");
_Static_assert(sizeof(pal3_scn_info_disk_t) == 32u,
               "PAL3 SCN info layout changed");
_Static_assert(sizeof(pal3_scn_role_disk_t) == 52u,
               "PAL3 SCN role layout changed");
_Static_assert(sizeof(pal3_scn_node_disk_t) == 104u,
               "PAL3 SCN node layout changed");
_Static_assert(sizeof(pal3_scn_waypoint_disk_t) == 12u,
               "PAL3 SCN waypoint layout changed");
_Static_assert(sizeof(pal3_scene_light_info_disk_t) == 16u,
               "PAL3 scene light info layout changed");
_Static_assert(sizeof(pal3_scene_light_disk_t) == 16u,
               "PAL3 scene light layout changed");
_Static_assert(sizeof(pal3_actor_info_t) == 24u,
               "PAL3 actor info layout changed");
_Static_assert(sizeof(pal3_vec3_disk_t) == 6u,
               "PAL3 actor vertex layout changed");
_Static_assert(sizeof(pal3_actor_triangle_disk_t) == 32u,
               "PAL3 actor triangle layout changed");
_Static_assert(sizeof(pal3_script_info_disk_t) == 32u,
               "PAL3 script info layout changed");
_Static_assert(sizeof(pal3_script_procedure_disk_t) == 32u,
               "PAL3 script procedure layout changed");
_Static_assert(sizeof(pal3_script_instruction_disk_t) == 36u,
               "PAL3 script instruction layout changed");
_Static_assert(sizeof(pal3_script_local_disk_t) == 16u,
               "PAL3 script local layout changed");
_Static_assert(sizeof(pal3_script_rest_disk_t) == 32u,
               "PAL3 script rest layout changed");
_Static_assert(sizeof(pal3_script_shop_disk_t) == 64u,
               "PAL3 script shop layout changed");
_Static_assert(sizeof(pal3_script_shop_item_disk_t) == 4u,
               "PAL3 script shop item layout changed");
_Static_assert(sizeof(pal3_font_info_disk_t) == 24u,
               "PAL3 font info layout changed");
_Static_assert(sizeof(pal3_font_glyph_disk_t) == 8u,
               "PAL3 font glyph layout changed");
_Static_assert(sizeof(pal3_image_info_disk_t) == 24u,
               "PAL3 image info layout changed");
_Static_assert(sizeof(pal3_combat_info_disk_t) == 16u,
               "PAL3 combat info layout changed");
_Static_assert(sizeof(pal3_combat_position_disk_t) == 8u,
               "PAL3 combat position layout changed");
_Static_assert(sizeof(pal3_combat_formation_disk_t) == 116u,
               "PAL3 combat formation layout changed");
_Static_assert(sizeof(pal3_combat_actor_disk_t) == 180u,
               "PAL3 combat actor layout changed");
_Static_assert(sizeof(pal3_combat_skill_disk_t) == 184u,
               "PAL3 combat skill layout changed");
_Static_assert(sizeof(pal3_game_item_disk_t) == 200u,
               "PAL3 game item layout changed");
_Static_assert(sizeof(pal3_combat_effect_disk_t) == 14u,
               "PAL3 combat effect layout changed");
_Static_assert(sizeof(pal3_combat_effect_sfx_disk_t) == 8u,
               "PAL3 combat effect SFX layout changed");
_Static_assert(sizeof(pal3_combat_effect_group_disk_t) == 8u,
               "PAL3 combat effect group layout changed");
_Static_assert(sizeof(pal3_combat_effect_visual_group_disk_t) == 8u,
               "PAL3 combat effect visual group layout changed");
_Static_assert(sizeof(pal3_combat_effect_visual_object_disk_t) == 18u,
               "PAL3 combat effect visual object layout changed");
_Static_assert(sizeof(pal3_combat_effect_visual_task_disk_t) == 12u,
               "PAL3 combat effect visual task layout changed");
_Static_assert(sizeof(pal3_combat_effect_visual_texture_disk_t) == 16u,
               "PAL3 combat effect visual texture layout changed");

#endif
