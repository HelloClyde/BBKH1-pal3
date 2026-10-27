#ifndef PAL3_COMBO_WEAPON_H
#define PAL3_COMBO_WEAPON_H
#include "pal3_combo_actor.h"
#include "pal3_blade.h"
#define PAL3_COMBO_BONE_SECTION 0x7001bu
#define PAL3_COMBO_WEAPON_SECTION 0x7001cu
#define PAL3_COMBO_BLADE_POINT_SECTION 0x7001du
#define PAL3_COMBO_BLADE_HISTORY_SECTION 0x7001eu
#define PAL3_COMBO_WEAPON_MAX_VERTICES 512u
/* Load only the actual equipped appearance; 0 means no equipment definition. */
int pal3_combo_weapon_prepare(pal3_asset_bundle_t *assets, u32 item_id);
/* hand 0 = original tag_weapon1/right, 1 = tag_weapon2/left.
 * Temporary transformed mesh uses caller-owned storage. */
int pal3_combo_weapon_mesh(const pal3_asset_bundle_t *assets,
    const pal3_combo_actor_pose_t *pose, u16 actor_id, u32 item_id, u8 hand,
    pal3_actor_asset_t *mesh, pal3_actor_info_t *info,
    pal3_vec3_disk_t *vertices, u32 capacity);
int pal3_combo_weapon_trail(const pal3_asset_bundle_t *assets,u16 combo,u32 age,
    u16 actor,u8 formation,u32 item,u8 hand,u32 triangle,pal3_blade_vertex_t out[3]);
#endif
