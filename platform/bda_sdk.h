/* PAL3's 9588 source API, implemented by the native H1 backend. */
#ifndef H1PAL3_BDA_SDK_H
#define H1PAL3_BDA_SDK_H
#include "bda_types.h"
#include <stddef.h>
#define BDA_SEEK_SET 0
#define BDA_SEEK_CUR 1
#define BDA_SEEK_END 2
#define BDA_KEY_ESCAPE 0x01u
#define BDA_KEY_ENTER 0x1cu
#define BDA_KEY_UP 0x67u
#define BDA_KEY_LEFT 0x69u
#define BDA_KEY_RIGHT 0x6au
#define BDA_KEY_DOWN 0x6cu
#define BDA_INPUT_PACKET_RIGHT_INDEX 0u
#define BDA_INPUT_PACKET_LEFT_INDEX 1u
#define BDA_INPUT_PACKET_DOWN_INDEX 2u
#define BDA_INPUT_PACKET_UP_INDEX 3u
#define BDA_INPUT_PACKET_ESCAPE_INDEX 4u
#define BDA_INPUT_PACKET_ENTER_INDEX 5u
#define BDA_INPUT_EVENT_TOUCH_DOWN 8u
#define BDA_INPUT_EVENT_KEY_DOWN 9u
#define BDA_INPUT_EVENT_KEY_UP 10u
#define BDA_INPUT_EVENT_TOUCH_UP 11u
#define BDA_INPUT_EVENT_TOUCH_MOVE 12u
#define BDA_MSG_DRAW_CONTEXT_ATTACH 0x60u
#define BDA_MSG_DRAW_CONTEXT_DETACH 0x66u
#define BDA_MSG_REDRAW_INPUT 0xb1u
#define BDA_GUI_FRAMEBUFFER_WIDTH 480u
#define BDA_GUI_FRAMEBUFFER_HEIGHT 272u
#define BDA_GUI_FRAMEBUFFER_STRIDE_BYTES (BDA_GUI_FRAMEBUFFER_WIDTH * 2u)
#define BDA_GUI_FRAMEBUFFER_SIZE_BYTES (BDA_GUI_FRAMEBUFFER_STRIDE_BYTES * BDA_GUI_FRAMEBUFFER_HEIGHT)
#define BDA_AUDIO_SAMPLE_RATE_22050 22050u
#define BDA_AUDIO_BITS_16 16u
#define BDA_AUDIO_CHANNELS_MONO 1u
#define BDA_AUDIO_ATTENUATION_FULL_SCALE 0u
typedef struct bda_gui_input_packet { u8 bytes[6]; } bda_gui_input_packet_t;
typedef struct bda_gui_raw_event { s32 code, value; } bda_gui_raw_event_t;
typedef struct bda_frame_desc {
    u32 style, internal28; const char *title;
    u32 internal44, internal48, helper_arg14;
    bda_wndproc_t wndproc; s32 x, y, height, width; u32 surface, aux30;
} bda_frame_desc_t;
typedef struct bda_gui_message {
    bda_handle_t handle; u32 message, wparam, lparam, aux10, aux14, aux18;
} bda_gui_message_t;
typedef struct bda_gui_framebuffer {
    volatile u16 *pixels; u32 width, height, stride_bytes, rotate_180;
} bda_gui_framebuffer_t;
void *bda_memset(void *destination, int byte, bda_size_t size);
void *bda_memcpy(void *destination, const void *source, bda_size_t size);
void *bda_alloc(bda_size_t size);
void bda_free(void *pointer);
int bda_fs_fopen_raw(const char *path, const char *mode);
int bda_fs_file_is_valid(int file);
int bda_fs_close_raw(int file);
int bda_fs_read_raw(int file, void *buffer, bda_size_t size);
int bda_fs_write_raw(int file, const void *buffer, bda_size_t size);
int bda_fs_seek_raw(int file, s32 offset, int whence);
int bda_fs_tell_raw(int file);
int bda_msgbox(const char *title, const char *message);
bda_handle_t bda_gui_register_frame_desc(bda_frame_desc_t *descriptor);
int bda_gui_frame_activate(bda_handle_t frame, u32 mode);
int bda_gui_frame_stop(bda_handle_t frame);
int bda_gui_frame_release(bda_handle_t frame);
void bda_gui_close_frame(bda_handle_t frame);
int bda_gui_default_proc(bda_handle_t frame, u32 message, u32 wparam, u32 lparam);
int bda_gui_event_pump_frame_once(bda_gui_message_t *message, bda_handle_t frame);
int bda_gui_framebuffer_acquire(bda_gui_framebuffer_t *framebuffer);
int bda_gui_framebuffer_present_rgb565(const bda_gui_framebuffer_t *framebuffer, const u16 *pixels);
int bda_gui_input_packet(bda_gui_input_packet_t *packet);
int bda_gui_raw_event_fetch(bda_gui_raw_event_t *event);
void bda_gui_touch_position(u16 *x, u16 *y);
void bda_gui_millisecond_timer_start(void);
void bda_gui_millisecond_timer_stop(void);
u32 bda_gui_millisecond_count(void);
u32 bda_gui_tick_count_25ms(void);
void bda_audio_open_pcm(u32 sample_rate, u32 bits, u32 channels);
int bda_audio_ready(void);
int bda_audio_write(const void *pcm, bda_size_t bytes);
void bda_audio_stop(void);
int bda_audio_get_attenuation(void);
void bda_audio_set_attenuation(u32 attenuation);
#endif
