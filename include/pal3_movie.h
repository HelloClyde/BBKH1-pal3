#ifndef PAL3_MOVIE_H
#define PAL3_MOVIE_H

#include "pal3_asset_format.h"

#define PAL3_MOVIE_NAME_CAPACITY 16u
#define PAL3_MOVIE_PATH_CAPACITY 64u
#define PAL3_MOVIE_READ_BUFFER_SIZE 4096u
#define PAL3_MOVIE_PIXEL_COUNT \
    (PAL3_MOVIE_WIDTH * PAL3_MOVIE_HEIGHT)
#define PAL3_MOVIE_MAX_PIXEL_COUNT \
    (PAL3_MOVIE_NATIVE_WIDTH * PAL3_MOVIE_NATIVE_HEIGHT)

typedef struct pal3_movie {
    int file;
    pal3_movie_header_t header;
    u16 *pixels;
    void *decoder;
    u8 *encoded_frame;
    u32 frame_index;
    u32 ticks_on_frame;
    u32 crc32;
    u16 read_offset;
    u16 read_size;
    u8 active;
    u8 owns_pixels;
    u8 reserved[2];
    char name[PAL3_MOVIE_NAME_CAPACITY];
    /* Unconsumed compressed video survives actor/scene loads between frames. */
    u8 read_buffer[PAL3_MOVIE_READ_BUFFER_SIZE];
} pal3_movie_t;

void pal3_movie_init(pal3_movie_t *movie);
void pal3_movie_bind_framebuffer(u16 *pixels, u32 pixel_count);
void pal3_movie_unbind_framebuffer(const u16 *pixels);
int pal3_movie_open(pal3_movie_t *movie, const char *name);
int pal3_movie_update(pal3_movie_t *movie, int skip);
void pal3_movie_close(pal3_movie_t *movie);
const u16 *pal3_movie_pixels(const pal3_movie_t *movie);

#endif
