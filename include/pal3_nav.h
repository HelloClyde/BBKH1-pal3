#ifndef PAL3_NAV_H
#define PAL3_NAV_H

#include "pal3_asset.h"

typedef enum pal3_nav_result {
    PAL3_NAV_OK = 0,
    PAL3_NAV_OUTSIDE = 1,
    PAL3_NAV_BLOCKED = 2,
    PAL3_NAV_BAD_LAYER = 3
} pal3_nav_result_t;

pal3_nav_result_t pal3_nav_world_to_cell(
    const pal3_scene_asset_t *scene,
    u32 layer_index,
    s32 world_x_q16,
    s32 world_z_q16,
    u32 *cell_x,
    u32 *cell_z
);
pal3_nav_result_t pal3_nav_sample(
    const pal3_scene_asset_t *scene,
    u32 layer_index,
    s32 world_x_q16,
    s32 world_z_q16,
    s16 *height,
    u16 *distance_to_border
);

#endif
