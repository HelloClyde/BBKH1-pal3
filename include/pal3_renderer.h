#ifndef PAL3_RENDERER_H
#define PAL3_RENDERER_H

#include "pal3_asset.h"
#include "pal3_game.h"
#include "pal3_input.h"
#include "pal3_menu.h"
#include "pal3_sce_vm.h"

typedef struct pal3_render_metrics {
    u32 map_ms;
    u32 actor_ms;
    u32 ui_ms;
    u32 dialog_ms;
    u32 aa_ms;
    u32 render_ms;
    u32 present_ms;
    u32 total_ms;
    u32 frame_count;
    u32 fps;
    u32 visible_triangles;
    u32 visible_sectors;
    u32 dialog_active;
    u32 aa_active;
} pal3_render_metrics_t;

typedef struct pal3_renderer {
    u16 *pixels;
    u16 *depth;
    void *actor_points;
    u32 actor_point_capacity;
    u8 bilinear_filter;
    u8 ui_reference;
    u8 reserved[2];
    u16 *map_pixels,*map_depth;
    u32 map_capacity;
    void *map_geometry;
    void *retail_data;
} pal3_renderer_t;

int pal3_renderer_init(
    pal3_renderer_t *renderer, u32 actor_vertex_capacity
);
void pal3_renderer_shutdown(pal3_renderer_t *renderer);
/* Call before replacing scene/save assets to release derived map data. */
void pal3_renderer_release_map_cache(pal3_renderer_t *renderer);
void pal3_renderer_prepare_combat_effects(pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,pal3_game_t *game);
#if PAL3_ACTOR_LOD
/* Run between logic and drawing, with the mutable asset owner. */
void pal3_renderer_update_actor_lod(pal3_asset_bundle_t *assets,const pal3_game_t *game,int force_full,int allow_streaming);
#endif
void pal3_renderer_render(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    const pal3_sce_vm_t *vm,
    const pal3_menu_t *menu,
    pal3_audio_t *audio,
    u32 animation_frame,
    const pal3_input_state_t *input,
    pal3_rotation_t rotation,
    u8 edge_aa,
    u8 bilinear_filter,
    pal3_render_metrics_t *metrics
);
/* Native-pixel frontend. Coverage blending preserves retail cloud/button glow. */
void pal3_renderer_front_image(pal3_renderer_t *renderer,
    const pal3_image_asset_t *image, u32 sx, u32 sy, u32 width, u32 height,
    s32 x, s32 y, u8 opacity, int circle_clip);
void pal3_renderer_front_outline(pal3_renderer_t *renderer,
    s32 x, s32 y, s32 width, s32 height, u16 color);
void pal3_renderer_front_text(pal3_renderer_t *renderer,
    const pal3_font_asset_t *font, const char *text, s32 x, s32 y, u16 color);
void pal3_renderer_front_movie(pal3_renderer_t *renderer, const pal3_movie_t *movie);
/* P3I texture atlas plus original mesh/frame sections; native UI coordinates. */
int pal3_renderer_front_model(pal3_renderer_t *renderer,
    const pal3_image_asset_t *model,s32 center_x,s32 center_y,u32 span,
    u32 yaw_q16,u32 frame_q8,int book);
int pal3_renderer_front_model_tilt(pal3_renderer_t *renderer,
    const pal3_image_asset_t *model,s32 center_x,s32 center_y,u32 span,
    u32 yaw_q16,s32 pitch_q16,u32 frame_q8,int book);
void pal3_renderer_front_subgame(pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets, const pal3_game_t *game,
    const pal3_sce_vm_t *vm);
void pal3_renderer_error(
    pal3_renderer_t *renderer,
    const char *error_text,
    const char *asset_path,
    const pal3_input_state_t *input
);
s32 pal3_renderer_pick_role(
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u16 screen_x,
    u16 screen_y
);
int pal3_renderer_pick_ground(
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u16 screen_x,
    u16 screen_y,
    s32 *nav_x,
    s32 *nav_z
);
const u16 *pal3_renderer_pixels(const pal3_renderer_t *renderer);

#endif
