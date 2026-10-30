#ifndef H1_PS1_LCD565_H
#define H1_PS1_LCD565_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Two-phase ownership: stage stops LCD while the caller fills RGB565;
 * commit publishes the completed frame. Close restores native RGB888 before
 * any menu, video24, clock transition or GUI shutdown. */
int h1_lcd565_stage(uint32_t *native_surface);
int h1_lcd565_commit(void);
int h1_lcd565_close(void);
// Read-only ownership test, accepting either RAM alias of the exact surface.
int h1_lcd565_owns(const void *buffer) __attribute__((noinline,used,externally_visible));
extern volatile uint32_t h1_lcd565_stats[16];
extern volatile uint32_t h1_lcd565_enabled;
#ifdef __cplusplus
}
#endif
#endif
