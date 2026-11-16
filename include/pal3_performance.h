#ifndef PAL3_PERFORMANCE_H
#define PAL3_PERFORMANCE_H
#include "pal3_asset.h"
#define PAL3_PERFORMANCE_INDEX_SECTION 0x70011u
#define PAL3_PERFORMANCE_BILLBOARD 1u
#define PAL3_PERFORMANCE_ADDITIVE 2u
#define PAL3_PERFORMANCE_IGNORE_Z 4u
#define PAL3_PERFORMANCE_ONE_ONE 8u
typedef struct __attribute__((packed)) pal3_performance_quad {
    u16 texture, flags;
    u32 color_argb;
    s32 xyz_q4[12];
    s16 uv_q12[4];
} pal3_performance_quad_t;
typedef struct __attribute__((packed)) pal3_performance_texture {
    u32 width, height, first_pixel, first_alpha, flags, reserved;
} pal3_performance_texture_t;
typedef struct __attribute__((packed)) pal3_performance_sound {
    u32 tick;
    char name[12];
} pal3_performance_sound_t;
/* Returns 1 when ready, 0 for an old resource set, -1 on invalid/missing data. */
int pal3_performance_prepare(pal3_asset_bundle_t *assets, u16 combo);
void pal3_performance_release(void);
u32 pal3_performance_duration(const pal3_asset_bundle_t *assets, u16 combo);
u16 pal3_performance_current(void);
int pal3_performance_frame(u32 age, const pal3_performance_quad_t **quads, u32 *count);
int pal3_performance_unpack_frame(const u8 *source,u32 size,void *output,u32 expected,u32 crc);
/* Independent 32-quad byte-plane blocks. Scratch holds one padded frame. */
int pal3_performance_unpack_frame32(const u8 *source,u32 size,void *output,
    u32 expected,u32 crc,void *scratch,u32 scratch_size);
const pal3_performance_texture_t *pal3_performance_texture(u32 index);
const u16 *pal3_performance_pixels(void);
const u8 *pal3_performance_alpha(void);
const pal3_performance_sound_t *pal3_performance_sounds(u32 age, u32 *count);
#endif
