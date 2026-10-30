#ifndef H1PAL3_PLATFORM_H
#define H1PAL3_PLATFORM_H
#include <stdint.h>
#include <stddef.h>
typedef struct h1pal3_stats {
    uint32_t magic, version, frames, keys, taps, io_reads, io_bytes, error;
    uint32_t allocated_bytes, peak_allocated_bytes, presents_skipped, audio_batches;
    uint32_t audio_underruns;
} h1pal3_stats_t;
extern volatile h1pal3_stats_t h1pal3_stats;
void h1pal3_platform_init(void);
void h1pal3_platform_shutdown(void);
void h1pal3_shutdown(void);
void h1pal3_pump(void);
unsigned h1pal3_milliseconds(void);
int h1pal3_is_closing(void);
uint32_t h1pal3_keyboard_actions(void);
int h1pal3_video_open(void);
void h1pal3_video_close(void);
#if defined(PAL3_LCD565_PRESENT) && PAL3_LCD565_PRESENT
void h1pal3_lcd565_request(int enabled);
int h1pal3_video_native32(void);
#endif
int h1pal3_present_rgb565(const uint16_t *pixels, unsigned width, unsigned height, unsigned pitch);
void h1pal3_set_view(unsigned width, unsigned height);
void h1pal3_log(const char *message);
int h1pal3_audio_open(unsigned rate);
int h1pal3_audio_ready(unsigned frames);
int h1pal3_audio_write(const int16_t *mono, unsigned frames);
void h1pal3_audio_close(void);
#endif
