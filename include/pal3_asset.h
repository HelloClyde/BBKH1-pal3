#ifndef PAL3_ASSET_H
#define PAL3_ASSET_H

#include "pal3_asset_format.h"

#ifndef PAL3_DEFER_COMBO_DATA
#define PAL3_DEFER_COMBO_DATA 0
#endif
#ifndef PAL3_ACTOR_LOD
#define PAL3_ACTOR_LOD 0
#endif

#ifdef H1PAL3_NATIVE
/* Licensed Q09/c needs 114 distinct global/scene/movement clips, before
 * transient scripted poses and battle actions. 64 rejected whole cities. */
#define PAL3_ACTOR_CLIP_CACHE_CAPACITY 128u
#else
#define PAL3_ACTOR_CLIP_CACHE_CAPACITY 64u
#endif

/* Backward-compatible SCN role metadata in the existing reserved word.
 * Original +0x60 is fixed Hold height; +0x14c says whether Hold animates. */
#define PAL3_SCN_ROLE_HAS_HOLD_METADATA(role) (((role)->reserved & 0x80000000u) != 0u)
#define PAL3_SCN_ROLE_FIXED_Y(role) ((s16)((role)->reserved & 0xffffu))
#define PAL3_SCN_ROLE_HOLD_ANIMATED(role) (((role)->reserved & 0x00010000u) != 0u)
#define PAL3_ACTOR_CLIP_PIN_NONE 0u
#define PAL3_ACTOR_CLIP_PIN_PRELOAD 1u
#define PAL3_ACTOR_CLIP_PIN_SCENE 2u
#ifdef H1PAL3_NATIVE
#define PAL3_PORTRAIT_CACHE_CAPACITY 12u
#else
#define PAL3_PORTRAIT_CACHE_CAPACITY 2u
#endif
#define PAL3_PORTRAIT_NAME_CAPACITY 16u
#define PAL3_SCRIPT_SLOT_COUNT 9u
#define PAL3_ASSET_IO_BUFFER_SIZE 3840u

struct pal3_sce_vm;

extern u8 g_pal3_asset_io_buffer[PAL3_ASSET_IO_BUFFER_SIZE];

typedef enum pal3_asset_result {
    PAL3_ASSET_OK = 0,
    PAL3_ASSET_ERR_OPEN = 1,
    PAL3_ASSET_ERR_SIZE = 2,
    PAL3_ASSET_ERR_MEMORY = 3,
    PAL3_ASSET_ERR_READ = 4,
    PAL3_ASSET_ERR_MAGIC = 5,
    PAL3_ASSET_ERR_VERSION = 6,
    PAL3_ASSET_ERR_LAYOUT = 7,
    PAL3_ASSET_ERR_CRC = 8,
    PAL3_ASSET_ERR_SECTION = 9,
    PAL3_ASSET_ERR_CONTENT = 10
} pal3_asset_result_t;

typedef struct pal3_pack {
    u8 *data;
    u32 size;
    const pal3_pack_header_t *header;
    const pal3_pack_section_t *sections;
} pal3_pack_t;

typedef struct pal3_manifest_asset {
    pal3_pack_t pack;
    const pal3_manifest_info_disk_t *info;
    const pal3_manifest_entry_disk_t *entries;
    const char *strings;
    u32 entry_count;
    u32 strings_size;
} pal3_manifest_asset_t;

typedef struct pal3_scene_asset {
    pal3_pack_t pack;
    const pal3_scene_info_t *info;
    const pal3_map_triangle_disk_t *triangles;
    const u16 *textures;
    const pal3_nav_layer_disk_t *nav_layers;
    const pal3_nav_cell_disk_t *nav_cells;
    const pal3_scene_sector_disk_t *sectors;
    const pal3_scn_info_disk_t *scn_info;
    const pal3_scn_role_disk_t *roles;
    const pal3_scene_encounter_disk_t *encounters;
    const pal3_scene_pickup_disk_t *pickups;
    const pal3_scn_node_disk_t *nodes;
    const pal3_scn_waypoint_disk_t *waypoints;
    const char *scn_strings;
    const pal3_scene_light_info_disk_t *light_info;
    const pal3_scene_light_disk_t *lights;
    const pal3_scene_object_animation_disk_t *object_animations;
    const pal3_scene_object_animation_vertex_disk_t
        *object_animation_vertices;
    const pal3_ski_path_point_disk_t *ski_path;
    const u16 *ski_rewards;
    u32 nav_layer_count;
    u32 nav_cell_count;
    u32 sector_count;
    u32 role_count;
    u32 encounter_count;
    u32 pickup_count;
    u32 node_count;
    u32 waypoint_count;
    u32 scn_strings_size;
    u32 light_count;
    u32 object_animation_count;
    u32 object_animation_vertex_count;
    u32 ski_path_count;
    u32 ski_reward_count;
} pal3_scene_asset_t;

