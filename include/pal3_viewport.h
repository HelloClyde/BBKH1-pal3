#ifndef PAL3_VIEWPORT_H
#define PAL3_VIEWPORT_H
#include "pal3_asset_format.h"
#include "pal3_game.h"

#define PAL3_RETAIL_FOCAL_LENGTH (751 * (s32)PAL3_LOGICAL_HEIGHT / 240)
#define PAL3_LEGACY_FOCAL_LENGTH_MAX 400
/* Framing and rasterization must use the same projection, including old packs. */
static __inline__ s32 pal3_scene_focal_length(const pal3_scene_info_t *info)
{ return info->logical_width==PAL3_LOGICAL_WIDTH && info->logical_height==PAL3_LOGICAL_HEIGHT && info->focal_length>0
    ? info->focal_length : info->focal_length <= PAL3_LEGACY_FOCAL_LENGTH_MAX
    ? PAL3_RETAIL_FOCAL_LENGTH : info->focal_length; }
static __inline__ s32 pal3_camera_focal_length(
    const pal3_scene_info_t *info, const pal3_game_t *game)
{ return game && game->combat.active && game->combat.combo_pending!=1u &&
    game->combat.overview_focal_length ? game->combat.overview_focal_length
    : pal3_scene_focal_length(info); }
static __inline__ int pal3_camera_is_overview(const pal3_game_t *game)
{ return game && game->combat.active && game->combat.combo_pending!=1u &&
    game->combat.overview_focal_length; }
static __inline__ s32 pal3_camera_center_x(const pal3_game_t *game)
{ return pal3_camera_is_overview(game) ? game->combat.overview_center_x
    : (s32)PAL3_LOGICAL_WIDTH/2; }
static __inline__ s32 pal3_camera_center_y(
    const pal3_scene_info_t *info, const pal3_game_t *game)
{ return pal3_camera_is_overview(game) ? game->combat.overview_center_y
    : info->screen_center_y; }

/* The world is rasterized at native resolution. Original 4:3 menu artwork
 * uses an independent, aspect-preserving layout, with matching touch input. */
static __inline__ s32 pal3_ui_y(s32 y)
{ return y * (s32)PAL3_LOGICAL_HEIGHT / 240; }
static __inline__ s32 pal3_ui_x(s32 x)
{ return ((s32)PAL3_LOGICAL_WIDTH - 320 * (s32)PAL3_LOGICAL_HEIGHT / 240) / 2 + pal3_ui_y(x); }
static __inline__ s32 pal3_ui_reference_x(s32 x)
{ return ((x - pal3_ui_x(0) + 1) * 240 - 1) / (s32)PAL3_LOGICAL_HEIGHT; }
static __inline__ s32 pal3_ui_reference_y(s32 y)
{ return ((y + 1) * 240 - 1) / (s32)PAL3_LOGICAL_HEIGHT; }
#endif
