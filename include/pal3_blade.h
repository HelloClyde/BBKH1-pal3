#ifndef PAL3_BLADE_H
#define PAL3_BLADE_H
#include "pal3_asset_format.h"
struct pal3_renderer;
struct pal3_game;
typedef struct pal3_blade_vertex {
    s32 x_q16, y_q16, z_q16;
    u32 argb;
} pal3_blade_vertex_t;
/* Retail blade.gbf: two-sided diffuse SRCALPHA/ONE, depth test, no depth write. */
void pal3_renderer_draw_blade_triangle(struct pal3_renderer *renderer,
    const pal3_scene_info_t *scene, const struct pal3_game *game,
    const pal3_blade_vertex_t vertices[3]);
#endif
