#ifndef PAL3_PERFORMANCE_RENDER_H
#define PAL3_PERFORMANCE_RENDER_H
#include "pal3_renderer.h"
#include "pal3_performance.h"
typedef struct pal3_effect_camera {
    s32 eye_q4[3],basis_q15[9];
    s32 focal,center_y;
} pal3_effect_camera_t;
void pal3_renderer_effect_quad(pal3_renderer_t *renderer,
    const pal3_effect_camera_t *camera,const pal3_performance_quad_t *quad,
    const pal3_performance_texture_t *texture,const u16 *pixels,const u8 *alpha);
/* Draw the original global stage effect once, before the combat HUD. */
int pal3_performance_draw(pal3_renderer_t *renderer,
                         const pal3_asset_bundle_t *assets,
                         const pal3_game_t *game);
#endif
