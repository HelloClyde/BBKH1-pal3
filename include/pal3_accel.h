#ifndef PAL3_ACCEL_H
#define PAL3_ACCEL_H
#include "bda_sdk.h"
typedef struct pal3_accel_point { s32 x,y,z; } pal3_accel_point_t;
typedef struct pal3_accel_camera {
    s32 eye[3];
    s32 basis[9];
} pal3_accel_camera_t;
/* Four-byte-aligned 4x4 blocks; residuals are in [-512,511], or NULL for
 * an empty block. Strides are byte counts divisible by four. */
typedef struct pal3_accel_block {
    u8 *target;
    const u8 *prediction;
    const s32 *residual;
    u32 target_stride, prediction_stride;
} pal3_accel_block_t;
typedef struct pal3_accel_stats {
    u32 transform_calls, transform_vertices, scalar_vertices;
    u32 rgb_pixels, clear_pixels, idct_blocks, reconstruction_blocks;
} pal3_accel_stats_t;
extern volatile pal3_accel_stats_t pal3_accel_stats;
void pal3_accel_transform(const pal3_accel_camera_t *camera,
    const pal3_accel_point_t *source,pal3_accel_point_t *target,u32 count);
void pal3_accel_rgb565(u32 *target,const u16 *source,u32 count);
#if defined(PAL3_MXU_RASTER) && PAL3_MXU_RASTER
/* Opaque tiled rows only: both buffers aligned to four bytes, count in
 * 4..480 and divisible by four. UV/Z retain modulo-32-bit stepping. */
void pal3_mxu_tile_span64(u16 *,u16 *,const u16 *,u32,u32,u32,u32,const s32[3]);
void pal3_mxu_tile_span128(u16 *,u16 *,const u16 *,u32,u32,u32,u32,const s32[3]);
#endif
#if defined(PAL3_FUSED_PRESENT) && PAL3_FUSED_PRESENT
void pal3_accel_rgb565_copy(u32 *target,const u16 *source,u32 count,u16 *shadow);
#endif
void pal3_accel_clear(u16 *pixels,u16 *depth,u16 color,u32 count);
int pal3_accel_idct4(s32 *data);
void pal3_accel_reconstruct(const pal3_accel_block_t *blocks,u32 count);
#endif