#ifdef H1PAL3_NATIVE
typedef struct pal3_shared_texture {
    u16 *pixels;
    u32 bytes, hash, references;
    u32 width, height, count;
} pal3_shared_texture_t;
#endif

typedef struct pal3_actor_asset {
    pal3_pack_t pack;
    const pal3_actor_info_t *info;
    const pal3_vec3_disk_t *frames;
    const pal3_actor_triangle_disk_t *triangles;
    const u16 *texture;
    u32 duration_ticks;
    u8 flip_v;
#if PAL3_ACTOR_LOD
    u8 lod_level;
    u8 lod_unavailable;
    u8 lod_retry_frames;
    s16 lod_low[3],lod_high[3];
#endif
#ifdef H1PAL3_NATIVE
    pal3_shared_texture_t *shared_texture;
#endif
#if defined(PAL3_ACTOR_CLIP_BOUNDS_CULL) && PAL3_ACTOR_CLIP_BOUNDS_CULL
    /* Owned by this exact immutable geometry binding, never by actor ID. */
    s16 clip_bounds_min[3],clip_bounds_max[3];
    u16 clip_bounds_valid,clip_bounds_reserved;
    const pal3_vec3_disk_t *clip_bounds_frames;
    u32 clip_bounds_frame_count,clip_bounds_vertex_count;
#endif
} pal3_actor_asset_t;

/* Verified legacy MV3 packs only; canonical/unknown packs remain untouched. */
int pal3_asset_model_uv_flip(const pal3_pack_t *pack);

typedef struct pal3_script_asset {
    pal3_pack_t pack;
    const pal3_script_info_disk_t *info;
    const pal3_script_procedure_disk_t *procedures;
    const pal3_script_instruction_disk_t *instructions;
    const pal3_script_local_disk_t *locals;
    const pal3_script_rest_disk_t *rests;
    const pal3_script_shop_disk_t *shops;
    const pal3_script_shop_item_disk_t *shop_items;
    const u8 *constants;
    u32 procedure_count;
    u32 instruction_count;
    u32 local_count;
    u32 rest_count;
    u32 shop_count;
    u32 shop_item_count;
    u32 constants_size;
} pal3_script_asset_t;

typedef struct pal3_font_asset {
    pal3_pack_t pack;
    const pal3_font_info_disk_t *info;
    const pal3_font_glyph_disk_t *glyphs;
    const u8 *bitmaps;
    u32 glyph_count;
    u32 bitmap_size;
} pal3_font_asset_t;

typedef struct pal3_image_asset {
    pal3_pack_t pack;
    const pal3_image_info_disk_t *info;
    const u16 *pixels;
    const u8 *alpha;
    u32 alpha_size;
} pal3_image_asset_t;

typedef struct pal3_combat_asset {
    pal3_pack_t pack;
    const pal3_combat_info_disk_t *info;
    const pal3_combat_actor_disk_t *actors;
    const pal3_combat_skill_disk_t *skills;
    const pal3_game_item_disk_t *items;
    const pal3_combat_effect_disk_t *effects;
    const pal3_combat_effect_sfx_disk_t *effect_sfx;
    const pal3_combat_effect_group_disk_t *effect_groups;
    const pal3_combat_effect_visual_group_disk_t *effect_visual_groups;
    const pal3_combat_effect_visual_object_disk_t *effect_visual_objects;
    const pal3_combat_effect_visual_task_disk_t *effect_visual_tasks;
    const pal3_combat_effect_visual_texture_disk_t *effect_visual_textures;
    const u16 *effect_visual_pixels;
    const u8 *effect_visual_alpha;
    const pal3_combat_formation_disk_t *formation;
    const u32 *level_experience;
    const char *strings;
    u32 actor_count;
    u32 skill_count;
    u32 item_count;
    u32 effect_count;
    u32 effect_sfx_count;
    u32 effect_group_count;
    u32 effect_visual_group_count;
    u32 effect_visual_object_count;
    u32 effect_visual_task_count;
    u32 effect_visual_texture_count;
    u32 effect_visual_pixel_count;
    u32 effect_visual_alpha_size;
    u32 level_count;
    u32 strings_size;
} pal3_combat_asset_t;

