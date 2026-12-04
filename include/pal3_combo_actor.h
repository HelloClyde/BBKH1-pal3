#ifndef PAL3_COMBO_ACTOR_H
#define PAL3_COMBO_ACTOR_H

#include "pal3_asset.h"

#define PAL3_COMBO_ACTOR_SECTION 0x7001au
#define PAL3_COMBO_FRAME_TIME_SECTION 0x7001fu
#define PAL3_COMBO_ACTOR_MAX_VERTICES 2048u

typedef struct pal3_combo_actor_pose {
    const pal3_actor_asset_t *actor;
    s32 x_q16, y_q16, z_q16;
    s16 facing_x_q15, facing_z_q15;
    u32 frame;
    u32 next_frame, frame_fraction_q16;
    u32 clip_seconds_q16;
    u16 action;
    u8 alpha;
    signed char left_weapon, right_weapon;
    const s32 *weapon_matrices; /* Optional current right/left 3x4 matrices. */
} pal3_combo_actor_pose_t;

/* 1: original samples present; 0: no original track; -1: malformed/missing clip. */
int pal3_combo_actor_prepare(pal3_asset_bundle_t *assets, u16 combo_id);
int pal3_combo_actor_sample(const pal3_asset_bundle_t *assets, u16 combo_id,
                           u32 age_ticks, u16 actor_id, u8 formation,
                           pal3_combo_actor_pose_t *pose);
int pal3_combo_actor_mesh(const pal3_combo_actor_pose_t *pose,
                         pal3_actor_asset_t *mesh,pal3_actor_info_t *info,
                         pal3_vec3_disk_t *vertices,u32 capacity);

#endif
