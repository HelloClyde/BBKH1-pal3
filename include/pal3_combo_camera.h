#ifndef PAL3_COMBO_CAMERA_H
#define PAL3_COMBO_CAMERA_H

#include "pal3_asset.h"

#define PAL3_COMBO_CAMERA_SECTION 0x70019u

typedef struct pal3_combo_camera_pose {
    s32 eye_x_q16, eye_y_q16, eye_z_q16;
    s16 right_x_q15, right_y_q15, right_z_q15;
    s16 up_x_q15, up_y_q15, up_z_q15;
    s16 forward_x_q15, forward_y_q15, forward_z_q15;
} pal3_combo_camera_pose_t;

/* 1: active sample, 0: absent/inactive, -1: invalid arguments or corrupt data.
 * Variant is the original selected enemy index 0..5. Age is the baked 30 Hz
 * sample index and clamps to the final frame. Output is unchanged on 0/-1. */
int pal3_combo_camera_sample(const pal3_asset_bundle_t *assets, u16 combo_id,
    u8 target_variant, u32 age_ticks, pal3_combo_camera_pose_t *pose);

#endif