typedef struct pal3_asset_bundle {
    pal3_manifest_asset_t manifest;
    pal3_scene_asset_t scene;
    pal3_actor_asset_t actor;
    pal3_script_asset_t script_slots[PAL3_SCRIPT_SLOT_COUNT];
    pal3_script_asset_t *script;
    u8 script_slot_used[PAL3_SCRIPT_SLOT_COUNT];
    pal3_font_asset_t font;
    pal3_combat_asset_t combat;
    pal3_actor_asset_t actor_clip_cache[
        PAL3_ACTOR_CLIP_CACHE_CAPACITY
    ];
#ifdef H1PAL3_NATIVE
    pal3_shared_texture_t actor_textures[PAL3_ACTOR_CLIP_CACHE_CAPACITY + 1u];
#endif
    const pal3_manifest_entry_disk_t *actor_clip_entries[
        PAL3_ACTOR_CLIP_CACHE_CAPACITY
    ];
    u8 actor_clip_pinned[PAL3_ACTOR_CLIP_CACHE_CAPACITY];
#if PAL3_ACTOR_LOD
    u8 actor_lod_cursor;
    u32 actor_lod_swaps,actor_lod_saved_bytes,actor_lod_failures;
#endif
    pal3_image_asset_t portraits[PAL3_PORTRAIT_CACHE_CAPACITY];
    char portrait_names[
        PAL3_PORTRAIT_CACHE_CAPACITY
    ][PAL3_PORTRAIT_NAME_CAPACITY];
    u8 portrait_slot_used[PAL3_PORTRAIT_CACHE_CAPACITY];
    u8 portrait_next_slot;
    char current_scene[8];
    char current_subscene[8];
    u8 combat_scene_loaded;
#if PAL3_DEFER_COMBO_DATA
    /* A valid compact core owns no original combo extension payloads. */
    u8 combat_extensions_deferred;
#endif
} pal3_asset_bundle_t;

#if PAL3_ACTOR_LOD
/* One atomic clip replacement; a missing/invalid sidecar retains the old clip. */
int pal3_asset_actor_lod_replace(pal3_asset_bundle_t *bundle,u32 slot,u8 level);
void pal3_asset_actor_lod_pump(void (*pump)(void *),void *context);
void pal3_asset_actor_lod_bounds(const pal3_actor_asset_t *actor,s32 low[3],s32 high[3]);
#endif

const pal3_actor_asset_t *pal3_asset_find_actor_clip(
    const pal3_asset_bundle_t *bundle,
    u16 actor_id,
    const char *action
);
const pal3_actor_asset_t *pal3_asset_default_actor_clip(
    const pal3_asset_bundle_t *bundle, u16 actor_id
);
const pal3_actor_asset_t *pal3_asset_find_npc_actor(
    const pal3_asset_bundle_t *bundle, u16 role_id
);
u32 pal3_asset_max_actor_vertices(
    const pal3_asset_bundle_t *bundle
);
const pal3_image_asset_t *pal3_asset_find_portrait(
    const pal3_asset_bundle_t *bundle,
    const char *name
);
const pal3_combat_actor_disk_t *pal3_asset_find_combat_actor(
    const pal3_asset_bundle_t *bundle, u32 actor_id
);
const pal3_combat_skill_disk_t *pal3_asset_find_combat_skill(
    const pal3_asset_bundle_t *bundle, u32 skill_id
);
const pal3_game_item_disk_t *pal3_asset_find_game_item(
    const pal3_asset_bundle_t *bundle, u32 item_id
);
const pal3_combat_effect_disk_t *pal3_asset_find_combat_effect(
    const pal3_asset_bundle_t *bundle, u32 action_id
);
const char *pal3_asset_find_effect_sfx_name(
    const pal3_asset_bundle_t *bundle, u32 effect_group_id
);
const pal3_combat_effect_group_disk_t *pal3_asset_find_effect_group(
    const pal3_asset_bundle_t *bundle, u32 effect_group_id
);
const pal3_combat_effect_visual_group_disk_t *
pal3_asset_find_effect_visual_group(
    const pal3_asset_bundle_t *bundle, u32 effect_group_id
);
const pal3_scene_object_animation_disk_t *
pal3_asset_find_object_animation(
    const pal3_scene_asset_t *scene, u16 object_id
);
const char *pal3_asset_combat_string(
    const pal3_asset_bundle_t *bundle, u32 offset
);
u8 pal3_asset_combat_level_for_experience(
    const pal3_asset_bundle_t *bundle, u32 experience
);

