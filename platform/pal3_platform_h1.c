/* Native landscape presentation; no intermediate portrait or rotated copy. */
#include "pal3_platform.h"
#include "h1_platform.h"
#include "pal3_clock_control.h"
#include "pal3_diagnostics.h"
static pal3_platform_t *active_platform;
static int window_proc(bda_handle_t frame,u32 message,u32 wp,u32 lp) {
    (void)frame;(void)wp;(void)lp;
    if (active_platform && message==BDA_MSG_DRAW_CONTEXT_DETACH) active_platform->detached=1;
    return 0;
}
int pal3_platform_init(pal3_platform_t *p) {
    bda_frame_desc_t descriptor;
    if (!p) return -1;
    bda_memset(p,0,sizeof(*p));bda_memset(&descriptor,0,sizeof(descriptor));
    descriptor.title="PAL3 for H1";descriptor.wndproc=window_proc;descriptor.width=PAL3_LOGICAL_WIDTH;descriptor.height=PAL3_LOGICAL_HEIGHT;
    pal3_boot_checkpoint("STARTUP=VIDEO_BEGIN");
    active_platform=p;p->frame=bda_gui_register_frame_desc(&descriptor);
    if (!p->frame) { active_platform=0;return -2; }
    bda_gui_frame_activate(p->frame,0);
    if (bda_gui_framebuffer_acquire(&p->framebuffer)) { pal3_platform_shutdown(p);return -3; }
    p->timer_started=1;
    pal3_boot_checkpoint("STARTUP=VIDEO_READY");
#if PAL3_CPU_MHZ > 336
    pal3_boot_checkpoint("STARTUP=CLOCK_BEGIN");
    if(!h1pal3_clock_start() && h1_clock_stats[2]==4u) {
        pal3_platform_shutdown(p);return -4;
    }
    pal3_boot_checkpoint("STARTUP=CLOCK_READY");
#else
    pal3_boot_checkpoint("STARTUP=CLOCK_DISABLED");
#endif
    return 0;
}
int pal3_platform_present(pal3_platform_t *p,const u16 *pixels,pal3_rotation_t rotation) {
    (void)rotation;
    if (!p || !p->frame) return -1;
    if (h1pal3_is_closing()) p->detached=1;
    return h1pal3_present_rgb565(pixels,PAL3_LOGICAL_WIDTH,PAL3_LOGICAL_HEIGHT,PAL3_LOGICAL_WIDTH);
}
u32 pal3_platform_time_ms(void) { return h1pal3_milliseconds(); }
void pal3_platform_shutdown(pal3_platform_t *p) {
    if (!p) return;
#if defined(PAL3_LCD565_PRESENT) && PAL3_LCD565_PRESENT
    if(!h1pal3_video_native32())return;
#endif
#if PAL3_CPU_MHZ > 336
    (void)h1pal3_clock_stop();
#endif
    if (p->frame) bda_gui_close_frame(p->frame);
    p->frame=0;p->native_pixels=0;p->timer_started=0;active_platform=0;
}
