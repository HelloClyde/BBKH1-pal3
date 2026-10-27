#ifndef PAL3_PLATFORM_H
#define PAL3_PLATFORM_H

#include "bda_sdk.h"
#include "pal3_asset_format.h"

typedef enum pal3_rotation {
    PAL3_ROTATE_CW = 0,
    PAL3_ROTATE_CCW = 1
} pal3_rotation_t;

typedef struct pal3_platform {
    bda_handle_t frame;
    bda_gui_framebuffer_t framebuffer;
    u16 *native_pixels;
    volatile int detached;
    int timer_started;
} pal3_platform_t;

int pal3_platform_init(pal3_platform_t *platform);
int pal3_platform_present(
    pal3_platform_t *platform,
    const u16 *logical_pixels,
    pal3_rotation_t rotation
);
u32 pal3_platform_time_ms(void);
void pal3_platform_shutdown(pal3_platform_t *platform);

#endif
