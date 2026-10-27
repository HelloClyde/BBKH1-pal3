#ifndef PAL3_PERFORMANCE_RENDER_H
#define PAL3_PERFORMANCE_RENDER_H
#include "pal3_renderer.h"
/* Draw the original global stage effect once, before the combat HUD. */
int pal3_performance_draw(pal3_renderer_t *renderer,
                         const pal3_asset_bundle_t *assets,
                         const pal3_game_t *game);
#endif
