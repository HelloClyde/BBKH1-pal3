#include "pal3_platform.h"
#include "pal3_memory.h"

static pal3_platform_t *g_active_platform;

static int pal3_window_proc(
    bda_handle_t handle, u32 message, u32 wparam, u32 lparam
)
{
    if (g_active_platform) {
        if (message == BDA_MSG_DRAW_CONTEXT_ATTACH)
            g_active_platform->frame = handle;
        else if (message == BDA_MSG_DRAW_CONTEXT_DETACH)
            g_active_platform->detached = 1;
    }
    return bda_gui_default_proc(handle, message, wparam, lparam);
}

int pal3_platform_init(pal3_platform_t *platform)
{
    bda_frame_desc_t descriptor;
    if (!platform)
        return -1;
    bda_memset(platform, 0, sizeof(*platform));
    bda_memset(&descriptor, 0, sizeof(descriptor));
    platform->native_pixels = (u16 *)pal3_memory_alloc(
        BDA_GUI_FRAMEBUFFER_SIZE_BYTES
    );
    if (!platform->native_pixels ||
        (u32)platform->native_pixels == 0xffffffffu) {
        platform->native_pixels = 0;
        return -2;
    }
    g_active_platform = platform;
    descriptor.title = "PAL3 FOR 9588";
    descriptor.wndproc = pal3_window_proc;
    descriptor.height = BDA_GUI_FRAMEBUFFER_WIDTH;
    descriptor.width = BDA_GUI_FRAMEBUFFER_HEIGHT;
    platform->frame = bda_gui_register_frame_desc(&descriptor);
    if (!platform->frame || (u32)platform->frame == 0xffffffffu) {
        pal3_memory_free(platform->native_pixels);
        bda_memset(platform, 0, sizeof(*platform));
        g_active_platform = 0;
        return -3;
    }
    (void)bda_gui_frame_activate(platform->frame, 0x100u);
    if (bda_gui_framebuffer_acquire(&platform->framebuffer) != 0) {
        pal3_platform_shutdown(platform);
        return -4;
    }
    bda_gui_millisecond_timer_start();
    platform->timer_started = 1;
    return 0;
}

int pal3_platform_present(
    pal3_platform_t *platform,
    const u16 *logical_pixels,
    pal3_rotation_t rotation
)
{
    u32 logical_y;
    if (!platform || !platform->native_pixels || !logical_pixels)
        return -1;
    for (logical_y = 0u; logical_y < PAL3_LOGICAL_HEIGHT; ++logical_y) {
        u32 logical_x;
        const u16 *source =
            logical_pixels + logical_y * PAL3_LOGICAL_WIDTH;
        for (logical_x = 0u;
             logical_x < PAL3_LOGICAL_WIDTH;
             ++logical_x) {
            u32 native_x;
            u32 native_y;
            if (rotation == PAL3_ROTATE_CW) {
                native_x = PAL3_LOGICAL_HEIGHT - 1u - logical_y;
                native_y = logical_x;
            } else {
                native_x = logical_y;
                native_y = PAL3_LOGICAL_WIDTH - 1u - logical_x;
            }
            platform->native_pixels[
                native_y * BDA_GUI_FRAMEBUFFER_WIDTH + native_x
            ] = source[logical_x];
        }
    }
    return bda_gui_framebuffer_present_rgb565(
        &platform->framebuffer, platform->native_pixels
    );
}

u32 pal3_platform_time_ms(void)
{
    return bda_gui_millisecond_count();
}

void pal3_platform_shutdown(pal3_platform_t *platform)
{
    bda_gui_message_t message;
    u32 wait_count = 0u;
    if (!platform)
        return;
    if (platform->timer_started) {
        bda_gui_millisecond_timer_stop();
        platform->timer_started = 0;
    }
    if (platform->frame) {
        bda_memset(&message, 0, sizeof(message));
        (void)bda_gui_frame_stop(platform->frame);
        (void)bda_gui_frame_release(platform->frame);
        while (!platform->detached && wait_count < 128u) {
            if (!bda_gui_event_pump_frame_once(
                    &message, platform->frame
                ))
                break;
            ++wait_count;
        }
        bda_gui_close_frame(platform->frame);
        platform->frame = 0;
    }
    if (platform->native_pixels) {
        pal3_memory_free(platform->native_pixels);
        platform->native_pixels = 0;
    }
    g_active_platform = 0;
}
