#include "bda_sdk.h"
#include "pal3_platform.h"
#include "pal3_renderer.h"
#include "pal3_performance_render.h"
#include "pal3_skill_visual.h"
#include "pal3_memory.h"
#include "pal3_diagnostics.h"
#include "pal3_nav.h"
#include "pal3_sword_menu.h"
#include "pal3_chest_menu.h"
#include "pal3_combo.h"
#include "pal3_combo_actor.h"
#include "pal3_combo_weapon.h"
#include "pal3_blade.h"
#include "pal3_viewport.h"
#include "pal3_game_ui.h"
#include "pal3_combat_ui.h"
#include "pal3_accel.h"
#include "pal3_ui_text.h"
#if defined(H1PAL3_NATIVE) && PAL3_RETAIL_SKI_HUD
#include "pal3_ski_ui_art.inc"
#endif
#include "pal3_actor_pose.h"
#if PAL3_ACTOR_LOD
static int pal3_camera_bounds_visible(const pal3_scene_info_t *,
    const pal3_game_t *,s32,s32,s32,s32,s32,s32,s32);
static void pal3_transform_batch(const pal3_game_t *,const pal3_accel_camera_t *,
    const pal3_accel_point_t *,pal3_accel_point_t *,u32);
#define PAL3_ACTOR_TEXTURE_OVERRIDE(actor) (actor)
#else
#define PAL3_ACTOR_TEXTURE_OVERRIDE(actor) ((actor)?(actor)->texture:0)
#endif

#define PAL3_FRAME_PIXELS (PAL3_LOGICAL_WIDTH * PAL3_LOGICAL_HEIGHT)
#define PAL3_FRAME_BYTES (PAL3_FRAME_PIXELS * 2u)
static u32 pal3_baked_skill_ticks(pal3_renderer_t *,const pal3_asset_bundle_t *,u32,u32);
static int pal3_draw_baked_skill(pal3_renderer_t *,const pal3_asset_bundle_t *,
    const pal3_game_t *,u32,u32,u32,s32,s32,s32);

/* Optional direct map target. The owned sample pair stays independent of the
 * native actor/UI framebuffer. Raster and pre-AA retain their native stride. */
#if defined(PAL3_DIRECT_MAP_BUFFER) && PAL3_DIRECT_MAP_BUFFER
#define PAL3_MAP_SAMPLE_STRIDE(width) PAL3_LOGICAL_WIDTH
#define PAL3_MAP_SAMPLE_PIXELS(width,height) PAL3_FRAME_PIXELS
#else
#define PAL3_MAP_SAMPLE_STRIDE(width) (width)
#define PAL3_MAP_SAMPLE_PIXELS(width,height) ((width)*(height))
#endif
static u8 pal3_world_planar;
static u8 pal3_retail_overlay_active;
#if defined(PAL3_MAP_OPAQUE_FLAGS) && PAL3_MAP_OPAQUE_FLAGS && (!defined(PAL3_MAP_TILED_TEXTURES) || !PAL3_MAP_TILED_TEXTURES)
#error Opacity-only maps require the validated map texture contract
#endif
#include "pal3_map_profile.inc"
#if defined(PAL3_NATIVE_MAP_DIRECT) && PAL3_NATIVE_MAP_DIRECT
volatile u32 pal3_native_map_direct_frames,pal3_native_map_cache_frames;
#endif
#if defined(PAL3_MAP_TILED_TEXTURES) && PAL3_MAP_TILED_TEXTURES
static const u16 *pal3_map_tiled_texture;
#if defined(PAL3_MAP_OPAQUE_FLAGS) && PAL3_MAP_OPAQUE_FLAGS
#if !defined(PAL3_MAP_RAW_OPAQUE) || !PAL3_MAP_RAW_OPAQUE || !defined(PAL3_MAP_RAW_RATIO) || PAL3_MAP_RAW_RATIO!=0
#error Opacity-only maps require the static always-raw opaque sampler
#endif
#if (defined(PAL3_RAW_RUNTIME_TEST) && PAL3_RAW_RUNTIME_TEST) || (defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE)
#error Opacity-only maps cannot use runtime or transposed tiled sampling
#endif
static u8 pal3_map_opaque_texture;
/* magic/version/builds/checked materials/avoided-copy high bytes. */
volatile u32 pal3_map_opacity_stats[5]={0x50334f46u,1u};
#endif
#if defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE
static const u16 *pal3_map_tiled_transposed;
/* magic/version/current bytes/high bytes/transposed triangles/normal
 * eligible triangles/successful builds/unavailable builds. */
volatile u32 pal3_tile_transpose_stats[8]={0x50335458u,1u};
#endif
#endif
static s32 pal3_view_width=PAL3_LOGICAL_WIDTH,pal3_view_height=PAL3_LOGICAL_HEIGHT;
static u8 pal3_aa_regions;
static u16 pal3_aa_left[PAL3_LOGICAL_HEIGHT],pal3_aa_right[PAL3_LOGICAL_HEIGHT];
static void pal3_aa_include(s32 left,s32 top,s32 right,s32 bottom)
{
    if(!pal3_aa_regions)return;
    left-=2;top-=2;right+=3;bottom+=3;
    if(left<0)left=0;
    if(top<0)top=0;
    if(right>(s32)PAL3_LOGICAL_WIDTH)right=PAL3_LOGICAL_WIDTH;
    if(bottom>(s32)PAL3_LOGICAL_HEIGHT)bottom=PAL3_LOGICAL_HEIGHT;
    if(left>=right)return;
    for(s32 y=top;y<bottom;++y){
        if(left<pal3_aa_left[y])pal3_aa_left[y]=(u16)left;
        if(right>pal3_aa_right[y])pal3_aa_right[y]=(u16)right;
    }
}
#ifdef H1PAL3_NATIVE
/* H1 has a larger code window: optimize raster loops for speed. */
#define PAL3_RENDER_HOT __attribute__((optimize("O3")))
#define PAL3_INPUT_HINT(h1, legacy) h1
#else
#define PAL3_RENDER_HOT __attribute__((optimize("Os")))
#define PAL3_INPUT_HINT(h1, legacy) legacy
#endif

#define PAL3_CAMERA_RIGHT_X_Q15 26554
#define PAL3_CAMERA_RIGHT_Y_Q15 0
#define PAL3_CAMERA_RIGHT_Z_Q15 (-19200)
#define PAL3_CAMERA_UP_X_Q15 (-7679)
#define PAL3_CAMERA_UP_Y_Q15 30033
#define PAL3_CAMERA_UP_Z_Q15 (-10620)
#define PAL3_CAMERA_FORWARD_X_Q15 (-17598)
#define PAL3_CAMERA_FORWARD_Y_Q15 (-13105)
#define PAL3_CAMERA_FORWARD_Z_Q15 (-24338)

typedef struct pal3_screen_point {
    s32 x;
    s32 y;
    s32 z;
    s32 valid;
} pal3_screen_point_t;

typedef struct pal3_raster_vertex {
    s32 x;
    s32 y;
    s32 z;
    s32 u;
    s32 v;
} pal3_raster_vertex_t;

typedef struct pal3_raster_edge {
    s32 x;
    s32 z;
    s32 u;
    s32 v;
    s32 dx;
    s32 dz;
    s32 du;
    s32 dv;
} pal3_raster_edge_t;

typedef void (*pal3_draw_span_function_t)(
    pal3_renderer_t *renderer,
    s32 y,
    const pal3_raster_edge_t *left,
    const pal3_raster_edge_t *right,
    const u16 *texture,
    u32 texture_size,
    u8 opacity
);

static s32 pal3_clamp(s32 value, s32 minimum, s32 maximum)
{
    if (value < minimum)
        return minimum;
    if (value > maximum)
        return maximum;
    return value;
}

static u16 pal3_rgb565(u32 red, u32 green, u32 blue)
{
    return (u16)(((red & 0xf8u) << 8) |
                 ((green & 0xfcu) << 3) |
                 (blue >> 3));
}

static void pal3_fill_rect(
    pal3_renderer_t *renderer,
    s32 x,
    s32 y,
    s32 width,
    s32 height,
    u16 color
)
{
    s32 x0, y0, x1, y1;
    s32 row;
    if (renderer->ui_reference) {
        x0 = x == 0 && width == 320 ? 0 : pal3_ui_x(x);
        x1 = x == 0 && width == 320 ? (s32)PAL3_LOGICAL_WIDTH : pal3_ui_x(x + width);
        y0 = pal3_ui_y(y); y1 = pal3_ui_y(y + height);
    } else { x0 = x; x1 = x + width; y0 = y; y1 = y + height; }
    x0 = pal3_clamp(x0, 0, PAL3_LOGICAL_WIDTH);
    x1 = pal3_clamp(x1, 0, PAL3_LOGICAL_WIDTH);
    y0 = pal3_clamp(y0, 0, PAL3_LOGICAL_HEIGHT);
    y1 = pal3_clamp(y1, 0, PAL3_LOGICAL_HEIGHT);
    for (row = y0; row < y1; ++row) {
        u16 *target =
            renderer->pixels + (u32)row * PAL3_LOGICAL_WIDTH;
        s32 column;
        for (column = x0; column < x1; ++column)
            target[column] = color;
    }
}

static void pal3_outline_rect(
    pal3_renderer_t *renderer,
    s32 x,
    s32 y,
    s32 width,
    s32 height,
    u16 color
)
{
    pal3_fill_rect(renderer, x, y, width, 2, color);
    pal3_fill_rect(renderer, x, y + height - 2, width, 2, color);
    pal3_fill_rect(renderer, x, y, 2, height, color);
    pal3_fill_rect(renderer, x + width - 2, y, 2, height, color);
}

static void pal3_draw_alpha8_region(pal3_renderer_t *r,const pal3_image_asset_t *im,
    u32 sx,u32 sy,u32 w,u32 h,s32 x,s32 y)
{
    s32 left=r->ui_reference?pal3_ui_x(x):x,top=r->ui_reference?pal3_ui_y(y):y;
    s32 right=r->ui_reference?pal3_ui_x(x+(s32)w):x+(s32)w;
    s32 bottom=r->ui_reference?pal3_ui_y(y+(s32)h):y+(s32)h;
    if(right<=left || bottom<=top)return;
    for(s32 dy=pal3_clamp(top,0,PAL3_LOGICAL_HEIGHT);dy<bottom && dy<(s32)PAL3_LOGICAL_HEIGHT;++dy){
        u32 iy=sy+(u32)(dy-top)*h/(u32)(bottom-top);
        for(s32 dx=pal3_clamp(left,0,PAL3_LOGICAL_WIDTH);dx<right && dx<(s32)PAL3_LOGICAL_WIDTH;++dx){
            u32 ix=sx+(u32)(dx-left)*w/(u32)(right-left);
            u32 a=im->alpha[iy*im->info->alpha_row_bytes+ix];
            if(!a)continue;
            u16 color=im->pixels[iy*im->info->width+ix],*dest=r->pixels+dy*PAL3_LOGICAL_WIDTH+dx;
            if(a==255u)*dest=color;
            else {u32 inv=255u-a,d=*dest;
                u32 red=((color>>11)*a+(d>>11)*inv+127u)/255u;
                u32 green=(((color>>5)&63u)*a+((d>>5)&63u)*inv+127u)/255u;
                u32 blue=((color&31u)*a+(d&31u)*inv+127u)/255u;
                *dest=(u16)((red<<11)|(green<<5)|blue);
            }
        }
    }
}

static void pal3_draw_image(
    pal3_renderer_t *renderer,
    const pal3_image_asset_t *image,
    s32 x,
    s32 y
)
{
    u32 row;
    if (!renderer || !image || !image->info ||
        !image->pixels || !image->alpha)
        return;
    if(image->info->flags&PAL3_IMAGE_FLAG_ALPHA8){
        pal3_draw_alpha8_region(renderer,image,0u,0u,image->info->width,image->info->height,x,y);return;
    }
    for (row = 0u; row < image->info->height; ++row) {
        u32 column;
        for (column = 0u;
             column < image->info->width;
             ++column) {
            u8 alpha = image->alpha[
                row * image->info->alpha_row_bytes +
                column / 8u
            ];
            s32 target_x;
            s32 target_y;
            if ((alpha & (1u << (7u - column % 8u))) == 0u)
                continue;
            target_x = x + (s32)column;
            target_y = y + (s32)row;
            if (renderer->ui_reference) {
                pal3_fill_rect(renderer, target_x, target_y, 1, 1,
                    image->pixels[row * image->info->width + column]);
                continue;
            }
            if (target_x >= 0 && target_y >= 0 &&
                target_x < (s32)PAL3_LOGICAL_WIDTH &&
                target_y < (s32)PAL3_LOGICAL_HEIGHT)
                renderer->pixels[
                    (u32)target_y * PAL3_LOGICAL_WIDTH +
                    (u32)target_x
                ] = image->pixels[
                    row * image->info->width + column
                ];
        }
    }
}

static void pal3_draw_image_region(
    pal3_renderer_t *renderer,
    const pal3_image_asset_t *image,
    u32 source_x,
    u32 source_y,
    u32 width,
    u32 height,
    s32 x,
    s32 y
)
{
    u32 row;
    if (!renderer || !image || !image->info ||
        !image->pixels || !image->alpha ||
        source_x >= image->info->width ||
        source_y >= image->info->height)
        return;
    if (width > image->info->width - source_x)
        width = image->info->width - source_x;
    if (height > image->info->height - source_y)
        height = image->info->height - source_y;
    if(image->info->flags&PAL3_IMAGE_FLAG_ALPHA8){
        pal3_draw_alpha8_region(renderer,image,source_x,source_y,width,height,x,y);return;
    }
    for (row = 0u; row < height; ++row) {
        u32 column;
        u32 image_y = source_y + row;
        for (column = 0u; column < width; ++column) {
            u32 image_x = source_x + column;
            u8 alpha = image->alpha[
                image_y * image->info->alpha_row_bytes +
                image_x / 8u
            ];
            s32 target_x;
            s32 target_y;
            if ((alpha & (1u << (7u - image_x % 8u))) == 0u)
                continue;
            target_x = x + (s32)column;
            target_y = y + (s32)row;
            if (renderer->ui_reference) {
                pal3_fill_rect(renderer, target_x, target_y, 1, 1,
                    image->pixels[image_y * image->info->width + image_x]);
                continue;
            }
            if (target_x >= 0 && target_y >= 0 &&
                target_x < (s32)PAL3_LOGICAL_WIDTH &&
                target_y < (s32)PAL3_LOGICAL_HEIGHT)
                renderer->pixels[
                    (u32)target_y * PAL3_LOGICAL_WIDTH +
                    (u32)target_x
                ] = image->pixels[
                    image_y * image->info->width + image_x
                ];
        }
    }
}

static u8 pal3_glyph_row(char character, u32 row)
{
    static const u8 digits[10][7] = {
        {14, 17, 19, 21, 25, 17, 14},
        {4, 12, 4, 4, 4, 4, 14},
        {14, 17, 1, 2, 4, 8, 31},
        {30, 1, 1, 14, 1, 1, 30},
        {2, 6, 10, 18, 31, 2, 2},
        {31, 16, 16, 30, 1, 1, 30},
        {14, 16, 16, 30, 17, 17, 14},
        {31, 1, 2, 4, 8, 8, 8},
        {14, 17, 17, 14, 17, 17, 14},
        {14, 17, 17, 15, 1, 1, 14},
    };
    static const u8 letters[26][7] = {
        {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30},
        {14,17,16,16,16,17,14}, {30,17,17,17,17,17,30},
        {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
        {14,17,16,23,17,17,15}, {17,17,17,31,17,17,17},
        {14,4,4,4,4,4,14}, {7,2,2,2,18,18,12},
        {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
        {17,27,21,21,17,17,17}, {17,25,21,19,17,17,17},
        {14,17,17,17,17,17,14}, {30,17,17,30,16,16,16},
        {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
        {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4},
        {17,17,17,17,17,17,14}, {17,17,17,17,17,10,4},
        {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},
        {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31},
    };
    if (row >= 7u)
        return 0u;
    if (character >= '0' && character <= '9')
        return digits[(u32)(character - '0')][row];
    if (character >= 'A' && character <= 'Z')
        return letters[(u32)(character - 'A')][row];
    if (character == '-')
        return row == 3u ? 31u : 0u;
    if (character == '+')
        return row == 3u ? 31u : row >= 1u && row <= 5u ? 4u : 0u;
    if (character == ':')
        return (row == 2u || row == 5u) ? 4u : 0u;
    if (character == '/')
        return (u8)(1u << (row < 5u ? row : 4u));
    if (character == '.')
        return row == 6u ? 4u : 0u;
    if (character == '>')
        return row == 1u ? 8u :
            row == 2u ? 4u :
            row == 3u ? 2u :
            row == 4u ? 4u :
            row == 5u ? 8u : 0u;
    return 0u;
}

static void pal3_draw_text(
    pal3_renderer_t *renderer,
    s32 x,
    s32 y,
    const char *text,
    u16 color
)
{
    while (text && *text) {
        u32 row;
        for (row = 0u; row < 7u; ++row) {
            u8 bits = pal3_glyph_row(*text, row);
            u32 column;
            for (column = 0u; column < 5u; ++column) {
                if (bits & (1u << (4u - column))) {
                    s32 px = x + (s32)column;
                    s32 py = y + (s32)row;
                    if (renderer->ui_reference) {
                        pal3_fill_rect(renderer, px, py, 1, 1, color);
                        continue;
                    }
                    if (px >= 0 && py >= 0 &&
                        px < (s32)PAL3_LOGICAL_WIDTH &&
                        py < (s32)PAL3_LOGICAL_HEIGHT)
                        renderer->pixels[
                            (u32)py * PAL3_LOGICAL_WIDTH + (u32)px
                        ] = color;
                }
            }
        }
        x += 6;
        ++text;
    }
}

static const u8 *pal3_font_glyph_bitmap(
    const pal3_font_asset_t *font, u32 codepoint
)
{
    u32 low = 0u;
    u32 high;
    if (!font || !font->info || !font->glyphs || !font->bitmaps)
        return 0;
    high = font->glyph_count;
    while (low < high) {
        u32 middle = low + (high - low) / 2u;
        u32 candidate = font->glyphs[middle].codepoint;
        if (candidate < codepoint)
            low = middle + 1u;
        else
            high = middle;
    }
    if (low >= font->glyph_count ||
        font->glyphs[low].codepoint != codepoint)
        return 0;
    return font->bitmaps + font->glyphs[low].bitmap_offset;
}

static void pal3_draw_font_glyph(
    pal3_renderer_t *renderer,
    const pal3_font_asset_t *font,
    s32 x,
    s32 y,
    u32 codepoint,
    u16 color
)
{
    const u8 *bitmap = pal3_font_glyph_bitmap(font, codepoint);
    u32 row;
    if (!bitmap) {
        pal3_outline_rect(
            renderer,
            x,
            y + 1,
            (s32)font->info->glyph_width,
            (s32)font->info->glyph_height - 2,
            color
        );
        return;
    }
    for (row = 0u; row < font->info->glyph_height; ++row) {
        u32 column;
        for (column = 0u;
             column < font->info->glyph_width;
             ++column) {
            u32 coverage;
            s32 px;
            s32 py;
            if(font->info->reserved&PAL3_FONT_ALPHA4) {
                u8 pair=bitmap[row*font->info->row_bytes+column/2u];
                coverage=column&1u ? pair&15u:pair>>4;
            } else {
                u8 bits=bitmap[row*font->info->row_bytes+column/8u];
                coverage=bits&(1u<<(7u-column%8u)) ? 15u:0u;
            }
            if(!coverage)continue;
            px = x + (s32)column;
            py = y + (s32)row;
            if (renderer->ui_reference) {
                pal3_fill_rect(renderer, px, py, 1, 1, color);
                continue;
            }
            if (px >= 0 && py >= 0 &&
                px < (s32)PAL3_LOGICAL_WIDTH &&
                py < (s32)PAL3_LOGICAL_HEIGHT)
            {
                u16 *dest=&renderer->pixels[(u32)py*PAL3_LOGICAL_WIDTH+(u32)px];
                if(coverage==15u)*dest=color;
                else {
                    u32 inv=15u-coverage;
                    u32 red=(((color>>11)*coverage+(*dest>>11)*inv+7u)/15u);
                    u32 green=((((color>>5)&63u)*coverage+((*dest>>5)&63u)*inv+7u)/15u);
                    u32 blue=(((color&31u)*coverage+(*dest&31u)*inv+7u)/15u);
                    *dest=(u16)((red<<11)|(green<<5)|blue);
                }
            }
        }
    }
}

static u32 pal3_utf8_next(
    const char **cursor
)
{
    const u8 *text = (const u8 *)*cursor;
    u32 codepoint;
    if (text[0] < 0x80u) {
        *cursor += 1;
        return text[0];
    }
    if ((text[0] & 0xe0u) == 0xc0u &&
        (text[1] & 0xc0u) == 0x80u) {
        codepoint =
            ((u32)(text[0] & 0x1fu) << 6) |
            (u32)(text[1] & 0x3fu);
        *cursor += 2;
        return codepoint >= 0x80u ? codepoint : 0xfffdu;
    }
    if ((text[0] & 0xf0u) == 0xe0u &&
        (text[1] & 0xc0u) == 0x80u &&
        (text[2] & 0xc0u) == 0x80u) {
        codepoint =
            ((u32)(text[0] & 0x0fu) << 12) |
            ((u32)(text[1] & 0x3fu) << 6) |
            (u32)(text[2] & 0x3fu);
        *cursor += 3;
        return codepoint >= 0x800u ? codepoint : 0xfffdu;
    }
    if ((text[0] & 0xf8u) == 0xf0u &&
        (text[1] & 0xc0u) == 0x80u &&
        (text[2] & 0xc0u) == 0x80u &&
        (text[3] & 0xc0u) == 0x80u) {
        codepoint =
            ((u32)(text[0] & 0x07u) << 18) |
            ((u32)(text[1] & 0x3fu) << 12) |
            ((u32)(text[2] & 0x3fu) << 6) |
            (u32)(text[3] & 0x3fu);
        *cursor += 4;
        return codepoint >= 0x10000u &&
            codepoint <= 0x10ffffu
            ? codepoint : 0xfffdu;
    }
    *cursor += 1;
    return 0xfffdu;
}

static void pal3_draw_utf8_line(
    pal3_renderer_t *renderer,
    const pal3_font_asset_t *font,
    const char *text,
    s32 x,
    s32 y,
    u16 color
)
{
    while (renderer && font && font->info &&
           text && *text) {
        u32 codepoint = pal3_utf8_next(&text);
        if (codepoint < 0x80u && !(font->info->reserved&PAL3_FONT_ALPHA4)) {
            char ascii[2];
            ascii[0] = (char)codepoint;
            ascii[1] = '\0';
            pal3_draw_text(renderer, x, y, ascii, color);
            x += 6;
        } else {
            pal3_draw_font_glyph(
                renderer, font, x, y, codepoint, color
            );
            x += codepoint<128u ? (s32)(font->info->glyph_width+1u)/2:(s32)font->info->glyph_width;
        }
    }
}

static void pal3_draw_dialog_text(
    pal3_renderer_t *renderer,
    const pal3_font_asset_t *font,
    const char *text,
    s32 left,
    s32 top,
    s32 right,
    s32 bottom
)
{
    s32 x = left;
    s32 y = top;
    u16 color = 0xffffu;
    while (text && *text && y < bottom) {
        u32 codepoint;
        s32 advance;
        if (text[0] == '\\' && text[1] == 'i') {
            color = 0x07ffu;
            text += 2;
            continue;
        }
        if (text[0] == '\\' && text[1] == 'r') {
            color = 0xffffu;
            text += 2;
            continue;
        }
        if (text[0] == '\\' && text[1] == 'n') {
            text += 2;
            x = left;
            y += (s32)font->info->glyph_height;
            continue;
        }
        if (*text == '\r' || *text == '\n') {
            if (*text == '\r' && text[1] == '\n')
                ++text;
            ++text;
            x = left;
            y += (s32)font->info->glyph_height;
            continue;
        }
        codepoint = pal3_utf8_next(&text);
        advance = codepoint < 0x80u
            ? 6 : (s32)font->info->glyph_width;
        if (x + advance > right) {
            x = left;
            y += (s32)font->info->glyph_height;
            if (y >= bottom)
                break;
        }
        if (codepoint < 0x80u) {
            char character[2];
            character[0] = (char)codepoint;
            character[1] = '\0';
            pal3_draw_text(renderer, x, y + 4, character, color);
        } else {
            pal3_draw_font_glyph(
                renderer, font, x, y, codepoint, color
            );
        }
        x += advance;
    }
}

static void pal3_draw_dialog_selection(
    pal3_renderer_t *renderer,
    const pal3_font_asset_t *font,
    const pal3_sce_vm_t *vm
)
{
    u32 first = pal3_sce_vm_selection_first(vm);
    u32 row;
    pal3_fill_rect(renderer, 35, 36, 250, 176, 0x0841u);
    pal3_outline_rect(renderer, 35, 36, 250, 176, 0xbdf7u);
    for (row = 0u;
         row < PAL3_SCE_SELECTION_VISIBLE &&
         first + row < vm->dialog_option_count;
         ++row) {
        u32 index = first + row;
        s32 y = (s32)PAL3_SCE_SELECTION_TOP +
            (s32)row * PAL3_SCE_SELECTION_ROW_HEIGHT;
        u16 color = index == vm->dialog_selection_index
            ? 0xffe0u : 0xbdf7u;
        if (index == vm->dialog_selection_index)
            pal3_fill_rect(
                renderer,
                PAL3_SCE_SELECTION_LEFT,
                y,
                PAL3_SCE_SELECTION_RIGHT -
                    PAL3_SCE_SELECTION_LEFT,
                PAL3_SCE_SELECTION_ROW_HEIGHT - 4,
                0x2104u
            );
        pal3_outline_rect(
            renderer,
            PAL3_SCE_SELECTION_LEFT,
            y,
            PAL3_SCE_SELECTION_RIGHT -
                PAL3_SCE_SELECTION_LEFT,
            PAL3_SCE_SELECTION_ROW_HEIGHT - 4,
            color
        );
        pal3_draw_dialog_text(
            renderer,
            font,
            pal3_sce_vm_selection_text(vm, index),
            PAL3_SCE_SELECTION_LEFT + 8,
            y + 6,
            PAL3_SCE_SELECTION_RIGHT - 8,
            y + PAL3_SCE_SELECTION_ROW_HEIGHT - 6
        );
    }
}

static void pal3_draw_world_map(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    const pal3_sce_vm_t *vm
)
{
    const pal3_image_asset_t *background =
        pal3_asset_find_portrait(assets, "BIGMAP");
    const pal3_font_asset_t *font = &assets->font;
    u32 count = pal3_game_world_map_selectable_count(game);
    u32 first = pal3_sce_vm_world_map_first(vm, game);
    u32 ordinal = 0u;
    u32 region;
    pal3_fill_rect(renderer, 0, 0, 320, 240, 0x0821u);
    if (background)
        pal3_draw_image(renderer, background, -32, 0);
    pal3_fill_rect(
        renderer,
        PAL3_SCE_WORLD_MAP_PANEL_LEFT - 4,
        0,
        324 - PAL3_SCE_WORLD_MAP_PANEL_LEFT,
        240,
        0x0841u
    );
    pal3_outline_rect(
        renderer,
        PAL3_SCE_WORLD_MAP_PANEL_LEFT - 4,
        0,
        324 - PAL3_SCE_WORLD_MAP_PANEL_LEFT,
        240,
        0xbdf7u
    );
    pal3_draw_utf8_line(
        renderer, font, "大地图",
        PAL3_SCE_WORLD_MAP_PANEL_LEFT + 3, 8, 0xffe0u
    );
    pal3_fill_rect(renderer, 244, 4, 72, 25, 0x2104u);
    pal3_outline_rect(renderer, 244, 4, 72, 25, 0x07ffu);
    pal3_draw_utf8_line(
        renderer, font, "关闭", 264, 8, 0xffffu
    );
    if (count == 0u) {
        pal3_draw_utf8_line(
            renderer, font, "大地图尚未开启",
            PAL3_SCE_WORLD_MAP_PANEL_LEFT + 3, 66, 0xffffu
        );
        pal3_draw_text(
            renderer,
            PAL3_SCE_WORLD_MAP_PANEL_LEFT + 3,
            92,
            PAL3_INPUT_HINT("Z/X:BACK", "A/B:BACK"),
            0xbdf7u
        );
        return;
    }
    for (region = 0u;
         region < PAL3_WORLD_MAP_REGION_COUNT;
         ++region) {
        s32 y;
        u16 color;
        if (pal3_game_world_map_region_get(game, region) != 2u)
            continue;
        if (ordinal < first) {
            ++ordinal;
            continue;
        }
        if (ordinal >= first + PAL3_SCE_WORLD_MAP_VISIBLE)
            break;
        y = (s32)PAL3_SCE_WORLD_MAP_ROW_TOP +
            (s32)(ordinal - first) *
                PAL3_SCE_WORLD_MAP_ROW_HEIGHT;
        color = region == vm->world_map_selection
            ? 0xffe0u : 0xbdf7u;
        if (region == vm->world_map_selection)
            pal3_fill_rect(
                renderer,
                PAL3_SCE_WORLD_MAP_PANEL_LEFT,
                y,
                142,
                PAL3_SCE_WORLD_MAP_ROW_HEIGHT - 3,
                0x2104u
            );
        pal3_outline_rect(
            renderer,
            PAL3_SCE_WORLD_MAP_PANEL_LEFT,
            y,
            142,
            PAL3_SCE_WORLD_MAP_ROW_HEIGHT - 3,
            color
        );
        pal3_draw_utf8_line(
            renderer,
            font,
            pal3_sce_vm_world_map_region_name(region),
            PAL3_SCE_WORLD_MAP_PANEL_LEFT + 7,
            y + 5,
            color
        );
        ++ordinal;
    }
    if (first != 0u)
        pal3_draw_text(renderer, 306, 32, "^", 0x07ffu);
    if (first + PAL3_SCE_WORLD_MAP_VISIBLE < count)
        pal3_draw_text(renderer, 306, 229, "v", 0x07ffu);
}

static void pal3_append_u32(char *buffer, u32 *offset, u32 value)
{
    char reverse[10];
    u32 count = 0u;
    do {
        reverse[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0u);
    while (count != 0u)
        buffer[(*offset)++] = reverse[--count];
}

static void pal3_draw_metric(
    pal3_renderer_t *renderer,
    s32 x,
    s32 y,
    const char *label,
    u32 value
)
{
    char line[32];
    u32 offset = 0u;
    while (*label)
        line[offset++] = *label++;
    pal3_append_u32(line, &offset, value);
    line[offset] = '\0';
    pal3_draw_text(renderer, x, y, line, 0xffffu);
}

static void pal3_draw_metric_color(
    pal3_renderer_t *renderer,
    s32 x,
    s32 y,
    const char *label,
    u32 value,
    u16 color
)
{
    char line[32];
    u32 offset = 0u;
    while (*label)
        line[offset++] = *label++;
    pal3_append_u32(line, &offset, value);
    line[offset] = '\0';
    pal3_draw_text(renderer, x, y, line, color);
}

static void pal3_draw_fps(
    pal3_renderer_t *renderer, u32 fps
)
{
    pal3_fill_rect(renderer, 2, 2, 46, 11, 0x0001u);
    if (fps == 0u)
        pal3_draw_text(renderer, 4, 4, "FPS:--", 0xffe0u);
    else
        pal3_draw_metric_color(
            renderer, 4, 4, "FPS:", fps, 0xffe0u
        );
}

static void pal3_draw_line(
    pal3_renderer_t *renderer,
    s32 x0,
    s32 y0,
    s32 x1,
    s32 y1,
    u16 color
)
{
    s32 dx = x1 >= x0 ? x1 - x0 : x0 - x1;
    s32 sx = x0 < x1 ? 1 : -1;
    s32 dy = y1 >= y0 ? y0 - y1 : y1 - y0;
    s32 sy = y0 < y1 ? 1 : -1;
    s32 error = dx + dy;
    for (;;) {
        pal3_fill_rect(renderer, x0, y0, 1, 1, color);
        if (x0 == x1 && y0 == y1)
            break;
        {
            s32 twice_error = error * 2;
            if (twice_error >= dy) {
                error += dy;
                x0 += sx;
            }
            if (twice_error <= dx) {
                error += dx;
                y0 += sy;
            }
        }
    }
}

static void pal3_draw_retail_encamp(pal3_renderer_t *,const pal3_asset_bundle_t *,const pal3_game_t *,const pal3_sce_vm_t *);

static void pal3_draw_retail_kill_fly(pal3_renderer_t *,const pal3_asset_bundle_t *,const pal3_sce_vm_t *);

static void pal3_draw_shop(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    const pal3_sce_vm_t *vm
)
{
    const pal3_font_asset_t *font = &assets->font;
    u32 count = pal3_sce_vm_shop_item_count(
        vm, assets, game
    );
    u32 first = pal3_sce_vm_shop_first(vm, assets, game);
    u32 row;
    const char *merchant = vm->shop && vm->shop_script
        ? (const char *)(
            vm->shop_script->constants +
            vm->shop->merchant_name_offset
        )
        : "";
    pal3_fill_rect(renderer, 0, 0, 320, 240, 0x0821u);
    pal3_outline_rect(renderer, 3, 3, 314, 234, 0x07ffu);
    pal3_draw_utf8_line(
        renderer, font, merchant, 10, 9, 0xffe0u
    );
    pal3_draw_utf8_line(
        renderer, font, "金钱", 190, 9, 0xffffu
    );
    pal3_draw_metric(renderer, 240, 13, "", game->money);

    pal3_fill_rect(
        renderer, 8, 36, 97, 28,
        vm->shop_mode == PAL3_SCE_SHOP_BUY ? 0x2104u : 0x0841u
    );
    pal3_outline_rect(
        renderer, 8, 36, 97, 28,
        vm->shop_mode == PAL3_SCE_SHOP_BUY ? 0xffe0u : 0x7befu
    );
    pal3_draw_utf8_line(
        renderer, font, "买入", 39, 42,
        vm->shop_mode == PAL3_SCE_SHOP_BUY ? 0xffe0u : 0xbdf7u
    );
    pal3_fill_rect(
        renderer, 111, 36, 97, 28,
        vm->shop_mode == PAL3_SCE_SHOP_SELL ? 0x2104u : 0x0841u
    );
    pal3_outline_rect(
        renderer, 111, 36, 97, 28,
        vm->shop_mode == PAL3_SCE_SHOP_SELL ? 0xffe0u : 0x7befu
    );
    pal3_draw_utf8_line(
        renderer, font, "卖出", 142, 42,
        vm->shop_mode == PAL3_SCE_SHOP_SELL ? 0xffe0u : 0xbdf7u
    );
    pal3_fill_rect(
        renderer, 214, 36, 98, 28,
        vm->shop_mode == PAL3_SCE_SHOP_TALK ? 0x2104u : 0x0841u
    );
    pal3_outline_rect(
        renderer, 214, 36, 98, 28,
        vm->shop_mode == PAL3_SCE_SHOP_TALK ? 0xffe0u : 0x7befu
    );
    pal3_draw_utf8_line(
        renderer, font, "交谈", 246, 42,
        vm->shop_mode == PAL3_SCE_SHOP_TALK ? 0xffe0u : 0xbdf7u
    );

    for (row = 0u;
         row < PAL3_SCE_SHOP_VISIBLE && first + row < count;
         ++row) {
        u32 index = first + row;
        u32 item_id = pal3_sce_vm_shop_item_id(
            vm, assets, game, index
        );
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(assets, item_id);
        const char *name = item
            ? pal3_asset_combat_string(
                assets, item->name_offset
            )
            : "";
        u32 price = item && item->price > 0
            ? (u32)item->price : 0u;
        s32 y = (s32)PAL3_SCE_SHOP_ROW_TOP +
            (s32)row * PAL3_SCE_SHOP_ROW_HEIGHT;
        u16 color = index == vm->shop_selection
            ? 0xffe0u : 0xbdf7u;
        if (vm->shop_mode == PAL3_SCE_SHOP_SELL) {
            price /= 2u;
            if (price == 0u && item)
                price = 1u;
        }
        if (index == vm->shop_selection)
            pal3_fill_rect(
                renderer, 8, y, 262,
                PAL3_SCE_SHOP_ROW_HEIGHT - 2,
                0x2104u
            );
        pal3_outline_rect(
            renderer, 8, y, 262,
            PAL3_SCE_SHOP_ROW_HEIGHT - 2, color
        );
        pal3_draw_utf8_line(
            renderer, font, name, 14, y + 3, color
        );
        pal3_draw_metric(
            renderer, 168, y + 7, "", price
        );
        pal3_draw_utf8_line(
            renderer, font, "持有", 218, y + 3, 0x7befu
        );
        pal3_draw_metric(
            renderer, 256, y + 7, "",
            pal3_game_inventory_count(game, item_id)
        );
    }
    if (vm->shop_mode == PAL3_SCE_SHOP_TALK) {
        pal3_draw_utf8_line(
            renderer, font, "与掌柜交谈", 109, 113, 0xffffu
        );
    } else if (count == 0u) {
        pal3_draw_utf8_line(
            renderer, font, "没有可卖物品",
            82, 113, 0xbdf7u
        );
    }
    if (first != 0u)
        pal3_draw_text(renderer, 292, 78, "^", 0x07ffu);
    if (first + PAL3_SCE_SHOP_VISIBLE < count)
        pal3_draw_text(renderer, 292, 169, "v", 0x07ffu);
    pal3_outline_rect(renderer, 8, 198, 156, 34, 0x07ffu);
    pal3_draw_utf8_line(
        renderer, font,
        vm->shop_mode == PAL3_SCE_SHOP_BUY ? "购买" :
        vm->shop_mode == PAL3_SCE_SHOP_SELL ? "出售" : "交谈",
        66, 207, 0xffffu
    );
    pal3_outline_rect(renderer, 168, 198, 144, 34, 0x7befu);
    pal3_draw_utf8_line(
        renderer, font, "离开", 216, 207, 0xbdf7u
    );
    if (vm->shop_status[0] != '\0')
        pal3_draw_utf8_line(
            renderer, font, vm->shop_status,
            100, 20, 0x07ffu
        );
}

static int pal3_draw_retail_appraise(pal3_renderer_t *,const pal3_asset_bundle_t *,const pal3_sce_vm_t *);
static void pal3_draw_retail_trade(pal3_renderer_t *,const pal3_asset_bundle_t *,const pal3_game_t *,const pal3_sce_vm_t *);
static void pal3_draw_subgame(pal3_renderer_t *r,const pal3_asset_bundle_t *a,
    const pal3_game_t *g,const pal3_sce_vm_t *v)
{
    if(v->subgame==PAL3_SCE_SUBGAME_APPRAISE)pal3_draw_retail_appraise(r,a,v);
    else pal3_draw_retail_trade(r,a,g,v);
}

static void pal3_clear_scene(pal3_renderer_t *renderer,
    const pal3_scene_asset_t *scene)
{
    int black=scene && scene->scn_info;
    u32 y;
    for (y = 0u; y < (u32)pal3_view_height; ++y) {
        u32 red = 32u + y * 44u / (u32)pal3_view_height;
        u32 green = 68u + y * 64u / (u32)pal3_view_height;
        u32 blue = 108u + y * 42u / (u32)pal3_view_height;
        u16 color = black ? 0u : pal3_rgb565(red, green, blue);
        u32 offset = y * PAL3_LOGICAL_WIDTH;
#if defined(__mips__) && defined(H1PAL3_NATIVE)
        pal3_accel_clear(renderer->pixels+offset,renderer->depth+offset,color,(u32)pal3_view_width);
#else
        u32 x;
        for(x=0;x<(u32)pal3_view_width;++x){renderer->pixels[offset+x]=color;renderer->depth[offset+x]=0xffffu;}
#endif
    }
}

static void pal3_clear(pal3_renderer_t *renderer)
{
    pal3_clear_scene(renderer,0);
}

static void pal3_swap_vertex(
    pal3_raster_vertex_t *first, pal3_raster_vertex_t *second
)
{
    pal3_raster_vertex_t temporary = *first;
    *first = *second;
    *second = temporary;
}

#ifdef H1PAL3_NATIVE
#include "pal3_raster_div.inc"
static __inline__ __attribute__((always_inline)) s32 pal3_raster_div(s32 value,s32 divisor)
{
    if(!value)return 0;
    if(divisor==1)return value;
    if((u32)(divisor-2)<=1022u) {
        u32 sign=(u32)(value>>31),magnitude=((u32)value^sign)-sign;
        u32 quotient=(u32)(((unsigned long long)magnitude*pal3_raster_recip[divisor])>>32);
        quotient+=(magnitude-quotient*(u32)divisor)>=(u32)divisor;
        return (s32)((quotient^sign)-sign);
    }
    return value/divisor;
}
#else
#define pal3_raster_div(value,divisor) ((value)/(divisor))
#endif

static int pal3_setup_edge(
    pal3_raster_edge_t *edge,
    const pal3_raster_vertex_t *first,
    const pal3_raster_vertex_t *second,
    s32 start_y
)
{
    s32 height = second->y - first->y;
    s32 offset;
    if (height <= 0)
        return 0;
    edge->dx = pal3_raster_div((second->x - first->x) * 65536,height);
    edge->dz = pal3_raster_div((second->z - first->z) * 65536,height);
    edge->du = pal3_raster_div((second->u - first->u) * 65536,height);
    edge->dv = pal3_raster_div((second->v - first->v) * 65536,height);
    offset = start_y - first->y;
    edge->x = first->x * 65536 + edge->dx * offset;
    edge->z = first->z * 65536 + edge->dz * offset;
    edge->u = first->u * 65536 + edge->du * offset;
    edge->v = first->v * 65536 + edge->dv * offset;
    return 1;
}

static __inline__ u16 __attribute__((always_inline))
pal3_rgb565_average(u16 first, u16 second)
{
#if defined(PAL3_AA_PACKED) && PAL3_AA_PACKED
    return (u16)((first&second)+(((first^second)&0xf7deu)>>1));
#else
    return (u16)(
        ((first & 0xf7deu) >> 1) +
        ((second & 0xf7deu) >> 1) +
        (first & second & 0x0821u)
    );
#endif
}

static __inline__ u16 __attribute__((always_inline))
pal3_rgb565_lerp_q2(u16 first, u16 second, u32 fraction)
{
    u16 middle = pal3_rgb565_average(first, second);
    if (fraction == 0u)
        return first;
    if (fraction == 2u)
        return middle;
    return pal3_rgb565_average(
        fraction == 1u ? first : second,
        middle
    );
}

static __inline__ u16 __attribute__((always_inline))
pal3_texture_sample_bilinear(
    const u16 *texture, u32 texture_size, s32 u, s32 v
)
{
    /* Normalized UVs address texel centres at (i+.5)/size. */
    u=(s32)((u32)u-(1u<<(15u+PAL3_UV_FRACTION_BITS)));
    v=(s32)((u32)v-(1u<<(15u+PAL3_UV_FRACTION_BITS)));
    u32 mask = texture_size - 1u;
    u32 texture_u =
        ((u32)(u >> (16 + PAL3_UV_FRACTION_BITS))) & mask;
    u32 texture_v =
        ((u32)(v >> (16 + PAL3_UV_FRACTION_BITS))) & mask;
    u32 fraction_u =
        ((u32)(u >> (14 + PAL3_UV_FRACTION_BITS))) & 3u;
    u32 fraction_v =
        ((u32)(v >> (14 + PAL3_UV_FRACTION_BITS))) & 3u;
    u32 next_u = (texture_u + 1u) & mask;
    u32 next_v = (texture_v + 1u) & mask;
    u16 top_left = texture[texture_v * texture_size + texture_u];
    u16 top_right;
    u16 bottom_left;
    u16 bottom_right;
    u16 top;
    u16 bottom;

    if (top_left == PAL3_ALPHA_KEY_RGB565 || texture_size == 1u)
        return top_left;
    top_right = texture[texture_v * texture_size + next_u];
    bottom_left = texture[next_v * texture_size + texture_u];
    bottom_right = texture[next_v * texture_size + next_u];
    if (top_right == PAL3_ALPHA_KEY_RGB565)
        top_right = top_left;
    if (bottom_left == PAL3_ALPHA_KEY_RGB565)
        bottom_left = top_left;
    if (bottom_right == PAL3_ALPHA_KEY_RGB565)
        bottom_right = top_left;
    top = pal3_rgb565_lerp_q2(top_left, top_right, fraction_u);
    bottom = pal3_rgb565_lerp_q2(
        bottom_left, bottom_right, fraction_u
    );
    return pal3_rgb565_lerp_q2(top, bottom, fraction_v);
}

static __inline__ __attribute__((always_inline)) void pal3_draw_span_nearest(
    pal3_renderer_t *renderer,
    s32 y,
    const pal3_raster_edge_t *left,
    const pal3_raster_edge_t *right,
    const u16 *texture,
    u32 texture_size,
    u8 opacity
)
{
    static const u8 dither[16] = {
        0u, 8u, 2u, 10u,
        12u, 4u, 14u, 6u,
        3u, 11u, 1u, 9u,
        15u, 7u, 13u, 5u,
    };
    u32 mask = texture_size - 1u;
    s32 x0 = left->x >> 16;
    s32 x1 = right->x >> 16;
    s32 z = left->z;
    s32 u = left->u;
    s32 v = left->v;
    s32 width;
    s32 dz;
    s32 du;
    s32 dv;
    s32 x;
    if (y < 0 || y >= pal3_view_height || x1 <= x0)
        return;
    width = x1 - x0;
    dz = pal3_raster_div(right->z - left->z,width);
    du = pal3_raster_div(right->u - left->u,width);
    dv = pal3_raster_div(right->v - left->v,width);
    if (x0 < 0) {
        s32 skip = -x0;
        z += dz * skip;
        u += du * skip;
        v += dv * skip;
        x0 = 0;
    }
    if (x1 > pal3_view_width)
        x1 = pal3_view_width;
#ifdef H1PAL3_NATIVE
    /* Common map/actor textures: keep pointers in registers, reject depth
     * before calculating a texel address, and fold the row multiply into a
     * bitfield. This preserves every texel and the original strict Z test. */
    if(opacity==255u && (texture_size==128u || texture_size==256u
#if PAL3_ACTOR_LOD
        || texture_size==64u || texture_size==32u
#endif
    )) {
        u16 *out=renderer->pixels+(u32)y*PAL3_LOGICAL_WIDTH+(u32)x0;
        u16 *depth_buffer=renderer->depth+(u32)y*PAL3_LOGICAL_WIDTH+(u32)x0;
        const u16 *end=depth_buffer+(x1-x0);
#if PAL3_ACTOR_LOD
        if(texture_size==64u || texture_size==32u) {
            u32 mask=texture_size-1u,row_mask=mask*texture_size;
            u32 row_shift=texture_size==64u?15u:16u;
            while(depth_buffer<end) {
                u32 d=(u32)(z>>16);
                if(d<*depth_buffer) {
                    u32 at=(((u32)u>>21)&mask)|(((u32)v>>row_shift)&row_mask);
                    u16 color=texture[at];
                    if(color!=PAL3_ALPHA_KEY_RGB565){*out=color;*depth_buffer=(u16)d;}
                }
                ++out;++depth_buffer;z+=dz;u+=du;v+=dv;
            }
        } else
#endif
        if(texture_size==128u) {
            while(depth_buffer<end) {
                u32 d=(u32)(z>>16);
                if(d<*depth_buffer) {
                    u32 at=(((u32)u>>21)&127u)|(((u32)v>>14)&16256u);
                    u16 color=texture[at];
                    if(color!=PAL3_ALPHA_KEY_RGB565){*out=color;*depth_buffer=(u16)d;}
                }
                ++out;++depth_buffer;z+=dz;u+=du;v+=dv;
            }
        } else {
            while(depth_buffer<end) {
                u32 d=(u32)(z>>16);
                if(d<*depth_buffer) {
                    u32 at=(((u32)u>>21)&255u)|(((u32)v>>13)&65280u);
                    u16 color=texture[at];
                    if(color!=PAL3_ALPHA_KEY_RGB565){*out=color;*depth_buffer=(u16)d;}
                }
                ++out;++depth_buffer;z+=dz;u+=du;v+=dv;
            }
        }
        return;
    }
#endif
    for (x = x0; x < x1; ++x) {
        u32 target = (u32)y * PAL3_LOGICAL_WIDTH + (u32)x;
        u32 depth = (u32)(z >> 16);
        if (depth < renderer->depth[target] &&
            opacity != 0u &&
            (
                opacity == 255u ||
                (u32)dither[
                    ((u32)y & 3u) * 4u + ((u32)x & 3u)
                ] * 16u + 8u < opacity
            )) {
            u32 texture_u = ((u32)(u >>
                (16 + PAL3_UV_FRACTION_BITS))) & mask;
            u32 texture_v = ((u32)(v >>
                (16 + PAL3_UV_FRACTION_BITS))) & mask;
            u16 color = texture[
                texture_v * texture_size + texture_u
            ];
            if (color != PAL3_ALPHA_KEY_RGB565) {
                renderer->pixels[target] = color;
                renderer->depth[target] = (u16)depth;
            }
        }
        z += dz;
        u += du;
        v += dv;
    }
}

static void PAL3_RENDER_HOT pal3_draw_span_bilinear(
    pal3_renderer_t *renderer,
    s32 y,
    const pal3_raster_edge_t *left,
    const pal3_raster_edge_t *right,
    const u16 *texture,
    u32 texture_size,
    u8 opacity
)
{
    static const u8 dither[16] = {
        0u, 8u, 2u, 10u,
        12u, 4u, 14u, 6u,
        3u, 11u, 1u, 9u,
        15u, 7u, 13u, 5u,
    };
    s32 x0 = left->x >> 16;
    s32 x1 = right->x >> 16;
    s32 z = left->z;
    s32 u = left->u;
    s32 v = left->v;
    s32 width;
    s32 dz;
    s32 du;
    s32 dv;
    s32 x;
    if (y < 0 || y >= pal3_view_height || x1 <= x0)
        return;
    width = x1 - x0;
    dz = (right->z - left->z) / width;
    du = (right->u - left->u) / width;
    dv = (right->v - left->v) / width;
    if (x0 < 0) {
        s32 skip = -x0;
        z += dz * skip;
        u += du * skip;
        v += dv * skip;
        x0 = 0;
    }
    if (x1 > pal3_view_width)
        x1 = pal3_view_width;
    for (x = x0; x < x1; ++x) {
        u32 target = (u32)y * PAL3_LOGICAL_WIDTH + (u32)x;
        u32 depth = (u32)(z >> 16);
        if (depth < renderer->depth[target] &&
            opacity != 0u &&
            (
                opacity == 255u ||
                (u32)dither[
                    ((u32)y & 3u) * 4u + ((u32)x & 3u)
                ] * 16u + 8u < opacity
            )) {
            u16 color = pal3_texture_sample_bilinear(
                texture, texture_size, u, v
            );
            if (color != PAL3_ALPHA_KEY_RGB565) {
                renderer->pixels[target] = color;
                renderer->depth[target] = (u16)depth;
            }
        }
        z += dz;
        u += du;
        v += dv;
    }
}

static void PAL3_RENDER_HOT pal3_raster_half(
    pal3_renderer_t *renderer,
    s32 start_y,
    s32 end_y,
    pal3_raster_edge_t *left,
    pal3_raster_edge_t *right,
    const u16 *texture,
    u32 texture_size,
    u8 opacity,
    pal3_draw_span_function_t draw_span
)
{
    u32 map_profile_start=P3_MP_SCOPE_NOW();
    s32 y;
    if (start_y < 0) {
        s32 skip = -start_y;
        left->x += left->dx * skip;
        left->z += left->dz * skip;
        left->u += left->du * skip;
        left->v += left->dv * skip;
        right->x += right->dx * skip;
        right->z += right->dz * skip;
        right->u += right->du * skip;
        right->v += right->dv * skip;
        start_y = 0;
    }
    if (end_y > pal3_view_height)
        end_y = pal3_view_height;
    for (y = start_y; y < end_y; ++y) {
        if(draw_span==pal3_draw_span_nearest)pal3_draw_span_nearest(
            renderer, y, left, right, texture, texture_size,opacity);
        else draw_span(
            renderer, y, left, right, texture, texture_size,
            opacity
        );
        left->x += left->dx;
        left->z += left->dz;
        left->u += left->du;
        left->v += left->dv;
        right->x += right->dx;
        right->z += right->dz;
        right->u += right->du;
        right->v += right->dv;
    }
    P3_MP_ADD(P3_MP_SCAN,map_profile_start);
}

static void PAL3_RENDER_HOT pal3_plane_half(pal3_renderer_t *renderer,
    s32 start,s32 end,s32 left,s32 right,s32 left_step,s32 right_step,
    const s32 base[3],const s32 dx[3],const s32 dy[3],s32 origin_y,
    const u16 *texture,u32 texture_size)
{
    u32 map_profile_start=P3_MP_SCOPE_NOW();
    s32 y;
    const u32 sx0=(u32)dx[0],sx1=(u32)dx[1],sx2=(u32)dx[2];
    const u32 sy0=(u32)dy[0],sy1=(u32)dy[1],sy2=(u32)dy[2];
    u32 mask=texture_size-1u,row_shift=texture_size==64u ? 15u:texture_size==128u ? 14u:13u;
    u32 row_mask=mask*(texture_size);
    u32 row_z,row_u,row_v;
    if(start<0){left=(s32)((u32)left-(u32)left_step*(u32)start);
        right=(s32)((u32)right-(u32)right_step*(u32)start);start=0;}
    if(end>pal3_view_height)end=pal3_view_height;
    row_z=(u32)base[0]+sy0*(u32)(start-origin_y);
    row_u=(u32)base[1]+sy1*(u32)(start-origin_y);
    row_v=(u32)base[2]+sy2*(u32)(start-origin_y);
    for(y=start;y<end;++y) {
        s32 x0=left>>16,x1=right>>16;
        if(x0<0)x0=0;
        if(x1>pal3_view_width)x1=pal3_view_width;
        if(x0<x1) {
            u32 z=row_z+sx0*(u32)x0,u=row_u+sx1*(u32)x0;
            u32 v=row_v+sx2*(u32)x0,count=(u32)(x1-x0),index;
            u16 *pixels=renderer->pixels+(u32)y*PAL3_LOGICAL_WIDTH+(u32)x0;
            u16 *depth=renderer->depth+(u32)y*PAL3_LOGICAL_WIDTH+(u32)x0;
            #pragma GCC unroll 4
            for(index=0;index<count;++index) {
                u32 d=(u32)((s32)z>>16);
                if(d<depth[index]) {
                    u16 color=texture[((u>>21)&mask)|((v>>row_shift)&row_mask)];
                    if(color!=PAL3_ALPHA_KEY_RGB565){pixels[index]=color;depth[index]=(u16)d;}
                }
                z+=sx0;u+=sx1;v+=sx2;
            }
        }
        left=(s32)((u32)left+(u32)left_step);right=(s32)((u32)right+(u32)right_step);
        row_z+=sy0;row_u+=sy1;row_v+=sy2;
    }
    P3_MP_ADD(P3_MP_LINEAR,map_profile_start);
}

#if defined(PAL3_MAP_TILED_TEXTURES) && PAL3_MAP_TILED_TEXTURES
static void PAL3_RENDER_HOT pal3_plane_half_tiled(pal3_renderer_t *renderer,
    s32 start,s32 end,s32 left,s32 right,s32 left_step,s32 right_step,
    const s32 base[3],const s32 dx[3],const s32 dy[3],s32 origin_y,
    const u16 *texture,u32 texture_size)
{
    u32 map_profile_start=P3_MP_SCOPE_NOW();
    s32 y;
    const u32 sx0=(u32)dx[0],sx1=(u32)dx[1],sx2=(u32)dx[2];
    const u32 sy0=(u32)dy[0],sy1=(u32)dy[1],sy2=(u32)dy[2];
    u32 mask=texture_size-1u,row_shift=texture_size==64u ? 15u:texture_size==128u ? 14u:13u;
    u32 tile_u_mask=(mask&~7u)<<3,tile_v_mask=(mask&~7u)*texture_size;
    u32 row_z,row_u,row_v;
    if(start<0){left=(s32)((u32)left-(u32)left_step*(u32)start);
        right=(s32)((u32)right-(u32)right_step*(u32)start);start=0;}
    if(end>pal3_view_height)end=pal3_view_height;
    row_z=(u32)base[0]+sy0*(u32)(start-origin_y);
    row_u=(u32)base[1]+sy1*(u32)(start-origin_y);
    row_v=(u32)base[2]+sy2*(u32)(start-origin_y);
    for(y=start;y<end;++y) {
        s32 x0=left>>16,x1=right>>16;
        if(x0<0)x0=0;
        if(x1>pal3_view_width)x1=pal3_view_width;
        if(x0<x1) {
            u32 z=row_z+sx0*(u32)x0,u=row_u+sx1*(u32)x0;
            u32 v=row_v+sx2*(u32)x0,count=(u32)(x1-x0),index;
            u16 *pixels=renderer->pixels+(u32)y*PAL3_LOGICAL_WIDTH+(u32)x0;
            u16 *depth=renderer->depth+(u32)y*PAL3_LOGICAL_WIDTH+(u32)x0;
            #pragma GCC unroll 4
            for(index=0;index<count;++index) {
                u32 d=(u32)((s32)z>>16);
                if(d<depth[index]) {
                    u16 color=texture[((u>>21)&7u)|((u>>18)&tile_u_mask)|((v>>18)&56u)|((v>>row_shift)&tile_v_mask)];
                    /* Both tiled mip levels were verified opaque once. */
                    pixels[index]=color;depth[index]=(u16)d;
                }
                z+=sx0;u+=sx1;v+=sx2;
            }
        }
        left=(s32)((u32)left+(u32)left_step);right=(s32)((u32)right+(u32)right_step);
        row_z+=sy0;row_u+=sy1;row_v+=sy2;
    }
    P3_MP_ADD(P3_MP_TILED,map_profile_start);
}

#endif

#if defined(PAL3_TILE_UV_ACCUM) && PAL3_TILE_UV_ACCUM
#include "pal3_tile_uv_half.inc"
#endif

#if defined(PAL3_MAP_RAW_OPAQUE) && PAL3_MAP_RAW_OPAQUE
#if !defined(PAL3_MAP_TILED_TEXTURES) || !PAL3_MAP_TILED_TEXTURES
#error Raw opaque sampling requires the checked tiled opacity contract
#endif
#if defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE
#error Raw opaque and transposed cache experiments are separate
#endif
#ifndef PAL3_MAP_RAW_RATIO
#define PAL3_MAP_RAW_RATIO 2u
#endif
#if PAL3_MAP_RAW_RATIO!=0 && PAL3_MAP_RAW_RATIO!=1 && PAL3_MAP_RAW_RATIO!=2 && PAL3_MAP_RAW_RATIO!=4 && PAL3_MAP_RAW_RATIO!=8
#error Raw opaque ratio must be 0, 1, 2, 4 or 8
#endif
volatile u32 pal3_raw_opaque_stats[4]={0x50335257u,1u};
#if defined(PAL3_RAW_RUNTIME_TEST) && PAL3_RAW_RUNTIME_TEST
#include "pal3_raw_runtime_test.inc"
#endif
#include "pal3_raw_opaque_half.inc"
#if defined(PAL3_COLOR_ID_PREFIX) && PAL3_COLOR_ID_PREFIX
#include "pal3_color_id_prefix.inc"
#endif
#endif

#if defined(__mips__) && defined(PAL3_MXU_RASTER) && PAL3_MXU_RASTER
#ifndef PAL3_MXU_RASTER_MIN_SPAN
#define PAL3_MXU_RASTER_MIN_SPAN 64u
#endif
volatile u32 pal3_mxu_raster_stats[6]={0x50334d52u,1u};
#if defined(PAL3_MXU_RASTER_VERIFY) && PAL3_MXU_RASTER_VERIFY
volatile u32 pal3_mxu_raster_verify[16]={0x50334d56u,0u,0u,0xffffffffu};
#endif
#include "pal3_mxu_tiled_half.inc"
#endif
#if defined(PAL3_COMMUTE_ORDER) && PAL3_COMMUTE_ORDER
#include "pal3_commute_half.inc"
#define PAL3_MAP_HALF(renderer,draw,...) pal3_commute_submit(renderer,draw,__VA_ARGS__)
#else
#define PAL3_MAP_HALF(renderer,draw,...) draw(renderer,__VA_ARGS__)
#endif
static int __attribute__((noinline,optimize("Os"))) pal3_plane_triangle(pal3_renderer_t *renderer,
    const pal3_raster_vertex_t *a,const pal3_raster_vertex_t *b,const pal3_raster_vertex_t *c,
    const u16 *texture,u32 texture_size,s32 area)
{
    __typeof__(pal3_plane_half) *draw_half=pal3_plane_half;
#if defined(PAL3_MAP_RAW_OPAQUE) && PAL3_MAP_RAW_OPAQUE
    const u16 *canonical_texture=texture;
#endif
#if defined(PAL3_MAP_TILED_TEXTURES) && PAL3_MAP_TILED_TEXTURES
    if(pal3_map_tiled_texture){draw_half=pal3_plane_half_tiled;texture=pal3_map_tiled_texture;}
#if defined(PAL3_TILE_UV_ACCUM) && PAL3_TILE_UV_ACCUM
    if(pal3_map_tiled_texture && (texture_size==64u || texture_size==128u))
#if defined(PAL3_TILE_UV_SPECIALIZE) && PAL3_TILE_UV_SPECIALIZE
        draw_half=texture_size==64u ? pal3_plane_half_tiled_uv64:pal3_plane_half_tiled_uv128;
#else
        draw_half=pal3_plane_half_tiled_uv;
#endif
#endif
#if defined(__mips__) && defined(PAL3_MXU_RASTER) && PAL3_MXU_RASTER
    if(pal3_map_tiled_texture){
        s32 lo=a->x,hi=a->x;if(b->x<lo)lo=b->x;if(c->x<lo)lo=c->x;
        if(b->x>hi)hi=b->x;if(c->x>hi)hi=c->x;
        if(hi-lo>=(s32)PAL3_MXU_RASTER_MIN_SPAN
#if defined(PAL3_MXU_RASTER_VERIFY) && PAL3_MXU_RASTER_VERIFY
            && !pal3_mxu_raster_verify[2]
#endif
        )draw_half=pal3_plane_half_tiled_mxu;
    }
#endif
#endif
    s32 dx[3],dy[3],base[3],attr0[3]={a->z,a->u,a->v};
    s32 attr1[3]={b->z,b->u,b->v},attr2[3]={c->z,c->u,c->v};
    s32 x1=b->x-a->x,x2=c->x-a->x,y1=b->y-a->y,y2=c->y-a->y;
    u32 divisor=area<0 ? 0u-(u32)area:(u32)area;
    u32 reciprocal=0x80000000u/divisor,index;
    s32 long_step,left,right,short_step;
    u32 small=(u32)(x1+4096)<=8192u && (u32)(x2+4096)<=8192u &&
        (u32)(y1+4096)<=8192u && (u32)(y2+4096)<=8192u;
    if(!reciprocal)return 0;
    for(index=0;index<3;++index) {
        long long first=(long long)attr1[index]-attr0[index],second=(long long)attr2[index]-attr0[index];
        long long nx,ny,gx,gy;
        if(small && first>=-65535 && first<=65535 && second>=-65535 && second<=65535){
            nx=(s32)first*y2-(s32)second*y1;ny=(s32)second*x1-(s32)first*x2;
        }else{nx=first*y2-second*y1;ny=second*x1-first*x2;}
        if(area<0){nx=-nx;ny=-ny;}
        if(nx<-2147483647LL || nx>2147483647LL || ny<-2147483647LL || ny>2147483647LL)return 0;
        gx=(nx*reciprocal)>>15;gy=(ny*reciprocal)>>15;
        if(gx<-2147483647LL || gx>2147483647LL || gy<-2147483647LL || gy>2147483647LL)return 0;
        dx[index]=(s32)gx;dy[index]=(s32)gy;
        base[index]=(s32)((u32)attr0[index]*65536u-(u32)dx[index]*(u32)a->x);
    }
#if defined(PAL3_MAP_RAW_OPAQUE) && PAL3_MAP_RAW_OPAQUE
    if(
#if defined(PAL3_MAP_OPAQUE_FLAGS) && PAL3_MAP_OPAQUE_FLAGS
       pal3_map_opaque_texture
#else
       pal3_map_tiled_texture
#endif
       && (texture_size==64u || texture_size==128u)){
        u32 use_raw=1u;
#if defined(PAL3_RAW_RUNTIME_TEST) && PAL3_RAW_RUNTIME_TEST
        if(!pal3_raw_runtime_initialized)pal3_raw_runtime_load();
        use_raw=pal3_raw_runtime_mode!=0u;
        if(pal3_raw_runtime_mode==2u){
            u32 du=dx[1]<0?0u-(u32)dx[1]:(u32)dx[1];
            u32 dv=dx[2]<0?0u-(u32)dx[2]:(u32)dx[2];
            use_raw=du/2u>=dv;
        }
#elif PAL3_MAP_RAW_RATIO!=0
        u32 du=dx[1]<0?0u-(u32)dx[1]:(u32)dx[1];
        u32 dv=dx[2]<0?0u-(u32)dx[2]:(u32)dx[2];
        use_raw=du/PAL3_MAP_RAW_RATIO>=dv;
#endif
        if(use_raw){
            draw_half=texture_size==64u?pal3_plane_half_raw64:pal3_plane_half_raw128;
#if defined(PAL3_COLOR_ID_PREFIX) && PAL3_COLOR_ID_PREFIX
            if(pal3_color_id_owns(renderer))draw_half=pal3_color_id_half;
#endif
            texture=canonical_texture;++pal3_raw_opaque_stats[2];
        }
        else ++pal3_raw_opaque_stats[3];
    }
#endif
#if defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE
    if(pal3_map_tiled_texture && pal3_map_tiled_transposed){
        u32 du=dx[1]<0?0u-(u32)dx[1]:(u32)dx[1];
        u32 dv=dx[2]<0?0u-(u32)dx[2]:(u32)dx[2];
        if(dv>du){
            s32 temp=dx[1];dx[1]=dx[2];dx[2]=temp;
            temp=dy[1];dy[1]=dy[2];dy[2]=temp;
            temp=base[1];base[1]=base[2];base[2]=temp;
            texture=pal3_map_tiled_transposed;++pal3_tile_transpose_stats[4];
        }else ++pal3_tile_transpose_stats[5];
    }
#endif
#if defined(PAL3_COLOR_ID_PREFIX) && PAL3_COLOR_ID_PREFIX
    if(draw_half!=pal3_color_id_half)pal3_color_id_barrier(renderer);
#endif
    long_step=pal3_raster_div((c->x-a->x)*65536,y2);
    if(y1>0) {
        short_step=pal3_raster_div((b->x-a->x)*65536,y1);
        left=right=a->x*65536;
        PAL3_MAP_HALF(renderer,draw_half,a->y,b->y,left,right,area>0 ? long_step:short_step,
            area>0 ? short_step:long_step,base,dx,dy,a->y,texture,texture_size);
    }
    if(c->y>b->y) {
        short_step=pal3_raster_div((c->x-b->x)*65536,c->y-b->y);
        left=(s32)((u32)a->x*65536u+(u32)long_step*(u32)y1);right=b->x*65536;
        PAL3_MAP_HALF(renderer,draw_half,b->y,c->y,area>0 ? left:right,area>0 ? right:left,
            area>0 ? long_step:short_step,area>0 ? short_step:long_step,
            base,dx,dy,a->y,texture,texture_size);
    }
    return 1;
}

static void PAL3_RENDER_HOT pal3_draw_triangle(
    pal3_renderer_t *renderer,
    pal3_raster_vertex_t first,
    pal3_raster_vertex_t second,
    pal3_raster_vertex_t third,
    const u16 *texture,
    u32 texture_size,
    u8 opacity
)
{
    pal3_raster_edge_t long_edge;
    pal3_raster_edge_t short_edge;
    pal3_draw_span_function_t draw_span = renderer->bilinear_filter
        ? pal3_draw_span_bilinear : pal3_draw_span_nearest;
    s32 cross_value;
    int long_is_left;
    if ((first.x < 0 && second.x < 0 && third.x < 0) ||
        (first.x >= pal3_view_width &&
         second.x >= pal3_view_width &&
         third.x >= pal3_view_width) ||
        (first.y < 0 && second.y < 0 && third.y < 0) ||
        (first.y >= pal3_view_height &&
         second.y >= pal3_view_height &&
         third.y >= pal3_view_height))
        return;
    if (second.y < first.y)
        pal3_swap_vertex(&first, &second);
    if (third.y < first.y)
        pal3_swap_vertex(&first, &third);
    if (third.y < second.y)
        pal3_swap_vertex(&second, &third);
    if (first.y == third.y)
        return;
    cross_value =
        (second.x - first.x) * (third.y - first.y) -
        (third.x - first.x) * (second.y - first.y);
    if (cross_value == 0)
        return;
    if(pal3_world_planar && !renderer->bilinear_filter && opacity==255u &&
        (texture_size==64u || texture_size==128u || texture_size==256u) &&
        pal3_plane_triangle(renderer,&first,&second,&third,texture,texture_size,cross_value)){
        return;
    }
#if defined(PAL3_COLOR_ID_PREFIX) && PAL3_COLOR_ID_PREFIX
    pal3_color_id_barrier(renderer);
#endif
#if defined(PAL3_COMMUTE_ORDER) && PAL3_COMMUTE_ORDER
    /* Non-planar, blended and filtered draws form an original-order barrier. */
    pal3_commute_flush();
#endif
    long_is_left = cross_value > 0;
    if (!pal3_setup_edge(&long_edge, &first, &third, first.y))
        return;
    if (first.y < second.y &&
        pal3_setup_edge(&short_edge, &first, &second, first.y)) {
        if (long_is_left)
            pal3_raster_half(
                renderer, first.y, second.y,
                &long_edge, &short_edge, texture, texture_size,
                opacity, draw_span
            );
        else
            pal3_raster_half(
                renderer, first.y, second.y,
                &short_edge, &long_edge, texture, texture_size,
                opacity, draw_span
            );
    }
    if (second.y < third.y &&
        pal3_setup_edge(&short_edge, &second, &third, second.y)) {
        s32 offset=second.y-first.y;
        long_edge.x=(s32)((u32)first.x*65536u+(u32)long_edge.dx*(u32)offset);
        long_edge.z=(s32)((u32)first.z*65536u+(u32)long_edge.dz*(u32)offset);
        long_edge.u=(s32)((u32)first.u*65536u+(u32)long_edge.du*(u32)offset);
        long_edge.v=(s32)((u32)first.v*65536u+(u32)long_edge.dv*(u32)offset);
        if (long_is_left)
            pal3_raster_half(
                renderer, second.y, third.y,
                &long_edge, &short_edge, texture, texture_size,
                opacity, draw_span
            );
        else
            pal3_raster_half(
                renderer, second.y, third.y,
                &short_edge, &long_edge, texture, texture_size,
                opacity, draw_span
            );
    }
}

static __inline__ void __attribute__((always_inline))
pal3_edge_aa_pair(
    u16 *pixels,const u16 *depth,u32 first,u32 second,u16 a,u16 b
)
{
    u16 middle;
    u32 da,db,near,far;
    s32 contrast;
#if !defined(PAL3_AA_PACKED) || !PAL3_AA_PACKED
    da=depth[first];db=depth[second];
    if(da==65535u && db==65535u)return;
#endif
    contrast=(s32)((a>>11)+((a>>5)&63u)+(a&31u))-
        (s32)((b>>11)+((b>>5)&63u)+(b&31u));
    if(contrast>-12 && contrast<12)return;
#if defined(PAL3_AA_PACKED) && PAL3_AA_PACKED
    da=depth[first];db=depth[second];
    if(da==65535u && db==65535u)return;
#endif
    near=da<db?da:db;far=da<db?db:da;
    middle=pal3_rgb565_average(a,b);
#if defined(PAL3_AA_PACKED) && PAL3_AA_PACKED
    /* Two independent RGB565 lanes; the mask removes every channel's low
     * bit before shifting, so neither channel nor halfword carries leak. */
    u32 pair=(u32)a|((u32)b<<16),mid=(u32)middle|((u32)middle<<16);
    u32 quarters=(pair&mid)+(((pair^mid)&0xf7def7deu)>>1);
    if(far==65535u || far-near>(near>>3)+8u){
        if(da<db)pixels[first]=(u16)quarters;
        else pixels[second]=(u16)(quarters>>16);
    }else{pixels[first]=(u16)quarters;pixels[second]=(u16)(quarters>>16);}
#else
    if(far==65535u || far-near>(near>>3)+8u){
        /* Quarter coverage on the nearer surface preserves thin silhouettes. */
        if(da<db)pixels[first]=pal3_rgb565_average(a,middle);
        else pixels[second]=pal3_rgb565_average(b,middle);
    }else{
        /* Same surface: smooth a high-contrast texture edge symmetrically. */
        pixels[first]=pal3_rgb565_average(a,middle);
        pixels[second]=pal3_rgb565_average(b,middle);
    }
#endif
}

/* One pair per two pixels, with fixed horizontal/vertical directions.
 * High-contrast texture edges and silhouettes share this bounded pass. There
 * is no temporal alternation, full-size scratch buffer or extra geometry. */
static void PAL3_RENDER_HOT __attribute__((noinline))
pal3_apply_edge_aa(pal3_renderer_t *renderer,u32 phase)
{
    u16 *pixels=renderer->pixels;const u16 *depth=renderer->depth;
    u32 x,y;(void)phase;
    u32 width=(u32)pal3_view_width,height=(u32)pal3_view_height;
    for(y=0u;y+1u<height;++y){
        u32 row=y*PAL3_LOGICAL_WIDTH;
        u32 left=pal3_aa_regions ? pal3_aa_left[y]:0u;
        u32 right=pal3_aa_regions ? pal3_aa_right[y]:width;
        for(x=left+((left^y)&1u);x+1u<right;x+=2u){
            u32 at=row+x,neighbour=at+1u;
            u16 first=pixels[at],second=pixels[neighbour];
            if(((first^second)&0xc618u)==0u){
                neighbour=at+PAL3_LOGICAL_WIDTH;second=pixels[neighbour];
                if(((first^second)&0xc618u)==0u)continue;
            }
            pal3_edge_aa_pair(pixels,depth,at,neighbour,first,second);
        }
    }
    y=height-1u;
    u32 left=pal3_aa_regions ? pal3_aa_left[y]:0u;
    u32 right=pal3_aa_regions ? pal3_aa_right[y]:width;
    for(x=left+((left^y)&1u);x+1u<right;x+=2u){
        u32 at=y*PAL3_LOGICAL_WIDTH+x;
        u16 first=pixels[at],second=pixels[at+1u];
        if((first^second)&0xc618u)pal3_edge_aa_pair(pixels,depth,at,at+1u,first,second);
    }
}

static int PAL3_RENDER_HOT pal3_project(
    const pal3_scene_info_t *info,
    const pal3_game_t *game,
    s32 x,
    s32 y,
    s32 z,
    s32 u,
    s32 v,
    pal3_raster_vertex_t *result
)
{
    u32 map_profile_start=P3_MP_SCOPE_NOW();
    s32 focal_length = pal3_camera_focal_length(info,game);
    if (z <= 30 || z >= 65535) {
        P3_MP_ADD(P3_MP_PROJECT,map_profile_start);return 0;
    }
    /*
     * P3S packs through P162 encoded a 55-degree vertical FOV (f=230).
     * Retail PAL3 uses a 24.05-degree horizontal FOV at 4:3 (f=751).
     * Normalize legacy packs here so a BDA-only update repairs existing
     * A:/B: resource installations as well as newly packed data.
     */
    result->x =
        pal3_camera_center_x(game) + x * focal_length / z;
    result->y =
        pal3_camera_center_y(info,game) - y * focal_length / z;
    if(pal3_view_width!=PAL3_LOGICAL_WIDTH)result->x=result->x*pal3_view_width/(s32)PAL3_LOGICAL_WIDTH;
    if(pal3_view_height!=PAL3_LOGICAL_HEIGHT)result->y=result->y*pal3_view_height/(s32)PAL3_LOGICAL_HEIGHT;
    result->z = z;
    result->u = u;
    result->v = v;
    P3_MP_ADD(P3_MP_PROJECT,map_profile_start);return 1;
}

static s32 pal3_abs_s32(s32 value)
{
    return value < 0 ? -value : value;
}

static void PAL3_RENDER_HOT pal3_camera_build(
    const pal3_game_t *game,pal3_accel_camera_t *c
)
{
    const pal3_player_t *player = &game->player;
    s32 eye_x;
    s32 eye_y;
    s32 eye_z;
    s32 right_x;
    s32 right_y;
    s32 right_z;
    s32 up_x;
    s32 up_y;
    s32 up_z;
    s32 forward_x;
    s32 forward_y;
    s32 forward_z;
    if (game->camera_mode == PAL3_CAMERA_SCRIPT) {
        eye_x = game->camera_eye_x_q16 >> 16;
        eye_y = game->camera_eye_y_q16 >> 16;
        eye_z = game->camera_eye_z_q16 >> 16;
        right_x = game->camera_right_x_q15;
        right_y = game->camera_right_y_q15;
        right_z = game->camera_right_z_q15;
        up_x = game->camera_up_x_q15;
        up_y = game->camera_up_y_q15;
        up_z = game->camera_up_z_q15;
        forward_x = game->camera_forward_x_q15;
        forward_y = game->camera_forward_y_q15;
        forward_z = game->camera_forward_z_q15;
    } else {
        int skiing = game->sailing_active &&
            game->sailing_segment == 2u;
        s32 sailing_sign =
            game->sailing_active && !skiing
                ? (game->sailing_segment == 0u ? -1 : 1)
                : 0;
        eye_x = (player->world_x_q16 >> 16) + (
            skiing
                ? -(s32)player->facing_x_q15 * 668 / 32768
                : sailing_sign == 0 ? 444 : 0
        );
        eye_y = (s32)(skiing ? game->ski_camera_ground_y : player->world_y) + 380;
        eye_z = (player->world_z_q16 >> 16) + (
            skiing
                ? -(s32)player->facing_z_q15 * 668 / 32768
                : sailing_sign == 0 ? 668 : -sailing_sign * 668
        );
        if (skiing) {
            right_x = player->facing_z_q15;
            right_y = 0;
            right_z = -player->facing_x_q15;
            up_x = (s32)player->facing_x_q15 * 13105 / 32768;
            up_y = 30033;
            up_z = (s32)player->facing_z_q15 * 13105 / 32768;
            forward_x =
                (s32)player->facing_x_q15 * 30033 / 32768;
            forward_y = -13105;
            forward_z =
                (s32)player->facing_z_q15 * 30033 / 32768;
        } else if (sailing_sign != 0) {
            right_x = -sailing_sign * 32767;
            right_y = 0;
            right_z = 0;
            up_x = 0;
            up_y = 30033;
            up_z = sailing_sign * 13105;
            forward_x = 0;
            forward_y = -13105;
            forward_z = sailing_sign * 30033;
        } else {
            right_x = PAL3_CAMERA_RIGHT_X_Q15;
            right_y = PAL3_CAMERA_RIGHT_Y_Q15;
            right_z = PAL3_CAMERA_RIGHT_Z_Q15;
            up_x = PAL3_CAMERA_UP_X_Q15;
            up_y = PAL3_CAMERA_UP_Y_Q15;
            up_z = PAL3_CAMERA_UP_Z_Q15;
            forward_x = PAL3_CAMERA_FORWARD_X_Q15;
            forward_y = PAL3_CAMERA_FORWARD_Y_Q15;
            forward_z = PAL3_CAMERA_FORWARD_Z_Q15;
        }
    }
    eye_x += game->camera_shake_x_q16 / 65536;
    eye_y += game->camera_shake_y_q16 / 65536;
    eye_z += game->camera_shake_z_q16 / 65536;
    c->eye[0]=eye_x;c->eye[1]=eye_y;c->eye[2]=eye_z;
    c->basis[0]=right_x;c->basis[1]=right_y;c->basis[2]=right_z;
    c->basis[3]=up_x;c->basis[4]=up_y;c->basis[5]=up_z;
    c->basis[6]=forward_x;c->basis[7]=forward_y;c->basis[8]=forward_z;
}

static void PAL3_RENDER_HOT pal3_world_to_camera(
    const pal3_game_t *game,
    s32 world_x,
    s32 world_y,
    s32 world_z,
    s32 *camera_x,
    s32 *camera_y,
    s32 *camera_z
)
{
    const pal3_player_t *player=&game->player;
    pal3_accel_camera_t c;
    s32 dx,dy,dz;
    if (game->world_rotation_active && !game->combat.active) {
        s32 pivot_x = player->world_x_q16 >> 16;
        s32 pivot_y = player->world_y;
        s32 pivot_z = player->world_z_q16 >> 16;
        s32 local_x = world_x - pivot_x;
        s32 local_y = world_y - pivot_y;
        s32 local_z = world_z - pivot_z;
        const s16 *rotation = game->world_rotation_q15;
        world_x = pivot_x + pal3_div_s64_s32(
                (long long)local_x * rotation[0] +
                (long long)local_y * rotation[1] +
                (long long)local_z * rotation[2],
            32767
        );
        world_y = pivot_y + pal3_div_s64_s32(
                (long long)local_x * rotation[3] +
                (long long)local_y * rotation[4] +
                (long long)local_z * rotation[5],
            32767
        );
        world_z = pivot_z + pal3_div_s64_s32(
                (long long)local_x * rotation[6] +
                (long long)local_y * rotation[7] +
                (long long)local_z * rotation[8],
            32767
        );
    }
    pal3_camera_build(game,&c);
    dx=world_x-c.eye[0];dy=world_y-c.eye[1];dz=world_z-c.eye[2];
    *camera_x=(dx*c.basis[0]+dy*c.basis[1]+dz*c.basis[2])/32768;
    *camera_y=(dx*c.basis[3]+dy*c.basis[4]+dz*c.basis[5])/32768;
    *camera_z=(dx*c.basis[6]+dy*c.basis[7]+dz*c.basis[8])/32768;
}

#if PAL3_ACTOR_LOD
/* Hysteresis uses the original all-frame bounds, unioned across this actor's
 * resident clips. The nearest/largest instance wins if an ID is shared.
 * Eight projected corners respect scripted cameras, yaw and world rotation. */
void pal3_renderer_update_actor_lod(pal3_asset_bundle_t *assets,const pal3_game_t *game,int force_full,int allow_streaming)
{
    struct lod_group {u32 id; s32 low[3],high[3];u8 wanted,protected;} groups[PAL3_ACTOR_CLIP_CACHE_CAPACITY];
    u8 group_for_slot[PAL3_ACTOR_CLIP_CACHE_CAPACITY];
    u32 count=0u,slot,budget=1u;
    if(!assets || !assets->scene.info || !game)return;
    pal3_accel_camera_t lod_camera;pal3_camera_build(game,&lod_camera);
    /* Ordinary arrow-key orbit also uses SCRIPT camera storage. The caller
     * identifies actual scripted close-ups through VM input/dialog state. */
    force_full=force_full || game->combat.active;
    if(force_full)budget=PAL3_ACTOR_CLIP_CACHE_CAPACITY;
    for(slot=0u;slot<PAL3_ACTOR_CLIP_CACHE_CAPACITY;++slot) {
        const pal3_manifest_entry_disk_t *entry=assets->actor_clip_entries[slot];
        const pal3_actor_asset_t *actor=&assets->actor_clip_cache[slot];
        u32 g;group_for_slot[slot]=255u;
        if(!entry || !actor->info)continue;
        if(assets->actor_clip_cache[slot].lod_retry_frames)--assets->actor_clip_cache[slot].lod_retry_frames;
        for(g=0u;g<count && groups[g].id!=entry->actor_id;++g){}
        if(g==count) {
            groups[g].id=entry->actor_id;groups[g].wanted=1u;groups[g].protected=force_full || entry->actor_id==101u;
            for(u32 k=0u;k<3u;++k){groups[g].low[k]=32767;groups[g].high[k]=-32768;}
            ++count;
        }
        if(assets->actor_clip_pinned[slot]==PAL3_ACTOR_CLIP_PIN_PRELOAD)groups[g].protected=1u;
        for(u32 k=0u;k<3u;++k) {
            if(actor->lod_low[k]<groups[g].low[k])groups[g].low[k]=actor->lod_low[k];
            if(actor->lod_high[k]>groups[g].high[k])groups[g].high[k]=actor->lod_high[k];
        }
        group_for_slot[slot]=(u8)g;
    }
    for(u32 g=0u;g<count;++g) {
        if(groups[g].protected){groups[g].wanted=0u;continue;}
        s32 largest=0;
        for(u32 n=0u;n<game->npc_count;++n) {
            const pal3_npc_t *npc=&game->npcs[n];
            if(npc->actor_id!=groups[g].id)continue;
            s32 center_x,center_y,center_z;
            s32 radius=16+288*(s32)npc->scale_q8/256;
            pal3_world_to_camera(game,npc->world_x_q16>>16,
                npc->world_y+80*(s32)npc->scale_q8/256,npc->world_z_q16>>16,&center_x,&center_y,&center_z);
            /* Being behind/outside the view never requests a full mesh.
             * In particular, crossing the camera plane during orbit used to
             * restore every offscreen clip and cause synchronous I/O stalls. */
            if(!pal3_camera_bounds_visible(assets->scene.info,game,center_x,center_y,center_z,
                    radius,radius,radius,1900))continue;
            s32 left=2147483647,right=-2147483647,top=2147483647,bottom=-2147483647;
            s32 facing_x=npc->facing_x_q15,facing_z=npc->facing_z_q15;
#if defined(PAL3_NORMALIZED_ACTOR_FACING) && PAL3_NORMALIZED_ACTOR_FACING
            pal3_actor_unit_facing(npc->facing_x_q15,npc->facing_z_q15,&facing_x,&facing_z);
#endif
            pal3_accel_point_t world_corners[8],camera_corners[8];
            for(u32 bits=0u;bits<8u;++bits) {
                s32 x=bits&1u?groups[g].high[0]:groups[g].low[0];
                s32 y=bits&2u?groups[g].high[1]:groups[g].low[1];
                s32 z=bits&4u?groups[g].high[2]:groups[g].low[2];
                s32 rx=(-x*facing_z-z*facing_x)/32768;
                s32 rz=(x*facing_x-z*facing_z)/32768;
                world_corners[bits].x=(npc->world_x_q16>>16)+rx*(s32)npc->scale_q8/256;
                world_corners[bits].y=npc->world_y+y*(s32)npc->scale_q8/256;
                world_corners[bits].z=(npc->world_z_q16>>16)+rz*(s32)npc->scale_q8/256;
            }
            /* Reuse the validated eight-point MXU path. World-rotation and
             * out-of-range matrices retain its exact scalar fallback. */
            pal3_transform_batch(game,&lod_camera,world_corners,camera_corners,8u);
            for(u32 bits=0u;bits<8u;++bits) {
                s32 cx=camera_corners[bits].x,cy=camera_corners[bits].y,cz=camera_corners[bits].z;
                if(cz<=30){largest=2147483647;break;}
                s32 focal=pal3_camera_focal_length(assets->scene.info,game);
                long long nx=(long long)cx*focal,ny=(long long)cy*focal;
                if(nx<-2147483647LL || nx>2147483647LL || ny<-2147483647LL || ny>2147483647LL) {
                    largest=2147483647;break;
                }
                /* Bounded projection is exactly S32 division. Calling the
                 * software S64 divider twice per corner dominated LOD time. */
                s32 sx=(s32)nx/cz,sy=(s32)ny/cz;
                if(sx<left)left=(s32)sx;if(sx>right)right=(s32)sx;
                if(sy<top)top=(s32)sy;if(sy>bottom)bottom=(s32)sy;
            }
            if(largest==2147483647)break;
            s32 extent=right-left;if(bottom-top>extent)extent=bottom-top;
            if(extent>largest)largest=extent;
        }
        /* 64px gentle LOD below 80px, 32px far LOD below 40px. Separate
         * restore thresholds (96/52px) prevent distance-boundary oscillation.
         * An absent world actor is restored for other uses. */
        int present=0;
        for(u32 n=0u;n<game->npc_count;++n)if(game->npcs[n].actor_id==groups[g].id){present=1;break;}
        groups[g].wanted=!present || largest>=96?0u:largest<=40?2u:
            largest<52?3u:largest<=80?1u:4u;
    }
    /* Prioritize the action/texture actually about to be seen at close range.
     * Other clips demote/restore one per frame. A camera cut may legitimately
     * need several synchronous restores before its first close-up draw. */
    if(!force_full)for(slot=0u;slot<PAL3_ACTOR_CLIP_CACHE_CAPACITY;++slot) {
        u32 g=group_for_slot[slot];
        pal3_actor_asset_t *actor=&assets->actor_clip_cache[slot];
        if(g==255u || groups[g].wanted!=0u || !actor->lod_level || actor->lod_retry_frames)continue;
        for(u32 n=0u;n<game->npc_count;++n) {
            const pal3_npc_t *npc=&game->npcs[n];
            if(npc->actor_id!=groups[g].id)continue;
            const char *action=npc->moving?pal3_game_actor_movement_action(npc->actor_id,npc->movement_mode):npc->action_name;
            const pal3_actor_asset_t *active=pal3_asset_find_actor_clip(assets,npc->actor_id,action);
            if(!active && npc->moving)active=pal3_asset_find_actor_clip(assets,npc->actor_id,"C02");
            if(!active)active=pal3_asset_default_actor_clip(assets,npc->actor_id);
            if(actor==active ||
                (npc->texture_action[0] && actor==pal3_asset_find_actor_clip(assets,npc->actor_id,npc->texture_action))) {
                (void)pal3_asset_actor_lod_replace(assets,slot,0u);break;
            }
        }
    }
    for(u32 offset=0u;offset<PAL3_ACTOR_CLIP_CACHE_CAPACITY && budget;++offset) {
        slot=(assets->actor_lod_cursor+offset)%PAL3_ACTOR_CLIP_CACHE_CAPACITY;
        u32 g=group_for_slot[slot];
        if(g==255u)continue;
        u8 wanted=groups[g].wanted;
        u8 current=assets->actor_clip_cache[slot].lod_level;
        if(wanted==3u)wanted=current?current:1u;
        else if(wanted==4u)wanted=current?1u:0u;
        /* Walking/orbit retains current far data. Only a visible close-up's
         * active action/override above may perform an immediate restore. */
        if(!allow_streaming && !force_full)continue;
        if(assets->actor_clip_cache[slot].lod_level==wanted ||
            assets->actor_clip_cache[slot].lod_retry_frames ||
            (wanted && (assets->actor_clip_cache[slot].lod_unavailable&(1u<<wanted))))continue;
        (void)pal3_asset_actor_lod_replace(assets,slot,wanted);--budget;
        if(!force_full){assets->actor_lod_cursor=(u8)((slot+1u)%PAL3_ACTOR_CLIP_CACHE_CAPACITY);break;}
    }
}
#endif

static void pal3_transform_batch(const pal3_game_t *game,
    const pal3_accel_camera_t *camera,const pal3_accel_point_t *src,
    pal3_accel_point_t *dst,u32 count)
{
    u32 map_profile_start=P3_MP_SCOPE_NOW();
#if defined(__mips__) && defined(H1PAL3_NATIVE)
    if(!game->world_rotation_active || game->combat.active){
        P3_MP_EVENT(P3_MP_MXU_BATCHES);
        P3_MP_ACCEL_BEGIN();
        pal3_accel_transform(camera,src,dst,count);
        P3_MP_ACCEL_END();
        P3_MP_ADD(P3_MP_TRANSFORM,map_profile_start);return;}
#else
    (void)camera;
#endif
    P3_MP_EVENT(P3_MP_SCALAR_BATCHES);
    P3_MP_COUNT(P3_MP_SCALAR_VERTICES,count);
    for(u32 i=0;i<count;++i)pal3_world_to_camera(game,src[i].x,src[i].y,src[i].z,
        &dst[i].x,&dst[i].y,&dst[i].z);
    P3_MP_ADD(P3_MP_TRANSFORM,map_profile_start);
}

static int PAL3_RENDER_HOT pal3_camera_bounds_visible(
    const pal3_scene_info_t *scene_info,
    const pal3_game_t *game,
    s32 camera_x,
    s32 camera_y,
    s32 camera_z,
    s32 radius_x,
    s32 radius_y,
    s32 radius_z,
    s32 far_limit
)
{
    s32 far_z;
    s32 focal_length = pal3_camera_focal_length(scene_info,game);
    if (camera_z + radius_z <= 30 ||
        camera_z - radius_z >= far_limit)
        return 0;
    far_z = camera_z + radius_z;
    if (far_z < 1)
        return 0;
    /*
     * Use the same focal length and screen centre as projection.  The old
     * 4/5 and 3/4 limits were deliberately loose for the legacy f=230
     * camera, but retained three to five times the actual view width after
     * retail PAL3's f=751 camera was restored.
     */
    if (-camera_x - radius_x >
        far_z * pal3_camera_center_x(game) / focal_length)
        return 0;
    if (camera_x - radius_x >
        far_z * ((s32)PAL3_LOGICAL_WIDTH-pal3_camera_center_x(game)) / focal_length)
        return 0;
    if (camera_y - radius_y >
        far_z * pal3_camera_center_y(scene_info,game) / focal_length)
        return 0;
    if (-camera_y - radius_y >
        far_z * (
            (s32)PAL3_LOGICAL_HEIGHT - pal3_camera_center_y(scene_info,game)
        ) / focal_length)
        return 0;
    return 1;
}

static int PAL3_RENDER_HOT pal3_sector_visible(
    const pal3_scene_sector_disk_t *sector,
    const pal3_scene_info_t *scene_info,
    const pal3_game_t *game,
    s32 offset_x,
    s32 offset_y,
    s32 offset_z
)
{
    s32 center_x =
        ((s32)sector->minimum_x + sector->maximum_x) / 2 +
        offset_x;
    s32 center_y =
        ((s32)sector->minimum_y + sector->maximum_y) / 2 +
        offset_y;
    s32 center_z =
        ((s32)sector->minimum_z + sector->maximum_z) / 2 +
        offset_z;
    s32 extent_x =
        ((s32)sector->maximum_x - sector->minimum_x + 1) / 2;
    s32 extent_y =
        ((s32)sector->maximum_y - sector->minimum_y + 1) / 2;
    s32 extent_z =
        ((s32)sector->maximum_z - sector->minimum_z + 1) / 2;
    s32 camera_x;
    s32 camera_y;
    s32 camera_z;
    s32 radius_x;
    s32 radius_y;
    s32 radius_z;
    pal3_world_to_camera(
        game, center_x, center_y, center_z,
        &camera_x, &camera_y, &camera_z
    );
    if (game->world_rotation_active && !game->combat.active) {
        radius_x = extent_x + extent_y + extent_z;
        radius_y = radius_x;
        radius_z = radius_x;
    } else if (game->camera_mode == PAL3_CAMERA_SCRIPT) {
        radius_x = (
            extent_x * pal3_abs_s32(game->camera_right_x_q15) +
            extent_y * pal3_abs_s32(game->camera_right_y_q15) +
            extent_z * pal3_abs_s32(game->camera_right_z_q15)
        ) / 32768;
        radius_y = (
            extent_x * pal3_abs_s32(game->camera_up_x_q15) +
            extent_y * pal3_abs_s32(game->camera_up_y_q15) +
            extent_z * pal3_abs_s32(game->camera_up_z_q15)
        ) / 32768;
        radius_z = (
            extent_x * pal3_abs_s32(game->camera_forward_x_q15) +
            extent_y * pal3_abs_s32(game->camera_forward_y_q15) +
            extent_z * pal3_abs_s32(game->camera_forward_z_q15)
        ) / 32768;
    } else if (game->sailing_active &&
               game->sailing_segment == 2u) {
        radius_x = extent_x + extent_z;
        radius_y = (
            (extent_x + extent_z) * 13105 +
            extent_y * 30033
        ) / 32768;
        radius_z = (
            (extent_x + extent_z) * 30033 +
            extent_y * 13105
        ) / 32768;
    } else if (game->sailing_active) {
        radius_x = extent_x;
        radius_y = (
            extent_y * 30033 + extent_z * 13105
        ) / 32768;
        radius_z = (
            extent_y * 13105 + extent_z * 30033
        ) / 32768;
    } else {
        radius_x = (
            extent_x * pal3_abs_s32(PAL3_CAMERA_RIGHT_X_Q15) +
            extent_y * pal3_abs_s32(PAL3_CAMERA_RIGHT_Y_Q15) +
            extent_z * pal3_abs_s32(PAL3_CAMERA_RIGHT_Z_Q15)
        ) / 32768;
        radius_y = (
            extent_x * pal3_abs_s32(PAL3_CAMERA_UP_X_Q15) +
            extent_y * pal3_abs_s32(PAL3_CAMERA_UP_Y_Q15) +
            extent_z * pal3_abs_s32(PAL3_CAMERA_UP_Z_Q15)
        ) / 32768;
        radius_z = (
            extent_x * pal3_abs_s32(
                PAL3_CAMERA_FORWARD_X_Q15
            ) +
            extent_y * pal3_abs_s32(
                PAL3_CAMERA_FORWARD_Y_Q15
            ) +
            extent_z * pal3_abs_s32(
                PAL3_CAMERA_FORWARD_Z_Q15
            )
        ) / 32768;
    }
    return pal3_camera_bounds_visible(
        scene_info, game,
        camera_x, camera_y, camera_z,
        radius_x, radius_y, radius_z,
        1900
    );
}

static int PAL3_RENDER_HOT pal3_triangle_camera_visible(
    const pal3_scene_info_t *scene_info,
    const pal3_game_t *game,
    const s32 camera_x[3],
    const s32 camera_y[3],
    const s32 camera_z[3]
)
{
    s32 focal_length = pal3_camera_focal_length(scene_info,game);
    int outside_left = 1;
    int outside_right = 1;
    int outside_top = 1;
    int outside_bottom = 1;
    u32 corner;
    for (corner = 0u; corner < 3u; ++corner) {
        s32 z = camera_z[corner];
        if (z <= 30 || z >= 65535)
            return 0;
        outside_left = outside_left &&
            camera_x[corner] * focal_length <
                -pal3_camera_center_x(game) * z;
        outside_right = outside_right &&
            camera_x[corner] * focal_length >=
                ((s32)PAL3_LOGICAL_WIDTH-pal3_camera_center_x(game)) * z;
        outside_top = outside_top &&
            camera_y[corner] * focal_length >
                pal3_camera_center_y(scene_info,game) * z;
        outside_bottom = outside_bottom &&
            -camera_y[corner] * focal_length >=
                ((s32)PAL3_LOGICAL_HEIGHT -
                 pal3_camera_center_y(scene_info,game)) * z;
    }
    return !(
        outside_left || outside_right ||
        outside_top || outside_bottom
    );
}


#include "pal3_map_cache.inc"

static void PAL3_RENDER_HOT pal3_draw_map_subset(
    pal3_renderer_t *renderer,
    const pal3_scene_asset_t *scene,
    const pal3_game_t *game,
    pal3_render_metrics_t *metrics,
    u32 subset
)
{
#if defined(PAL3_MAP_OPAQUE_FLAGS) && PAL3_MAP_OPAQUE_FLAGS
    pal3_map_opaque_texture=0;
#endif
#if defined(PAL3_MAP_TILED_TEXTURES) && PAL3_MAP_TILED_TEXTURES
    pal3_map_tiled_texture=0;
#if defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE
    pal3_map_tiled_transposed=0;
#endif
#endif
    pal3_accel_camera_t camera;
    pal3_camera_build(game,&camera);
    pal3_map_geometry_t *geometry=0;
#ifdef PAL3_INDEXED_MAP
    geometry=pal3_index_map(renderer,scene);
    if(geometry && ++geometry->frame==0u){
        for(u32 j=0;j<geometry->point_count;++j){
            pal3_map_point_t *point=pal3_map_point_at(geometry,j);
            point->frame=point->projected=0u;
        }
        geometry->frame=1u;
    }
    if(geometry){
        geometry->clip_focal=pal3_camera_focal_length(scene->info,game);
        geometry->clip_center_x=pal3_camera_center_x(game);
        geometry->clip_center_y=pal3_camera_center_y(scene->info,game);
    }
#endif
#if defined(PAL3_SECTOR_BVH) && PAL3_SECTOR_BVH
    const u8 *sector_mask=pal3_sector_bvh_prepare(geometry,scene,game,&camera);
#endif
    u32 sector_index;
    u32 texture_size = scene->info->texture_width;
    u32 texture_stride = texture_size * scene->info->texture_height;
#ifdef PAL3_MAP_MIP64
    u32 mip_threshold=(4096u*PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT)/
        ((u32)pal3_view_width*(u32)pal3_view_height);
#endif
    metrics->visible_triangles = 0u;
    metrics->visible_sectors = 0u;
    for (sector_index = 0u;
         sector_index < scene->sector_count;
         ++sector_index) {
#if defined(PAL3_SECTOR_BVH) && PAL3_SECTOR_BVH
        if(sector_mask && !sector_mask[sector_index])continue;
#endif
        const pal3_scene_sector_disk_t *sector =
            &scene->sectors[sector_index];
        /* The encamp camera is fixed. Cache scenery separately while the
         * five original sitting animations retain their normal depth. */
        if(subset && ((sector->object_id<5u)!=(subset==2u)))continue;
        s32 offset_x = 0;
        s32 offset_y = 0;
        s32 offset_z = 0;
        const pal3_scene_object_animation_disk_t *animation = 0;
        const pal3_scene_object_animation_vertex_disk_t
            *animation_frame = 0;
        u32 end;
        u32 index;
        if (sector->object_id != PAL3_NO_OBJECT_ID) {
            if (!pal3_game_object_is_active(
                    game, sector->object_id
                ))
                continue;
            pal3_game_object_offset(
                game,
                sector->object_id,
                &offset_x,
                &offset_y,
                &offset_z
            );
            animation = pal3_asset_find_object_animation(
                scene, sector->object_id
            );
            if (animation &&
                game->objects[
                    sector->object_id
                ].animation_duration_ticks != 0u) {
                const pal3_object_state_t *object =
                    &game->objects[sector->object_id];
                u32 frame_index =
                    (u32)object->animation_elapsed_ticks *
                    (animation->frame_count - 1u) /
                    object->animation_duration_ticks;
                animation_frame =
                    scene->object_animation_vertices +
                    animation->first_vertex +
                    frame_index * animation->triangle_count * 3u;
            } else if(animation && pal3_retail_overlay_active && animation->duration_ticks) {
                const pal3_scn_node_disk_t *node=0;
                for(u32 n=0;n<scene->node_count;++n)if(scene->nodes[n].index==sector->object_id){node=&scene->nodes[n];break;}
                if(node && node->node_type==17u && !node->parameters[1]){
                    u32 delay=15u+(sector->object_id*47u)%90u;
                    u32 elapsed=(game->logic_ticks+sector->object_id*17u)%(animation->duration_ticks+delay);
                    u32 frame=elapsed<delay?0u:(elapsed-delay)*(animation->frame_count-1u)/animation->duration_ticks;
                    animation_frame=scene->object_animation_vertices+animation->first_vertex+frame*animation->triangle_count*3u;
                }
            }
        }
        if (!pal3_sector_visible(
                sector, scene->info, game,
                offset_x, offset_y, offset_z
            ))
            continue;
        ++metrics->visible_sectors;
        end = sector->first_triangle + sector->triangle_count;
        u32 cached_first=sector->first_triangle,cached_count=0;
        pal3_accel_point_t cached[48],source_points[48];
        for (index = sector->first_triangle; index < end; ++index) {
            const pal3_map_triangle_disk_t *triangle =
                &scene->triangles[index];
            pal3_raster_vertex_t vertex[3];
            s32 camera_x[3];
            s32 camera_y[3];
            s32 camera_z[3];
            u32 corner;
            if(index==cached_first+cached_count){
                u32 map_batch_start=P3_MP_SCOPE_NOW();
                cached_first=index;cached_count=end-index;if(cached_count>16)cached_count=16;
                if(geometry && !animation_frame)pal3_cached_map_batch(geometry,game,&camera,
                    index,cached_count,offset_x,offset_y,offset_z,cached);
                else {
                for(u32 t=0;t<cached_count;++t)for(u32 c=0;c<3;++c){
                    const pal3_map_vertex_disk_t *v=&scene->triangles[index+t].vertex[c];
                    s32 x=v->x,y=v->y,z=v->z;
                    if(animation_frame && animation && index+t>=animation->first_triangle &&
                        index+t<animation->first_triangle+animation->triangle_count){
                        const pal3_scene_object_animation_vertex_disk_t *v=&animation_frame[(index+t-animation->first_triangle)*3+c];
                        x=v->x;y=v->y;z=v->z;}
                    source_points[t*3+c]=(pal3_accel_point_t){x+offset_x,y+offset_y,z+offset_z};
                }
                pal3_transform_batch(game,&camera,source_points,cached,cached_count*3);
                }
                P3_MP_ADD(P3_MP_BATCH,map_batch_start);
            }
            pal3_map_point_t *map_points[3];
            if(geometry && !animation_frame){
                const u32 *ids=geometry->indices+index*3u;
                if(geometry->points){
                    for(corner=0;corner<3u;++corner)map_points[corner]=&geometry->points[ids[corner]];
                }else{
                    for(corner=0;corner<3u;++corner)map_points[corner]=pal3_map_point_at(geometry,ids[corner]);
                }
                u32 a=map_points[0]->outcode,b=map_points[1]->outcode,c=map_points[2]->outcode;
                if(((a|b|c)&16u) || ((a&b&c)&15u))continue;
            }else{
                for(corner=0;corner<3;++corner){
                    const pal3_accel_point_t *v=&cached[(index-cached_first)*3+corner];
                    camera_x[corner]=v->x;camera_y[corner]=v->y;camera_z[corner]=v->z;
                }
                if(!pal3_triangle_camera_visible(scene->info,game,camera_x,camera_y,camera_z))continue;
            }
            if(triangle->texture >= scene->info->texture_count)continue;
            for (corner = 0u; corner < 3u; ++corner) {
                if(geometry && !animation_frame) {
                    pal3_map_point_t *point=map_points[corner];
                    if(point->projected!=geometry->frame){
                        (void)pal3_project(scene->info,game,point->camera.x,point->camera.y,point->camera.z,0,0,&vertex[corner]);
                        point->screen_x=vertex[corner].x;point->screen_y=vertex[corner].y;point->projected=geometry->frame;
                    }
                    vertex[corner]=(pal3_raster_vertex_t){point->screen_x,point->screen_y,point->camera.z,
                        triangle->vertex[corner].u,triangle->vertex[corner].v};continue;
                }
                (void)pal3_project(
                    scene->info, game,
                    camera_x[corner],
                    camera_y[corner],
                    camera_z[corner],
                    triangle->vertex[corner].u,
                    triangle->vertex[corner].v,
                    &vertex[corner]
                );
            }
            ++metrics->visible_triangles;
            const u16 *triangle_texture=scene->textures+(u32)triangle->texture*texture_stride;
            u32 triangle_size=texture_size;
#ifdef PAL3_MAP_MIP64
            if(geometry && geometry->mip_textures && !game->combat.active && !renderer->bilinear_filter &&
                geometry->mip_valid[triangle->texture] && pal3_map_mip_is_minified(vertex,mip_threshold)){
                triangle_texture=geometry->mip_textures+(u32)triangle->texture*64u*64u;
                triangle_size=64u;
                for(u32 c=0;c<3u;++c){vertex[c].u>>=1;vertex[c].v>>=1;}
            }
#endif
#if defined(PAL3_MAP_TILED_TEXTURES) && PAL3_MAP_TILED_TEXTURES
            pal3_map_tiled_texture=0;
#if defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE
            pal3_map_tiled_transposed=0;
#endif
#if defined(PAL3_MAP_OPAQUE_FLAGS) && PAL3_MAP_OPAQUE_FLAGS
            pal3_map_opaque_texture=geometry && geometry->tiled_slots[triangle->texture] ? 1u:0u;
#else
            if(geometry && geometry->tiled_textures && geometry->tiled_slots[triangle->texture])
                pal3_map_tiled_texture=geometry->tiled_textures+
                    ((u32)geometry->tiled_slots[triangle->texture]-1u)*20480u+
                    (triangle_size==64u ? 16384u:0u);
#endif
#if defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE
            if(geometry && geometry->tiled_slots[triangle->texture]){
                const u16 *page=geometry->transposed_pages[geometry->tiled_slots[triangle->texture]-1u];
                if(page)pal3_map_tiled_transposed=page+(triangle_size==64u ? 16384u:0u);
            }
#endif
#endif
            u32 map_triangle_start=P3_MP_SCOPE_NOW();
            P3_MP_EVENT(P3_MP_TRIANGLES);
            pal3_draw_triangle(
                renderer,
                vertex[0],
                vertex[1],
                vertex[2],
                triangle_texture,
                triangle_size,
                255u
            );
            P3_MP_ADD(P3_MP_TRI,map_triangle_start);
        }
    }
#if defined(PAL3_MAP_OPAQUE_FLAGS) && PAL3_MAP_OPAQUE_FLAGS
    pal3_map_opaque_texture=0;
#endif
#if defined(PAL3_MAP_TILED_TEXTURES) && PAL3_MAP_TILED_TEXTURES
    pal3_map_tiled_texture=0;
#if defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE
    pal3_map_tiled_transposed=0;
#endif
#endif
}

static void PAL3_RENDER_HOT pal3_draw_map(pal3_renderer_t *renderer,
    const pal3_scene_asset_t *scene,const pal3_game_t *game,pal3_render_metrics_t *metrics)
{
#if defined(PAL3_ROW_DEPTH_BOUNDS) && PAL3_ROW_DEPTH_BOUNDS
    pal3_row_depth_begin(renderer);
#endif
#if defined(PAL3_COMMUTE_ORDER) && PAL3_COMMUTE_ORDER
    pal3_commute_begin(renderer);
#endif
    pal3_draw_map_subset(renderer,scene,game,metrics,0u);
#if defined(PAL3_COMMUTE_ORDER) && PAL3_COMMUTE_ORDER
    pal3_commute_end();
#endif
#if defined(PAL3_ROW_DEPTH_BOUNDS) && PAL3_ROW_DEPTH_BOUNDS
    pal3_row_depth_end();
#endif
}

#if defined(PAL3_ACTOR_CLIP_BOUNDS_CULL) && PAL3_ACTOR_CLIP_BOUNDS_CULL
typedef struct pal3_actor_box {s32 lo[3],hi[3];} pal3_actor_box_t;
static __inline__ __attribute__((always_inline)) int pal3_actor_i32(long long v)
{return v>=(-2147483647LL-1LL) && v<=2147483647LL;}
static __inline__ __attribute__((always_inline)) void pal3_actor_box_add(
    pal3_actor_box_t *box,const s32 p[3],u32 first)
{
    for(u32 axis=0;axis<3u;++axis){
        if(first || p[axis]<box->lo[axis])box->lo[axis]=p[axis];
        if(first || p[axis]>box->hi[axis])box->hi[axis]=p[axis];
    }
}
static __inline__ __attribute__((always_inline)) u32 pal3_actor_vertex_outcode(s32 x,s32 y)
{
    return (x<0?1u:0u)|(x>=pal3_view_width?2u:0u)|
        (y<0?4u:0u)|(y>=pal3_view_height?8u:0u);
}
/* Only a proof of no projected vertex AND unchanged regional-AA state may skip
 * vertex work. Keep the existing coarse cull, resource lookup and emotes.
 * Each rounding stage first becomes its own enclosing integer axis box. */
static int PAL3_RENDER_HOT __attribute__((noinline)) pal3_actor_bounds_outside(
    const pal3_actor_asset_t *actor,const pal3_game_t *game,
    const pal3_accel_camera_t *camera,const pal3_scene_info_t *scene,
    s32 world_x,s32 world_y,s32 world_z,s32 facing_x,s32 facing_z,u32 scale)
{
    pal3_actor_box_t world,rotated,view,screen;
    if(actor->clip_bounds_valid!=1u || actor->clip_bounds_frames!=actor->frames ||
        actor->clip_bounds_frame_count!=actor->info->frame_count ||
        actor->clip_bounds_vertex_count!=actor->info->vertex_count ||
        pal3_view_width!=(s32)PAL3_LOGICAL_WIDTH || pal3_view_height!=(s32)PAL3_LOGICAL_HEIGHT)
        return 0;
    for(u32 bits=0;bits<8u;++bits){
        s32 x=(bits&1u)?actor->clip_bounds_max[0]:actor->clip_bounds_min[0];
        s32 y=(bits&2u)?actor->clip_bounds_max[1]:actor->clip_bounds_min[1];
        s32 z=(bits&4u)?actor->clip_bounds_max[2]:actor->clip_bounds_min[2];
        long long nx=(long long)x*facing_z+(long long)z*facing_x;
        long long nz=-(long long)x*facing_x+(long long)z*facing_z;
        if(!pal3_actor_i32(nx) || !pal3_actor_i32(nz))return 0;
        long long sx=(long long)((s32)nx/32768)*scale,sy=(long long)y*scale,sz=(long long)((s32)nz/32768)*scale;
        if(!pal3_actor_i32(sx) || !pal3_actor_i32(sy) || !pal3_actor_i32(sz))return 0;
        long long px=(long long)world_x+(s32)sx/256,py=(long long)world_y+(s32)sy/256,pz=(long long)world_z+(s32)sz/256;
        if(!pal3_actor_i32(px) || !pal3_actor_i32(py) || !pal3_actor_i32(pz))return 0;
        s32 p[3]={(s32)px,(s32)py,(s32)pz};pal3_actor_box_add(&world,p,bits==0u);
    }
    if(game->world_rotation_active && !game->combat.active){
        s32 pivot[3]={game->player.world_x_q16>>16,game->player.world_y,game->player.world_z_q16>>16};
        const s16 *matrix=game->world_rotation_q15;
        for(u32 bits=0;bits<8u;++bits){
            long long local[3];s32 p[3];
            for(u32 axis=0;axis<3u;++axis){
                local[axis]=(long long)((bits&(1u<<axis))?world.hi[axis]:world.lo[axis])-pivot[axis];
                if(!pal3_actor_i32(local[axis]))return 0;
            }
            for(u32 axis=0;axis<3u;++axis){
                long long value=local[0]*matrix[axis*3u]+local[1]*matrix[axis*3u+1u]+local[2]*matrix[axis*3u+2u];
                value=value/32767+pivot[axis];if(!pal3_actor_i32(value))return 0;p[axis]=(s32)value;
            }
            pal3_actor_box_add(&rotated,p,bits==0u);
        }
        world=rotated;
    }
    for(u32 bits=0;bits<8u;++bits){
        long long delta[3];s32 p[3];
        for(u32 axis=0;axis<3u;++axis){
            delta[axis]=(long long)((bits&(1u<<axis))?world.hi[axis]:world.lo[axis])-camera->eye[axis];
            if(!pal3_actor_i32(delta[axis]))return 0;
        }
        for(u32 axis=0;axis<3u;++axis){
            long long a=delta[0]*camera->basis[axis*3u],b=delta[1]*camera->basis[axis*3u+1u],c=delta[2]*camera->basis[axis*3u+2u];
            if(!pal3_actor_i32(a) || !pal3_actor_i32(b) || !pal3_actor_i32(c) ||
                !pal3_actor_i32(a+b) || !pal3_actor_i32(a+b+c))return 0;
            p[axis]=(s32)(a+b+c)/32768;
        }
        pal3_actor_box_add(&view,p,bits==0u);
    }
    /* Match projection's actual Z domain, never tighten the old coarse1900. */
    s32 near=view.lo[2]>30?view.lo[2]:31,far=view.hi[2]<65535?view.hi[2]:65534;
    if(near>far)return 1;
    s32 focal=pal3_camera_focal_length(scene,game),cx=pal3_camera_center_x(game),cy=pal3_camera_center_y(scene,game);
    for(u32 bits=0;bits<8u;++bits){
        s32 x=(bits&1u)?view.hi[0]:view.lo[0],y=(bits&2u)?view.hi[1]:view.lo[1],z=(bits&4u)?far:near;
        long long nx=(long long)x*focal,ny=(long long)y*focal;
        if(!pal3_actor_i32(nx) || !pal3_actor_i32(ny))return 0;
        long long px=(long long)cx+(s32)nx/z,py=(long long)cy-(s32)ny/z;
        if(px<(-2147483647LL+4LL) || px>(2147483647LL-4LL) ||
            py<(-2147483647LL+4LL) || py>(2147483647LL-4LL))return 0;
        s32 p[3]={(s32)px,(s32)py,0};pal3_actor_box_add(&screen,p,bits==0u);
    }
    if(!(screen.hi[0]<0 || screen.lo[0]>=(s32)PAL3_LOGICAL_WIDTH ||
            screen.hi[1]<0 || screen.lo[1]>=(s32)PAL3_LOGICAL_HEIGHT))return 0;
    if(!pal3_aa_regions)return 1;
    /* Original extrema are seeded with width/height and zero, so even a
     * distant offscreen model can register border AA. Enclose that seeded
     * registration, then skip only if it is already an idempotent update. */
    s32 left=(screen.lo[0]<(s32)PAL3_LOGICAL_WIDTH?screen.lo[0]:(s32)PAL3_LOGICAL_WIDTH)-2;
    s32 right=(screen.hi[0]>0?screen.hi[0]:0)+3;
    s32 top=(screen.lo[1]<(s32)PAL3_LOGICAL_HEIGHT?screen.lo[1]:(s32)PAL3_LOGICAL_HEIGHT)-2;
    s32 bottom=(screen.hi[1]>0?screen.hi[1]:0)+3;
    if(left<0)left=0;if(top<0)top=0;
    if(right>(s32)PAL3_LOGICAL_WIDTH)right=PAL3_LOGICAL_WIDTH;
    if(bottom>(s32)PAL3_LOGICAL_HEIGHT)bottom=PAL3_LOGICAL_HEIGHT;
    if(left>=right || top>=bottom)return 1;
    for(s32 y=top;y<bottom;++y)
        if(pal3_aa_left[y]>(u32)left || pal3_aa_right[y]<(u32)right)return 0;
    return 1;
}
#endif


#if defined(PAL3_ACTOR_DEPTH_CULL) && PAL3_ACTOR_DEPTH_CULL
/* Only ordinary edge/scanline depth interpolation in a bounded native view.
 * Integer positive-width steps stay between their positive Q16 endpoints.
 * Thus every possible fragment depth is >= the minimum valid vertex Z.
 * AA registration has already happened; this only avoids model triangles.
 * The current depth may include earlier actors as well as the map. */
static int __attribute__((noinline,noclone)) pal3_actor_depth_blocked(
    const pal3_renderer_t *r,s32 left,s32 top,s32 right,s32 bottom,
    u32 nearest,u32 farthest)
{
    if(pal3_world_planar || pal3_view_width!=PAL3_LOGICAL_WIDTH ||
        pal3_view_height!=PAL3_LOGICAL_HEIGHT || nearest<31u ||
        nearest>farthest || farthest>=16384u || left<0 || top<0 ||
        right>=PAL3_LOGICAL_WIDTH || bottom>=PAL3_LOGICAL_HEIGHT ||
        left>right || top>bottom)return 0;
    u32 width=(u32)(right-left+1),height=(u32)(bottom-top+1);
    /* Bound the extra scan; a failure always keeps the original renderer. */
    if(width*height>8192u)return 0;
    const u16 *d=r->depth;
    if(d[(u32)top*PAL3_LOGICAL_WIDTH+(u32)left]>nearest ||
        d[(u32)top*PAL3_LOGICAL_WIDTH+(u32)right]>nearest ||
        d[(u32)bottom*PAL3_LOGICAL_WIDTH+(u32)left]>nearest ||
        d[(u32)bottom*PAL3_LOGICAL_WIDTH+(u32)right]>nearest ||
        d[(u32)((top+bottom)/2)*PAL3_LOGICAL_WIDTH+(u32)((left+right)/2)]>nearest)
        return 0;
    for(s32 y=top;y<=bottom;++y){
        const u16 *row=d+(u32)y*PAL3_LOGICAL_WIDTH+(u32)left;
        for(u32 x=0;x<width;++x)if(row[x]>nearest)return 0;
    }
    return 1;
}
#endif

static void PAL3_RENDER_HOT pal3_draw_actor(
    pal3_renderer_t *renderer,
    const pal3_scene_info_t *scene_info,
    const pal3_actor_asset_t *actor,
#if PAL3_ACTOR_LOD
    const pal3_actor_asset_t *texture_override,
#else
    const u16 *texture_override,
#endif
    const pal3_game_t *camera_game,
    s32 world_x_q16,
    s32 world_z_q16,
    s16 world_y,
    s16 facing_x_q15,
    s16 facing_z_q15,
    u16 scale_q8,
    u32 animation_frame,
    u8 opacity
)
{
    pal3_screen_point_t *points =
        (pal3_screen_point_t *)renderer->actor_points;
    u16 hazard_texture = 0xf800u;
    int hazard_flash =
        (camera_game->hazard_flash_ticks & 2u) != 0u &&
        world_x_q16 == camera_game->player.world_x_q16 &&
        world_z_q16 == camera_game->player.world_z_q16 &&
        world_y == camera_game->player.world_y;
    u32 frame_index = animation_frame % actor->info->frame_count;
    const pal3_vec3_disk_t *frame =
        actor->frames + frame_index * actor->info->vertex_count;
    /*
     * PAL3 MV3 characters are authored looking along local -Z.  Gameplay
     * facing vectors point toward the destination/target, so turn the model
     * basis by 180 degrees here instead of reversing script or movement
     * semantics.
     */
    s32 model_facing_x_q15 = -(s32)facing_x_q15;
    s32 model_facing_z_q15 = -(s32)facing_z_q15;
#if defined(PAL3_NORMALIZED_ACTOR_FACING) && PAL3_NORMALIZED_ACTOR_FACING
    {
        s32 fx,fz;pal3_actor_unit_facing(facing_x_q15,facing_z_q15,&fx,&fz);
        model_facing_x_q15=-fx;model_facing_z_q15=-fz;
    }
#endif
    u32 vertex_index;
    u32 triangle_index;
#if defined(PAL3_ACTOR_DEPTH_CULL) && PAL3_ACTOR_DEPTH_CULL
    u32 depth_nearest=65535u,depth_farthest=0u,depth_valid=0u;
#endif
    s32 aa_left=PAL3_LOGICAL_WIDTH,aa_top=PAL3_LOGICAL_HEIGHT,aa_right=0,aa_bottom=0;
    s32 camera_x;
    s32 camera_y;
    s32 camera_z;
    s32 radius = 16 + 288 * (s32)scale_q8 / 256;
    if (actor->info->vertex_count > renderer->actor_point_capacity)
        return;
    /*
     * Retail roles are much smaller than this conservative sphere.  Reject
     * the whole model before any per-vertex rotation/projection when its
     * world origin is outside the actual camera frustum.  This replaces the
     * old player-centred 900-unit square as the decisive visibility test.
     */
    pal3_world_to_camera(
        camera_game,
        world_x_q16 >> 16,
        (s32)world_y + 80 * (s32)scale_q8 / 256,
        world_z_q16 >> 16,
        &camera_x, &camera_y, &camera_z
    );
    if (!pal3_camera_bounds_visible(
            scene_info, camera_game,
            camera_x, camera_y, camera_z,
            radius, radius, radius,
            1900
        ))
        return;
    pal3_accel_camera_t camera;
    pal3_camera_build(camera_game,&camera);
#if defined(PAL3_ACTOR_CLIP_BOUNDS_CULL) && PAL3_ACTOR_CLIP_BOUNDS_CULL
    if(!camera_game->combat.active && pal3_actor_bounds_outside(actor,camera_game,&camera,scene_info,
            world_x_q16>>16,world_y,world_z_q16>>16,model_facing_x_q15,model_facing_z_q15,scale_q8))
        return;
    u32 actor_clip_outcode=15u;
#endif
    for(vertex_index=0;vertex_index<actor->info->vertex_count;vertex_index+=32){
        u32 count=actor->info->vertex_count-vertex_index;if(count>32)count=32;
        pal3_accel_point_t input_points[32],output_points[32];
        for(u32 j=0;j<count;++j){
        const pal3_vec3_disk_t *source = &frame[vertex_index+j];
        /* Preserve the MV3-authored model-local proportions. */
        s32 model_x = (s32)source->x;
        s32 rotated_x =
            (model_x * model_facing_z_q15 +
             (s32)source->z * model_facing_x_q15) / 32768;
        s32 rotated_z =
            (-model_x * model_facing_x_q15 +
             (s32)source->z * model_facing_z_q15) / 32768;
        s32 world_x =
            (world_x_q16 >> 16) +
            rotated_x * scale_q8 / 256;
        s32 vertex_world_y =
            (s32)world_y + (s32)source->y * scale_q8 / 256;
        s32 world_z =
            (world_z_q16 >> 16) +
            rotated_z * scale_q8 / 256;
            input_points[j]=(pal3_accel_point_t){world_x,vertex_world_y,world_z};
        }
        pal3_transform_batch(camera_game,&camera,input_points,output_points,count);
        for(u32 j=0;j<count;++j){
            pal3_raster_vertex_t projected;
            s32 camera_x=output_points[j].x,camera_y=output_points[j].y,camera_z=output_points[j].z;
        int valid = pal3_project(
            scene_info, camera_game,
            camera_x,
            camera_y,
            camera_z,
            0,
            0,
            &projected
        );
        points[vertex_index+j].valid = valid;
        if (valid) {
#if defined(PAL3_ACTOR_DEPTH_CULL) && PAL3_ACTOR_DEPTH_CULL
            ++depth_valid;
            if((u32)projected.z<depth_nearest)depth_nearest=(u32)projected.z;
            if((u32)projected.z>depth_farthest)depth_farthest=(u32)projected.z;
#endif
#if defined(PAL3_ACTOR_CLIP_BOUNDS_CULL) && PAL3_ACTOR_CLIP_BOUNDS_CULL
            if(actor_clip_outcode)actor_clip_outcode&=pal3_actor_vertex_outcode(projected.x,projected.y);
#endif
            points[vertex_index+j].x = projected.x;
            points[vertex_index+j].y = projected.y;
            points[vertex_index+j].z = projected.z;
            if(pal3_aa_regions){
                if(projected.x<aa_left)aa_left=projected.x;
                if(projected.x>aa_right)aa_right=projected.x;
                if(projected.y<aa_top)aa_top=projected.y;
                if(projected.y>aa_bottom)aa_bottom=projected.y;
            }
        }
        }
    }
    pal3_aa_include(aa_left,aa_top,aa_right,aa_bottom);
#if defined(PAL3_ACTOR_CLIP_BOUNDS_CULL) && PAL3_ACTOR_CLIP_BOUNDS_CULL
    /* Keep original AA registration before skipping unsubmitted triangles. */
    if(actor_clip_outcode)return;
#endif
    int actor_inside=pal3_aa_regions && aa_left>=0 && aa_top>=0 &&
        aa_right<pal3_view_width && aa_bottom<pal3_view_height;
#if defined(PAL3_ACTOR_DEPTH_CULL) && PAL3_ACTOR_DEPTH_CULL
    if(actor_inside && depth_valid && !camera_game->combat.active &&
        pal3_actor_depth_blocked(renderer,aa_left,aa_top,aa_right,aa_bottom,
            depth_nearest,depth_farthest))return;
#endif
    /* Match the rasterizer's empty/offscreen rejection before reading UVs
     * and passing three full vertices. Both winding directions still draw. */
    for (triangle_index = 0u;
         triangle_index < actor->info->triangle_count;
         ++triangle_index) {
        const pal3_actor_triangle_disk_t *triangle=&actor->triangles[triangle_index];
        u32 i0=triangle->corner[0].vertex,i1=triangle->corner[1].vertex,i2=triangle->corner[2].vertex;
        if(i0>=actor->info->vertex_count || i1>=actor->info->vertex_count ||
            i2>=actor->info->vertex_count || triangle->texture>=actor->info->texture_count)continue;
        const pal3_screen_point_t *a=&points[i0],*b=&points[i1],*c=&points[i2];
        if(!a->valid || !b->valid || !c->valid)continue;
        if(!actor_inside && ((a->x<0 && b->x<0 && c->x<0) ||
            (a->x>=pal3_view_width && b->x>=pal3_view_width && c->x>=pal3_view_width) ||
            (a->y<0 && b->y<0 && c->y<0) ||
            (a->y>=pal3_view_height && b->y>=pal3_view_height && c->y>=pal3_view_height)))continue;
        if((u32)(b->x-a->x)*(u32)(c->y-a->y)==(u32)(c->x-a->x)*(u32)(b->y-a->y))continue;
        pal3_raster_vertex_t vertex[3]={
            {a->x,a->y,a->z,triangle->corner[0].u,actor->flip_v?-triangle->corner[0].v:triangle->corner[0].v},
            {b->x,b->y,b->z,triangle->corner[1].u,actor->flip_v?-triangle->corner[1].v:triangle->corner[1].v},
            {c->x,c->y,c->z,triangle->corner[2].u,actor->flip_v?-triangle->corner[2].v:triangle->corner[2].v}
        };
        const u16 *triangle_texture=actor->texture;
#if PAL3_ACTOR_LOD
        u32 texture_width=actor->info->texture_width;
        if(texture_override && !hazard_flash) {
            /* Actions can finish streaming on different frames. Geometry UVs
             * remain correct even when the texture override has another LOD. */
            u32 override_width=texture_override->info->texture_width;
            if(override_width!=texture_width)for(u32 j=0u;j<3u;++j) {
                vertex[j].u=(s32)((long long)vertex[j].u*override_width/texture_width);
                vertex[j].v=(s32)((long long)vertex[j].v*override_width/texture_width);
            }
            triangle_texture=texture_override->texture;texture_width=override_width;
        } else if(!hazard_flash)triangle_texture+=(u32)triangle->texture*texture_width*actor->info->texture_height;
        else triangle_texture=&hazard_texture;
        pal3_draw_triangle(renderer,vertex[0],vertex[1],vertex[2],triangle_texture,
            hazard_flash?1u:texture_width,opacity);
#else
        if(hazard_flash)triangle_texture=&hazard_texture;
        else triangle_texture+=(u32)triangle->texture*actor->info->texture_width*actor->info->texture_height;
        pal3_draw_triangle(renderer,vertex[0],vertex[1],vertex[2],
            !hazard_flash && texture_override?texture_override:triangle_texture,
            hazard_flash?1u:actor->info->texture_width,opacity);
#endif
    }
}

static u32 pal3_actor_frame_from_ticks(
    const pal3_actor_asset_t *actor, u32 ticks, int hold
)
{
    u32 duration;
    if (!actor || !actor->info || actor->info->frame_count < 2u)
        return 0u;
    if (hold)
        return actor->info->frame_count - 1u;
    duration = actor->duration_ticks;
    if (duration == 0u)
        duration = actor->info->frame_count * 2u;
    return (ticks % duration) *
        (actor->info->frame_count - 1u) / duration;
}

static u32 pal3_npc_animation_frame(
    const pal3_actor_asset_t *actor, const pal3_game_t *game,
    const pal3_npc_t *npc
)
{
    if (npc->moving)
        return pal3_actor_frame_from_ticks(actor, npc->movement_ticks, 0);
    if (npc->action_active)
        return pal3_actor_frame_from_ticks(actor, npc->action_ticks, npc->action_hold);
#ifdef H1PAL3_NATIVE
    /* An authored Hold can freeze its initial pose. Ordinary idle clips
     * still animate; the legacy renderer froze every stationary NPC. */
    if (!npc->initial_hold_frozen)
        return pal3_actor_frame_from_ticks(actor, game->logic_ticks, 0);
#else
    (void)game;
#endif
    return 0u;
}

static void pal3_draw_ski_path_actor(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    const pal3_actor_asset_t *actor,
    u32 path_index,
    s16 height_offset
)
{
    const pal3_ski_path_point_disk_t *point;
    if (!actor || path_index >= assets->scene.ski_path_count)
        return;
    point = &assets->scene.ski_path[path_index];
    pal3_draw_actor(
        renderer,
        assets->scene.info,
        actor,
        0,
        game,
        (s32)point->x * 65536,
        (s32)point->z * 65536,
        (s16)((s32)point->y + height_offset),
        g_pal3_sine_q15[point->facing_index & 15u],
        g_pal3_cosine_q15[point->facing_index & 15u],
        256u,
        0u,
        255u
    );
}

static void pal3_draw_ski_entities(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game
)
{
    const pal3_actor_asset_t *actor;
    u32 index;
    u32 end;
    if (!game->sailing_active || game->sailing_segment != 2u ||
        !assets->scene.ski_path || assets->scene.ski_path_count == 0u)
        return;
    actor = pal3_asset_find_actor_clip(
        assets, PAL3_SKI_BOARD_ACTOR_ID,
        PAL3_SKI_BOARD_ACTOR_ACTION
    );
    if (actor)
        pal3_draw_actor(
            renderer, assets->scene.info, actor, 0, game,
            game->player.world_x_q16,
            game->player.world_z_q16,
            (s16)((s32)game->player.world_y - 2),
            game->player.facing_x_q15,
            game->player.facing_z_q15,
            256u, 0u, 255u
        );
    actor = pal3_asset_find_actor_clip(
        assets, PAL3_SKI_ITEM_ACTOR_ID,
        PAL3_SKI_ITEM_ACTOR_ACTION
    );
    end = (u32)game->ski_path_index + 181u;
    if (end > assets->scene.ski_path_count)
        end = assets->scene.ski_path_count;
    for (index = (u32)game->ski_path_index + 1u;
         actor && index < end;
         ++index) {
        u32 event = assets->scene.ski_path[index].event;
        if (event >= PAL3_SKI_EVENT_OBSTACLE_FIRST &&
            event <= PAL3_SKI_EVENT_OBSTACLE_LAST) {
            pal3_draw_ski_path_actor(
                renderer, assets, game, actor, index, 0
            );
        } else if (event >= PAL3_SKI_EVENT_TREASURE_FIRST &&
                   event <= PAL3_SKI_EVENT_TREASURE_LAST) {
            u32 reward;
            u32 slot = event - PAL3_SKI_EVENT_TREASURE_FIRST;
            for (reward = 0u;
                 reward < PAL3_SKI_REWARD_COUNT;
                 ++reward) {
                if (slot == PAL3_SKI_REWARD_SLOT(
                        game->ski_reward_seed, reward
                    )) {
                    pal3_draw_ski_path_actor(
                        renderer, assets, game, actor, index, 70
                    );
                    break;
                }
            }
        }
    }
    if (game->ski_ball_index != 0u) {
        actor = pal3_asset_find_actor_clip(
            assets, PAL3_SKI_BALL_ACTOR_ID,
            PAL3_SKI_BALL_ACTOR_ACTION
        );
        pal3_draw_ski_path_actor(
            renderer, assets, game, actor,
            game->ski_ball_index, 0
        );
    }
}

static const pal3_actor_asset_t *pal3_combat_ally_actor(
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *ally
)
{
    const pal3_actor_asset_t *actor;
    const char *action = "Z04";
    pal3_combat_motion_t motion;
    if (!assets || !ally)
        return 0;
    motion = ally->alive
        ? (pal3_combat_motion_t)ally->motion
        : PAL3_COMBAT_MOTION_DEAD;
    switch (motion) {
    case PAL3_COMBAT_MOTION_ATTACK:
        action = "Z01";
        break;
    case PAL3_COMBAT_MOTION_CAST:
        action = "Z06";
        break;
    case PAL3_COMBAT_MOTION_ITEM:
        action = "Z12";
        break;
    case PAL3_COMBAT_MOTION_HIT:
        action = "Z05";
        break;
    case PAL3_COMBAT_MOTION_DEFEND:
        action = "Z15";
        break;
    case PAL3_COMBAT_MOTION_FLEE:
        action = "Z20";
        break;
    case PAL3_COMBAT_MOTION_VICTORY:
        action = "Z19";
        break;
    case PAL3_COMBAT_MOTION_DEAD:
        action = "Z18";
        break;
    case PAL3_COMBAT_MOTION_IDLE:
    default:
        if ((ally->status_mask & PAL3_COMBAT_STATE_BIT(
                PAL3_COMBAT_STATE_DYING
            )) != 0u ||
            (ally->max_hp > 0 && ally->hp > 0 &&
             ally->hp <= ally->max_hp / 10))
            action = "Z17";
        break;
    }
    actor = pal3_asset_find_actor_clip(
        assets, ally->model_actor_id, action
    );
    if (!actor && motion == PAL3_COMBAT_MOTION_HIT)
        actor = pal3_asset_find_actor_clip(
            assets, ally->model_actor_id, "Z142"
        );
    if (!actor)
        actor = pal3_asset_find_actor_clip(
            assets, ally->model_actor_id, "Z04"
        );
    return actor ? actor : pal3_asset_default_actor_clip(
        assets, ally->model_actor_id
    );
}

static const pal3_actor_asset_t *pal3_combat_enemy_actor(
    const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *enemy
)
{
    const pal3_actor_asset_t *actor = 0;
    const char *action = "Z1";
    pal3_combat_motion_t motion;
    if (!assets || !enemy)
        return 0;
    motion = enemy->alive
        ? (pal3_combat_motion_t)enemy->motion
        : PAL3_COMBAT_MOTION_DEAD;
    switch (motion) {
    case PAL3_COMBAT_MOTION_ATTACK:
        action = "G";
        break;
    case PAL3_COMBAT_MOTION_CAST:
        action = "X1";
        break;
    case PAL3_COMBAT_MOTION_HIT:
    case PAL3_COMBAT_MOTION_DEAD:
        action = "B";
        break;
    default:
        break;
    }
    actor = pal3_asset_find_actor_clip(
        assets, enemy->model_actor_id, action
    );
    if (!actor && motion == PAL3_COMBAT_MOTION_CAST)
        actor = pal3_asset_find_actor_clip(
            assets, enemy->model_actor_id, "X2"
        );
    if (!actor && motion == PAL3_COMBAT_MOTION_CAST)
        actor = pal3_asset_find_actor_clip(
            assets, enemy->model_actor_id, "X3"
        );
    if (!actor && motion == PAL3_COMBAT_MOTION_CAST)
        actor = pal3_asset_find_actor_clip(
            assets, enemy->model_actor_id, "G"
        );
    if (!actor)
        actor = pal3_asset_find_actor_clip(
            assets, enemy->model_actor_id, "Z1"
        );
    return actor ? actor : pal3_asset_default_actor_clip(
        assets, enemy->model_actor_id
    );
}

static u32 pal3_combat_actor_frame(
    const pal3_actor_asset_t *actor,
    const pal3_combatant_t *combatant
)
{
    u32 frame;
    if (!actor || !actor->info || actor->info->frame_count == 0u ||
        !combatant)
        return 0u;
    if (combatant->motion == PAL3_COMBAT_MOTION_IDLE)
        return combatant->action_ticks / 2u;
    frame = (u32)combatant->action_ticks *
        actor->info->frame_count /
        PAL3_COMBAT_MOTION_DURATION_TICKS;
    return frame < actor->info->frame_count
        ? frame : actor->info->frame_count - 1u;
}

static void pal3_draw_combo_weapon(
    pal3_renderer_t *renderer, const pal3_asset_bundle_t *assets,
    const pal3_game_t *game, const pal3_combatant_t *ally,
    const pal3_combo_actor_pose_t *pose)
{
    static pal3_vec3_disk_t vertices[PAL3_COMBO_WEAPON_MAX_VERTICES];
    pal3_actor_asset_t mesh;
    pal3_actor_info_t info;
    u32 index, item=0u;
    u8 hand;
    for (index=0u;index<PAL3_PARTY_MEMBER_CAPACITY;++index) {
        if (game->party_members[index].actor_id==ally->actor_id) {
            item=game->party_members[index].equipment_item_ids[PAL3_EQUIPMENT_WEAPON];
            break;
        }
    }
    if (!item || !pose->alpha) return;
    for (hand=0u;hand<2u;++hand) {
        if (pal3_combo_weapon_mesh(assets,pose,ally->actor_id,item,hand,
                &mesh,&info,vertices,PAL3_COMBO_WEAPON_MAX_VERTICES)!=1) continue;
        pal3_draw_actor(renderer,assets->scene.info,&mesh,0,game,
            pose->x_q16,pose->z_q16,(s16)(pose->y_q16/65536),
            pose->facing_x_q15,pose->facing_z_q15,256u,0u,pose->alpha);
    }
}

static int pal3_combat_skill_actor(pal3_asset_bundle_t *assets,const pal3_game_t *game,
    u32 side,u32 index,pal3_combo_actor_pose_t *pose,int load)
{
    const pal3_combat_t *c=&game->combat;
    const pal3_combatant_t *actor;
    const pal3_combat_effect_disk_t *effect;
    static const u16 roles[5]={101u,104u,106u,107u,102u};
    u32 role=10u;
    if(c->event_kind==PAL3_COMBAT_EVENT_ALLY_COMBO || !c->event_effect_ticks)return 0;
    if(side) {
        if(!c->event_source_side || c->event_source_index!=index || index>=c->enemy_count)return 0;
        actor=c->enemies+index;
    } else {
        if(index>=c->ally_count)return 0;
        actor=c->allies+index;
        for(role=0u;role<5u && roles[role]!=actor->actor_id;++role){}
        if(role==5u)return 0;
    }
    effect=pal3_asset_find_combat_effect(assets,c->event_id);if(!effect)return 0;
    for(u32 slot=0;slot<2u;++slot) {
        u32 wait=((u32)effect->wait_q4[slot]*30u+8u)/16u;
        pal3_skill_actor_sample_t row;
        if(!effect->effect_ids[slot] || effect->effect_ids[slot]==0xffffu || c->event_effect_age<wait)continue;
        if(pal3_skill_actor_sample(slot,c->event_effect_age-wait,role,actor->slot+1u,&row)!=1)continue;
        int native=pal3_skill_actor_native_frame(slot,actor->model_actor_id,&row);
        /* The original GotoAction leaves the current clip in place when the
         * installed enemy model has no such authored action (e.g. B27/Z05). */
        if(side && native==0)return 0;
        if(native<0)return -1;
        /* Preparing equipment may evict/move an actor cache entry. Complete
         * every load before borrowing the body pointer for this pose. */
        if(load && !side && pal3_skill_actor_weapon(slot,c->event_effect_age-wait,role,actor->slot+1u))
            for(u32 member=0;member<PAL3_PARTY_MEMBER_CAPACITY;++member)
                if(game->party_members[member].actor_id==actor->actor_id &&
                   pal3_combo_weapon_prepare(assets,game->party_members[member].equipment_item_ids[PAL3_EQUIPMENT_WEAPON])<0)return -1;
        char name[8],reverse[5];u32 n=row.action,digits=0,at=1;
        name[0]='Z';do {reverse[digits++]=(char)('0'+n%10u);n/=10u;}while(n);
        if(digits==1u)name[at++]='0';
        while(digits)name[at++]=reverse[--digits];
        name[at]=0;
        if(load && !pal3_asset_find_actor_clip(assets,actor->model_actor_id,name) &&
           pal3_asset_bundle_load_actor_clip(assets,actor->model_actor_id,name)!=PAL3_ASSET_OK)return -1;
        const pal3_actor_asset_t *clip=pal3_asset_find_actor_clip(assets,actor->model_actor_id,name);
        if(!clip || !clip->info || !clip->info->frame_count)return -1;
        bda_memset(pose,0,sizeof(*pose));pose->actor=clip;pose->action=row.action;
        pose->x_q16=row.x_q16;pose->y_q16=row.y_q16;pose->z_q16=row.z_q16;
        pose->frame=row.frame;pose->next_frame=row.next_frame;pose->frame_fraction_q16=row.fraction_q16;
        pose->clip_seconds_q16=row.clip_seconds_q16;
        pose->weapon_matrices=pal3_skill_actor_weapon(slot,c->event_effect_age-wait,role,actor->slot+1u);
        if(side) {
            pose->x_q16+=actor->world_x_q16;pose->y_q16+=(s32)actor->world_y*65536;pose->z_q16+=actor->world_z_q16;
        }
        if(pose->frame>=clip->info->frame_count || pose->next_frame>=clip->info->frame_count)return -1;
        pose->facing_x_q15=row.facing_x_q15;pose->facing_z_q15=row.facing_z_q15;pose->alpha=row.alpha;
        pose->left_weapon=(row.flags&2u)!=0;pose->right_weapon=(row.flags&4u)!=0;
        return 1;
    }
    return 0;
}

static void pal3_draw_combat_actors(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game
)
{
    const pal3_combat_t *combat = &game->combat;
    static pal3_vec3_disk_t combo_vertices[PAL3_COMBO_ACTOR_MAX_VERTICES];
    u32 index;
    for (index = 0u; index < combat->ally_count; ++index) {
        const pal3_combatant_t *ally = &combat->allies[index];
        const pal3_actor_asset_t *actor;
        pal3_combo_actor_pose_t pose;
        if(pal3_combat_skill_actor((pal3_asset_bundle_t *)assets,game,0u,index,&pose,0)==1) {
            pal3_actor_asset_t mesh;pal3_actor_info_t info;
            if(pal3_combo_actor_mesh(&pose,&mesh,&info,combo_vertices,PAL3_COMBO_ACTOR_MAX_VERTICES)==1)
                pal3_draw_actor(renderer,assets->scene.info,&mesh,0,game,pose.x_q16,pose.z_q16,
                    (s16)(pose.y_q16/65536),pose.facing_x_q15,pose.facing_z_q15,256u,0u,pose.alpha);
            pal3_draw_combo_weapon(renderer,assets,game,ally,&pose);
            continue;
        }
        if (combat->combo_pending == 1u &&
            combat->event_kind == PAL3_COMBAT_EVENT_ALLY_COMBO &&
            pal3_combo_actor_sample(assets, combat->event_id,
                combat->event_effect_age, ally->actor_id, (u8)(ally->slot + 1u), &pose) == 1) {
            if (pose.alpha) {
                pal3_actor_asset_t mesh;
                pal3_actor_info_t info;
                if (pal3_combo_actor_mesh(&pose,&mesh,&info,combo_vertices,
                        PAL3_COMBO_ACTOR_MAX_VERTICES)==1)
                    pal3_draw_actor(renderer, assets->scene.info, &mesh, 0, game,
                        pose.x_q16, pose.z_q16, (s16)(pose.y_q16 / 65536),
                        pose.facing_x_q15, pose.facing_z_q15, 256u, 0u, pose.alpha);
            }
            pal3_draw_combo_weapon(renderer,assets,game,ally,&pose);
            continue;
        }
        actor = pal3_combat_ally_actor(assets, ally);
        if (!actor)
            continue;
        pal3_draw_actor(
            renderer,
            assets->scene.info,
            actor,
            0,
            game,
            ally->world_x_q16,
            ally->world_z_q16,
            ally->world_y,
            ally->facing_x_q15,
            ally->facing_z_q15,
            256u,
            pal3_combat_actor_frame(actor, ally),
            255u
        );
    }
    for (index = 0u; index < combat->enemy_count; ++index) {
        const pal3_combatant_t *enemy = &combat->enemies[index];
        const pal3_actor_asset_t *actor;
        u8 alpha = 255u;
        pal3_combo_actor_pose_t skill_pose;
        if(pal3_combat_skill_actor((pal3_asset_bundle_t *)assets,game,1u,index,&skill_pose,0)==1) {
            pal3_actor_asset_t mesh;pal3_actor_info_t info;
            if(pal3_combo_actor_mesh(&skill_pose,&mesh,&info,combo_vertices,PAL3_COMBO_ACTOR_MAX_VERTICES)==1)
                pal3_draw_actor(renderer,assets->scene.info,&mesh,0,game,skill_pose.x_q16,skill_pose.z_q16,
                    (s16)(skill_pose.y_q16/65536),skill_pose.facing_x_q15,skill_pose.facing_z_q15,256u,0u,skill_pose.alpha);
            continue;
        }
        if (enemy->escaped)
            continue;
        if (!enemy->alive) {
            if (enemy->action_ticks >=
                PAL3_COMBAT_MOTION_DURATION_TICKS)
                continue;
            alpha = (u8)(255u -
                (u32)enemy->action_ticks * 255u /
                PAL3_COMBAT_MOTION_DURATION_TICKS);
        }
        if (combat->phase == PAL3_COMBAT_PHASE_ENEMY_FLEE &&
            combat->acting_index == index)
            alpha = (u8)(combat->phase_ticks * 255u / 30u);
        actor = pal3_combat_enemy_actor(assets, enemy);
        if (!actor)
            continue;
        pal3_draw_actor(
            renderer,
            assets->scene.info,
            actor,
            0,
            game,
            enemy->world_x_q16,
            enemy->world_z_q16,
            enemy->world_y,
            enemy->facing_x_q15,
            enemy->facing_z_q15,
            256u,
            pal3_combat_actor_frame(actor, enemy),
            alpha
        );
    }
    if (combat->combo_pending==1u && combat->event_kind==PAL3_COMBAT_EVENT_ALLY_COMBO) {
        for (index=0u;index<combat->ally_count;++index) {
            const pal3_combatant_t *ally=&combat->allies[index];
            u32 member,item=0u,triangle;
            u8 hand;
            pal3_blade_vertex_t vertices[3];
            for (member=0u;member<PAL3_PARTY_MEMBER_CAPACITY;++member)
                if (game->party_members[member].actor_id==ally->actor_id) {
                    item=game->party_members[member].equipment_item_ids[PAL3_EQUIPMENT_WEAPON];
                    break;
                }
            for (hand=0u;hand<2u;++hand)
                for (triangle=0u;triangle<512u;++triangle) {
                    if (pal3_combo_weapon_trail(assets,combat->event_id,
                            combat->event_effect_age,ally->actor_id,(u8)(ally->slot+1u),
                            item,hand,triangle,vertices)!=1) break;
                    pal3_renderer_draw_blade_triangle(renderer,assets->scene.info,game,vertices);
                }
        }
    }
}

static void pal3_draw_controls(
    pal3_renderer_t *renderer, const pal3_input_state_t *input
)
{
#ifdef H1PAL3_NATIVE
    /* H1 uses its keyboard; keep the scene and battle UI unobstructed. */
    (void)renderer;
    (void)input;
#else
    u16 normal = 0x7befu;
    u16 active = 0xffe0u;
    pal3_outline_rect(
        renderer, 43, 145, 30, 82,
        (input->held & (PAL3_ACTION_UP | PAL3_ACTION_DOWN))
            ? active : normal
    );
    pal3_outline_rect(
        renderer, 17, 171, 82, 30,
        (input->held & (PAL3_ACTION_LEFT | PAL3_ACTION_RIGHT))
            ? active : normal
    );
    pal3_outline_rect(
        renderer, 260, 162, 48, 48,
        (input->held & PAL3_ACTION_CONFIRM) ? active : normal
    );
    pal3_draw_text(renderer, 277, 183, "A", 0xffffu);
    pal3_outline_rect(
        renderer, 210, 190, 36, 32,
        (input->held & PAL3_ACTION_CANCEL) ? active : normal
    );
    pal3_draw_text(renderer, 225, 202, "B", 0xffffu);
    pal3_outline_rect(
        renderer, 282, 8, 30, 30,
        (input->held & PAL3_ACTION_MENU) ? active : normal
    );
    pal3_draw_text(renderer, 288, 19, "MENU", 0xffffu);
    if (input->pointer_down) {
        pal3_fill_rect(
            renderer,
            (s32)input->pointer_x - 2,
            (s32)input->pointer_y - 2,
            5,
            5,
            0xf81fu
        );
    }
#endif
}

static void __attribute__((unused)) pal3_draw_combat_hp(
    pal3_renderer_t *renderer,
    s32 x,
    s32 y,
    s32 width,
    const pal3_combatant_t *combatant,
    u16 color
)
{
    s32 fill = 0;
    if (!combatant)
        return;
    if (combatant->max_hp > 0 && combatant->hp > 0)
        fill = (s32)(
            (u32)width * (u32)combatant->hp /
            (u32)combatant->max_hp
        );
    pal3_fill_rect(renderer, x, y, width, 6, 0x2104u);
    if (fill > 0)
        pal3_fill_rect(renderer, x, y, fill, 6, color);
    pal3_outline_rect(renderer, x, y, width, 6, 0xffffu);
}

static void __attribute__((unused)) pal3_draw_combat_time(
    pal3_renderer_t *renderer,
    s32 x,
    s32 y,
    s32 width,
    const pal3_combatant_t *combatant
)
{
    s32 fill = 0;
    u16 color = 0x07ffu;
    if (!combatant)
        return;
    if (combatant->casting &&
        combatant->cast_total_ticks != 0u) {
        u32 elapsed = (u32)combatant->cast_total_ticks -
            combatant->cast_ticks;
        fill = (s32)(
            (u32)width * elapsed /
            combatant->cast_total_ticks
        );
        color = 0xf81fu;
    } else {
        u32 gauge = combatant->time_gauge;
        if (gauge > PAL3_COMBAT_TIME_READY)
            gauge = PAL3_COMBAT_TIME_READY;
        fill = (s32)(
            (u32)width * gauge / PAL3_COMBAT_TIME_READY
        );
    }
    pal3_fill_rect(renderer, x, y, width, 4, 0x2104u);
    if (fill > 0)
        pal3_fill_rect(renderer, x, y, fill, 4, color);
    pal3_outline_rect(renderer, x, y, width, 4, 0x7befu);
}

static const char *pal3_combat_status_tag(u32 status_mask)
{
    static const struct {
        u32 mask;
        const char *tag;
    } tags[] = {
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_DEATH), "DOWN" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_PARALYSIS), "PAR" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_SEAL), "SEAL" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_FORBIDDEN), "BAN" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_SLEEP), "SLP" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_CHAOS), "CHA" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_MADNESS), "MAD" },
        { PAL3_PERSISTENT_STATUS_MASK, "POI" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_ATTACK_DECREASE), "ATK-" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_DEFENSE_DECREASE), "DEF-" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_SPEED_DECREASE), "SPD-" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_LUCK_DECREASE), "LCK-" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_ATTACK_INCREASE), "ATK+" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_DEFENSE_INCREASE), "DEF+" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_SPEED_INCREASE), "SPD+" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_LUCK_INCREASE), "LCK+" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_REFLECTION), "MIR" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_WALL), "WAL" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_WARD), "WRD" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_INVISIBLE), "INV" },
        { PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_POISON_RESIST), "PRS" }
    };
    u32 index;
    for (index = 0u; index < sizeof(tags) / sizeof(tags[0]); ++index) {
        if ((status_mask & tags[index].mask) != 0u)
            return tags[index].tag;
    }
    return 0;
}

static int pal3_project_world_point(
    const pal3_scene_info_t *scene_info,
    const pal3_game_t *game,
    s32 world_x,
    s32 world_y,
    s32 world_z,
    pal3_raster_vertex_t *point
);

typedef struct pal3_combat_effect_view {
    u16 effect_id;
    u8 flags;
    u8 wait_q4;
    u8 duration_q4;
    u16 color;
} pal3_combat_effect_view_t;

static void pal3_draw_effect_texture(
    pal3_renderer_t *renderer,
    const pal3_combat_asset_t *combat,
    const pal3_combat_effect_visual_texture_disk_t *texture,
    s32 center_x,
    s32 center_y,
    s32 size,
    u8 opacity,
    u32 dither_phase
)
{
    static const u8 dither[16] = {
        0u, 8u, 2u, 10u,
        12u, 4u, 14u, 6u,
        3u, 11u, 1u, 9u,
        15u, 7u, 13u, 5u,
    };
    s32 left;
    s32 top;
    s32 start_x;
    s32 start_y;
    s32 end_x;
    s32 end_y;
    s32 y;
    if (!renderer || !combat || !texture || opacity == 0u || size <= 0)
        return;
    left = center_x - size / 2;
    top = center_y - size / 2;
    start_x = pal3_clamp(left, 0, (s32)PAL3_LOGICAL_WIDTH);
    start_y = pal3_clamp(top, 0, (s32)PAL3_LOGICAL_HEIGHT);
    end_x = pal3_clamp(left + size, 0, (s32)PAL3_LOGICAL_WIDTH);
    end_y = pal3_clamp(top + size, 0, (s32)PAL3_LOGICAL_HEIGHT);
    for (y = start_y; y < end_y; ++y) {
        u32 source_y = (u32)(y - top) * texture->height / (u32)size;
        s32 x;
        for (x = start_x; x < end_x; ++x) {
            u32 source_x =
                (u32)(x - left) * texture->width / (u32)size;
            u32 source = source_y * texture->width + source_x;
            u32 alpha = combat->effect_visual_alpha[
                texture->first_alpha + source
            ];
            u32 combined = (alpha * opacity + 127u) / 255u;
            u32 pattern = (((u32)y + dither_phase) & 3u) * 4u +
                (((u32)x + dither_phase * 3u) & 3u);
            if (combined == 0u ||
                (combined < 255u &&
                 (u32)dither[pattern] * 16u + 8u >= combined))
                continue;
            renderer->pixels[(u32)y * PAL3_LOGICAL_WIDTH + (u32)x] =
                combat->effect_visual_pixels[
                    texture->first_pixel + source
                ];
        }
    }
}

static int pal3_draw_effect_visual(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_scene_info_t *scene_info,
    const pal3_game_t *game,
    u32 effect_group_id,
    u32 elapsed_ticks,
    s32 anchor_x_q16,
    s32 anchor_y_q16,
    s32 anchor_z_q16
)
{
    const pal3_combat_effect_visual_group_disk_t *group =
        pal3_asset_find_effect_visual_group(assets, effect_group_id);
    u32 index;
    if (!group || !renderer || !assets || !scene_info || !game)
        return 0;
    for (index = 0u; index < group->object_count; ++index) {
        const pal3_combat_effect_visual_object_disk_t *object =
            &assets->combat.effect_visual_objects[
                group->first_object + index
            ];
        const pal3_combat_effect_visual_texture_disk_t *texture =
            &assets->combat.effect_visual_textures[
                object->texture_index
            ];
        long long x_q16 = anchor_x_q16 +
            (long long)object->position[0] * 65536;
        long long y_q16 = anchor_y_q16 +
            (long long)object->position[1] * 65536;
        long long z_q16 = anchor_z_q16 +
            (long long)object->position[2] * 65536;
        long long alpha_q16 = (long long)object->initial_alpha * 65536;
        pal3_raster_vertex_t point;
        s32 screen_size;
        u32 task_index;
        for (task_index = 0u;
             task_index < object->task_count;
             ++task_index) {
            const pal3_combat_effect_visual_task_disk_t *task =
                &assets->combat.effect_visual_tasks[
                    object->first_task + task_index
                ];
            u32 active_ticks;
            if (elapsed_ticks <= task->start_ticks)
                continue;
            active_ticks = elapsed_ticks - task->start_ticks;
            if (active_ticks > task->duration_ticks)
                active_ticks = task->duration_ticks;
            x_q16 += pal3_div_s64_s32(
                (long long)task->speed_x * active_ticks * 65536,
                30
            );
            y_q16 += pal3_div_s64_s32(
                (long long)task->speed_y * active_ticks * 65536,
                30
            );
            z_q16 += pal3_div_s64_s32(
                (long long)task->speed_z * active_ticks * 65536,
                30
            );
            alpha_q16 += pal3_div_s64_s32(
                (long long)task->speed_alpha * active_ticks * 65536,
                30
            );
        }
        if (alpha_q16 <= 0 ||
            !pal3_project_world_point(
                scene_info,
                game,
                (s32)(x_q16 >> 16),
                (s32)(y_q16 >> 16),
                (s32)(z_q16 >> 16),
                &point
            ))
            continue;
        if (alpha_q16 > 255 * 65536)
            alpha_q16 = 255 * 65536;
        screen_size = (s32)(
            (long long)object->size * 2 *
            pal3_camera_focal_length(scene_info,game) /
            point.z
        );
        screen_size = pal3_clamp(screen_size, 1, 128);
        pal3_draw_effect_texture(
            renderer,
            &assets->combat,
            texture,
            point.x,
            point.y,
            screen_size,
            (u8)(alpha_q16 >> 16),
            index
        );
    }
    return 1;
}

static u16 pal3_combat_element_color(u32 element)
{
    static const u16 colors[5] = {
        0x07ffu, /* water */
        0xf800u, /* fire */
        0x07e0u, /* wind */
        0xf81fu, /* thunder */
        0xffe0u  /* earth */
    };
    return element < 5u ? colors[element] : 0xffffu;
}

static void pal3_combat_event_effects(
    const pal3_asset_bundle_t *assets,
    const pal3_combat_t *combat,
    pal3_combat_effect_view_t result[2]
)
{
    const pal3_combat_effect_disk_t *effect;
    u32 best_element = 5u;
    u32 best_value = 0u;
    u32 index;
    u16 color = 0xffffu;
    for (index = 0u; index < 2u; ++index) {
        result[index].effect_id = 0xffffu;
        result[index].flags = 0u;
        result[index].wait_q4 = 0u;
        result[index].duration_q4 = 0u;
        result[index].color = color;
    }
    if (!assets || !combat || combat->event_id == 0u)
        return;
    if (combat->event_kind == PAL3_COMBAT_EVENT_ALLY_ITEM) {
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(assets, combat->event_id);
        if (!item)
            return;
        color = 0x07e0u;
        for (index = 0u; index < 5u; ++index) {
            if ((u32)item->element_attributes[index] > best_value) {
                best_value = item->element_attributes[index];
                best_element = index;
            }
        }
    } else if (
        combat->event_kind == PAL3_COMBAT_EVENT_ALLY_SKILL ||
        combat->event_kind == PAL3_COMBAT_EVENT_ENEMY_SKILL
    ) {
        const pal3_combat_skill_disk_t *skill =
            pal3_asset_find_combat_skill(assets, combat->event_id);
        if (!skill)
            return;
        for (index = 0u; index < 5u; ++index) {
            s32 signed_value = skill->element_attributes[index];
            u32 value = signed_value >= 0
                ? (u32)signed_value
                : (u32)(-(signed_value + 1)) + 1u;
            if (value > best_value) {
                best_value = value;
                best_element = index;
            }
        }
    }
    if (best_element < 5u)
        color = pal3_combat_element_color(best_element);
    effect = pal3_asset_find_combat_effect(
        assets, combat->event_id
    );
    if (!effect)
        return;
    for (index = 0u; index < 2u; ++index) {
        result[index].effect_id = effect->effect_ids[index];
        result[index].flags = effect->flags[index];
        result[index].wait_q4 = effect->wait_q4[index];
        result[index].duration_q4 = effect->duration_q4[index];
        result[index].color = color;
    }
}

static void pal3_draw_combat_effect(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_scene_info_t *scene_info,
    const pal3_game_t *game,
    const pal3_combatant_t *combatant,
    const pal3_combat_feedback_t *feedback,
    const pal3_combat_effect_view_t *effect,
    u32 phase,
    s32 fallback_x,
    s32 fallback_y
)
{
    pal3_raster_vertex_t point;
    s32 x = fallback_x;
    s32 y = fallback_y;
    s32 height = 70;
    s32 radius;
    u32 local_phase;
    u32 wait_ticks;
    u32 duration_ticks;
    u32 style;
    u32 baked_slot=0u;
    pal3_combatant_t anchor;
    if (!renderer || !combatant || !effect ||
        effect->effect_id == 0u ||
        effect->effect_id == 0xffffu)
        return;
    wait_ticks = ((u32)effect->wait_q4 * 30u + 8u) / 16u;
    duration_ticks =
        ((u32)effect->duration_q4 * 30u + 8u) / 16u;
    {
        const pal3_combat_effect_disk_t *link=pal3_asset_find_combat_effect(assets,game->combat.event_id);
        if(link && link->effect_ids[0]!=effect->effect_id)baked_slot=1u;
        u32 original=pal3_baked_skill_ticks(renderer,assets,baked_slot,effect->effect_id);
        if(original>duration_ticks)duration_ticks=original;
    }
    if (phase < wait_ticks)
        return;
    local_phase = phase - wait_ticks;
    if ((duration_ticks == 0u && local_phase != 0u) ||
        (duration_ticks != 0u && local_phase >= duration_ticks))
        return;
    if ((effect->flags & PAL3_COMBAT_EFFECT_RECEIVER_ACTOR) != 0u)
        height = 105;
    if(effect->flags&5u) {
        const pal3_combat_t *c=&game->combat;
        if(!c->event_source_side && c->event_source_index<c->ally_count)combatant=&c->allies[c->event_source_index];
        else if(c->event_source_side && c->event_source_index<c->enemy_count)combatant=&c->enemies[c->event_source_index];
    } else if(effect->flags&2u) {
        const pal3_combat_t *c=&game->combat;long long sums[3]={0,0,0};u32 count=0u;
        for(u32 side=0u;side<2u;++side) {
            const pal3_combatant_t *list=side?c->enemies:c->allies;
            u32 n=side?c->enemy_count:c->ally_count,mask=side?c->event_enemy_target_mask:c->event_ally_target_mask;
            for(u32 i=0;i<n;++i)if(mask&(1u<<i)) {
                sums[0]+=list[i].world_x_q16;sums[1]+=list[i].world_y;sums[2]+=list[i].world_z_q16;++count;
            }
        }
        if(count){anchor=*combatant;anchor.world_x_q16=(s32)(sums[0]/count);anchor.world_y=(s16)(sums[1]/count);
            anchor.world_z_q16=(s32)(sums[2]/count);combatant=&anchor;}
    }
    if(pal3_draw_baked_skill(renderer,assets,game,baked_slot,effect->effect_id,local_phase,
            combatant->world_x_q16/4096,(s32)combatant->world_y*16,combatant->world_z_q16/4096))return;
    if (pal3_draw_effect_visual(
            renderer,
            assets,
            scene_info,
            game,
            effect->effect_id,
            local_phase,
            combatant->world_x_q16,
            ((s32)combatant->world_y + height) * 65536,
            combatant->world_z_q16
        ))
        return;
    if (scene_info && pal3_project_world_point(
            scene_info,
            game,
            combatant->world_x_q16 >> 16,
            (s32)combatant->world_y + height,
            combatant->world_z_q16 >> 16,
            &point
        )) {
        x = point.x;
        y = point.y;
    }
    radius = 9 + (s32)(effect->effect_id % 7u) +
        (s32)(local_phase & 3u);
    radius = pal3_clamp(radius, 7, 34);
    style = effect->effect_id % 3u;
    if (style == 0u) {
        pal3_draw_line(
            renderer, x, y - radius, x + radius, y, effect->color
        );
        pal3_draw_line(
            renderer, x + radius, y, x, y + radius, effect->color
        );
        pal3_draw_line(
            renderer, x, y + radius, x - radius, y, effect->color
        );
        pal3_draw_line(
            renderer, x - radius, y, x, y - radius, effect->color
        );
    } else if (style == 1u) {
        pal3_draw_line(
            renderer, x - radius, y, x + radius, y, effect->color
        );
        pal3_draw_line(
            renderer, x, y - radius, x, y + radius, effect->color
        );
        pal3_draw_line(
            renderer,
            x - radius / 2,
            y - radius / 2,
            x + radius / 2,
            y + radius / 2,
            effect->color
        );
        pal3_draw_line(
            renderer,
            x + radius / 2,
            y - radius / 2,
            x - radius / 2,
            y + radius / 2,
            effect->color
        );
    } else {
        pal3_outline_rect(
            renderer,
            x - radius,
            y - radius,
            radius * 2 + 1,
            radius * 2 + 1,
            effect->color
        );
        pal3_outline_rect(
            renderer,
            x - radius / 2,
            y - radius / 2,
            radius + 1,
            radius + 1,
            effect->color
        );
    }
    if (feedback && feedback->ticks != 0u &&
        (feedback->flags & PAL3_COMBAT_FEEDBACK_CRITICAL) != 0u) {
        pal3_draw_line(
            renderer,
            x - radius - 3,
            y - radius - 3,
            x + radius + 3,
            y + radius + 3,
            0xffe0u
        );
    }
}

void pal3_renderer_prepare_combat_effects(pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,pal3_game_t *game)
{
    const pal3_combat_effect_disk_t *effect;
    pal3_combat_t *combat;
    pal3_combo_camera_pose_t camera_pose;
    int camera_active=0;
    if(!renderer || !assets || !game || !game->combat.active)return;
    combat=&game->combat;
    if(!combat->event_effect_ticks || combat->event_kind==PAL3_COMBAT_EVENT_ALLY_COMBO)goto restore_camera;
    effect=pal3_asset_find_combat_effect(assets,combat->event_id);
    if(!effect)goto restore_camera;
    for(u32 i=0;i<2u;++i) {
        if(!effect->effect_ids[i] || effect->effect_ids[i]==0xffffu)continue;
        u32 count=pal3_baked_skill_ticks(renderer,assets,i,effect->effect_ids[i]);
          if(count)combat->skill_visual_pending=1u;
        u32 total=count+((u32)effect->wait_q4[i]*30u+8u)/16u;
        if(count && total>combat->event_effect_age && total-combat->event_effect_age>combat->event_effect_ticks)
            combat->event_effect_ticks=(u16)(total-combat->event_effect_age);
        u32 wait=((u32)effect->wait_q4[i]*30u+8u)/16u;
        if(combat->event_effect_age>=wait) {
            const pal3_combatant_t *source=0;
            if(combat->event_source_side && combat->event_source_index<combat->enemy_count)source=combat->enemies+combat->event_source_index;
            if(!combat->event_source_side && combat->event_source_index<combat->ally_count)source=combat->allies+combat->event_source_index;
            u32 target=0,mask=combat->event_source_side?combat->event_ally_target_mask:combat->event_enemy_target_mask;
            const pal3_combatant_t *targets=combat->event_source_side?combat->allies:combat->enemies;
            u32 target_count=combat->event_source_side?combat->ally_count:combat->enemy_count;
            for(u32 t=0;t<target_count;++t)if(mask&(1u<<t)){target=targets[t].slot;break;}
            if(source) {
                int active=pal3_skill_camera_sample(i,combat->event_effect_age-wait,
                    combat->event_source_side,source->slot,target,&camera_pose);
                if(active>0)camera_active=active;
            }
        }
    }
    for(u32 side=0;side<2u;++side)for(u32 index=0;index<(side?combat->enemy_count:combat->ally_count);++index) {
        pal3_combo_actor_pose_t actor;
        if(pal3_combat_skill_actor((pal3_asset_bundle_t *)assets,game,side,index,&actor,1)<0)combat->presentation_error=1u;
    }
restore_camera:
    if(camera_active) {
        if(!combat->skill_camera_active) {pal3_camera_state_save(game,&combat->skill_camera);combat->skill_camera_active=1u;}
        if(camera_active==2) {
            const pal3_camera_state_t *s=&combat->skill_camera;
            pal3_combo_camera_pose_t base={s->eye_x_q16,s->eye_y_q16,s->eye_z_q16,
                s->right_x_q15,s->right_y_q15,s->right_z_q15,s->up_x_q15,s->up_y_q15,s->up_z_q15,
                s->forward_x_q15,s->forward_y_q15,s->forward_z_q15};
            if(!pal3_skill_camera_relative(&base,&camera_pose)){combat->presentation_error=1u;return;}
        }
        game->camera_eye_x_q16=camera_pose.eye_x_q16;game->camera_eye_y_q16=camera_pose.eye_y_q16;game->camera_eye_z_q16=camera_pose.eye_z_q16;
        game->camera_right_x_q15=camera_pose.right_x_q15;game->camera_right_y_q15=camera_pose.right_y_q15;game->camera_right_z_q15=camera_pose.right_z_q15;
        game->camera_up_x_q15=camera_pose.up_x_q15;game->camera_up_y_q15=camera_pose.up_y_q15;game->camera_up_z_q15=camera_pose.up_z_q15;
        game->camera_forward_x_q15=camera_pose.forward_x_q15;game->camera_forward_y_q15=camera_pose.forward_y_q15;game->camera_forward_z_q15=camera_pose.forward_z_q15;
        game->camera_mode=PAL3_CAMERA_SCRIPT;
    } else if(combat->skill_camera_active) {
        pal3_camera_state_restore(game,&combat->skill_camera);combat->skill_camera_active=0u;
    }
}

static u32 pal3_combat_feedback_magnitude(s32 value)
{
    if (value >= 0)
        return (u32)value;
    return (u32)(-(value + 1)) + 1u;
}

static void __attribute__((unused)) pal3_draw_combat_feedback(
    pal3_renderer_t *renderer,
    const pal3_scene_info_t *scene_info,
    const pal3_game_t *game,
    const pal3_combatant_t *combatant,
    const pal3_combat_feedback_t *feedback,
    s32 fallback_x,
    s32 fallback_y
)
{
    pal3_raster_vertex_t point;
    const char *status;
    s32 x = fallback_x;
    s32 y = fallback_y;
    s32 row = 0;
    s32 lines = 0;
    s32 height;
    u16 outline = 0x7befu;
    if (!feedback || feedback->ticks == 0u)
        return;
    if ((feedback->flags & PAL3_COMBAT_FEEDBACK_MISS) != 0u)
        ++lines;
    if ((feedback->flags & PAL3_COMBAT_FEEDBACK_CRITICAL) != 0u) {
        ++lines;
        outline = 0xffe0u;
    }
    if (feedback->hp_delta != 0)
        ++lines;
    if (feedback->sp_delta != 0)
        ++lines;
    if (feedback->mp_delta != 0)
        ++lines;
    if (feedback->status_added != 0u)
        ++lines;
    if (feedback->status_removed != 0u)
        ++lines;
    if (lines == 0)
        return;
    height = lines * 9 + 5;
    if (scene_info && pal3_project_world_point(
            scene_info,
            game,
            combatant->world_x_q16 >> 16,
            (s32)combatant->world_y + 145,
            combatant->world_z_q16 >> 16,
            &point
        )) {
        x = point.x - 32;
        y = point.y - height -
            (s32)((PAL3_COMBAT_FEEDBACK_DURATION -
                   feedback->ticks) / 4u);
    }
    x = pal3_clamp(x, 1, (s32)PAL3_LOGICAL_WIDTH - 65);
    y = pal3_clamp(y, 35, (s32)PAL3_LOGICAL_HEIGHT - height - 1);
    pal3_fill_rect(renderer, x, y, 64, height, 0x0841u);
    pal3_outline_rect(renderer, x, y, 64, height, outline);
    x += 4;
    y += 3;
    if ((feedback->flags & PAL3_COMBAT_FEEDBACK_MISS) != 0u) {
        pal3_draw_text(renderer, x, y + row * 9, "MISS", 0xbdf7u);
        ++row;
    }
    if ((feedback->flags & PAL3_COMBAT_FEEDBACK_CRITICAL) != 0u) {
        pal3_draw_text(renderer, x, y + row * 9, "CRITICAL", 0xffe0u);
        ++row;
    }
    if (feedback->hp_delta != 0) {
        pal3_draw_metric_color(
            renderer, x, y + row * 9,
            feedback->hp_delta < 0 ? "DMG:" : "HP+:",
            pal3_combat_feedback_magnitude(feedback->hp_delta),
            feedback->hp_delta < 0 ? 0xf800u : 0x07e0u
        );
        ++row;
    }
    if (feedback->sp_delta != 0) {
        pal3_draw_metric_color(
            renderer, x, y + row * 9,
            feedback->sp_delta < 0 ? "SP-:" : "SP+:",
            pal3_combat_feedback_magnitude(feedback->sp_delta),
            feedback->sp_delta < 0 ? 0xf81fu : 0x07ffu
        );
        ++row;
    }
    if (feedback->mp_delta != 0) {
        pal3_draw_metric_color(
            renderer, x, y + row * 9,
            feedback->mp_delta < 0 ? "MP-:" : "MP+:",
            pal3_combat_feedback_magnitude(feedback->mp_delta),
            feedback->mp_delta < 0 ? 0xf81fu : 0x07ffu
        );
        ++row;
    }
    status = pal3_combat_status_tag(feedback->status_added);
    if (feedback->status_added != 0u) {
        pal3_draw_text(renderer, x, y + row * 9, "STATE", 0xffe0u);
        if (status)
            pal3_draw_text(renderer, x + 34, y + row * 9, status, 0xffe0u);
        ++row;
    }
    status = pal3_combat_status_tag(feedback->status_removed);
    if (feedback->status_removed != 0u) {
        pal3_draw_text(renderer, x, y + row * 9, "CURE", 0x07ffu);
        if (status)
            pal3_draw_text(renderer, x + 28, y + row * 9, status, 0x07ffu);
    }
}

static void __attribute__((unused)) pal3_draw_combat_event(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_combat_t *combat
)
{
    const char *name = 0;
    if (!combat || combat->event_ticks == 0u)
        return;
    if (combat->event_kind == PAL3_COMBAT_EVENT_ALLY_ATTACK)
        name = "ATTACK";
    else if (combat->event_kind == PAL3_COMBAT_EVENT_ENEMY_ATTACK)
        name = "ENEMY ATTACK";
    else if (combat->event_kind == PAL3_COMBAT_EVENT_ALLY_COMBO) {
        const pal3_combo_definition_t *combo = pal3_combo_find(combat->event_id);
        if (combo)
            name = combo->name;
    }
    else if (combat->event_kind == PAL3_COMBAT_EVENT_ALLY_ITEM) {
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(assets, combat->event_id);
        if (item)
            name = pal3_asset_combat_string(assets, item->name_offset);
    } else {
        const pal3_combat_skill_disk_t *skill =
            pal3_asset_find_combat_skill(assets, combat->event_id);
        if (skill)
            name = pal3_asset_combat_string(assets, skill->name_offset);
    }
    if (!name)
        name = combat->event_kind == PAL3_COMBAT_EVENT_ALLY_ITEM
            ? "ITEM" : "SKILL";
    pal3_fill_rect(renderer, 78, 38, 164, 17, 0x0841u);
    pal3_outline_rect(renderer, 78, 38, 164, 17, 0xffe0u);
    pal3_draw_utf8_line(renderer, &assets->font, name, 86, 42, 0xffffu);
}

static void pal3_draw_combat_target_pointer(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game
)
{
    const pal3_combat_t *combat;
    const pal3_combatant_t *target = 0;
    const pal3_image_asset_t *list_art;
    pal3_raster_vertex_t point;
    u32 frame;
    if (!renderer || !assets || !game || !assets->scene.info)
        return;
#ifdef H1PAL3_NATIVE
    {
        int enemy;u32 mask=pal3_game_combat_ui_target_mask(game,assets,&enemy),index;
        list_art=pal3_asset_find_portrait(assets,"COMBATLISTUI");if(!list_art || !mask)return;
        frame=(game->logic_ticks/5u)%11u;
        for(index=0;index<(enemy?game->combat.enemy_count:game->combat.ally_count);++index){
            if(!(mask&(1u<<index)))continue;
            target=enemy?&game->combat.enemies[index]:&game->combat.allies[index];
            if(pal3_project_world_point(assets->scene.info,game,target->world_x_q16>>16,target->world_y+pal3_game_combat_head_height(assets,target),target->world_z_q16>>16,&point))
                pal3_draw_image_region(renderer,list_art,150u+(frame%6u)*24u,136u+(frame/6u)*32u,24u,32u,point.x-12,point.y-31);
        }
        return;
    }
#endif
    combat = &game->combat;
    if ((combat->phase == PAL3_COMBAT_PHASE_ATTACK_TARGET ||
         combat->phase == PAL3_COMBAT_PHASE_SKILL_ENEMY_TARGET ||
         combat->phase == PAL3_COMBAT_PHASE_ITEM_ENEMY_TARGET) &&
        combat->selected_enemy < combat->enemy_count) {
        target = &combat->enemies[combat->selected_enemy];
    } else if (
        (combat->phase == PAL3_COMBAT_PHASE_SKILL_TARGET ||
         combat->phase == PAL3_COMBAT_PHASE_ITEM_TARGET) &&
        combat->selected_ally < combat->ally_count
    ) {
        target = &combat->allies[combat->selected_ally];
    }
    if (!target || target->escaped)
        return;
    list_art = pal3_asset_find_portrait(assets, "COMBATLISTUI");
    if (!list_art || !pal3_project_world_point(
            assets->scene.info,
            game,
            target->world_x_q16 >> 16,
            (s32)target->world_y + pal3_game_combat_head_height(assets,target),
            target->world_z_q16 >> 16,
            &point
        )) {
        return;
    }
    /* Eleven distinct 1/6-second authored keys; key 12 closes the loop. */
    frame = (game->logic_ticks / 5u) % 11u;
    pal3_draw_image_region(
        renderer,
        list_art,
        150u + (frame % 6u) * 24u,
        136u + (frame / 6u) * 32u,
        24u,
        32u,
        point.x - 12,
        point.y - 31
    );
}

#ifndef H1PAL3_NATIVE
static void pal3_draw_combat_overlay(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    const pal3_input_state_t *input
)
{
    static const char *const actions[PAL3_COMBAT_ACTION_VISUAL_COUNT] = {
        "ATTACK", "MAGIC", "SKILL", "ITEM", "DEFEND",
        "FLEE", "LINE", "PROTECT", "AI"
    };
    static const s16 command_icon_x[PAL3_COMBAT_ACTION_VISUAL_COUNT] = {
        48, -1, 48, 48, 97, 80, 80, 17, 17
    };
    static const s16 command_icon_y[PAL3_COMBAT_ACTION_VISUAL_COUNT] = {
        48, 48, -1, 97, 48, 79, 17, 79, 17
    };
    const pal3_combat_t *combat = &game->combat;
    pal3_combat_effect_view_t effects[2];
    int original_performance;
    u32 index;
    u32 effect_index;
    original_performance = pal3_performance_draw(renderer, assets, game);
    if (combat->combo_pending == 1u)
        return;
    renderer->ui_reference = 1u;
    pal3_combat_event_effects(assets, combat, effects);
    pal3_fill_rect(renderer, 0, 0, 320, 34, 0x0841u);
    pal3_draw_utf8_line(renderer, &assets->font, "战斗", 8, 5, 0xffe0u);
    for (index = 0u; index < combat->enemy_count; ++index) {
        const pal3_combatant_t *enemy = &combat->enemies[index];
        const pal3_combat_actor_disk_t *actor =
            pal3_asset_find_combat_actor(
                assets, enemy->actor_id
            );
        s32 x = 8 + (s32)index * 102;
        const char *status_tag =
            pal3_combat_status_tag(enemy->status_mask);
        u16 color = index == combat->selected_enemy
            ? 0xffe0u : 0xf800u;
        pal3_draw_metric(
            renderer, x, 17, "E:", enemy->actor_id
        );
        pal3_draw_combat_hp(
            renderer, x + 35, 20, 58, enemy, color
        );
        pal3_draw_combat_time(
            renderer, x + 35, 28, 58, enemy
        );
        if (enemy->escaped)
            pal3_draw_text(renderer, x + 35, 26, "FLED", 0x7befu);
        else if (actor && !enemy->alive)
            pal3_draw_text(renderer, x + 35, 26, "DOWN", 0x7befu);
        else if (status_tag)
            pal3_draw_text(renderer, x, 26, status_tag, 0xffe0u);
    }
    for (index = 0u; index < combat->ally_count; ++index) {
        const pal3_combatant_t *ally = &combat->allies[index];
        const char *status_tag =
            pal3_combat_status_tag(ally->status_mask);
        /* Five authored party slots must all fit above the 240px edge. */
        s32 y = 166 + (s32)index * 14;
        pal3_fill_rect(renderer, 104, y, 108, 13, 0x0841u);
        pal3_outline_rect(
            renderer,
            104,
            y,
            108,
            13,
            ((combat->phase == PAL3_COMBAT_PHASE_COMMAND ||
              combat->phase == PAL3_COMBAT_PHASE_ATTACK_TARGET ||
              combat->phase == PAL3_COMBAT_PHASE_SKILL_SELECT ||
              combat->phase == PAL3_COMBAT_PHASE_ITEM_SELECT ||
              combat->phase == PAL3_COMBAT_PHASE_LINEUP_SELECT) &&
             index == combat->command_ally_index) ||
            (combat->phase == PAL3_COMBAT_PHASE_AI_CONFIG &&
             index == combat->selected_ally) ||
            ((combat->phase == PAL3_COMBAT_PHASE_SKILL_TARGET ||
              combat->phase == PAL3_COMBAT_PHASE_ITEM_TARGET ||
              combat->phase == PAL3_COMBAT_PHASE_PROTECT_SELECT) &&
             index == combat->selected_ally)
                ? 0xffe0u : 0x7befu
        );
        pal3_draw_metric(
            renderer, 108, y + 1, "P:", ally->actor_id
        );
        pal3_draw_combat_hp(
            renderer, 147, y + 1, 58, ally, 0x07e0u
        );
        pal3_draw_combat_time(
            renderer, 147, y + 8, 58, ally
        );
        if (status_tag)
            pal3_draw_text(
                renderer, 108, y + 7, status_tag, 0xffe0u
            );
    }
    if (combat->protect_ticks != 0u &&
        combat->protector_ally < combat->ally_count) {
        pal3_draw_text(renderer, 137, 134, "PROTECT", 0x07ffu);
    }
    pal3_draw_combat_event(renderer, assets, combat);
    renderer->ui_reference = 0u;
    for (index = 0u; index < combat->enemy_count; ++index) {
        if (!original_performance && combat->event_effect_ticks != 0u &&
            (combat->event_enemy_target_mask & (1u << index)) != 0u) {
            for (effect_index = 0u; effect_index < 2u; ++effect_index)
                pal3_draw_combat_effect(
                    renderer, assets, assets->scene.info, game,
                    &combat->enemies[index],
                    &combat->enemy_feedback[index],
                    &effects[effect_index], combat->event_effect_age,
                    40 + (s32)index * 102, 85
                );
        }
        pal3_draw_combat_feedback(
            renderer, assets->scene.info, game,
            &combat->enemies[index], &combat->enemy_feedback[index],
            8 + (s32)index * 102, 38
        );
    }
    for (index = 0u; index < combat->ally_count; ++index) {
        if (!original_performance && combat->event_effect_ticks != 0u &&
            (combat->event_ally_target_mask & (1u << index)) != 0u) {
            for (effect_index = 0u; effect_index < 2u; ++effect_index)
                pal3_draw_combat_effect(
                    renderer, assets, assets->scene.info, game,
                    &combat->allies[index],
                    &combat->ally_feedback[index],
                    &effects[effect_index], combat->event_effect_age,
                    70 + (s32)index * 65, 145
                );
        }
        pal3_draw_combat_feedback(
            renderer, assets->scene.info, game,
            &combat->allies[index], &combat->ally_feedback[index],
            38 + (s32)index * 65, 155
        );
    }
    renderer->ui_reference = 1u;
    if (combat->phase == PAL3_COMBAT_PHASE_COMMAND) {
        const pal3_image_asset_t *command_art =
            pal3_asset_find_portrait(assets, "COMBATUI");
        const pal3_combatant_t *command_ally =
            &combat->allies[combat->command_ally_index];
        u16 disabled = 0u;
        int protect_target_available = 0;
        for (index = 0u; index < combat->ally_count; ++index) {
            if (index != combat->command_ally_index &&
                combat->allies[index].alive) {
                protect_target_available = 1;
                break;
            }
        }
        if ((command_ally->status_mask & PAL3_COMBAT_STATE_BIT(
                PAL3_COMBAT_STATE_SEAL
            )) != 0u) {
            disabled |= (u16)(
                (1u << PAL3_COMBAT_ACTION_MAGIC) |
                (1u << PAL3_COMBAT_ACTION_TECHNIQUE)
            );
        }
        if ((command_ally->status_mask & PAL3_COMBAT_STATE_BIT(
                PAL3_COMBAT_STATE_FORBIDDEN
            )) != 0u)
            disabled |= (u16)(1u << PAL3_COMBAT_ACTION_ITEM);
        if (combat->flee_disabled || combat->unbeatable)
            disabled |= (u16)(1u << PAL3_COMBAT_ACTION_FLEE);
        if (command_ally->slot !=
                PAL3_FORMATION_POSITION_COUNT - 1u ||
            !protect_target_available) {
            disabled |= (u16)(1u << PAL3_COMBAT_ACTION_PROTECT);
        }
        if (command_art) {
            const s32 wheel_x = 92;
            const s32 wheel_y = 34;
            pal3_draw_image_region(
                renderer, command_art,
                0u, 0u, 136u, 136u, wheel_x, wheel_y
            );
            for (index = 0u;
                 index < PAL3_COMBAT_ACTION_VISUAL_COUNT;
                 ++index) {
                u32 state_row;
                u32 source_x;
                u32 source_y;
                if ((disabled & (1u << index)) != 0u)
                    state_row = 1u;
                else if (index == combat->selected_action)
                    state_row = 0u;
                else
                    continue;
                source_x = 136u + (index % 4u) * 40u;
                source_y = state_row * 120u +
                    (index / 4u) * 40u;
                pal3_draw_image_region(
                    renderer, command_art,
                    source_x, source_y, 40u, 40u,
                    wheel_x + command_icon_x[index],
                    wheel_y + command_icon_y[index]
                );
            }
        } else {
            static const s16 fallback_x[
                PAL3_COMBAT_ACTION_VISUAL_COUNT
            ] = {
                136, 94, 136, 136, 178, 178, 178, 94, 94
            };
            static const s16 fallback_y[
                PAL3_COMBAT_ACTION_VISUAL_COUNT
            ] = {
                88, 88, 62, 114, 88, 114, 62, 114, 62
            };
            for (index = 0u;
                 index < PAL3_COMBAT_ACTION_VISUAL_COUNT;
                 ++index) {
                u16 color = (disabled & (1u << index)) != 0u
                    ? 0x7befu
                    : index == combat->selected_action
                        ? 0xffe0u : 0xffffu;
                if (index == combat->selected_action &&
                    (disabled & (1u << index)) == 0u) {
                    pal3_fill_rect(
                        renderer,
                        fallback_x[index] - 4,
                        fallback_y[index] - 2,
                        39, 13, 0x2104u
                    );
                }
                pal3_draw_text(
                    renderer,
                    fallback_x[index],
                    fallback_y[index],
                    actions[index],
                    color
                );
            }
        }
    } else if (combat->phase == PAL3_COMBAT_PHASE_AI_CONFIG) {
        static const u32 actor_ids[PAL3_PARTY_MEMBER_CAPACITY] = {
            101u, 104u, 106u, 107u, 102u
        };
        static const u8 option_source_rows[6] = {
            0u, 1u, 2u, 3u, 4u, 5u
        };
        static const u8 option_bits[6] = {
            PAL3_COMBAT_AI_CONTROL,
            PAL3_COMBAT_AI_FULL_POWER,
            PAL3_COMBAT_AI_ATTACK,
            PAL3_COMBAT_AI_MAGIC,
            PAL3_COMBAT_AI_TECHNIQUE,
            PAL3_COMBAT_AI_ITEM
        };
        const pal3_image_asset_t *ai_art =
            pal3_asset_find_portrait(assets, "COMBATAIUI");
        const pal3_combatant_t *selected =
            &combat->allies[combat->selected_ally];
        u8 settings = combat->ai_settings[combat->selected_ally];
        u32 name_index = PAL3_PARTY_MEMBER_CAPACITY;
        u32 option;
        for (index = 0u;
             index < PAL3_PARTY_MEMBER_CAPACITY;
             ++index) {
            if (actor_ids[index] == selected->actor_id) {
                name_index = index;
                break;
            }
        }
        if (ai_art) {
            pal3_draw_image_region(
                renderer, ai_art, 0u, 0u, 150u, 149u,
                85, 38
            );
            if (name_index < PAL3_PARTY_MEMBER_CAPACITY)
                pal3_draw_image_region(
                    renderer, ai_art,
                    name_index * 60u, 175u, 60u, 16u,
                    130, 47
                );
            for (option = 0u; option < 6u; ++option) {
                u32 state = (settings & option_bits[option]) != 0u;
                s32 destination_x = (option & 1u) != 0u
                    ? 160 : 88;
                s32 destination_y = 70 + (s32)(option / 2u) * 28;
                pal3_draw_image_region(
                    renderer, ai_art,
                    150u + state * 72u,
                    option_source_rows[option] * 25u,
                    72u, 25u,
                    destination_x, destination_y
                );
            }
            pal3_draw_image_region(
                renderer, ai_art,
                combat->selected_skill == 7u ? 90u : 0u,
                150u, 90u, 25u,
                115, 158
            );
        } else {
            pal3_fill_rect(renderer, 85, 38, 150, 149, 0x0841u);
            pal3_outline_rect(renderer, 85, 38, 150, 149, 0x07ffu);
            pal3_draw_metric(
                renderer, 126, 48, "ACTOR:", selected->actor_id
            );
            pal3_draw_text(
                renderer, 96, 76,
                (settings & PAL3_COMBAT_AI_CONTROL) != 0u
                    ? "AI" : "MANUAL",
                0xffffu
            );
            pal3_draw_text(
                renderer, 168, 76,
                (settings & PAL3_COMBAT_AI_FULL_POWER) != 0u
                    ? "FULL" : "CAREFUL",
                0xffffu
            );
            pal3_draw_text(
                renderer, 96, 104,
                (settings & PAL3_COMBAT_AI_ATTACK) != 0u
                    ? "ATTACK" : "NO ATTACK",
                0xffffu
            );
            pal3_draw_text(
                renderer, 168, 104,
                (settings & PAL3_COMBAT_AI_MAGIC) != 0u
                    ? "MAGIC" : "NO MAGIC",
                0xffffu
            );
            pal3_draw_text(
                renderer, 96, 132,
                (settings & PAL3_COMBAT_AI_TECHNIQUE) != 0u
                    ? "SKILL" : "NO SKILL",
                0xffffu
            );
            pal3_draw_text(
                renderer, 168, 132,
                (settings & PAL3_COMBAT_AI_ITEM) != 0u
                    ? "ITEM" : "NO ITEM",
                0xffffu
            );
            pal3_draw_text(renderer, 143, 165, "OK", 0xffe0u);
        }
        if (combat->selected_skill == 0u) {
            pal3_outline_rect(renderer, 124, 44, 72, 22, 0xffe0u);
        } else if (combat->selected_skill < 7u) {
            u32 control = combat->selected_skill - 1u;
            pal3_outline_rect(
                renderer,
                (control & 1u) != 0u ? 160 : 88,
                70 + (s32)(control / 2u) * 28,
                72, 25,
                0xffe0u
            );
        } else {
            pal3_outline_rect(renderer, 115, 158, 90, 25, 0xffe0u);
        }
    } else if (combat->phase ==
               PAL3_COMBAT_PHASE_ATTACK_TARGET) {
        pal3_fill_rect(renderer, 96, 52, 128, 45, 0x0841u);
        pal3_outline_rect(renderer, 96, 52, 128, 45, 0xffe0u);
        pal3_draw_text(
            renderer, 112, 60, "ATTACK TARGET", 0x07ffu
        );
        pal3_draw_metric(
            renderer, 126, 79, "E:",
            combat->enemies[combat->selected_enemy].actor_id
        );
    } else if (combat->phase ==
               PAL3_COMBAT_PHASE_LINEUP_SELECT) {
        pal3_fill_rect(renderer, 65, 40, 190, 118, 0x0841u);
        for (index = 0u;
             index < PAL3_FORMATION_POSITION_COUNT;
             ++index) {
            s32 y = 62 + (s32)index * 14;
            u32 ally_index;
            if (index == combat->selected_ally)
                pal3_fill_rect(renderer, 76, y - 1, 168, 13, 0x2104u);
            if (index == combat->selected_skill)
                pal3_draw_text(renderer, 78, y, "SRC", 0x07e0u);
            pal3_draw_metric(renderer, 105, y, "SLOT:", index);
            for (ally_index = 0u;
                 ally_index < combat->ally_count;
                 ++ally_index) {
                if (combat->allies[ally_index].slot != index)
                    continue;
                pal3_draw_metric(
                    renderer, 160, y, "P:",
                    combat->allies[ally_index].actor_id
                );
                break;
            }
            if (ally_index == combat->ally_count)
                pal3_draw_text(renderer, 160, y, "EMPTY", 0x7befu);
        }
    } else if (combat->phase ==
               PAL3_COMBAT_PHASE_PROTECT_SELECT) {
        const pal3_combatant_t *protector =
            &combat->allies[combat->command_ally_index];
        u32 line = 0u;
        pal3_fill_rect(renderer, 65, 45, 190, 112, 0x0841u);
        pal3_draw_metric(
            renderer, 82, 54, "CENTER:", protector->actor_id
        );
        for (index = 0u; index < combat->ally_count; ++index) {
            s32 y;
            if (index == combat->command_ally_index)
                continue;
            y = 72 + (s32)line * 16;
            if (index == combat->selected_ally)
                pal3_fill_rect(
                    renderer, 78, y - 2, 164, 15, 0x2104u
                );
            pal3_draw_metric(
                renderer, 86, y,
                index == protector->protect_target ? "PROTECT P:" : "P:",
                combat->allies[index].actor_id
            );
            ++line;
        }
    } else if (combat->phase ==
               PAL3_COMBAT_PHASE_SKILL_SELECT) {
        const pal3_image_asset_t *list_art =
            pal3_asset_find_portrait(assets, "COMBATLISTUI");
        const pal3_combatant_t *caster =
            &combat->allies[combat->command_ally_index];
        u32 first_skill =
            ((u32)combat->selected_skill / 4u) * 4u;
        u32 last_skill = first_skill + 4u;
        u32 page_count =
            ((u32)combat->skill_option_count + 3u) / 4u;
        if (last_skill > combat->skill_option_count)
            last_skill = combat->skill_option_count;
        if (list_art) {
            u32 panel_x = combat->selected_action ==
                    PAL3_COMBAT_ACTION_MAGIC
                ? 0u : 150u;
            pal3_draw_image_region(
                renderer, list_art,
                panel_x, 0u, 150u, 120u, 85, 38
            );
        } else {
            pal3_fill_rect(renderer, 85, 38, 150, 120, 0x0841u);
            pal3_outline_rect(renderer, 85, 38, 150, 120, 0x07ffu);
        }
        pal3_draw_metric(
            renderer, 100, 146, "SP:", (u32)caster->sp
        );
        pal3_draw_metric(
            renderer, 154, 146, "MP:", (u32)caster->mp
        );
        pal3_draw_metric(
            renderer, 207, 146, "P:", first_skill / 4u + 1u
        );
        pal3_draw_metric(
            renderer, 231, 146, "/", page_count
        );
        for (index = first_skill;
             index < last_skill;
             ++index) {
            const pal3_combat_skill_disk_t *skill =
                pal3_asset_find_combat_skill(
                    assets, combat->skill_option_ids[index]
                );
            const char *name = skill
                ? pal3_asset_combat_string(
                    assets, skill->name_offset
                )
                : 0;
            s32 y = 88 + (s32)(index - first_skill) * 15;
            u16 color = index == combat->selected_skill
                ? 0xffe0u : 0xffffu;
            if (index == combat->selected_skill) {
                if (list_art) {
                    pal3_draw_image_region(
                        renderer, list_art,
                        150u, 120u, 120u, 12u,
                        100, y - 2
                    );
                } else {
                    pal3_fill_rect(
                        renderer, 100, y - 2, 120, 12, 0x2104u
                    );
                }
            }
            pal3_draw_utf8_line(
                renderer,
                &assets->font,
                name ? name : "?",
                112,
                y,
                color
            );
            if (skill)
                pal3_draw_metric(
                    renderer,
                    185,
                    y,
                    skill->sp_consume_value != 0
                        ? "SP:" : "MP:",
                    (u32)(
                        skill->sp_consume_value != 0
                            ? skill->sp_consume_value
                            : skill->mp_consume_value
                    )
                );
        }
    } else if (combat->phase ==
               PAL3_COMBAT_PHASE_SKILL_TARGET) {
        const pal3_combat_skill_disk_t *skill =
            pal3_asset_find_combat_skill(
                assets,
                combat->skill_option_ids[combat->selected_skill]
            );
        const char *name = skill
            ? pal3_asset_combat_string(
                assets, skill->name_offset
            )
            : 0;
        pal3_fill_rect(renderer, 65, 48, 190, 66, 0x0841u);
        pal3_draw_text(
            renderer, 76, 56, "SKILL TARGET", 0x07ffu
        );
        pal3_draw_utf8_line(
            renderer,
            &assets->font,
            name ? name : "?",
            76,
            75,
            0xffffu
        );
        pal3_draw_metric(
            renderer,
            76,
            94,
            "ACTOR:",
            combat->allies[combat->selected_ally].actor_id
        );
    } else if (combat->phase ==
               PAL3_COMBAT_PHASE_ITEM_SELECT) {
        const pal3_image_asset_t *list_art =
            pal3_asset_find_portrait(assets, "COMBATLISTUI");
        u32 first_item =
            ((u32)combat->selected_item / 4u) * 4u;
        u32 last_item = first_item + 4u;
        u32 page_count =
            ((u32)combat->item_option_count + 3u) / 4u;
        if (last_item > combat->item_option_count)
            last_item = combat->item_option_count;
        if (list_art) {
            pal3_draw_image_region(
                renderer, list_art,
                0u, 120u, 150u, 120u, 85, 38
            );
        } else {
            pal3_fill_rect(renderer, 85, 38, 150, 120, 0x0841u);
            pal3_outline_rect(renderer, 85, 38, 150, 120, 0x07ffu);
        }
        pal3_draw_metric(
            renderer, 207, 146, "P:", first_item / 4u + 1u
        );
        pal3_draw_metric(
            renderer, 231, 146, "/", page_count
        );
        for (index = first_item;
             index < last_item;
             ++index) {
            const pal3_game_item_disk_t *item =
                pal3_asset_find_game_item(
                    assets, combat->item_option_ids[index]
                );
            const char *name = item
                ? pal3_asset_combat_string(
                    assets, item->name_offset
                )
                : 0;
            u32 count = item
                ? pal3_game_inventory_count(
                    game, item->item_id
                )
                : 0u;
            s32 y = 88 + (s32)(index - first_item) * 15;
            u16 color = index == combat->selected_item
                ? 0xffe0u : 0xffffu;
            if (index == combat->selected_item) {
                if (list_art) {
                    pal3_draw_image_region(
                        renderer, list_art,
                        150u, 120u, 120u, 12u,
                        100, y - 2
                    );
                } else {
                    pal3_fill_rect(
                        renderer, 100, y - 2, 120, 12, 0x2104u
                    );
                }
            }
            pal3_draw_utf8_line(
                renderer,
                &assets->font,
                name ? name : "?",
                112,
                y,
                color
            );
            pal3_draw_metric(
                renderer, 196, y, "N:", count
                );
        }
    } else if (combat->phase ==
               PAL3_COMBAT_PHASE_ITEM_TARGET) {
        const pal3_game_item_disk_t *item =
            pal3_asset_find_game_item(
                assets,
                combat->item_option_ids[combat->selected_item]
            );
        const char *name = item
            ? pal3_asset_combat_string(
                assets, item->name_offset
            )
            : 0;
        pal3_fill_rect(renderer, 65, 48, 190, 66, 0x0841u);
        pal3_draw_text(renderer, 76, 56, "ITEM TARGET", 0x07ffu);
        pal3_draw_utf8_line(
            renderer,
            &assets->font,
            name ? name : "?",
            76,
            75,
            0xffffu
        );
        pal3_draw_metric(
            renderer,
            76,
            94,
            "ACTOR:",
            combat->allies[combat->selected_ally].actor_id
        );
    } else if (combat->phase == PAL3_COMBAT_PHASE_FLEE) {
        pal3_fill_rect(renderer, 91, 80, 138, 52, 0x0841u);
        pal3_outline_rect(renderer, 91, 80, 138, 52, 0xbdf7u);
        pal3_draw_text(
            renderer, combat->flee_succeeded ? 135 : 119, 99,
            combat->flee_succeeded ? "ESCAPED" : "FLEE FAILED",
            combat->flee_succeeded ? 0x07e0u : 0xf800u
        );
    } else if (combat->phase == PAL3_COMBAT_PHASE_ENEMY_FLEE) {
        pal3_fill_rect(renderer, 91, 80, 138, 52, 0x0841u);
        pal3_outline_rect(renderer, 91, 80, 138, 52, 0xbdf7u);
        pal3_draw_metric(
            renderer, 107, 99, "ENEMY FLED:",
            combat->enemies[combat->acting_index].actor_id
        );
    } else if (combat->phase == PAL3_COMBAT_PHASE_VICTORY) {
        const pal3_image_asset_t *result_art =
            pal3_asset_find_portrait(assets, "RESULTUI");
        u32 ally_index;
        u32 level_up_count = 0u;
        u32 page = combat->result_page;
        u32 page_count = combat->result_page_count != 0u
            ? combat->result_page_count : 1u;
        for (ally_index = 0u;
             ally_index < combat->ally_count;
             ++ally_index) {
            if (combat->allies[ally_index].reward_level >
                combat->allies[ally_index].level_before)
                ++level_up_count;
        }
        if (page >= page_count)
            page = page_count - 1u;
        if (result_art) {
            if (combat->phase_ticks > 30u) {
                pal3_draw_image_region(
                    renderer, result_art,
                    0u, 128u, 76u, 72u, 15, 64
                );
            } else {
                pal3_draw_image_region(
                    renderer, result_art,
                    0u, 0u, 76u, 128u, 15, 8
                );
            }
        } else {
            pal3_draw_text(
                renderer, 26, 56, "VICTORY", 0xffe0u
            );
        }
        if (combat->phase_ticks != 0u)
            goto combat_overlay_done;
        pal3_fill_rect(renderer, 105, 20, 150, 200, 0x0841u);
        if (result_art) {
            pal3_draw_image_region(
                renderer, result_art,
                152u, 0u, 150u, 200u, 105, 20
            );
        } else {
            pal3_outline_rect(
                renderer, 105, 20, 150, 200, 0xbdf7u
            );
        }
        if (page == 0u) {
            pal3_draw_utf8_line(
                renderer, &assets->font,
                "获得经验", 119, 52, 0xffffu
            );
            pal3_draw_metric(
                renderer, 185, 57, "", combat->earned_experience
            );
            pal3_draw_utf8_line(
                renderer, &assets->font,
                "获得金钱", 119, 82, 0xffffu
            );
            pal3_draw_metric(
                renderer, 185, 87, "", combat->earned_money
            );
            pal3_draw_utf8_line(
                renderer, &assets->font,
                "升级人数", 119, 112, 0xffffu
            );
            pal3_draw_metric(
                renderer, 185, 117, "", level_up_count
            );
            pal3_draw_utf8_line(
                renderer, &assets->font,
                "物品种类", 119, 142, 0xffffu
            );
            pal3_draw_metric(
                renderer, 185, 147, "", combat->loot_count
            );
        } else if (level_up_count != 0u && page == 1u) {
            u32 level_line = 0u;
            if (result_art) {
                pal3_draw_image_region(
                    renderer, result_art,
                    0u, 200u, 150u, 40u, 105, 25
                );
            } else {
                pal3_draw_text(
                    renderer, 154, 42, "LEVEL UP", 0x07ffu
                );
            }
            for (ally_index = 0u;
                 ally_index < combat->ally_count &&
                 level_line < 5u;
                 ++ally_index) {
                const pal3_combatant_t *ally =
                    &combat->allies[ally_index];
                const pal3_combat_actor_disk_t *actor;
                const char *name;
                s32 y;
                if (ally->reward_level <= ally->level_before)
                    continue;
                actor = pal3_asset_find_combat_actor(
                    assets, ally->actor_id
                );
                name = actor
                    ? pal3_asset_combat_string(
                        assets, actor->name_offset
                    )
                    : 0;
                y = 72 + (s32)level_line * 21;
                if (name) {
                    pal3_draw_utf8_line(
                        renderer, &assets->font,
                        name, 118, y, 0xffffu
                    );
                } else {
                    pal3_draw_metric(
                        renderer, 118, y,
                        "ACTOR:", ally->actor_id
                    );
                }
                pal3_draw_metric(
                    renderer, 205, y + 4,
                    "LV:", ally->reward_level
                );
                ++level_line;
            }
        } else {
            u32 loot_page = page - 1u -
                (level_up_count != 0u ? 1u : 0u);
            u32 first_loot = loot_page * 4u;
            u32 loot_index;
            if (result_art) {
                pal3_draw_image_region(
                    renderer, result_art,
                    150u, 200u, 150u, 40u, 105, 25
                );
            } else {
                pal3_draw_text(
                    renderer, 166, 42, "LOOT", 0x07ffu
                );
            }
            for (loot_index = first_loot;
                 loot_index < combat->loot_count &&
                 loot_index < first_loot + 4u;
                 ++loot_index) {
                const pal3_game_item_disk_t *item =
                    pal3_asset_find_game_item(
                        assets, combat->loot_item_ids[loot_index]
                    );
                const char *name = item
                    ? pal3_asset_combat_string(
                        assets, item->name_offset
                    )
                    : 0;
                s32 y = 76 +
                    (s32)(loot_index - first_loot) * 24;
                pal3_draw_utf8_line(
                    renderer, &assets->font,
                    name ? name : "?", 118, y, 0xffffu
                );
                pal3_draw_metric(
                    renderer, 220, y + 4, "X",
                    combat->loot_item_counts[loot_index]
                );
            }
        }
        pal3_draw_metric(
            renderer, 119, 171, "", page + 1u
        );
        pal3_draw_text(renderer, 132, 171, "/", 0xffffu);
        pal3_draw_metric(
            renderer, 140, 171, "", page_count
        );
        pal3_draw_utf8_line(
            renderer, &assets->font,
            "上下翻页", 119, 184, 0x07ffu
        );
    } else if (combat->phase == PAL3_COMBAT_PHASE_DEFEAT) {
        const pal3_image_asset_t *result_art =
            pal3_asset_find_portrait(assets, "RESULTUI");
        if (result_art) {
            if (combat->phase_ticks > 30u) {
                pal3_draw_image_region(
                    renderer, result_art,
                    76u, 128u, 76u, 72u, 122, 84
                );
            } else {
                pal3_draw_image_region(
                    renderer, result_art,
                    76u, 0u, 76u, 128u, 122, 56
                );
            }
        } else {
            pal3_fill_rect(renderer, 91, 80, 138, 52, 0x0841u);
            pal3_outline_rect(renderer, 91, 80, 138, 52, 0xbdf7u);
            pal3_draw_text(renderer, 137, 99, "DEFEAT", 0xf800u);
        }
    }
    renderer->ui_reference = 0u;
    pal3_draw_combat_target_pointer(renderer, assets, game);
    renderer->ui_reference = 1u;
combat_overlay_done:
    if (combat->phase != PAL3_COMBAT_PHASE_DEFEAT &&
        !(combat->phase == PAL3_COMBAT_PHASE_VICTORY &&
          combat->phase_ticks != 0u))
        pal3_draw_controls(renderer, input);
}
#else
static void pal3_draw_combat_overlay(pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,const pal3_game_t *game,
    const pal3_input_state_t *input)
{
    const pal3_combat_t *combat=&game->combat;
    pal3_combat_effect_view_t effects[2];u32 i,j,centered_drawn=0u;
    int original=pal3_performance_draw(renderer,assets,game);
    if(combat->combo_pending==1u)return;
    renderer->ui_reference=0u;
    pal3_combat_event_effects(assets,combat,effects);
    for(i=0;i<combat->enemy_count+combat->ally_count;++i){
        int enemy=i<combat->enemy_count;u32 index=enemy?i:i-combat->enemy_count;
        const pal3_combatant_t *p=enemy?&combat->enemies[index]:&combat->allies[index];
        const pal3_combat_feedback_t *f=enemy?&combat->enemy_feedback[index]:&combat->ally_feedback[index];
        u32 mask=enemy?combat->event_enemy_target_mask:combat->event_ally_target_mask;
        if(!original && combat->event_effect_ticks && (mask&(1u<<index)))
            for(j=0;j<2u;++j) {
                if(effects[j].flags&7u) {
                    if(centered_drawn&(1u<<j))continue;
                    centered_drawn|=1u<<j;
                }
                pal3_draw_combat_effect(renderer,assets,assets->scene.info,game,p,f,&effects[j],combat->event_effect_age,240,100);
            }
    }
    if(!pal3_combat_ui_draw(renderer,assets,game,input)){
        pal3_draw_utf8_line(renderer,&assets->font,"战斗界面资源读取失败",100,100,0xf800u);
        return;
    }
    for(i=0;i<combat->enemy_count;++i)pal3_combat_ui_feedback(renderer,assets,game,&combat->enemies[i],&combat->enemy_feedback[i]);
    for(i=0;i<combat->ally_count;++i)pal3_combat_ui_feedback(renderer,assets,game,&combat->allies[i],&combat->ally_feedback[i]);
    pal3_draw_combat_target_pointer(renderer,assets,game);
}
#endif

static void pal3_draw_party_targets(
    pal3_renderer_t *renderer, const pal3_asset_bundle_t *assets,
    const pal3_game_t *game, u8 selected
)
{
    u32 index;
    for (index = 0u; index < PAL3_PARTY_MEMBER_CAPACITY; ++index) {
        const pal3_party_member_state_t *member = &game->party_members[index];
        const pal3_combat_actor_disk_t *actor;
        s32 y = 50 + (s32)index * 28;
        u16 color;
        if (!pal3_game_actor_in_team(game, member->actor_id)) continue;
        actor = pal3_asset_find_combat_actor(assets, member->actor_id);
        color = index == selected ? 0xffe0u : member->current_hp > 0 ? 0xffffu : 0xf800u;
        if (index == selected) pal3_fill_rect(renderer, 14, y, 292, 27, 0x2104u);
        if (actor) pal3_draw_utf8_line(renderer, &assets->font,
            pal3_asset_combat_string(assets, actor->name_offset), 20, y + 2, color);
        if (member->current_hp <= 0)
            pal3_draw_text(renderer, 236, y + 4, "KO", 0xf800u);
        else if (member->persistent_status_mask & PAL3_PERSISTENT_STATUS_MASK)
            pal3_draw_text(renderer, 236, y + 4, "POISON", 0x07e0u);
        pal3_draw_metric(renderer, 20, y + 18, "HP:", (u32)member->current_hp);
        pal3_draw_metric(renderer, 118, y + 18, "SP:", (u32)member->current_sp);
        pal3_draw_metric(renderer, 216, y + 18, "MP:", (u32)member->current_mp);
    }
}

static void pal3_draw_sword_menu(pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets, const pal3_game_t *game,
    const pal3_menu_t *menu)
{
    static const char *const regions[10] = {
        "WATER YIN", "WATER YANG", "FIRE YIN", "FIRE YANG",
        "THUNDER YIN", "THUNDER YANG", "WIND YIN", "WIND YANG",
        "EARTH YIN", "EARTH YANG"
    };
    const pal3_sword_menu_view_t *view = pal3_sword_menu_view();
    pal3_sword_state_t current = pal3_sword_current(game);
    u32 i;
    pal3_fill_rect(renderer, 5, 8, 310, 226, 0x0841u);
    pal3_outline_rect(renderer, 5, 8, 310, 226, 0xbdf7u);
    pal3_draw_utf8_line(renderer, &assets->font, "魔剑净化", 132, 15, 0xffe0u);
    if (view->stage == 0u) {
        pal3_draw_metric(renderer, 18, 34, "ATK:", current.attack);
        pal3_draw_metric(renderer, 115, 34, "SYNC:", current.sync_rate);
        pal3_draw_metric(renderer, 212, 34, "STONES:", pal3_game_inventory_count(game, 6408u));
        for (i = 0u; i < 10u; ++i) {
            s32 x = (i & 1u) ? 165 : 16, y = 47 + (s32)(i / 2u) * 26;
            u16 color = i == view->region ? 0xffe0u :
                (current.purified_mask & (1u << i)) ? 0x07e0u : 0xbdf7u;
            if (i == view->region) pal3_fill_rect(renderer, x, y, 139, 23, 0x2104u);
            pal3_outline_rect(renderer, x, y, 139, 23, color);
            pal3_draw_text(renderer, x + 8, y + 8, regions[i], color);
            if (current.purified_mask & (1u << i)) pal3_draw_text(renderer, x + 126, y + 8, "+", 0x07e0u);
        }
        pal3_draw_metric(renderer,18,180,"CHARGE:",current.charge);
        pal3_draw_text(renderer,84,180,"/200",0xbdf7u);
    } else if (view->stage == 1u) {
        u32 first = view->selected >= 7u ? view->selected - 6u : 0u;
        pal3_draw_text(renderer, 18, 34, regions[view->region], 0xbdf7u);
        pal3_draw_metric(renderer, 164, 34, "SOUL:", view->preview.soul_used);
        pal3_draw_metric(renderer, 242, 34, "/", view->preview.soul_limit);
        for (i = first; i < view->count && i < first + 7u; ++i) {
            const pal3_game_item_disk_t *item = pal3_asset_find_game_item(assets, view->offers[i].item_id);
            s32 y = 47 + (s32)(i - first) * 20;
            u16 color = i == view->selected ? 0xffe0u : 0xffffu;
            if (i == view->selected) pal3_fill_rect(renderer, 12, y, 296, 20, 0x2104u);
            if (item) pal3_draw_utf8_line(renderer, &assets->font,
                pal3_asset_combat_string(assets, item->name_offset), 18, y + 2, color);
            pal3_draw_metric(renderer, 224, y + 6, "X", view->offers[i].count);
            pal3_draw_metric(renderer, 266, y + 6, "/",
                pal3_sword_material_count(game, assets, view->offers[i].item_id));
        }
        if (!view->count) pal3_draw_text(renderer, 76, 103, "NO UNEQUIPPED MATERIALS", 0x7befu);
    } else {
        const pal3_combat_skill_disk_t *skill = pal3_asset_find_combat_skill(assets, view->preview.state.skill_id);
        pal3_draw_text(renderer, 102, 40, regions[view->region], 0xffe0u);
        pal3_draw_text(renderer, 48, 65, "BEFORE", 0x7befu);
        pal3_draw_text(renderer, 213, 65, "AFTER", 0x07ffu);
        pal3_draw_metric(renderer, 44, 86, "ATK:", current.attack);
        pal3_draw_metric(renderer, 205, 86, "ATK:", view->preview.state.attack);
        pal3_draw_metric(renderer, 44, 106, "SYNC:", current.sync_rate);
        pal3_draw_metric(renderer, 205, 106, "SYNC:", view->preview.state.sync_rate);
        pal3_draw_text(renderer, 150, 86, ">", 0xffe0u);
        pal3_draw_text(renderer, 150, 106, ">", 0xffe0u);
        if (skill) pal3_draw_utf8_line(renderer, &assets->font,
            pal3_asset_combat_string(assets, skill->name_offset), 112, 126, 0x07ffu);
        pal3_draw_metric(renderer, 103, 149, "SOUL:", view->preview.soul_used);
        pal3_draw_text(renderer, 74, 168, "COST: 1 STONE + MATERIALS", 0xbdf7u);
    }
    if (menu->status[0]) pal3_draw_text(renderer, 78, 191, menu->status,
        view->preview.status == PAL3_SWORD_OK ? 0x07ffu : 0xffe0u);
    if (view->stage == 1u) {
        static const char *const labels[4] = {"BACK", "- QTY", "+ QTY", "REVIEW"};
        for (i = 0u; i < 4u; ++i) {
            s32 x = 8 + (s32)i * 77;
            pal3_outline_rect(renderer, x, 202, 73, 28, 0x7befu);
            pal3_draw_text(renderer, x + 17, 212, labels[i], 0xffffu);
        }
    } else {
        pal3_outline_rect(renderer, 16, 202, 136, 28, 0x7befu);
        pal3_outline_rect(renderer, 168, 202, 136, 28, 0xffe0u);
        pal3_draw_text(renderer, 67, 212, "BACK", 0xffffu);
        pal3_draw_text(renderer, 208, 212, view->stage == 2u ? "CONFIRM" : "CHOOSE", 0xffe0u);
    }
}

static void pal3_draw_chest_menu(pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets, const pal3_game_t *game)
{
    const pal3_chest_menu_view_t *view=pal3_chest_menu_view();
    u32 i;
    pal3_fill_rect(renderer, 5, 8, 310, 226, 0x0841u);
    pal3_outline_rect(renderer, 5, 8, 310, 226, 0xbdf7u);
    pal3_draw_utf8_line(renderer, &assets->font, "五行宝箱", 132, 15, 0xffe0u);
    if (!view->stage) {
        pal3_draw_metric(renderer,18,37,"FAILURES:",pal3_game_pickup_failures(game,assets,view->object_id));
        pal3_draw_text(renderer,204,37,"CHOOSE OPENER",0xbdf7u);
        for(i=0u;i<PAL3_PARTY_MEMBER_CAPACITY;++i) {
            const pal3_party_member_state_t *member=&game->party_members[i];
            const pal3_combat_actor_disk_t *actor=pal3_asset_find_combat_actor(assets,member->actor_id);
            int available=pal3_game_actor_in_team(game,member->actor_id) && member->current_hp>0;
            s32 y=52+(s32)i*28;
            u16 color=!available ? 0x7befu : i==view->member ? 0xffe0u : 0xffffu;
            if(i==view->member) pal3_fill_rect(renderer,12,y,296,26,0x2104u);
            if(actor) pal3_draw_utf8_line(renderer,&assets->font,
                pal3_asset_combat_string(assets,actor->name_offset),24,y+4,color);
            if(available) {
                pal3_draw_metric(renderer,176,y+9,"OPEN:",
                    (u32)pal3_game_pickup_threshold(assets,view->object_id,(u8)i)+1u);
                pal3_draw_text(renderer,250,y+9,"/100",color);
            } else pal3_draw_text(renderer,202,y+9,"UNAVAILABLE",color);
        }
    } else if(view->result==0) {
        const pal3_scn_node_disk_t *node=0;
        pal3_draw_text(renderer,118,41,"CHEST OPENED",0x07ffu);
        for(i=0u;i<assets->scene.node_count;++i)
            if(assets->scene.nodes[i].index==view->object_id) { node=&assets->scene.nodes[i];break; }
        if(node) for(i=0u;i<6u;++i) {
            const pal3_game_item_disk_t *item=pal3_asset_find_game_item(assets,(u32)node->parameters[i]);
            if(item) {
                pal3_draw_utf8_line(renderer,&assets->font,
                    pal3_asset_combat_string(assets,item->name_offset),58,64+(s32)i*20,0xffffu);
                pal3_draw_text(renderer,245,69+(s32)i*20,"X1",0x07ffu);
            }
        }
    } else {
        const char *message=view->result==-7 ? "OPEN FAILED" :
            view->result==-8 ? "CHEST DESTROYED" : view->result==1 ? "ALREADY OPENED" :
            view->result==-9 ? "ACTOR UNAVAILABLE" : view->result==-6 ? "INVENTORY FULL" : "ITEM DATA ERROR";
        pal3_draw_text(renderer,91,89,message,0xffe0u);
        pal3_draw_metric(renderer,106,115,"FAILURES:",pal3_game_pickup_failures(game,assets,view->object_id));
        if(view->result==-7) pal3_draw_text(renderer,58,146,"THREE FAILURES DESTROY THE CHEST",0xbdf7u);
        if(view->result==-8) pal3_draw_text(renderer,115,146,"NO REWARDS",0x7befu);
    }
    pal3_outline_rect(renderer,16,202,136,28,0x7befu);
    pal3_outline_rect(renderer,168,202,136,28,0xffe0u);
    pal3_draw_text(renderer,67,212,"BACK",0xffffu);
    pal3_draw_text(renderer,213,212,!view->stage ? "OPEN" :
        view->result<0 && view->result!=-8 ? "RETRY" : "CLOSE",0xffe0u);
}

static void __attribute__((noinline, optimize("Oz"))) pal3_draw_menu(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    const pal3_menu_t *menu,
    pal3_rotation_t rotation,
    u8 edge_aa,
    u8 bilinear_filter
)
{
    static const char *const items[PAL3_MENU_ITEM_COUNT] = {
        "STATUS",
        "FORMATION",
        "JUSTICE BOOK",
        "SAVE",
        "LOAD",
        "ITEMS",
        "EXIT",
        "SKILLS",
        "EQUIPMENT",
        "EDGE AA",
        "BILINEAR"
    };
    static const char *const equipment_slot_names[
        PAL3_EQUIPMENT_SLOT_CAPACITY
    ] = {
        "WEAPON", "CLOTH", "HAT", "SHOES", "ORNAMENT 1",
        "ORNAMENT 2"
    };
    static const char *const element_names[
        PAL3_FORMATION_POSITION_COUNT
    ] = {
        "WATER", "FIRE", "WIND", "THUNDER", "EARTH", "CENTER"
    };
    static const char *const status_resource_names[3] = {
        "HP:", "SP:", "MP:"
    };
    static const char *const status_attribute_names[4] = {
        "ATK:", "DEF:", "SPD:", "LUCK:"
    };
    static const char *const status_element_names[5] = {
        "W:", "F:", "A:", "T:", "E:"
    };
    u32 index;
    int game_over;
    if (!menu || !menu->open)
        return;
    if (menu->mode == PAL3_MENU_MODE_CHEST) {
        pal3_draw_chest_menu(renderer, assets, game);
        return;
    }
    if (menu->mode == PAL3_MENU_MODE_SWORD) {
        pal3_draw_sword_menu(renderer, assets, game, menu);
        return;
    }
    if (menu->mode == PAL3_MENU_MODE_CUTSCENE) {
        u16 resume_color = menu->selected == 0u
            ? 0xffe0u : 0xbdf7u;
        u16 exit_color = menu->selected != 0u
            ? 0xffe0u : 0xbdf7u;
        pal3_fill_rect(renderer, 54, 42, 212, 154, 0x0841u);
        pal3_outline_rect(renderer, 54, 42, 212, 154, 0xbdf7u);
        pal3_draw_text(renderer, 126, 56, "PAUSED", 0xffe0u);
        if (menu->selected == 0u)
            pal3_fill_rect(renderer, 80, 84, 160, 36, 0x2104u);
        pal3_outline_rect(renderer, 80, 84, 160, 36, resume_color);
        pal3_draw_text(renderer, 130, 98, "RESUME", resume_color);
        if (menu->selected != 0u)
            pal3_fill_rect(renderer, 80, 136, 160, 36, 0x2104u);
        pal3_outline_rect(renderer, 80, 136, 160, 36, exit_color);
        pal3_draw_text(renderer, 120, 150, "EXIT GAME", exit_color);
        pal3_draw_text(renderer, 87, 181,
            PAL3_INPUT_HINT("Z:OK  X:BACK", "TOUCH OR A / B"), 0x7befu);
        return;
    }
    if (menu->mode == PAL3_MENU_MODE_ITEMS) {
        u32 count = pal3_menu_item_candidate_count(game, assets);
        u32 first = menu->justice_selected >= 7u
            ? menu->justice_selected - 6u : 0u;
        pal3_fill_rect(renderer, 5, 8, 310, 226, 0x0841u);
        pal3_outline_rect(renderer, 5, 8, 310, 226, 0xbdf7u);
        pal3_draw_text(renderer, 136, 15, "ITEMS", 0xffe0u);
        if (menu->formation_first != PAL3_MENU_ITEM_BROWSE) {
            u32 item_id = pal3_menu_item_candidate_item_id(game, assets, menu->justice_selected);
            const pal3_game_item_disk_t *item = pal3_asset_find_game_item(assets, item_id);
            if (item) pal3_draw_utf8_line(renderer, &assets->font,
                pal3_asset_combat_string(assets, item->name_offset), 20, 32, 0xffffu);
            pal3_draw_party_targets(renderer, assets, game, menu->formation_selected);
            pal3_draw_text(renderer, 91, 205,
                PAL3_INPUT_HINT("Z:USE  X:BACK", "A:USE  B:BACK"), 0x7befu);
            if (menu->status[0]) pal3_draw_text(renderer, 82, 220, menu->status, 0x07ffu);
            return;
        }
        for (index = first;
             index < count && index < first + 7u;
             ++index) {
            u32 item_id = pal3_menu_item_candidate_item_id(
                game, assets, index
            );
            const pal3_game_item_disk_t *item =
                pal3_asset_find_game_item(assets, item_id);
            s32 y = 50 + (s32)(index - first) * 21;
            u16 color = index == menu->justice_selected
                ? 0xffe0u
                : item && (item->place_of_use == 2u || item->place_of_use == 3u)
                    ? 0xffffu : 0x7befu;
            if (index == menu->justice_selected)
                pal3_fill_rect(
                    renderer, 14, y, 292, 18, 0x2104u
                );
            if (item)
                pal3_draw_utf8_line(
                    renderer,
                    &assets->font,
                    pal3_asset_combat_string(
                        assets, item->name_offset
                    ),
                    20,
                    y + 6,
                    color
                );
            pal3_draw_metric(
                renderer,
                255,
                y + 6,
                "X",
                pal3_game_inventory_count(game, item_id)
            );
        }
        if (count == 0u)
            pal3_draw_text(renderer, 124, 104, "NO ITEMS", 0x7befu);
        pal3_draw_text(
            renderer, 91, 205,
            PAL3_INPUT_HINT("Z:USE  X:BACK", "A:USE  B:BACK"), 0x7befu
        );
        if (menu->status[0] != '\0')
            pal3_draw_text(
                renderer, 82, 220, menu->status, 0x07ffu
            );
        return;
    }
    if (menu->mode == PAL3_MENU_MODE_EQUIPMENT) {
        const pal3_party_member_state_t *member = 0;
        const pal3_combat_actor_disk_t *actor = 0;
        pal3_fill_rect(renderer, 5, 8, 310, 226, 0x0841u);
        pal3_outline_rect(renderer, 5, 8, 310, 226, 0xbdf7u);
        pal3_draw_text(renderer, 118, 14, "EQUIPMENT", 0xffe0u);
        if (menu->party_selected < PAL3_PARTY_MEMBER_CAPACITY) {
            member = &game->party_members[menu->party_selected];
            actor = pal3_asset_find_combat_actor(
                assets, member->actor_id
            );
        }
        if (member && actor) {
            pal3_draw_utf8_line(
                renderer,
                &assets->font,
                pal3_asset_combat_string(
                    assets, actor->name_offset
                ),
                14,
                32,
                0xffffu
            );
            pal3_draw_metric(
                renderer, 104, 32, "ATK:",
                (u32)pal3_game_party_attribute_effective(
                    game, assets, menu->party_selected, 3u
                )
            );
            pal3_draw_metric(
                renderer, 176, 32, "DEF:",
                (u32)pal3_game_party_attribute_effective(
                    game, assets, menu->party_selected, 4u
                )
            );
            pal3_draw_metric(
                renderer, 248, 32, "SPD:",
                (u32)pal3_game_party_attribute_effective(
                    game, assets, menu->party_selected, 5u
                )
            );
        }
        if (!member) {
            pal3_draw_text(renderer, 112, 104, "NO ACTOR", 0x7befu);
        } else if (menu->formation_first ==
                   PAL3_MENU_EQUIPMENT_BROWSE) {
            for (index = 0u;
                 index < PAL3_EQUIPMENT_SLOT_CAPACITY;
                 ++index) {
                const pal3_game_item_disk_t *item =
                    pal3_asset_find_game_item(
                        assets, member->equipment_item_ids[index]
                    );
                const char *name = item
                    ? pal3_asset_combat_string(
                        assets, item->name_offset
                    )
                    : "EMPTY";
                s32 y = 50 + (s32)index * 24;
                u16 color = index == menu->formation_selected
                    ? 0xffe0u : item ? 0xffffu : 0x7befu;
                if (index == menu->formation_selected)
                    pal3_fill_rect(
                        renderer, 12, y, 296, 20, 0x2104u
                    );
                pal3_draw_text(
                    renderer, 17, y + 6,
                    equipment_slot_names[index], color
                );
                pal3_draw_utf8_line(
                    renderer, &assets->font, name, 142, y + 6, color
                );
            }
            pal3_draw_text(
                renderer, 22, 207,
                PAL3_INPUT_HINT("< ACTOR  Z:SELECT  X:BACK  ACTOR >",
                    "< ACTOR  A:SELECT  B:BACK  ACTOR >"), 0x7befu
            );
        } else {
            u32 count = pal3_menu_equipment_candidate_count(
                game,
                assets,
                menu->party_selected,
                menu->formation_selected
            );
            u32 first = menu->justice_selected >= 7u
                ? menu->justice_selected - 6u : 0u;
            for (index = first;
                 index < count && index < first + 7u;
                 ++index) {
                u32 item_id = pal3_menu_equipment_candidate_item_id(
                    game,
                    assets,
                    menu->party_selected,
                    menu->formation_selected,
                    index
                );
                const pal3_game_item_disk_t *item = item_id != 0u
                    ? pal3_asset_find_game_item(assets, item_id) : 0;
                const char *name = item
                    ? pal3_asset_combat_string(
                        assets, item->name_offset
                    )
                    : "REMOVE";
                s32 y = 50 + (s32)(index - first) * 21;
                u16 color = index == menu->justice_selected
                    ? 0xffe0u : 0xffffu;
                if (index == menu->justice_selected)
                    pal3_fill_rect(
                        renderer, 12, y, 296, 18, 0x2104u
                    );
                pal3_draw_utf8_line(
                    renderer, &assets->font, name, 20, y + 6, color
                );
                if (item_id != 0u)
                    pal3_draw_metric(
                        renderer, 255, y + 6, "X",
                        pal3_game_inventory_count(game, item_id)
                    );
            }
            pal3_draw_text(
                renderer, 91, 207,
                PAL3_INPUT_HINT("Z:EQUIP  X:BACK", "A:EQUIP  B:BACK"), 0x7befu
            );
        }
        if (menu->status[0] != '\0')
            pal3_draw_text(
                renderer, 82, 220, menu->status, 0x07ffu
            );
        return;
    }
    if (menu->mode == PAL3_MENU_MODE_SKILLS) {
        const pal3_party_member_state_t *member = 0;
        const pal3_combat_actor_disk_t *actor = 0;
        u32 skill_count = 0u;
        pal3_fill_rect(renderer, 5, 8, 310, 226, 0x0841u);
        pal3_outline_rect(renderer, 5, 8, 310, 226, 0xbdf7u);
        if (menu->party_selected < PAL3_PARTY_MEMBER_CAPACITY) {
            member = &game->party_members[menu->party_selected];
            actor = pal3_asset_find_combat_actor(
                assets, member->actor_id
            );
            skill_count = member->skill_count;
            if (skill_count > PAL3_LEARNED_SKILL_CAPACITY)
                skill_count = PAL3_LEARNED_SKILL_CAPACITY;
        }
        pal3_draw_text(renderer, 132, 15, "SKILLS", 0xffe0u);
        if (member && actor) {
            pal3_draw_utf8_line(
                renderer,
                &assets->font,
                pal3_asset_combat_string(
                    assets, actor->name_offset
                ),
                18,
                32,
                0xffffu
            );
            pal3_draw_metric(
                renderer, 166, 32, "SP:", (u32)member->current_sp
            );
            pal3_draw_metric(
                renderer, 244, 32, "MP:", (u32)member->current_mp
            );
        }
        if (menu->formation_first != PAL3_MENU_SKILL_BROWSE) {
            pal3_draw_party_targets(renderer, assets, game, menu->formation_selected);
            pal3_draw_text(
                renderer, 92, 205,
                PAL3_INPUT_HINT("Z:USE  X:BACK", "A:USE  B:BACK"), 0x7befu
            );
        } else if (member && skill_count != 0u) {
            u32 first = menu->justice_selected >= 6u
                ? menu->justice_selected - 5u : 0u;
            for (index = first;
                 index < skill_count && index < first + 6u;
                 ++index) {
                const pal3_combat_skill_disk_t *skill =
                    pal3_asset_find_combat_skill(
                        assets, member->skill_ids[index]
                    );
                s32 y = 50 + (s32)(index - first) * 23;
                u16 color = !skill ? 0x39e7u :
                    index == menu->justice_selected ? 0xffe0u :
                    skill->usable_outside_combat ? 0xffffu : 0x7befu;
                if (index == menu->justice_selected)
                    pal3_fill_rect(
                        renderer, 14, y, 292, 18, 0x2104u
                    );
                if (!skill)
                    continue;
                pal3_draw_utf8_line(
                    renderer,
                    &assets->font,
                    pal3_asset_combat_string(
                        assets, skill->name_offset
                    ),
                    20,
                    y + 6,
                    color
                );
                pal3_draw_metric(
                    renderer,
                    158,
                    y + 6,
                    "L:",
                    member->skill_levels[index]
                );
                pal3_draw_metric(
                    renderer,
                    218,
                    y + 6,
                    skill->sp_consume_value != 0 ? "SP:" : "MP:",
                    (u32)(skill->sp_consume_value != 0
                        ? skill->sp_consume_value
                        : skill->mp_consume_value)
                );
            }
            pal3_draw_text(
                renderer, 42, 205,
                PAL3_INPUT_HINT("< CASTER  Z:USE  CASTER >",
                    "< CASTER  A:USE  CASTER >"), 0x7befu
            );
        } else {
            pal3_draw_text(
                renderer, 118, 104, "NO SKILLS", 0x7befu
            );
            pal3_draw_text(
                renderer, 42, 205,
                PAL3_INPUT_HINT("< CASTER  X:BACK  CASTER >",
                    "< CASTER  B:BACK  CASTER >"), 0x7befu
            );
        }
        if (menu->status[0] != '\0')
            pal3_draw_text(
                renderer, 82, 220, menu->status, 0x07ffu
            );
        return;
    }
    if (menu->mode == PAL3_MENU_MODE_STATUS ||
        menu->mode == PAL3_MENU_MODE_JUSTICE_BOOK) {
        pal3_fill_rect(renderer, 5, 8, 310, 226, 0x0841u);
        pal3_outline_rect(renderer, 5, 8, 310, 226, 0xbdf7u);
        if (menu->mode == PAL3_MENU_MODE_STATUS) {
            const pal3_party_member_state_t *member = 0;
            const pal3_combat_actor_disk_t *actor = 0;
            const char *status_tag = 0;
            pal3_draw_text(renderer, 132, 16, "STATUS", 0xffe0u);
            if (menu->party_selected < PAL3_PARTY_MEMBER_CAPACITY) {
                member = &game->party_members[menu->party_selected];
                actor = pal3_asset_find_combat_actor(
                    assets, member->actor_id
                );
                status_tag = pal3_combat_status_tag(
                    member->persistent_status_mask
                );
            }
            if (member && actor) {
                pal3_draw_utf8_line(
                    renderer,
                    &assets->font,
                    pal3_asset_combat_string(
                        assets, actor->name_offset
                    ),
                    132,
                    37,
                    0xffffu
                );
                pal3_draw_metric(
                    renderer, 24, 57, "LEVEL:", member->level
                );
                pal3_draw_metric(
                    renderer, 174, 57, "EXP:", member->experience
                );
                for (index = 0u; index < 3u; ++index) {
                    s32 y = 77 + (s32)index * 19;
                    pal3_draw_metric(
                        renderer, 24, y,
                        status_resource_names[index],
                        (u32)(&member->current_hp)[index]
                    );
                    pal3_draw_metric(
                        renderer, 174, y, "MAX:",
                        (u32)pal3_game_party_attribute_effective(
                            game,
                            assets,
                            menu->party_selected,
                            (u8)index
                        )
                    );
                }
                for (index = 0u; index < 4u; ++index)
                    pal3_draw_metric(
                        renderer,
                        24 + (s32)(index & 1u) * 150,
                        137 + (s32)(index >> 1u) * 19,
                        status_attribute_names[index],
                        (u32)pal3_game_party_attribute_effective(
                            game,
                            assets,
                            menu->party_selected,
                            (u8)(3u + index)
                        )
                    );
                for (index = 0u; index < 5u; ++index)
                    pal3_draw_metric(
                        renderer,
                        12 + (s32)index * 60,
                        179,
                        status_element_names[index],
                        (u32)pal3_game_party_attribute_effective(
                            game,
                            assets,
                            menu->party_selected,
                            (u8)(7u + index)
                        )
                    );
                if (status_tag)
                    pal3_draw_text(
                        renderer, 250, 38, status_tag, 0xffe0u
                    );
            } else {
                pal3_draw_text(
                    renderer, 112, 104, "NO ACTOR", 0x7befu
                );
            }
        } else {
            const pal3_combat_actor_disk_t *actor = 0;
            pal3_draw_utf8_line(
                renderer, &assets->font, "降妖谱", 136, 18, 0xffe0u
            );
            if (menu->justice_selected != PAL3_MENU_JUSTICE_NONE &&
                menu->justice_selected < assets->combat.actor_count)
                actor = &assets->combat.actors[
                    menu->justice_selected
                ];
            if (actor) {
                pal3_draw_utf8_line(
                    renderer,
                    &assets->font,
                    pal3_asset_combat_string(
                        assets, actor->name_offset
                    ),
                    116,
                    48,
                    0xffffu
                );
                pal3_draw_metric(
                    renderer, 34, 84, "ID=", actor->actor_id
                );
                pal3_draw_metric(
                    renderer, 180, 84, "TYPE=", actor->actor_type
                );
                pal3_draw_metric(
                    renderer, 34, 112, "LEVEL=", (u32)actor->level
                );
                pal3_draw_metric(
                    renderer, 180, 112, "HP=", (u32)actor->hp
                );
                pal3_draw_metric(
                    renderer, 34, 140, "ATK=", (u32)actor->attack
                );
                pal3_draw_metric(
                    renderer, 180, 140, "DEF=", (u32)actor->defense
                );
            } else {
                pal3_draw_text(
                    renderer, 112, 104, "NO RECORDS", 0x7befu
                );
            }
        }
        pal3_draw_text(renderer, 24, 208, "< PREV", 0xffffu);
        pal3_draw_text(renderer, 142, 208, "BACK", 0xffffu);
        pal3_draw_text(renderer, 244, 208, "NEXT >", 0xffffu);
        return;
    }
    if (menu->mode == PAL3_MENU_MODE_FORMATION) {
        pal3_fill_rect(renderer, 5, 8, 310, 226, 0x0841u);
        pal3_outline_rect(renderer, 5, 8, 310, 226, 0xbdf7u);
        pal3_draw_text(
            renderer, 112, 18, "FIVE FORMATION", 0xffe0u
        );
        for (index = 0u;
             index < PAL3_FORMATION_POSITION_COUNT;
             ++index) {
            s32 x;
            s32 y;
            s32 width;
            s32 height;
            u32 actor_id;
            const pal3_combat_actor_disk_t *actor;
            const char *name;
            u16 color = index == menu->formation_selected
                ? 0xffe0u : 0x7befu;
            if (!pal3_menu_formation_rect(
                    (u8)index, &x, &y, &width, &height
                ))
                continue;
            if (index == menu->formation_selected)
                pal3_fill_rect(
                    renderer, x, y, width, height, 0x2104u
                );
            if (index == menu->formation_first)
                color = 0x07e0u;
            pal3_outline_rect(
                renderer, x, y, width, height, color
            );
            pal3_draw_text(
                renderer, x + 4, y + 4,
                element_names[index], color
            );
            actor_id = pal3_game_formation_actor(
                game, (u8)index, 1
            );
            actor = actor_id != 0u
                ? pal3_asset_find_combat_actor(
                    assets, actor_id
                )
                : 0;
            name = actor
                ? pal3_asset_combat_string(
                    assets, actor->name_offset
                )
                : "EMPTY";
            pal3_draw_utf8_line(
                renderer,
                &assets->font,
                name,
                x + 4,
                y + 17,
                actor ? 0xffffu : 0x7befu
            );
        }
        pal3_draw_text(
            renderer, 91, 202,
            PAL3_INPUT_HINT("Z:SELECT  X:BACK", "A:SELECT  B:BACK"), 0x7befu
        );
        if (menu->status[0] != '\0')
            pal3_draw_text(
                renderer, 83, 218, menu->status, 0x07ffu
            );
        return;
    }
    game_over = menu->mode == PAL3_MENU_MODE_GAME_OVER;
    if (game_over) {
        const pal3_image_asset_t *plate =
            pal3_asset_find_portrait(assets, "GAMEOVER");
        if (plate)
            pal3_draw_image(renderer, plate, 100, 0);
    } else {
        pal3_fill_rect(renderer, 42, 10, 236, 224, 0x0841u);
        pal3_outline_rect(renderer, 42, 10, 236, 224, 0xbdf7u);
        pal3_draw_text(renderer, 105, 20, "PAL3 MENU", 0xffe0u);
        pal3_draw_text(
            renderer,
            195,
            20,
            rotation == PAL3_ROTATE_CW ? "L/R:CW" : "L/R:CCW",
            0x07ffu
        );
    }
    for (index = 0u; index < PAL3_MENU_ITEM_COUNT; ++index) {
        const char *label = index == 9u
            ? edge_aa ? "EDGE AA:ON" : "EDGE AA:OFF"
            : index == 10u
            ? bilinear_filter ? "BILINEAR:ON" : "BILINEAR:OFF"
            : items[index];
        s32 y = 31 + (s32)index * 17;
        u16 color = index == menu->selected
            ? 0xffe0u : 0x7befu;
        if (game_over && index != 4u && index != 6u)
            continue;
        if (index == 2u && !game->justice_book_enabled &&
            index != menu->selected)
            color = 0x39e7u;
        if (index == menu->selected)
            pal3_fill_rect(renderer, 55, y, 210, 16, 0x2104u);
        pal3_outline_rect(renderer, 55, y, 210, 16, color);
        pal3_draw_text(renderer, 75, y + 4, label, color);
    }
    if (menu->status[0] != '\0')
        pal3_draw_text(
            renderer, 58, 218, menu->status, 0x07ffu
        );
}



static void pal3_draw_fade(
    pal3_renderer_t *renderer, u8 alpha, int white
)
{
    u32 index;
    u32 keep;
    if (!renderer || alpha == 0u)
        return;
    if (alpha >= 248u) {
        pal3_fill_rect(
            renderer,
            0,
            0,
            PAL3_LOGICAL_WIDTH,
            PAL3_LOGICAL_HEIGHT,
            white ? 0xffffu : 0u
        );
        return;
    }
    keep = (255u - alpha + 4u) >> 3;
    for (index = 0u;
         index < PAL3_LOGICAL_WIDTH * PAL3_LOGICAL_HEIGHT;
         ++index) {
        u16 pixel = renderer->pixels[index];
        u16 blended;
        u32 red;
        u32 green;
        u32 blue;
        if (white)
            pixel = (u16)~pixel;
        red = ((pixel >> 11) & 31u) * keep >> 5;
        green = ((pixel >> 5) & 63u) * keep >> 5;
        blue = (pixel & 31u) * keep >> 5;
        blended = (u16)(
            (red << 11) | (green << 5) | blue
        );
        renderer->pixels[index] = white
            ? (u16)~blended : blended;
    }
}

static void pal3_draw_screen_effect(
    pal3_renderer_t *renderer, const pal3_game_t *game
)
{
    u32 index;
    if (!renderer || !game || game->screen_effect_mode == 0u)
        return;
    for (index = 0u;
         index < PAL3_LOGICAL_WIDTH * PAL3_LOGICAL_HEIGHT;
         ++index) {
        u16 pixel = renderer->pixels[index];
        u32 red = (pixel >> 11) & 31u;
        u32 green = (pixel >> 5) & 63u;
        u32 blue = pixel & 31u;
        if (game->screen_effect_mode == 1u) {
            u32 luminance = red * 2u + green + blue * 2u;
            red = luminance / 7u;
            green = luminance * 2u / 7u;
            blue = luminance / 8u;
        } else {
            red = red * 3u / 4u;
            green = green * 7u / 8u;
            blue += (31u - blue) / 3u;
            if ((index / PAL3_LOGICAL_WIDTH & 3u) == 3u) {
                red = red * 7u / 8u;
                green = green * 7u / 8u;
                blue = blue * 7u / 8u;
            }
        }
        if (game->xuejian_picture_ticks != 0u) {
            u32 boost =
                (u32)game->xuejian_picture_ticks / 12u;
            red = red + boost > 31u ? 31u : red + boost;
            green = green + boost * 2u > 63u
                ? 63u : green + boost * 2u;
            blue = blue + boost > 31u ? 31u : blue + boost;
        }
        renderer->pixels[index] = (u16)(
            (red << 11) | (green << 5) | blue
        );
    }
    if (game->xuejian_picture_ticks != 0u) {
        s32 inset = 8 + (s32)(
            (90u - game->xuejian_picture_ticks) / 6u
        );
        if (inset > 22)
            inset = 22;
        pal3_outline_rect(
            renderer,
            inset,
            inset,
            (s32)PAL3_LOGICAL_WIDTH - inset * 2,
            (s32)PAL3_LOGICAL_HEIGHT - inset * 2,
            0xffffu
        );
    }
}

static void pal3_draw_snow(
    pal3_renderer_t *renderer, const pal3_game_t *game
)
{
    u32 flake;
    if (!renderer || !game || !game->snow_active)
        return;
    for (flake = 0u; flake < 24u; ++flake) {
        u32 speed = 1u + (flake & 1u);
        s32 x = (s32)(
            (flake * 97u + game->logic_ticks * speed) %
            PAL3_LOGICAL_WIDTH
        );
        s32 y = (s32)(
            (flake * 53u + game->logic_ticks * (speed + 1u)) %
            PAL3_LOGICAL_HEIGHT
        );
        pal3_fill_rect(renderer, x, y, 1, (s32)speed, 0xffffu);
    }
}

static int pal3_project_world_point(
    const pal3_scene_info_t *scene_info,
    const pal3_game_t *game,
    s32 world_x,
    s32 world_y,
    s32 world_z,
    pal3_raster_vertex_t *point
)
{
    s32 camera_x;
    s32 camera_y;
    s32 camera_z;
    pal3_world_to_camera(
        game,
        world_x,
        world_y,
        world_z,
        &camera_x,
        &camera_y,
        &camera_z
    );
    return pal3_project(
        scene_info, game, camera_x, camera_y, camera_z, 0, 0, point
    );
}

int pal3_game_combat_point(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,const pal3_combatant_t *actor,
    s32 height,s32 *x,s32 *y)
{
    pal3_raster_vertex_t p;
    if(!game || !assets || !actor || !assets->scene.info ||
       !pal3_project_world_point(assets->scene.info,game,actor->world_x_q16>>16,
           actor->world_y+height,actor->world_z_q16>>16,&p))return 0;
    *x=p.x;*y=p.y;return 1;
}

typedef struct pal3_blade_camera_vertex {
    s32 x, y, z;
    s32 color[4]; /* A/R/G/B in Q16, retained across near/far clipping. */
} pal3_blade_camera_vertex_t;

static u32 pal3_blade_clip(const pal3_blade_camera_vertex_t *input, u32 count,
    pal3_blade_camera_vertex_t *output, s32 plane, int keep_greater)
{
    u32 i, written=0u;
    for(i=0u;i<count;++i) {
        const pal3_blade_camera_vertex_t *a=&input[i], *b=&input[(i+1u)%count];
        int a_in=keep_greater ? a->z>=plane : a->z<=plane;
        int b_in=keep_greater ? b->z>=plane : b->z<=plane;
        if(a_in) output[written++]=*a;
        if(a_in!=b_in) {
            pal3_blade_camera_vertex_t *v=&output[written++];
            long long t=(long long)(plane-a->z)*65536/(b->z-a->z);
            u32 component;
            v->x=a->x+(s32)((long long)(b->x-a->x)*t/65536);
            v->y=a->y+(s32)((long long)(b->y-a->y)*t/65536);v->z=plane;
            for(component=0;component<4;++component)
                v->color[component]=a->color[component]+(s32)(
                    (long long)(b->color[component]-a->color[component])*t/65536);
        }
    }
    return written;
}

static long long pal3_blade_edge(s32 ax,s32 ay,s32 bx,s32 by,s32 x,s32 y)
{ return (long long)(bx-ax)*(y-ay)-(long long)(by-ay)*(x-ax); }

static int pal3_blade_top_left(s32 ax,s32 ay,s32 bx,s32 by)
{ return by<ay || (by==ay && bx>ax); }

static void pal3_blade_raster(pal3_renderer_t *renderer,
    const pal3_scene_info_t *scene, const pal3_game_t *game,
    pal3_blade_camera_vertex_t vertices[3])
{
    s32 sx[3],sy[3],left,right,top,bottom,x,y;
    u32 inverse_z[3],i,shift=0;
    long long area,scaled_area;
    int inclusive[3];
    for(i=0;i<3;++i) {
        long long px=pal3_camera_center_x(game)+(long long)vertices[i].x*
            pal3_camera_focal_length(scene,game)/vertices[i].z;
        long long py=pal3_camera_center_y(scene,game)-(long long)vertices[i].y*
            pal3_camera_focal_length(scene,game)/vertices[i].z;
        /* Bound offscreen coordinates before edge products; the visible
         * viewport remains unchanged even for malformed enormous input. */
        sx[i]=(s32)(px<-(1<<28)?-(1<<28):px>(1<<28)?(1<<28):px)*2;
        sy[i]=(s32)(py<-(1<<28)?-(1<<28):py>(1<<28)?(1<<28):py)*2;
        inverse_z[i]=(1u<<24)/(u32)vertices[i].z;
    }
    area=pal3_blade_edge(sx[0],sy[0],sx[1],sy[1],sx[2],sy[2]);
    if(!area)return;
    if(area<0) {
        pal3_blade_camera_vertex_t temp=vertices[1];s32 t;u32 u;
        vertices[1]=vertices[2];vertices[2]=temp;
        t=sx[1];sx[1]=sx[2];sx[2]=t;t=sy[1];sy[1]=sy[2];sy[2]=t;
        u=inverse_z[1];inverse_z[1]=inverse_z[2];inverse_z[2]=u;area=-area;
    }
    scaled_area=area;
    while(scaled_area>(1LL<<30)) {scaled_area>>=1;++shift;}
    left=right=sx[0]/2;top=bottom=sy[0]/2;
    for(i=1;i<3;++i) {
        if(sx[i]/2<left)left=sx[i]/2;
        if(sx[i]/2>right)right=sx[i]/2;
        if(sy[i]/2<top)top=sy[i]/2;
        if(sy[i]/2>bottom)bottom=sy[i]/2;
    }
    left=pal3_clamp(left,0,PAL3_LOGICAL_WIDTH-1);right=pal3_clamp(right,0,PAL3_LOGICAL_WIDTH-1);
    top=pal3_clamp(top,0,PAL3_LOGICAL_HEIGHT-1);bottom=pal3_clamp(bottom,0,PAL3_LOGICAL_HEIGHT-1);
    for(i=0;i<3;++i)inclusive[i]=pal3_blade_top_left(
        sx[(i+1)%3],sy[(i+1)%3],sx[(i+2)%3],sy[(i+2)%3]);
    for(y=top;y<=bottom;++y)for(x=left;x<=right;++x) {
        long long e[3];u32 weight[3],sum=0u,channel[4],pixel,depth;
        u32 rgb[3],destination;int inside=1;
        for(i=0;i<3;++i) {
            e[i]=pal3_blade_edge(sx[(i+1)%3],sy[(i+1)%3],
                sx[(i+2)%3],sy[(i+2)%3],x*2+1,y*2+1);
            if(e[i]<0 || (!e[i]&&!inclusive[i])) {inside=0;break;}
            weight[i]=(u32)(((e[i]>>shift)*65536)/scaled_area);
            weight[i]=(u32)((unsigned long long)weight[i]*inverse_z[i]/65536);sum+=weight[i];
        }
        if(!inside || !sum)continue;
        depth=(1u<<24)/sum;pixel=(u32)y*PAL3_LOGICAL_WIDTH+(u32)x;
        if(depth>renderer->depth[pixel])continue;
        for(i=0;i<4;++i) {
            long long value=(long long)weight[0]*vertices[0].color[i]+
                (long long)weight[1]*vertices[1].color[i]+(long long)weight[2]*vertices[2].color[i];
            channel[i]=(u32)(value/sum+32768)/65536;
        }
        destination=renderer->pixels[pixel];
        rgb[0]=((destination>>11)&31u)*255u/31u;
        rgb[1]=((destination>>5)&63u)*255u/63u;
        rgb[2]=(destination&31u)*255u/31u;
        for(i=0;i<3;++i) {
            rgb[i]+=(channel[i+1]*channel[0]+127u)/255u;
            if(rgb[i]>255u)rgb[i]=255u;
        }
        renderer->pixels[pixel]=pal3_rgb565(rgb[0],rgb[1],rgb[2]);
        /* blade.gbf explicitly disables Z writes. */
    }
}

void pal3_renderer_draw_blade_triangle(pal3_renderer_t *renderer,
    const pal3_scene_info_t *scene, const pal3_game_t *game,
    const pal3_blade_vertex_t vertices[3])
{
    pal3_blade_camera_vertex_t first[6],second[6];u32 i,c,count;
    if(!renderer || !renderer->pixels || !renderer->depth || !scene || !game || !vertices)return;
    for(i=0;i<3;++i) {
        if(game->camera_mode==PAL3_CAMERA_SCRIPT) {
            long long dx=(long long)vertices[i].x_q16-game->camera_eye_x_q16-game->camera_shake_x_q16;
            long long dy=(long long)vertices[i].y_q16-game->camera_eye_y_q16-game->camera_shake_y_q16;
            long long dz=(long long)vertices[i].z_q16-game->camera_eye_z_q16-game->camera_shake_z_q16;
            first[i].x=(s32)((dx*game->camera_right_x_q15+dy*game->camera_right_y_q15+dz*game->camera_right_z_q15)/2147483648LL);
            first[i].y=(s32)((dx*game->camera_up_x_q15+dy*game->camera_up_y_q15+dz*game->camera_up_z_q15)/2147483648LL);
            first[i].z=(s32)((dx*game->camera_forward_x_q15+dy*game->camera_forward_y_q15+dz*game->camera_forward_z_q15)/2147483648LL);
        } else pal3_world_to_camera(game,vertices[i].x_q16/65536,vertices[i].y_q16/65536,
            vertices[i].z_q16/65536,&first[i].x,&first[i].y,&first[i].z);
        for(c=0;c<4;++c)first[i].color[c]=(s32)((vertices[i].argb>>(24-8*c))&255u)*65536;
    }
    count=pal3_blade_clip(first,3u,second,31,1);
    if(count<3u)return;
    count=pal3_blade_clip(second,count,first,65534,0);
    for(i=1;i+1<count;++i) {
        pal3_blade_camera_vertex_t triangle[3];
        triangle[0]=first[0];triangle[1]=first[i];triangle[2]=first[i+1];
        pal3_blade_raster(renderer,scene,game,triangle);
    }
}

static void pal3_draw_field_hints(pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets, const pal3_game_t *game)
{
    pal3_raster_vertex_t point;
    if(game->combat.active) return;
    if(game->encounter_lure_ms) {
        s32 left=PAL3_LOGICAL_WIDTH/2-49;
        pal3_fill_rect(renderer,left,24,96,13,0x0841u);
        pal3_draw_metric(renderer,left+5,27,"LURE:",(game->encounter_lure_ms+999u)/1000u);
        pal3_draw_text(renderer,left+74,27,"S",0xffe0u);
    }
    if(game->field_effects_mask & PAL3_FIELD_EYE) {
        u32 i,j;
        /* Retail 0x40C80D..0x40C934 draws authored monster_count above
         * each active type-2 actor. It does not expose HP or hidden NPCs. */
        for(i=0;i<assets->scene.encounter_count;++i) {
            const pal3_scene_encounter_disk_t *entry=&assets->scene.encounters[i];
            for(j=0;j<game->npc_count;++j) {
                const pal3_npc_t *npc=&game->npcs[j];
                if(npc->source_role_index!=entry->role_id || !npc->ai_is_enemy ||
                    !npc->visible || !npc->opacity)continue;
                if(pal3_project_world_point(assets->scene.info,game,
                    npc->world_x_q16>>16,(s32)npc->world_y+110,npc->world_z_q16>>16,&point)
                    && point.x>=4 && point.x<(s32)PAL3_LOGICAL_WIDTH-10 &&
                       point.y>=16 && point.y<(s32)PAL3_LOGICAL_HEIGHT-15)
                    pal3_draw_metric(renderer,point.x,point.y,"",entry->monster_count);
                break;
            }
        }
    }

}

s32 pal3_renderer_pick_role(
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u16 screen_x,
    u16 screen_y
)
{
    const pal3_npc_t *best = 0;
    u32 best_distance = 0xffffffffu;
    u32 index;
    if (!assets || !game || !assets->scene.info)
        return -1;
    for (index = 0u; index < game->npc_count; ++index) {
        const pal3_npc_t *npc = &game->npcs[index];
        pal3_raster_vertex_t point;
        s32 height;
        s32 hit_y;
        s32 hit_x;
        s32 delta_x;
        s32 delta_y;
        u32 distance;
        if (!npc->visible || npc->opacity == 0u ||
            npc->nav_layer != game->player.nav_layer)
            continue;
        height = PAL3_PLAYER_BODY_HEIGHT_UNITS * npc->scale_q8 / 256;
        if (!pal3_project_world_point(
                assets->scene.info, game,
                npc->world_x_q16 >> 16, npc->world_y + height / 2,
                npc->world_z_q16 >> 16, &point
            ))
            continue;
        hit_y = height * pal3_scene_focal_length(assets->scene.info) /
            point.z / 2 + 8;
        hit_x = hit_y / 2 + 8;
        delta_x = (s32)screen_x - point.x;
        delta_y = (s32)screen_y - point.y;
        if (pal3_abs_s32(delta_x) > hit_x ||
            pal3_abs_s32(delta_y) > hit_y)
            continue;
        distance = (u32)(delta_x * delta_x + delta_y * delta_y);
        if (distance < best_distance) {
            best_distance = distance;
            best = npc;
        }
    }
    return best ? best->source_role_index : -1;
}

int pal3_renderer_pick_ground(
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    u16 screen_x,
    u16 screen_y,
    s32 *nav_x,
    s32 *nav_z
)
{
    const pal3_nav_layer_disk_t *layer;
    u32 player_x;
    u32 player_z;
    u32 minimum_x;
    u32 minimum_z;
    u32 maximum_x;
    u32 maximum_z;
    u32 best_distance = 0xffffffffu;
    u32 x;
    u32 z;
    if (!assets || !game || !nav_x || !nav_z ||
        !assets->scene.info ||
        pal3_nav_world_to_cell(
            &assets->scene, game->player.nav_layer,
            game->player.world_x_q16, game->player.world_z_q16,
            &player_x, &player_z
        ) != PAL3_NAV_OK)
        return 0;
    layer = &assets->scene.nav_layers[game->player.nav_layer];
#ifdef H1PAL3_NATIVE
    /* A wider viewport can expose ground beyond the old player +/-32 box.
     * Picking runs on a new click only, so search the complete current layer. */
    minimum_x = minimum_z = 0u;
    maximum_x = layer->width - 1u;
    maximum_z = layer->height - 1u;
#else
    minimum_x = player_x > 32u ? player_x - 32u : 0u;
    minimum_z = player_z > 32u ? player_z - 32u : 0u;
    maximum_x = player_x + 32u < layer->width
        ? player_x + 32u : layer->width - 1u;
    maximum_z = player_z + 32u < layer->height
        ? player_z + 32u : layer->height - 1u;
#endif
    for (z = minimum_z; z <= maximum_z; ++z) {
        for (x = minimum_x; x <= maximum_x; ++x) {
            const pal3_nav_cell_disk_t *cell = &assets->scene.nav_cells[
                layer->first_cell + z * layer->width + x
            ];
            pal3_raster_vertex_t point;
            s32 delta_x;
            s32 delta_y;
            u32 distance;
            if (cell->distance_to_border == 0u ||
                !pal3_project_world_point(
                    assets->scene.info, game,
                    (layer->origin_x_q16 + (s32)x *
                        layer->step_x_q16) >> 16,
                    cell->height,
                    (layer->origin_z_q16 + (s32)z *
                        layer->step_z_q16) >> 16,
                    &point
                ))
                continue;
            delta_x = (s32)screen_x - point.x;
            delta_y = (s32)screen_y - point.y;
            /* Reject far-offscreen projections before squaring signed deltas. */
            if (delta_x < -(s32)PAL3_LOGICAL_WIDTH || delta_x > (s32)PAL3_LOGICAL_WIDTH ||
                delta_y < -(s32)PAL3_LOGICAL_HEIGHT || delta_y > (s32)PAL3_LOGICAL_HEIGHT)
                continue;
            distance = (u32)(delta_x * delta_x + delta_y * delta_y);
            if (distance < best_distance) {
                best_distance = distance;
                *nav_x = (s32)x;
                *nav_z = (s32)z;
            }
        }
    }
    return best_distance != 0xffffffffu;
}

#include "pal3_field_hud.inc"

static void pal3_draw_role_emote(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_actor_asset_t *actor, u32 animation_frame, u16 scale_q8,
    const pal3_scene_info_t *scene_info,
    const pal3_game_t *game,
    s32 world_x_q16,
    s32 world_z_q16,
    s16 world_y,
    u16 emoji_id,
    u16 emoji_ticks
);

static void pal3_draw_script_effect(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_scene_info_t *scene_info,
    const pal3_game_t *game
)
{
    pal3_raster_vertex_t point;
    s32 radius;
    u16 color;
    if (!game->effect_active || game->effect_ticks == 0u ||
        game->effect_duration_ticks == 0u)
        return;
    if (pal3_draw_effect_visual(
            renderer,
            assets,
            scene_info,
            game,
            game->effect_group_id,
            game->effect_duration_ticks - game->effect_ticks,
            game->effect_x_q16,
            game->effect_y_q16,
            game->effect_z_q16
        ))
        return;
    if (game->effect_group_id == 154u) {
        const pal3_image_asset_t *bee =
            pal3_asset_find_portrait(assets, "NAVBEE");
        u32 elapsed =
            game->effect_duration_ticks - game->effect_ticks;
        u32 duration = game->effect_duration_ticks;
        s32 world_x_q16 = game->effect_start_x_q16 +
            pal3_div_s64_s32(
                (
                    (long long)game->effect_x_q16 -
                    (long long)game->effect_start_x_q16
                ) * elapsed,
                (s32)duration
            );
        s32 world_y_q16 = game->effect_start_y_q16 +
            pal3_div_s64_s32(
                (
                    (long long)game->effect_y_q16 -
                    (long long)game->effect_start_y_q16
                ) * elapsed,
                (s32)duration
            );
        s32 world_z_q16 = game->effect_start_z_q16 +
            pal3_div_s64_s32(
                (
                    (long long)game->effect_z_q16 -
                    (long long)game->effect_start_z_q16
                ) * elapsed,
                (s32)duration
            );
        u32 arc = elapsed * (duration - elapsed);
        u32 frame = (game->logic_ticks / 3u) & 3u;
        world_y_q16 += pal3_div_s64_s32(
            (long long)arc * 120 * 65536,
            (s32)(duration * duration / 4u)
        );
        if (!pal3_project_world_point(
                scene_info,
                game,
                world_x_q16 >> 16,
                world_y_q16 >> 16,
                world_z_q16 >> 16,
                &point
            ))
            return;
        if (bee)
            pal3_draw_image_region(
                renderer,
                bee,
                (frame & 1u) * 32u,
                (frame >> 1u) * 32u,
                32u,
                32u,
                point.x - 16,
                point.y - 16
            );
        return;
    }
    if (!pal3_project_world_point(
            scene_info, game,
            game->effect_group_id == 152u
                ? game->player.world_x_q16 >> 16
                : game->effect_x_q16 >> 16,
            game->effect_group_id == 152u
                ? game->player.world_y + 60
                : game->effect_y_q16 >> 16,
            game->effect_group_id == 152u
                ? game->player.world_z_q16 >> 16
                : game->effect_z_q16 >> 16,
            &point
        ))
        return;
    radius = 4 + (s32)(
        game->effect_group_id == 152u
            ? (game->logic_ticks / 2u) % 12u
            : (game->effect_duration_ticks - game->effect_ticks) % 12u
    );
    color = game->effect_group_id == 152u
        ? 0x07ffu
        : (game->effect_group_id & 1u) != 0u
        ? 0x07ffu : 0xffe0u;
    pal3_outline_rect(
        renderer,
        point.x - radius,
        point.y - radius,
        radius * 2 + 1,
        radius * 2 + 1,
        color
    );
    pal3_fill_rect(renderer, point.x - 1, point.y - radius - 4, 3, 5, color);
    pal3_fill_rect(renderer, point.x - 1, point.y + radius, 3, 5, color);
    pal3_fill_rect(renderer, point.x - radius - 4, point.y - 1, 5, 3, color);
    pal3_fill_rect(renderer, point.x + radius, point.y - 1, 5, 3, color);
}

static void pal3_draw_overlay(
    pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,
    const pal3_sce_vm_t *vm,
    const pal3_menu_t *menu,
    const pal3_input_state_t *input,
    pal3_render_metrics_t *metrics
)
{
    const pal3_font_asset_t *font = &assets->font;
    u32 dialog_start = 0u;
    if (menu && menu->open)
        return;
    if (game->combat.active) {
        renderer->ui_reference = 0u;
        pal3_draw_combat_overlay(
            renderer, assets, game, input
        );
        return;
    }
    if (vm && vm->state == PAL3_SCE_VM_WAIT_WORLD_MAP) {
        pal3_draw_world_map(renderer, assets, game, vm);
        return;
    }
    if (vm && vm->state == PAL3_SCE_VM_WAIT_ENCAMP) {
        pal3_draw_retail_encamp(renderer, assets, game, vm);
        return;
    }
    if (vm && vm->state == PAL3_SCE_VM_WAIT_KILL_FLY) {
        pal3_draw_retail_kill_fly(renderer, assets, vm);
        return;
    }
    if (vm && vm->state == PAL3_SCE_VM_WAIT_SHOP) {
        pal3_draw_shop(renderer, assets, game, vm);
        return;
    }
    if (vm && vm->state == PAL3_SCE_VM_WAIT_SUBGAME) {
        pal3_draw_subgame(renderer, assets, game, vm);
        return;
    }
    if (vm && vm->state == PAL3_SCE_VM_WAIT_CAPTION) {
        const pal3_image_asset_t *caption =
            pal3_asset_find_portrait(
                assets, vm->caption_name
            );
        if (caption) {
            pal3_draw_image(
                renderer,
                caption,
                (320 -
                 (s32)caption->info->width) / 2,
                (240 -
                 (s32)caption->info->height) / 2
            );
        }
        return;
    }
    if (vm && vm->state != PAL3_SCE_VM_IDLE) {
        if (metrics &&
            (vm->state == PAL3_SCE_VM_WAIT_CONFIRM ||
             vm->state == PAL3_SCE_VM_WAIT_SELECTION)) {
            metrics->dialog_active = 1u;
            dialog_start = pal3_platform_time_ms();
        }
        if (vm->state == PAL3_SCE_VM_WAIT_CONFIRM) {
            const pal3_image_asset_t *portrait =
                pal3_asset_find_portrait(
                    assets, vm->dialog_face
                );
            s32 text_left = 12;
            s32 text_right = 306;
            /* Keep dialogue in its normal bottom-screen position. The
             * legacy controls never reserve space; H1 has no overlay. */
            pal3_fill_rect(renderer, 6, 162, 308, 72, 0x0841u);
            pal3_outline_rect(renderer, 6, 162, 308, 72, 0xbdf7u);
            if (portrait) {
                if (vm->dialog_face_right) {
                    pal3_draw_image(
                        renderer,
                        portrait,
                        312 - (s32)portrait->info->width,
                        166
                    );
                    text_right = 250;
                } else {
                    pal3_draw_image(renderer, portrait, 8, 166);
                    text_left = 68;
                }
            }
            pal3_draw_dialog_text(
                renderer,
                font,
                vm->dialog_page,
                text_left,
                167,
                text_right,
                231
            );
            if (vm->dialog_page_more)
                pal3_draw_text(renderer, 289, 222, ">", 0x07ffu);
            pal3_draw_text(renderer, 299, 222,
                PAL3_INPUT_HINT("Z", "A"), 0xffe0u);
            if (vm->dialog_kind == 3u)
                pal3_draw_metric(
                    renderer,
                    250,
                    164,
                    "T:",
                    (vm->dialog_timeout_ticks + 29u) / 30u
                );
        } else if (vm->state == PAL3_SCE_VM_WAIT_SELECTION) {
            pal3_draw_dialog_selection(renderer, font, vm);
        }
        if (metrics && metrics->dialog_active)
            metrics->dialog_ms =
                pal3_platform_time_ms() - dialog_start;
    }
    if (game->cave_game_active &&
        (!vm || vm->state == PAL3_SCE_VM_IDLE)) {
        if (game->cave_game_active == 1u) {
            u32 seconds = (game->cave_game_ticks + 29u) / 30u;
            pal3_draw_metric(renderer, 286, 6, "", seconds);
        } else {
            pal3_draw_utf8_line(
                renderer,
                font,
                game->cave_game_active == 2u
                    ? "游戏胜利!" : "游戏失败!",
                126,
                104,
                game->cave_game_active == 2u
                    ? 0xffe0u : 0xf800u
            );
            return;
        }
    }
    if (game->sailing_active && game->sailing_segment == 2u) {
        u32 elapsed=game->ski_elapsed_ticks/30u;
        u32 seconds=elapsed<PAL3_SKI_TIME_LIMIT_SECONDS ? PAL3_SKI_TIME_LIMIT_SECONDS-elapsed : 0u;
#if defined(H1PAL3_NATIVE) && PAL3_RETAIL_SKI_HUD
        s32 left=(s32)PAL3_LOGICAL_WIDTH-72;
        const pal3_image_asset_t *clock=&ski_ui_art[0];
        const pal3_image_asset_t *tens=&ski_ui_art[1u+seconds/10u];
        const pal3_image_asset_t *ones=&ski_ui_art[1u+seconds%10u];
        renderer->ui_reference=0u;
        pal3_renderer_front_image(renderer,clock,0,0,clock->info->width,clock->info->height,left,0,255u,0);
        pal3_renderer_front_image(renderer,tens,0,0,tens->info->width,tens->info->height,left+29,10,255u,0);
        pal3_renderer_front_image(renderer,ones,0,0,ones->info->width,ones->info->height,left+29,24,255u,0);
        pal3_ui_text_fit(renderer,"Z：加速  上方向键/X：跳跃  M：返回主菜单",81,258,320,0x0000u,0u);
        pal3_ui_text_fit(renderer,"Z：加速  上方向键/X：跳跃  M：返回主菜单",80,257,320,0xffffu,0u);
        renderer->ui_reference=1u;
#else
        pal3_draw_utf8_line(renderer,font,"倒计时",250,8,0xffffu);
        pal3_draw_metric(renderer,286,22,"",seconds);
#endif
    }
    if (game->hazard_flash_ticks != 0u) {
        renderer->ui_reference = 0u;
        pal3_raster_vertex_t point;
        s32 camera_x;
        s32 camera_y;
        s32 camera_z;
        pal3_world_to_camera(
            game,
            game->player.world_x_q16 >> 16,
            (s32)game->player.world_y +
                PAL3_PLAYER_BODY_HEIGHT_UNITS + 12,
            game->player.world_z_q16 >> 16,
            &camera_x, &camera_y, &camera_z
        );
        if (pal3_project(
                assets->scene.info, game,
                camera_x, camera_y, camera_z,
                0, 0, &point
            ))
            pal3_draw_text(
                renderer, point.x - 10, point.y - 4,
                PAL3_COLD_WEAPON_DAMAGE_TEXT, 0xf800u
            );
    }
    renderer->ui_reference = 1u;
    pal3_draw_controls(renderer, input);
}

static void pal3_draw_movie(
    pal3_renderer_t *renderer, const pal3_movie_t *movie
)
{
    const u16 *source = pal3_movie_pixels(movie);
    u32 output_height;
    u32 output_width;
    u32 output_left;
    u32 output_top;
    u32 output_y;
    if (!renderer || !source)
        return;
    if (
        movie->header.width == PAL3_LOGICAL_WIDTH &&
        movie->header.height <= PAL3_LOGICAL_HEIGHT
    ) {
        output_top =
            (PAL3_LOGICAL_HEIGHT - movie->header.height) / 2u;
        for (output_y = 0u;
             output_y < movie->header.height;
             ++output_y) {
            bda_memcpy(
                renderer->pixels +
                    (output_top + output_y) * PAL3_LOGICAL_WIDTH,
                source + output_y * PAL3_LOGICAL_WIDTH,
                PAL3_LOGICAL_WIDTH * (u32)sizeof(u16)
            );
        }
        return;
    }
    output_width = PAL3_LOGICAL_WIDTH;
    output_height = output_width * movie->header.height / movie->header.width;
    if (output_height > PAL3_LOGICAL_HEIGHT) {
        output_height = PAL3_LOGICAL_HEIGHT;
        output_width = output_height * movie->header.width / movie->header.height;
    }
    output_left = (PAL3_LOGICAL_WIDTH - output_width) / 2u;
    output_top = (PAL3_LOGICAL_HEIGHT - output_height) / 2u;
    for (output_y = 0u; output_y < output_height; ++output_y) {
        u32 source_y =
            output_y * movie->header.height / output_height;
        u16 *destination = renderer->pixels +
            (output_top + output_y) * PAL3_LOGICAL_WIDTH + output_left;
        u32 output_x;
        for (output_x = 0u;
             output_x < output_width;
             ++output_x) {
            u32 source_x =
                output_x * movie->header.width /
                output_width;
            destination[output_x] = source[
                source_y * movie->header.width + source_x
            ];
        }
    }
}

static void pal3_draw_movie_degrade(
    pal3_renderer_t *renderer, const pal3_sce_vm_t *vm
)
{
    const char *reason;
    if (!renderer || !vm ||
        vm->movie_degrade_reason ==
            PAL3_SCE_MOVIE_DEGRADE_NONE)
        return;
    if (vm->movie_degrade_reason ==
        PAL3_SCE_MOVIE_DEGRADE_AUDIO_OPEN) {
        pal3_fill_rect(renderer, 0, 0, 320, 28, 0x0000u);
        pal3_outline_rect(renderer, 0, 0, 320, 28, 0xffe0u);
        pal3_draw_text(
            renderer, 70, 6,
            "MOVIE AUDIO UNAVAILABLE", 0xffe0u
        );
        pal3_draw_text(renderer, 112, 17, vm->caption_name, 0xffffu);
        return;
    }
    reason = vm->movie_degrade_reason ==
            PAL3_SCE_MOVIE_DEGRADE_VIDEO_OPEN
        ? "VIDEO OPEN ERROR" : "VIDEO DATA ERROR";
    pal3_fill_rect(renderer, 18, 62, 284, 116, 0x0000u);
    pal3_outline_rect(renderer, 18, 62, 284, 116, 0xf800u);
    pal3_draw_text(
        renderer, 78, 76,
        "CUTSCENE UNAVAILABLE", 0xffffu
    );
    pal3_draw_text(renderer, 104, 94, reason, 0xf800u);
    pal3_draw_text(renderer, 86, 112, "MOVIE:", 0x7befu);
    pal3_draw_text(renderer, 134, 112, vm->caption_name, 0xffffu);
    pal3_draw_text(
        renderer, 55, 145,
        PAL3_INPUT_HINT("Z / X TO CONTINUE", "A/B OR TOUCH TO CONTINUE"),
        0x07ffu
    );
}

int pal3_renderer_init(
    pal3_renderer_t *renderer, u32 actor_vertex_capacity
)
{
    if (!renderer || actor_vertex_capacity == 0u)
        return -1;
    bda_memset(renderer, 0, sizeof(*renderer));
    renderer->pixels = (u16 *)pal3_memory_alloc(PAL3_FRAME_BYTES);
    renderer->depth = (u16 *)pal3_memory_alloc(PAL3_FRAME_BYTES);
    renderer->actor_points = pal3_memory_alloc(
        actor_vertex_capacity * sizeof(pal3_screen_point_t)
    );
    if (!renderer->pixels || (u32)renderer->pixels == 0xffffffffu ||
        !renderer->depth || (u32)renderer->depth == 0xffffffffu ||
        !renderer->actor_points ||
        (u32)renderer->actor_points == 0xffffffffu) {
        if ((u32)renderer->pixels != 0u &&
            (u32)renderer->pixels != 0xffffffffu)
            pal3_memory_free(renderer->pixels);
        if ((u32)renderer->depth != 0u &&
            (u32)renderer->depth != 0xffffffffu)
            pal3_memory_free(renderer->depth);
        if ((u32)renderer->actor_points != 0u &&
            (u32)renderer->actor_points != 0xffffffffu)
            pal3_memory_free(renderer->actor_points);
        bda_memset(renderer, 0, sizeof(*renderer));
        return -2;
    }
    renderer->actor_point_capacity = actor_vertex_capacity;
    return 0;
}

#include "pal3_retail_visuals.inc"
#include "pal3_trade_ui.inc"

void pal3_renderer_release_map_cache(pal3_renderer_t *renderer)
{
    if(!renderer)return;
    if(renderer->retail_data){
        pal3_retail_mini_release(renderer,renderer->retail_data);
        pal3_retail_scene_release(renderer,renderer->retail_data);
    }
    pal3_memory_free(renderer->map_pixels);pal3_memory_free(renderer->map_depth);
    renderer->map_pixels=renderer->map_depth=0;renderer->map_capacity=0u;
    pal3_free_map_geometry(renderer);
    pal3_view_width=PAL3_LOGICAL_WIDTH;pal3_view_height=PAL3_LOGICAL_HEIGHT;
    pal3_world_planar=pal3_aa_regions=0u;
}

void pal3_renderer_shutdown(pal3_renderer_t *renderer)
{
    if (!renderer)
        return;
    pal3_movie_unbind_framebuffer(renderer->pixels);
    pal3_game_ui_release();
    pal3_combat_ui_release();
    /* Combat preparation can allocate channels before the first render has
     * created retail_data (including an early error/exit). */
    pal3_skill_visual_release();
    pal3_retail_release(renderer);
    pal3_renderer_release_map_cache(renderer);
    if (renderer->actor_points)
        pal3_memory_free(renderer->actor_points);
    if (renderer->depth)
        pal3_memory_free(renderer->depth);
    if (renderer->pixels)
        pal3_memory_free(renderer->pixels);
    bda_memset(renderer, 0, sizeof(*renderer));
}

#ifdef PAL3_SCENE_WIDTH
static int pal3_begin_map_sample(pal3_renderer_t *r,u32 width,u32 height)
{
    u32 count=PAL3_MAP_SAMPLE_PIXELS(width,height);
    pal3_view_width=PAL3_LOGICAL_WIDTH;pal3_view_height=PAL3_LOGICAL_HEIGHT;
    if(!width || !height || width>PAL3_LOGICAL_WIDTH || height>PAL3_LOGICAL_HEIGHT
#if !defined(PAL3_ADAPTIVE_SCENE) || !PAL3_ADAPTIVE_SCENE
        || width>=PAL3_LOGICAL_WIDTH || height>=PAL3_LOGICAL_HEIGHT
#endif
    ){
#if defined(PAL3_MAP_REPLAY) && PAL3_MAP_REPLAY
        pal3_map_replay_invalidate(r);
#endif
        return 0;
    }
    if(r->map_capacity<count || !r->map_pixels || !r->map_depth) {
#if defined(PAL3_MAP_REPLAY) && PAL3_MAP_REPLAY
        pal3_map_replay_invalidate(r);
#endif
        u16 *pixels=pal3_memory_alloc(count*2u),*depth=pal3_memory_alloc(count*2u);
        if(!pixels || !depth || (u32)pixels==0xffffffffu || (u32)depth==0xffffffffu) {
            if(pixels && (u32)pixels!=0xffffffffu)pal3_memory_free(pixels);
            if(depth && (u32)depth!=0xffffffffu)pal3_memory_free(depth);
            return 0;
        }
        pal3_memory_free(r->map_pixels);pal3_memory_free(r->map_depth);
        r->map_pixels=pixels;r->map_depth=depth;r->map_capacity=count;
    }
    pal3_view_width=(s32)width;pal3_view_height=(s32)height;return 1;
}
#endif

static __inline__ __attribute__((always_inline)) u32 pal3_average_pair(u32 a,u32 b)
{
    return ((a&0xf7def7deu)>>1)+((b&0xf7def7deu)>>1)+(a&b&0x08210821u);
}

static void pal3_expand_320_row(u16 *destination,const u16 *source)
{
    u32 *out=(u32 *)destination;const u32 *in=(const u32 *)source;
    for(u32 x=0;x<80u;++x) {
        u32 a=in[0],b=in[1];
        u32 first=(a&65535u)|(b<<16),second=(a>>16)|(b&0xffff0000u);
        u32 average=pal3_average_pair(first,second);
        out[0]=(a&65535u)|(average<<16);out[1]=(a>>16)|(b<<16);
        out[2]=(b&0xffff0000u)|(average>>16);in+=2;out+=3;
    }
}

static void pal3_expand_320_map(pal3_renderer_t *r,u32 height,u16 rows[2][PAL3_LOGICAL_WIDTH])
{
    s32 cached[2]={-1,-1};
    for(u32 y=0;y<PAL3_LOGICAL_HEIGHT;++y) {
        u32 sy=y*2u/3u,next=sy+1u<height ? sy+1u:sy;
        if(sy>=height)sy=height-1u;
        if(next>=height)next=height-1u;
        u32 average_row=y%3u==1u;
        for(u32 j=0;j<2u;++j) {
            u32 line=j ? next:sy,slot=line&1u;
            if(cached[slot]!=(s32)line){pal3_expand_320_row(rows[slot],r->map_pixels+line*PAL3_MAP_SAMPLE_STRIDE(320u));cached[slot]=(s32)line;}
        }
        u32 *out=(u32 *)(r->pixels+y*PAL3_LOGICAL_WIDTH);
        const u32 *a=(const u32 *)rows[sy&1u],*b=(const u32 *)rows[next&1u];
        if(average_row)for(u32 x=0;x<PAL3_LOGICAL_WIDTH/2u;++x)out[x]=pal3_average_pair(a[x],b[x]);
        else bda_memcpy(out,a,PAL3_LOGICAL_WIDTH*2u);
        u32 line=average_row ? next:sy;
        const u32 *depth=(const u32 *)(r->map_depth+line*PAL3_MAP_SAMPLE_STRIDE(320u));
        u32 *target=(u32 *)(r->depth+y*PAL3_LOGICAL_WIDTH);
        for(u32 x=0;x<80u;++x) {
            u32 first=depth[0],second=depth[1];
            target[0]=first;target[1]=(first>>16)|(second<<16);
            target[2]=(second>>16)|(second&0xffff0000u);depth+=2;target+=3;
        }
    }
}

static void pal3_capture_map_sample(pal3_renderer_t *r)
{
    u32 width=(u32)pal3_view_width,height=(u32)pal3_view_height;
    for(u32 y=0;y<height;++y){
        bda_memcpy(r->map_pixels+y*width,r->pixels+y*PAL3_LOGICAL_WIDTH,width*2u);
        bda_memcpy(r->map_depth+y*width,r->depth+y*PAL3_LOGICAL_WIDTH,width*2u);
    }
}

/* Exact 2x specialization of the existing separable RGB565 filter.
 * Depth remains nearest with ties selecting the next source sample. */
#if defined(PAL3_STREAM_MAP_EXPAND) && PAL3_STREAM_MAP_EXPAND
/* Preserve the separable integer RGB565 filter and nearest depth exactly.
 * Stream each source row while the preceding even output row is still hot;
 * reuse new horizontal color/depth values instead of reading them back. */
static void PAL3_RENDER_HOT pal3_expand_240_map(pal3_renderer_t *r)
{
    const u32 *color=(const u32 *)r->map_pixels,*depth=(const u32 *)r->map_depth;
    u32 *out=(u32 *)r->pixels,*out_depth=(u32 *)r->depth;
    u32 a=color[0],z=depth[0];
    for(u32 x=0;x<119u;++x){
        u32 next=color[x+1u],next_depth=depth[x+1u];
        u32 right=(a>>16)|(next<<16),middle=pal3_average_pair(a,right);
        out[x*2u]=(a&65535u)|(middle<<16);
        out[x*2u+1u]=(a>>16)|(middle&0xffff0000u);
        out_depth[x*2u]=z;out_depth[x*2u+1u]=(z>>16)|(next_depth<<16);
        a=next;z=next_depth;
    }
    u32 right=(a>>16)|(a&0xffff0000u),middle=pal3_average_pair(a,right);
    out[238]=(a&65535u)|(middle<<16);out[239]=right;
    out_depth[238]=z;out_depth[239]=(z>>16)|(z&0xffff0000u);
    for(u32 y=1u;y<136u;++y){
        color=(const u32 *)(r->map_pixels+y*PAL3_MAP_SAMPLE_STRIDE(240u));depth=(const u32 *)(r->map_depth+y*PAL3_MAP_SAMPLE_STRIDE(240u));
        out=(u32 *)(r->pixels+y*2u*PAL3_LOGICAL_WIDTH);
        out_depth=(u32 *)(r->depth+y*2u*PAL3_LOGICAL_WIDTH);
        const u32 *previous=out-PAL3_LOGICAL_WIDTH;
        u32 *odd=out-PAL3_LOGICAL_WIDTH/2u,*odd_depth=out_depth-PAL3_LOGICAL_WIDTH/2u;
        a=color[0];z=depth[0];
        for(u32 x=0;x<119u;++x){
            u32 next=color[x+1u],next_depth=depth[x+1u];
            right=(a>>16)|(next<<16);middle=pal3_average_pair(a,right);
            u32 first=(a&65535u)|(middle<<16),second=(a>>16)|(middle&0xffff0000u);
            u32 first_depth=z,second_depth=(z>>16)|(next_depth<<16);
            out[x*2u]=first;out[x*2u+1u]=second;
            odd[x*2u]=pal3_average_pair(previous[x*2u],first);
            odd[x*2u+1u]=pal3_average_pair(previous[x*2u+1u],second);
            out_depth[x*2u]=odd_depth[x*2u]=first_depth;
            out_depth[x*2u+1u]=odd_depth[x*2u+1u]=second_depth;
            a=next;z=next_depth;
        }
        right=(a>>16)|(a&0xffff0000u);middle=pal3_average_pair(a,right);
        u32 first=(a&65535u)|(middle<<16),second=right,second_depth=(z>>16)|(z&0xffff0000u);
        out[238]=first;out[239]=second;
        odd[238]=pal3_average_pair(previous[238],first);odd[239]=pal3_average_pair(previous[239],second);
        out_depth[238]=odd_depth[238]=z;out_depth[239]=odd_depth[239]=second_depth;
    }
    bda_memcpy(r->pixels+271u*PAL3_LOGICAL_WIDTH,r->pixels+270u*PAL3_LOGICAL_WIDTH,PAL3_LOGICAL_WIDTH*2u);
    bda_memcpy(r->depth+271u*PAL3_LOGICAL_WIDTH,r->depth+270u*PAL3_LOGICAL_WIDTH,PAL3_LOGICAL_WIDTH*2u);
}
#else
static void PAL3_RENDER_HOT pal3_expand_240_map(pal3_renderer_t *r)
{
    for(u32 y=0;y<136u;++y){
        const u32 *color=(const u32 *)(r->map_pixels+y*PAL3_MAP_SAMPLE_STRIDE(240u));
        const u32 *depth=(const u32 *)(r->map_depth+y*PAL3_MAP_SAMPLE_STRIDE(240u));
        u32 *out=(u32 *)(r->pixels+y*2u*PAL3_LOGICAL_WIDTH);
        u32 *out_depth=(u32 *)(r->depth+y*2u*PAL3_LOGICAL_WIDTH);
        for(u32 x=0;x<119u;++x){
            u32 a=color[x],right=(a>>16)|(color[x+1u]<<16);
            u32 middle=pal3_average_pair(a,right);
            out[x*2u]=(a&65535u)|(middle<<16);
            out[x*2u+1u]=(a>>16)|(middle&0xffff0000u);
            a=depth[x];out_depth[x*2u]=a;
            out_depth[x*2u+1u]=(a>>16)|(depth[x+1u]<<16);
        }
        u32 a=color[119],right=(a>>16)|(a&0xffff0000u);
        u32 middle=pal3_average_pair(a,right);
        out[238]=(a&65535u)|(middle<<16);out[239]=right;
        a=depth[119];out_depth[238]=a;out_depth[239]=(a>>16)|(a&0xffff0000u);
    }
    for(u32 y=0;y<135u;++y){
        u32 *first=(u32 *)(r->pixels+y*2u*PAL3_LOGICAL_WIDTH);
        const u32 *second=first+PAL3_LOGICAL_WIDTH;
        u32 *out=first+PAL3_LOGICAL_WIDTH/2u;
        for(u32 x=0;x<PAL3_LOGICAL_WIDTH/2u;++x)out[x]=pal3_average_pair(first[x],second[x]);
        bda_memcpy(r->depth+(y*2u+1u)*PAL3_LOGICAL_WIDTH,
            r->depth+(y*2u+2u)*PAL3_LOGICAL_WIDTH,PAL3_LOGICAL_WIDTH*2u);
    }
    bda_memcpy(r->pixels+271u*PAL3_LOGICAL_WIDTH,r->pixels+270u*PAL3_LOGICAL_WIDTH,PAL3_LOGICAL_WIDTH*2u);
    bda_memcpy(r->depth+271u*PAL3_LOGICAL_WIDTH,r->depth+270u*PAL3_LOGICAL_WIDTH,PAL3_LOGICAL_WIDTH*2u);
}

#endif

static void PAL3_RENDER_HOT pal3_expand_map_sample(pal3_renderer_t *r)
{
    u32 width=(u32)pal3_view_width,height=(u32)pal3_view_height,x,y;
    if(width==240u && height==136u){pal3_expand_240_map(r);
        pal3_view_width=PAL3_LOGICAL_WIDTH;pal3_view_height=PAL3_LOGICAL_HEIGHT;return;}
    if(width==PAL3_LOGICAL_WIDTH && height==PAL3_LOGICAL_HEIGHT){
        bda_memcpy(r->pixels,r->map_pixels,PAL3_FRAME_BYTES);
        bda_memcpy(r->depth,r->map_depth,PAL3_FRAME_BYTES);return;}

    u32 row_words[2][PAL3_LOGICAL_WIDTH/2u];
    u16 (*rows)[PAL3_LOGICAL_WIDTH]=(u16 (*)[PAL3_LOGICAL_WIDTH])row_words,mx[PAL3_LOGICAL_WIDTH];
    u8 fraction[PAL3_LOGICAL_WIDTH];
    s32 cached[2]={-1,-1};
    if(width==320u){pal3_expand_320_map(r,height,rows);
        pal3_view_width=PAL3_LOGICAL_WIDTH;pal3_view_height=PAL3_LOGICAL_HEIGHT;return;}
    for(x=0;x<PAL3_LOGICAL_WIDTH;++x){mx[x]=(u16)(x*width/PAL3_LOGICAL_WIDTH);
        fraction[x]=(u8)((x*width%PAL3_LOGICAL_WIDTH)*4u/PAL3_LOGICAL_WIDTH);}
    for(y=0;y<PAL3_LOGICAL_HEIGHT;++y) {
        u32 sy=y*height/PAL3_LOGICAL_HEIGHT,next=sy+1u<height ? sy+1u:sy;
        u32 fy=(y*height%PAL3_LOGICAL_HEIGHT)*4u/PAL3_LOGICAL_HEIGHT,j;
        for(j=0;j<2u;++j) {
            u32 line=j ? next:sy,slot=line&1u;
            if(cached[slot]==(s32)line)continue;
            const u16 *source=r->map_pixels+line*PAL3_MAP_SAMPLE_STRIDE(width);
            for(x=0;x<PAL3_LOGICAL_WIDTH;++x) {
                u32 tx=mx[x],right=tx+1u<width ? tx+1u:tx;
                rows[slot][x]=pal3_rgb565_lerp_q2(source[tx],source[right],fraction[x]);
            }
            cached[slot]=(s32)line;
        }
        u16 *output=r->pixels+y*PAL3_LOGICAL_WIDTH;
        const u16 *first=rows[sy&1u],*second=rows[next&1u];
        if(!fy)bda_memcpy(output,first,PAL3_LOGICAL_WIDTH*2u);
        else if(fy==2u)for(x=0;x<PAL3_LOGICAL_WIDTH;++x)output[x]=pal3_rgb565_average(first[x],second[x]);
        else for(x=0;x<PAL3_LOGICAL_WIDTH;++x)output[x]=pal3_rgb565_lerp_q2(first[x],second[x],fy);
        const u16 *source_depth=r->map_depth+(fy>=2u ? next:sy)*PAL3_MAP_SAMPLE_STRIDE(width);
        for(x=0;x<PAL3_LOGICAL_WIDTH;++x){u32 tx=mx[x]+(fraction[x]>=2u);
            if(tx>=width)tx=width-1u;
            r->depth[y*PAL3_LOGICAL_WIDTH+x]=source_depth[tx];}
    }
    pal3_view_width=PAL3_LOGICAL_WIDTH;pal3_view_height=PAL3_LOGICAL_HEIGHT;
}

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
)
{
    u32 start;
    u32 map_end;
    u32 actor_start;
    u32 actor_end;
    u32 aa_start;
    u32 ui_start,sample_active=0u;
    if (!renderer || !assets || !game || !metrics)
        return;
    if(renderer->retail_data && (!vm || vm->state!=PAL3_SCE_VM_WAIT_SUBGAME ||
        vm->subgame==PAL3_SCE_SUBGAME_APPRAISE)){
        pal3_retail_render_data_t *d=renderer->retail_data;
        if(d->trade_page.info || d->trade_model.info)pal3_trade_release(d);
    }
    if(renderer->retail_data && (!vm ||
        (vm->state!=PAL3_SCE_VM_WAIT_ENCAMP && vm->state!=PAL3_SCE_VM_WAIT_KILL_FLY &&
        !(vm->state==PAL3_SCE_VM_WAIT_SUBGAME && vm->subgame==PAL3_SCE_SUBGAME_APPRAISE)))){
        pal3_retail_render_data_t *data=renderer->retail_data;
        if(data->mini_ready || data->camp_game || data->mini[15].info)
            pal3_retail_mini_release(renderer,data);
    }
    pal3_view_width=PAL3_LOGICAL_WIDTH;pal3_view_height=PAL3_LOGICAL_HEIGHT;
    pal3_aa_regions=0u;
    P3_MP_START(game);
    start = pal3_platform_time_ms();
    metrics->ui_ms = 0u;
    metrics->dialog_ms = 0u;
    metrics->aa_ms = 0u;
    metrics->dialog_active = 0u;
    metrics->aa_active = edge_aa ? 1u : 0u;
    renderer->bilinear_filter = bilinear_filter ? 1u : 0u;
    renderer->ui_reference = 0u;
    if(!game->combat.active)pal3_combat_ui_release();
    if(vm && vm->state==PAL3_SCE_VM_WAIT_SUBGAME && (!menu || !menu->open) &&
        (vm->subgame==PAL3_SCE_SUBGAME_SMELT ||
         (vm->subgame==PAL3_SCE_SUBGAME_PAWNSHOP &&
          (vm->pawnshop_mode==PAL3_SCE_PAWNSHOP_SELL ||
           vm->pawnshop_mode==PAL3_SCE_PAWNSHOP_BUY ||
           vm->pawnshop_mode==PAL3_SCE_PAWNSHOP_EXHIBIT)))){
        /* Retail opaque trade pages cover the whole field. In Q13 the
         * hidden field effect alone can request 6.7 MiB; neither geometry
         * nor effects should be loaded/drawn behind these modal panels. */
        pal3_world_planar=0u;renderer->ui_reference=1u;
        pal3_draw_subgame(renderer,assets,game,vm);
        pal3_draw_fps(renderer,metrics->fps);
        metrics->map_ms=metrics->actor_ms=0u;
        metrics->visible_triangles=metrics->visible_sectors=0u;
        metrics->ui_ms=metrics->render_ms=pal3_platform_time_ms()-start;
        pal3_audio_pump(audio);return;
    }
    if(vm && vm->state==PAL3_SCE_VM_WAIT_ENCAMP && (!menu || !menu->open)){
        /* This full-screen subgame owns its 3D backdrop. The story map and
         * actors would be overwritten, so do not draw them underneath. */
        pal3_world_planar=0u;
        renderer->ui_reference=1u;
        pal3_draw_retail_encamp(renderer,assets,game,vm);
        metrics->map_ms=metrics->actor_ms=0u;
        metrics->visible_triangles=metrics->visible_sectors=0u;
        metrics->ui_ms=metrics->render_ms=pal3_platform_time_ms()-start;
        pal3_audio_pump(audio);return;
    }
    if(menu && menu->open && menu->mode!=PAL3_MENU_MODE_CHEST && pal3_game_ui_has_backdrop()) {
        if(pal3_game_ui_draw(renderer,assets,game,menu,edge_aa,bilinear_filter)) {
            metrics->map_ms=metrics->actor_ms=0u;
            metrics->visible_triangles=metrics->visible_sectors=0u;
            metrics->render_ms=pal3_platform_time_ms()-start;
            pal3_audio_pump(audio);return;
        }
    }
    if (vm && vm->state == PAL3_SCE_VM_WAIT_MOVIE) {
#if defined(PAL3_MAP_REPLAY) && PAL3_MAP_REPLAY
        pal3_map_replay_invalidate(renderer);
#endif
        const u16 *movie_pixels = pal3_movie_pixels(&vm->movie);
        int movie_uses_framebuffer =
            movie_pixels && !vm->movie.owns_pixels;
        if (!movie_uses_framebuffer) {
            pal3_clear(renderer);
            pal3_draw_movie(renderer, &vm->movie);
        } else if (vm->movie.header.height < PAL3_LOGICAL_HEIGHT) {
            u32 movie_top =
                (PAL3_LOGICAL_HEIGHT - vm->movie.header.height) / 2u;
            pal3_fill_rect(
                renderer, 0, 0,
                PAL3_LOGICAL_WIDTH, movie_top, 0x0000u
            );
            pal3_fill_rect(
                renderer, 0,
                movie_top + vm->movie.header.height,
                PAL3_LOGICAL_WIDTH,
                PAL3_LOGICAL_HEIGHT, 0x0000u
            );
        }
        renderer->ui_reference = 1u;
        pal3_draw_movie_degrade(renderer, vm);
        if (vm->movie.header.height < PAL3_LOGICAL_HEIGHT)
            pal3_draw_fps(renderer, metrics->fps);
        metrics->map_ms = 0u;
        metrics->actor_ms = 0u;
        metrics->visible_triangles = 0u;
        metrics->visible_sectors = 0u;
        metrics->render_ms = pal3_platform_time_ms() - start;
        return;
    }
#ifdef PAL3_PLANAR_RASTER
    pal3_world_planar=!game->combat.active;
#endif
#ifdef PAL3_SCENE_WIDTH
    if(!game->combat.active && !bilinear_filter){
#if defined(PAL3_ADAPTIVE_SCENE) && PAL3_ADAPTIVE_SCENE
#if defined(PAL3_NATIVE_SCENE) && PAL3_NATIVE_SCENE
        /* Quality profile: keyboard/touch movement never lowers resolution. */
        sample_active=pal3_begin_map_sample(renderer,PAL3_LOGICAL_WIDTH,PAL3_LOGICAL_HEIGHT);
#else
        u32 moving=game->player.moving || (input && (input->held &
            (PAL3_ACTION_UP|PAL3_ACTION_DOWN|PAL3_ACTION_LEFT|PAL3_ACTION_RIGHT|
             PAL3_ACTION_CAMERA_LEFT|PAL3_ACTION_CAMERA_RIGHT|PAL3_ACTION_CAMERA_UP|PAL3_ACTION_CAMERA_DOWN)));
        if(moving)sample_active=pal3_begin_map_sample(renderer,240u,136u);
#if !defined(PAL3_ADAPTIVE_NATIVE_CACHE) || PAL3_ADAPTIVE_NATIVE_CACHE
        else sample_active=pal3_begin_map_sample(renderer,PAL3_LOGICAL_WIDTH,PAL3_LOGICAL_HEIGHT);
#endif
#endif
#else
        sample_active=pal3_begin_map_sample(renderer,PAL3_SCENE_WIDTH,(PAL3_SCENE_WIDTH*272u+240u)/480u);
#endif
    }
#endif
    u32 map_pre_aa=0u,map_replayed=0u,map_direct_native=0u;
#ifdef PAL3_REGIONAL_AA
    map_pre_aa=edge_aa && pal3_view_width!=(s32)PAL3_LOGICAL_WIDTH && !game->combat.active &&
        !game->snow_active && !game->screen_effect_mode && !game->effect_active;
#endif
#if defined(PAL3_MAP_REPLAY) && PAL3_MAP_REPLAY
    pal3_map_replay_key_t replay_key;
    u32 replay_eligible=pal3_map_replay_build_key(&replay_key,renderer,&assets->scene,game,
        edge_aa,bilinear_filter,map_pre_aa,sample_active);
#if defined(PAL3_NATIVE_MAP_DIRECT) && PAL3_NATIVE_MAP_DIRECT && defined(PAL3_DIRECT_MAP_BUFFER) && PAL3_DIRECT_MAP_BUFFER
    /* During movement the previous map will not be replayed. Draw directly
     * to the native target and defer building its immutable replay image
     * until a second frame has the identical key. State 2 records a key
     * only; it must never be treated as an image-cache hit. */
    if(replay_eligible && pal3_view_width==PAL3_LOGICAL_WIDTH && pal3_view_height==PAL3_LOGICAL_HEIGHT)
        map_direct_native=!pal3_map_replay_same_key(renderer,&replay_key);
#endif
    if(replay_eligible)map_replayed=pal3_map_replay_matches(renderer,&replay_key,metrics);
#endif
    if(!map_replayed){
#if defined(PAL3_DIRECT_MAP_BUFFER) && PAL3_DIRECT_MAP_BUFFER
        /* Build/match replay before redirection: its ownership checks require
         * distinct sample and native targets. No sample release occurs inside
         * clear/map/pre-AA; optional geometry rebuilding owns only geometry. */
        u16 *native_pixels=renderer->pixels,*native_depth=renderer->depth;
        if(sample_active && !map_direct_native){renderer->pixels=renderer->map_pixels;renderer->depth=renderer->map_depth;}
#endif
        u32 map_profile_clear=P3_MP_NOW();
        pal3_clear_scene(renderer,&assets->scene);
        P3_MP_OUTER_ADD(P3_MP_CLEAR,map_profile_clear);
        u32 map_profile_draw=P3_MP_NOW();P3_MP_MAP_BEGIN();
#if defined(PAL3_COLOR_ID_PREFIX) && PAL3_COLOR_ID_PREFIX
        pal3_color_id_begin(renderer,assets->scene.triangles);
#endif
        pal3_draw_map(renderer,&assets->scene,game,metrics);
#if defined(PAL3_COLOR_ID_PREFIX) && PAL3_COLOR_ID_PREFIX
        pal3_color_id_finish(renderer);
#endif
        P3_MP_OUTER_ADD(P3_MP_MAP,map_profile_draw);P3_MP_MAP_END();
        u32 map_profile_sky=P3_MP_NOW();
        pal3_draw_retail_sky(renderer,assets,game,audio);
        P3_MP_OUTER_ADD(P3_MP_SKY,map_profile_sky);
        if(map_pre_aa){
            aa_start=pal3_platform_time_ms();pal3_apply_edge_aa(renderer,animation_frame);
            metrics->aa_ms=pal3_platform_time_ms()-aa_start;
        }
#if defined(PAL3_DIRECT_MAP_BUFFER) && PAL3_DIRECT_MAP_BUFFER
        /* Restore before commit/expand, actors, UI, audio, or any outer exit.
         * Expansion always has disjoint immutable source and native output. */
        renderer->pixels=native_pixels;renderer->depth=native_depth;
#endif
        if(sample_active){
#if !defined(PAL3_DIRECT_MAP_BUFFER) || !PAL3_DIRECT_MAP_BUFFER
            pal3_capture_map_sample(renderer);
#endif
#if defined(PAL3_MAP_REPLAY) && PAL3_MAP_REPLAY
            if(replay_eligible){
                pal3_map_replay_commit(renderer,&replay_key,metrics);
                if(map_direct_native && renderer->map_geometry)
                    ((pal3_map_geometry_t *)renderer->map_geometry)->replay_valid=2u;
            }
#endif
        }
    }
    if(map_pre_aa){
        for(u32 y=0;y<PAL3_LOGICAL_HEIGHT;++y){pal3_aa_left[y]=PAL3_LOGICAL_WIDTH;pal3_aa_right[y]=0u;}
        pal3_aa_regions=1u;
    }
    if(sample_active && !map_direct_native)pal3_expand_map_sample(renderer);
#if defined(PAL3_NATIVE_MAP_DIRECT) && PAL3_NATIVE_MAP_DIRECT
    if(map_direct_native)++pal3_native_map_direct_frames;
    else if(sample_active)++pal3_native_map_cache_frames;
#endif
    pal3_world_planar=0u;
    if(!game->combat.active)pal3_draw_retail_overlay(renderer,assets,game,metrics);
    map_end = pal3_platform_time_ms();
    pal3_audio_pump(audio);
    actor_start = pal3_platform_time_ms();
    if (game->combat.active) {
        pal3_draw_combat_actors(renderer, assets, game);
    } else {
      pal3_draw_ski_entities(renderer, assets, game);
      if (game->player.visible) {
        const char *player_movement_action =
            pal3_game_actor_movement_action(
                101u, game->player.movement_mode
            );
        const pal3_actor_asset_t *player_actor =
            game->sailing_active && game->sailing_segment < 2u
                ? pal3_asset_find_actor_clip(
                    assets,
                    PAL3_SAILING_ACTOR_ID,
                    PAL3_SAILING_ACTOR_ACTION
                )
                : game->player.moving
                ? pal3_asset_find_actor_clip(
                    assets, 101u, player_movement_action
                )
                : game->player.action_active
                ? pal3_asset_find_actor_clip(
                    assets, 101u, game->player.action_name
                )
                : &assets->actor;
        u32 player_frame = game->sailing_active &&
            game->sailing_segment < 2u
            ? 0u
            : game->player.moving
            ? pal3_actor_frame_from_ticks(
                player_actor, game->player.movement_ticks, 0
            )
            : game->player.action_active
            ? pal3_actor_frame_from_ticks(
                player_actor,
                game->player.action_ticks,
                game->player.action_hold
            )
            : animation_frame;
        if (!player_actor && game->player.moving &&
            (player_movement_action[0] != 'C' ||
             player_movement_action[1] != '0' ||
             player_movement_action[2] != '2'))
            player_actor = pal3_asset_find_actor_clip(
                assets, 101u, "C02"
            );
        if (!player_actor)
            player_actor = &assets->actor;
        {
          const pal3_actor_asset_t *texture_actor =
              (!game->sailing_active ||
               game->sailing_segment == 2u) &&
              game->player.texture_action[0] != '\0'
                  ? pal3_asset_find_actor_clip(
                      assets,
                      101u,
                      game->player.texture_action
                  )
                  : 0;
        pal3_draw_actor(
            renderer,
            assets->scene.info,
            player_actor,
            PAL3_ACTOR_TEXTURE_OVERRIDE(texture_actor),
            game,
            game->player.world_x_q16,
            game->player.world_z_q16,
            game->player.world_y,
            game->player.facing_x_q15,
            game->player.facing_z_q15,
            game->player.scale_q8,
            player_frame,
            game->player.opacity
        );
        }
        if (!game->sailing_active || game->sailing_segment == 2u)
            pal3_draw_role_emote(
                renderer,
                assets, player_actor, player_frame, game->player.scale_q8,
                assets->scene.info,
                game,
                game->player.world_x_q16,
                game->player.world_z_q16,
                game->player.world_y,
                game->player.emoji_id,
                game->player.emoji_ticks
            );
      }
      {
        u32 npc_index;
#ifndef H1PAL3_NATIVE
        u32 rendered_npcs = 0u;
#endif
        for (npc_index = 0u;
             npc_index < game->npc_count
#ifndef H1PAL3_NATIVE
                 && rendered_npcs < 8u
#endif
             ;
             ++npc_index) {
            const pal3_npc_t *npc = &game->npcs[npc_index];
            s32 camera_x, camera_y, camera_z;
            s32 radius = 16 + 288 * (s32)npc->scale_q8 / 256;
            if (!npc->visible || !npc->opacity) continue;
            /* The 9588's first-eight budget could hide nearby monsters and
             * scripted actors. H1 draws every visible role; reject offscreen
             * positions before looking up or loading animation resources. */
            pal3_world_to_camera(game, npc->world_x_q16 >> 16,
                (s32)npc->world_y + 80 * (s32)npc->scale_q8 / 256,
                npc->world_z_q16 >> 16, &camera_x, &camera_y, &camera_z);
            if (!pal3_camera_bounds_visible(assets->scene.info,
                    game, camera_x, camera_y, camera_z, radius, radius, radius, 1900))
                continue;
            const char *movement_action =
                pal3_game_actor_movement_action(
                    npc->actor_id, npc->movement_mode
                );
            const pal3_actor_asset_t *npc_actor =
                pal3_asset_find_actor_clip(
                    assets,
                    npc->actor_id,
                    npc->moving
                        ? movement_action : npc->action_name
                );
            if (!npc_actor && npc->moving &&
                (movement_action[0] != 'C' ||
                 movement_action[1] != '0' ||
                 movement_action[2] != '2'))
                npc_actor = pal3_asset_find_actor_clip(
                    assets, npc->actor_id, "C02"
                );
            const pal3_actor_asset_t *texture_actor =
                npc->texture_action[0] != '\0'
                    ? pal3_asset_find_actor_clip(
                        assets,
                        npc->actor_id,
                        npc->texture_action
                    )
                    : 0;
#ifndef H1PAL3_NATIVE
            s32 delta_x = (
                npc->world_x_q16 - game->player.world_x_q16
            ) / 65536;
            s32 delta_z = (
                npc->world_z_q16 - game->player.world_z_q16
            ) / 65536;
#endif
            u32 npc_frame;
            if (!npc_actor)
                npc_actor = pal3_asset_default_actor_clip(
                    assets, npc->actor_id
                );
            if (!npc_actor
#ifndef H1PAL3_NATIVE
                ||
                pal3_abs_s32(delta_x) > 900 ||
                pal3_abs_s32(delta_z) > 900
#endif
                )
                continue;
            npc_frame = pal3_npc_animation_frame(npc_actor, game, npc);
            pal3_draw_actor(
                renderer,
                assets->scene.info,
                npc_actor,
                PAL3_ACTOR_TEXTURE_OVERRIDE(texture_actor),
                game,
                npc->world_x_q16,
                npc->world_z_q16,
                npc->world_y,
                npc->facing_x_q15,
                npc->facing_z_q15,
                npc->scale_q8,
                npc_frame,
                npc->opacity
            );
            pal3_draw_role_emote(
                renderer,
                assets, npc_actor, npc_frame, npc->scale_q8,
                assets->scene.info,
                game,
                npc->world_x_q16,
                npc->world_z_q16,
                npc->world_y,
                npc->emoji_id,
                npc->emoji_ticks
            );
#ifndef H1PAL3_NATIVE
            ++rendered_npcs;
#endif
        }
      }
      pal3_draw_destination(renderer,assets,game);
      pal3_draw_retail_field(renderer,assets,game);
      pal3_draw_script_effect(
          renderer, assets, assets->scene.info, game
      );
    }
    pal3_world_planar=0u;
    pal3_draw_screen_effect(renderer, game);
    pal3_draw_snow(renderer, game);
    actor_end = pal3_platform_time_ms();
    metrics->map_ms = map_end - start;
    metrics->actor_ms = actor_end - actor_start;
    metrics->render_ms = actor_end - start;
    pal3_audio_pump(audio);
    if(menu && menu->open && menu->mode!=PAL3_MENU_MODE_CHEST &&
       pal3_game_ui_draw(renderer,assets,game,menu,edge_aa,bilinear_filter)) {
        metrics->render_ms=pal3_platform_time_ms()-start;return;
    }
    if (edge_aa) {
        aa_start = pal3_platform_time_ms();
        pal3_apply_edge_aa(renderer, animation_frame);
        metrics->aa_ms += pal3_platform_time_ms() - aa_start;
    }
    pal3_aa_regions=0u;
    ui_start = pal3_platform_time_ms();
    renderer->ui_reference = 1u;
    pal3_draw_overlay(
        renderer,
        assets,
        game,
        vm,
        menu,
        input,
        metrics
    );
    renderer->ui_reference = 0u;
    pal3_draw_field_hints(renderer,assets,game);
#if defined(H1PAL3_NATIVE) && PAL3_FIELD_COMPASS
    if (!game->combat.active && !game->sailing_active &&
        (!menu || !menu->open) && vm->state==PAL3_SCE_VM_IDLE)
        pal3_draw_compass(renderer,game);
#endif
    metrics->ui_ms = pal3_platform_time_ms() - ui_start;
    pal3_draw_fade(
        renderer, game->fade_alpha, game->fade_white
    );
    renderer->ui_reference = 1u;
    if (menu && menu->open)
        pal3_draw_menu(
            renderer, assets, game, menu, rotation, edge_aa,
            bilinear_filter
        );
    if(!game->combat.active && !game->sailing_active)pal3_draw_fps(renderer, metrics->fps);
    metrics->render_ms = pal3_platform_time_ms() - start;
    P3_MP_FINISH();
}

void pal3_renderer_front_image(pal3_renderer_t *renderer,
    const pal3_image_asset_t *image, u32 sx, u32 sy, u32 width, u32 height,
    s32 x, s32 y, u8 opacity, int circle_clip)
{
    u32 row;
    if (!renderer || !renderer->pixels || !image || !image->info ||
        !image->pixels || !image->alpha || !opacity ||
        sx >= image->info->width || sy >= image->info->height)
        return;
    if (width > image->info->width-sx) width = image->info->width-sx;
    if (height > image->info->height-sy) height = image->info->height-sy;
    for (row=0u; row<height; ++row) {
        s32 ty = y+(s32)row;
        u32 column;
        if (ty<0 || ty>=(s32)PAL3_LOGICAL_HEIGHT) continue;
        for (column=0u; column<width; ++column) {
            s32 tx=x+(s32)column;
            u32 ix=sx+column, iy=sy+row;
            u32 a;
            u16 source, *target;
            if (tx<0 || tx>=(s32)PAL3_LOGICAL_WIDTH) continue;
            if (circle_clip) {
                s32 dx=tx-240, dy=ty-136;
                if (dx*dx+dy*dy>99*99) continue;
            }
            a = (image->info->flags & PAL3_IMAGE_FLAG_ALPHA8)
                ? image->alpha[iy*image->info->alpha_row_bytes+ix]
                : (image->alpha[iy*image->info->alpha_row_bytes+ix/8u] &
                   (1u<<(7u-ix%8u))) ? 255u : 0u;
            a=a*opacity/255u;
            if (!a) continue;
            source=image->pixels[iy*image->info->width+ix];
            target=&renderer->pixels[(u32)ty*PAL3_LOGICAL_WIDTH+(u32)tx];
            if (a==255u) *target=source;
            else {
                u32 inv=255u-a, dest=*target;
                u32 r=(((source>>11)&31u)*a+((dest>>11)&31u)*inv+127u)/255u;
                u32 g=(((source>>5)&63u)*a+((dest>>5)&63u)*inv+127u)/255u;
                u32 b=((source&31u)*a+(dest&31u)*inv+127u)/255u;
                *target=(u16)((r<<11)|(g<<5)|b);
            }
        }
    }
}

void pal3_renderer_front_outline(pal3_renderer_t *renderer,
    s32 x, s32 y, s32 width, s32 height, u16 color)
{
    renderer->ui_reference=0u;
    pal3_outline_rect(renderer,x,y,width,height,color);
}

void pal3_renderer_front_text(pal3_renderer_t *renderer,
    const pal3_font_asset_t *font, const char *text, s32 x, s32 y, u16 color)
{
    renderer->ui_reference=0u;
    pal3_draw_utf8_line(renderer,font,text,x,y,color);
}

void pal3_renderer_front_movie(pal3_renderer_t *renderer, const pal3_movie_t *movie)
{
    if(!renderer || !movie)return;
    renderer->ui_reference=0u;
    if(pal3_movie_pixels(movie)==renderer->pixels &&
        movie->header.width==PAL3_LOGICAL_WIDTH && movie->header.height==PAL3_LOGICAL_HEIGHT)
        return; /* Native decoding already wrote this frame; preserve it. */
    pal3_clear(renderer);
    pal3_draw_movie(renderer,movie);
}

void pal3_renderer_front_subgame(pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets, const pal3_game_t *game,
    const pal3_sce_vm_t *vm)
{
    pal3_clear(renderer);
    renderer->ui_reference=1u;
    pal3_draw_subgame(renderer,assets,game,vm);
}

void pal3_renderer_error(
    pal3_renderer_t *renderer,
    const char *error_text,
    const char *asset_path,
    const pal3_input_state_t *input
)
{
    char display_path[64];
    u32 path_index=0u;
    if (!renderer || !renderer->pixels || !renderer->depth)
        return;
    /* The emergency font has uppercase ASCII and '/', but no lowercase or
       backslash. Keep the original logical path in diagnostics, and make
       its emergency display readable even when the resource font is absent. */
    while(asset_path && asset_path[path_index] && path_index+1u<sizeof(display_path)) {
        u8 c=(u8)asset_path[path_index];
        if(c>=(u8)'a' && c<=(u8)'z')c=(u8)(c-(u8)'a'+(u8)'A');
        if(c==(u8)'\\')c=(u8)'/';
        display_path[path_index++]=(char)c;
    }
    display_path[path_index]='\0';
    pal3_clear(renderer);
    renderer->ui_reference = 1u;
    pal3_fill_rect(renderer, 12, 60, 296, 112, 0x1800u);
    pal3_outline_rect(renderer, 12, 60, 296, 112, 0xf800u);
    pal3_draw_text(renderer, 26, 77, "PAL3 ASSET ERROR", 0xffffu);
    pal3_draw_text(renderer, 26, 98, error_text, 0xffe0u);
    pal3_draw_text(renderer, 26, 114, display_path, 0x07ffu);
    pal3_draw_text(renderer, 26, 132, "PAL3 DATA: B: FIRST, A: FALLBACK", 0xffffu);
    pal3_draw_text(renderer, 26, 149, "ESC TO EXIT", 0xffffu);
    if (input)
        pal3_draw_controls(renderer, input);
}

const u16 *pal3_renderer_pixels(const pal3_renderer_t *renderer)
{
    return renderer ? renderer->pixels : 0;
}

static s32 pal3_ui_sine(u32 phase)
{
    static const s16 quarter[65]={0,804,1608,2410,3212,4011,4808,5602,6393,7179,7962,8739,9512,10278,11039,11793,12539,13279,14010,14732,15446,16151,16846,17530,18204,18868,19519,20159,20787,21403,22005,22594,23170,23731,24279,24811,25329,25832,26319,26790,27245,27683,28105,28510,28898,29268,29621,29956,30273,30571,30852,31113,31356,31580,31785,31971,32137,32285,32412,32521,32609,32678,32728,32757,32767};
    u32 quadrant=(phase>>14)&3u,p=phase&16383u,index,fraction;
    s32 value;
    if(quadrant&1u)p=16384u-p;
    index=p>>8;fraction=p&255u;
    value=quarter[index];
    if(index<64u)value+=(quarter[index+1u]-value)*(s32)fraction/256;
    return quadrant>=2u ? -value:value;
}

int pal3_renderer_front_model(pal3_renderer_t *r,const pal3_image_asset_t *model,
    s32 cx,s32 cy,u32 span,u32 yaw,u32 frame_q8,int book)
{
    return pal3_renderer_front_model_tilt(r,model,cx,cy,span,yaw,
        book?0:2185,frame_q8,book);
}

int pal3_renderer_front_model_tilt(pal3_renderer_t *r,const pal3_image_asset_t *model,
    s32 cx,s32 cy,u32 span,u32 yaw,s32 pitch,u32 frame_q8,int book)
{
    const pal3_pack_section_t *is,*fs,*ts;
    const pal3_actor_info_t *info;
    const pal3_vec3_disk_t *first,*second;
    const pal3_actor_triangle_disk_t *triangles;
    u32 frame,next,blend,index; s32 sine,cosine,row,left,right,top,bottom;
    int flip_v;
    if(!r || !model || !model->info || span>400u)return 0;
    is=pal3_pack_find_section(&model->pack,PAL3_SECTION_ACTOR_INFO);
    fs=pal3_pack_find_section(&model->pack,PAL3_SECTION_ACTOR_FRAMES);
    ts=pal3_pack_find_section(&model->pack,PAL3_SECTION_ACTOR_TRIANGLES);
    if(!is || !fs || !ts || is->size!=24u)return 0;
    info=(const void *)(model->pack.data+is->offset);
    if(!info->frame_count || info->frame_count>4096u || !info->vertex_count ||
       info->vertex_count>16384u || info->triangle_count!=ts->count || ts->stride!=32u ||
       fs->stride!=6u || fs->count!=info->vertex_count*info->frame_count ||
       !info->texture_count || info->texture_count>32u ||
       info->texture_width!=info->texture_height ||
       (info->texture_width!=64u && info->texture_width!=128u && info->texture_width!=256u) ||
       model->info->width!=info->texture_width ||
       model->info->height!=info->texture_height*info->texture_count)return 0;
    frame=(frame_q8>>8)%info->frame_count;next=frame+1u;
    if(next>=info->frame_count)next=book ? frame:0u;
    blend=frame_q8&255u;
    first=(const void *)(model->pack.data+fs->offset+frame*info->vertex_count*6u);
    second=(const void *)(model->pack.data+fs->offset+next*info->vertex_count*6u);
    triangles=(const void *)(model->pack.data+ts->offset);
    flip_v=pal3_asset_model_uv_flip(&model->pack);
    sine=pal3_ui_sine(yaw);cosine=pal3_ui_sine(yaw+16384u);
    left=pal3_clamp(cx-(s32)span/2-2,0,PAL3_LOGICAL_WIDTH);
    right=pal3_clamp(cx+(s32)span/2+3,0,PAL3_LOGICAL_WIDTH);
    top=pal3_clamp(cy-(s32)span/2-2,0,PAL3_LOGICAL_HEIGHT);
    bottom=pal3_clamp(cy+(s32)span/2+3,0,PAL3_LOGICAL_HEIGHT);
    for(row=top;row<bottom;++row)bda_memset(r->depth+row*PAL3_LOGICAL_WIDTH+left,255,(right-left)*2u);
    for(index=0u;index<info->triangle_count;++index) {
        const pal3_actor_triangle_disk_t *t=&triangles[index];pal3_raster_vertex_t v[3];u32 corner;
        if(t->texture>=info->texture_count)continue;
        for(corner=0u;corner<3u;++corner) {
            u32 id=t->corner[corner].vertex; s32 x,y,z,rx,rz,ry;
            if(id>=info->vertex_count)break;
            x=first[id].x+((s32)second[id].x-first[id].x)*(s32)blend/256;
            y=first[id].y+((s32)second[id].y-first[id].y)*(s32)blend/256;
            z=first[id].z+((s32)second[id].z-first[id].z)*(s32)blend/256;
            rx=(x*cosine+z*sine)/32768;rz=(-x*sine+z*cosine)/32768;
            s32 ps=pal3_ui_sine((u32)pitch),pc=pal3_ui_sine((u32)pitch+16384u);
            ry=(y*pc-rz*ps)/32768;rz=(y*ps+rz*pc)/32768;
            v[corner].x=cx+rx*(s32)span/2048;
            v[corner].y=cy-ry*(s32)span/2048;
            v[corner].z=4096-rz;
            v[corner].u=t->corner[corner].u;
            v[corner].v=flip_v ? -t->corner[corner].v:t->corner[corner].v;
        }
        if(book && corner==3u && (v[1].x-v[0].x)*(v[2].y-v[0].y)-
            (v[1].y-v[0].y)*(v[2].x-v[0].x)>=0)continue;
        if(corner==3u)pal3_draw_triangle(r,v[0],v[1],v[2],
            model->pixels+t->texture*info->texture_width*info->texture_height,info->texture_width,255u);
    }
    return 1;
}