pal3_asset_result_t pal3_pack_load(
    pal3_pack_t *pack, const char *path, u32 expected_magic
);
int pal3_asset_open_file(const char *logical_path);
/* Native H1: selected resource installation, B when its manifest is present. */
char pal3_asset_resource_drive(void);
/* Bounded random access for independently checksummed performance frames.
 * The resource must not have an outer P3Z wrapper. Also works inside PAL3.PAK. */
int pal3_asset_read_slice(const char *logical_path, u32 offset,
                          void *output, u32 size, u32 *total_size);
void pal3_pack_unload(pal3_pack_t *pack);
/* Independently owned UI images, outside the evictable portrait cache. */
pal3_asset_result_t pal3_asset_load_image(
    const pal3_asset_bundle_t *bundle, pal3_image_asset_t *image,
    const char *relative_path
);
void pal3_asset_unload_image(pal3_image_asset_t *image);
pal3_asset_result_t pal3_asset_load_font(pal3_font_asset_t *font,const char *path);
void pal3_asset_unload_font(pal3_font_asset_t *font);
const pal3_pack_section_t *pal3_pack_find_section(
    const pal3_pack_t *pack, u32 type
);

pal3_asset_result_t pal3_asset_bundle_load_title(pal3_asset_bundle_t *bundle);
pal3_asset_result_t pal3_asset_bundle_prepare_gameplay(pal3_asset_bundle_t *bundle);
pal3_asset_result_t pal3_asset_bundle_load(pal3_asset_bundle_t *bundle);
#if PAL3_DEFER_COMBO_DATA
/* Transactional storage changes: failure preserves the currently valid pack.
 * Call only at startup or a battle boundary, without retained core pointers. */
pal3_asset_result_t pal3_asset_bundle_compact_combat(pal3_asset_bundle_t *bundle);
pal3_asset_result_t pal3_asset_bundle_ensure_combat_full(pal3_asset_bundle_t *bundle);
#endif
pal3_asset_result_t pal3_asset_bundle_switch_scene(
    pal3_asset_bundle_t *bundle,
    const char *scene_name,
    const char *subscene_name
);
pal3_asset_result_t pal3_asset_bundle_enter_combat_scene(
    pal3_asset_bundle_t *bundle, const char *scene_name
);
pal3_asset_result_t pal3_asset_bundle_load_actor_clips(
    pal3_asset_bundle_t *bundle, u16 actor_id
);
pal3_asset_result_t pal3_asset_bundle_load_actor_clip(
    pal3_asset_bundle_t *bundle,
    u16 actor_id,
    const char *action
);
void pal3_asset_bundle_unload_actor_clip(
    pal3_asset_bundle_t *bundle,
    u16 actor_id,
    const char *action
);
pal3_asset_result_t pal3_asset_bundle_load_portrait(
    pal3_asset_bundle_t *bundle, const char *name
);
pal3_asset_result_t pal3_asset_bundle_load_script(
    pal3_asset_bundle_t *bundle,
    const char *name,
    const pal3_script_asset_t **script
);
pal3_asset_result_t pal3_asset_bundle_exit_combat_scene(
    pal3_asset_bundle_t *bundle
);
u32 pal3_asset_scene_initializer(
    const pal3_asset_bundle_t *bundle
);
u32 pal3_asset_scene_navigation_hint(
    const pal3_asset_bundle_t *bundle
);

u32 pal3_asset_scene_maze_entrance(
    const pal3_asset_bundle_t *bundle
);
void pal3_asset_bundle_collect_scripts(
    pal3_asset_bundle_t *bundle,
    const struct pal3_sce_vm *vm
);
const pal3_script_rest_disk_t *pal3_asset_find_script_rest(
    const pal3_script_asset_t *script,
    const char *source_path
);
const pal3_script_shop_disk_t *pal3_asset_find_script_shop(
    const pal3_script_asset_t *script,
    const char *source_path
);
void pal3_asset_bundle_unload(pal3_asset_bundle_t *bundle);
const char *pal3_asset_result_text(pal3_asset_result_t result);
const char *pal3_asset_last_path(void);

#endif
