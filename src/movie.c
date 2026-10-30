#include "bda_sdk.h"
#include "pal3_asset.h"
#include "pal3_diagnostics.h"
#include "pal3_memory.h"
#include "pal3_movie.h"
#ifdef H1PAL3_NATIVE
#include "pal3_h264.h"
#if defined(PAL3_LCD565_PRESENT) && PAL3_LCD565_PRESENT
#include "h1_platform.h"
#endif
#endif

static u16 *g_movie_framebuffer;
static u32 g_movie_crc_table[256];
static u8 g_movie_crc_ready;

static u32 pal3_movie_pixel_count(const pal3_movie_t *movie)
{
    if (!movie)
        return 0u;
    return (u32)movie->header.width * (u32)movie->header.height;
}

static int pal3_movie_dimensions_supported(u16 width, u16 height)
{
    return (
        width == PAL3_MOVIE_WIDTH &&
        height == PAL3_MOVIE_HEIGHT
    ) || (
        width == PAL3_MOVIE_WIDE_WIDTH &&
        height == PAL3_MOVIE_WIDE_HEIGHT
    ) || (
        width == PAL3_MOVIE_FULL_WIDTH &&
        height == PAL3_MOVIE_FULL_HEIGHT
    ) || (
        width == PAL3_MOVIE_NATIVE_WIDTH &&
        height == PAL3_MOVIE_NATIVE_HEIGHT
    );
}

static u16 pal3_movie_rgb332_to_rgb565(u8 pixel)
{
    u32 red = (pixel >> 5) & 0x07u;
    u32 green = (pixel >> 2) & 0x07u;
    u32 blue = pixel & 0x03u;
    u32 red5 = (red << 2) | (red >> 1);
    u32 green6 = (green << 3) | green;
    u32 blue5 =
        (blue << 3) | (blue << 1) | (blue >> 1);
    return (u16)((red5 << 11) | (green6 << 5) | blue5);
}

static int pal3_movie_name_character(char value)
{
    return (value >= 'a' && value <= 'z') ||
        (value >= 'A' && value <= 'Z') ||
        (value >= '0' && value <= '9') ||
        value == '_';
}

static char pal3_movie_lower(char value)
{
    if (value >= 'A' && value <= 'Z')
        return (char)(value - 'A' + 'a');
    return value;
}

static int pal3_movie_make_path(
    char path[PAL3_MOVIE_PATH_CAPACITY],
    char normalized[PAL3_MOVIE_NAME_CAPACITY],
    const char *name
)
{
    static const char prefix[] = "A:\\PAL3\\movie\\";
    static const char suffix[] = ".p3v";
    u32 offset = 0u;
    u32 index = 0u;
    if (!path || !normalized || !name || name[0] == '\0')
        return -1;
    while (name[index] != '\0') {
        if (index + 1u >= PAL3_MOVIE_NAME_CAPACITY ||
            !pal3_movie_name_character(name[index]))
            return -2;
        normalized[index] = pal3_movie_lower(name[index]);
        ++index;
    }
    normalized[index] = '\0';
    for (index = 0u; prefix[index] != '\0'; ++index)
        path[offset++] = prefix[index];
    for (index = 0u; normalized[index] != '\0'; ++index)
        path[offset++] = normalized[index];
    for (index = 0u; suffix[index] != '\0'; ++index)
        path[offset++] = suffix[index];
    if (offset >= PAL3_MOVIE_PATH_CAPACITY)
        return -3;
    path[offset] = '\0';
    return 0;
}

static u32 pal3_movie_crc32_update(
    u32 crc, const u8 *data, u32 size
)
{
    u32 index;
    if(!g_movie_crc_ready){
        for(index=0u;index<256u;++index){
            u32 value=index,bit;
            for(bit=0u;bit<8u;++bit)value=(value>>1)^(0xedb88320u&(0u-(value&1u)));
            g_movie_crc_table[index]=value;
        }
        g_movie_crc_ready=1u;
    }
    crc = ~crc;
    for (index = 0u; index < size; ++index) {
        crc=(crc>>8)^g_movie_crc_table[(crc^data[index])&255u];
    }
    return ~crc;
}

static int pal3_movie_read_exact(
    pal3_movie_t *movie, void *buffer, u32 size
)
{
    u8 *destination = (u8 *)buffer;
    u32 copied = 0u;
    if (!movie || !buffer || size == 0u)
        return -1;
    while (copied < size) {
        u32 available;
        u32 amount;
        if (movie->read_offset == movie->read_size) {
            int count;
            count = bda_fs_read_raw(
                movie->file,
                movie->read_buffer,
                sizeof(movie->read_buffer)
            );
            if (count <= 0)
                return -2;
            movie->read_offset = 0u;
            movie->read_size = (u16)count;
        }
        available = movie->read_size - movie->read_offset;
        amount = size - copied;
        if (amount > available)
            amount = available;
        bda_memcpy(
            destination + copied,
            movie->read_buffer + movie->read_offset,
            amount
        );
        movie->read_offset += amount;
        copied += amount;
    }
    movie->crc32 = pal3_movie_crc32_update(
        movie->crc32, destination, size
    );
    return 0;
}

static int pal3_movie_decode_frame(pal3_movie_t *movie)
{
    u32 pixel_count = pal3_movie_pixel_count(movie);
    u32 encoded_size;
    u32 source = 0u;
    u32 output = 0u;
    u8 size_bytes[4];
    u8 literals[64];
    if (pal3_movie_read_exact(movie, size_bytes, 4u) != 0)
        return -1;
    encoded_size =
        (u32)size_bytes[0] |
        ((u32)size_bytes[1] << 8) |
        ((u32)size_bytes[2] << 16) |
        ((u32)size_bytes[3] << 24);
    if (pixel_count == 0u || encoded_size == 0u ||
        encoded_size > movie->header.max_frame_size ||
        encoded_size > (movie->header.format_version==PAL3_MOVIE_AVC_VERSION
            ? pixel_count*2u : pixel_count+(pixel_count+63u)/64u))
        return -2;
#ifdef H1PAL3_NATIVE
    if(movie->header.format_version==PAL3_MOVIE_AVC_VERSION){
        if(!movie->decoder || !movie->encoded_frame || pal3_movie_read_exact(movie,movie->encoded_frame,encoded_size))return -3;
        bda_memset(movie->encoded_frame+encoded_size,0,32u);
        return pal3_h264_decode(movie->decoder,movie->encoded_frame,encoded_size,
            movie->pixels,movie->header.width,movie->header.height);
    }
#endif
    while (source < encoded_size &&
           output < pixel_count) {
        u8 control;
        if (pal3_movie_read_exact(movie, &control, 1u) != 0)
            return -3;
        ++source;
        u32 count =
            movie->header.format_version == PAL3_MOVIE_VERSION &&
                (control & 0x80u) != 0u
            ? (u32)(control & 0x3fu) + 1u
            : (u32)(control & 0x7fu) + 1u;
        u32 index;
        if (count > pixel_count - output)
            return -4;
        if (
            movie->header.format_version == PAL3_MOVIE_VERSION &&
            (control & 0xc0u) == 0xc0u
        ) {
            u16 pixel;
            if (source >= encoded_size)
                return -5;
            if (pal3_movie_read_exact(movie, literals, 1u) != 0)
                return -3;
            ++source;
            pixel = pal3_movie_rgb332_to_rgb565(
                literals[0]
            );
            for (index = 0u; index < count; ++index)
                movie->pixels[output + index] = pixel;
        } else if ((control & 0x80u) != 0u) {
            if (count > encoded_size - source || count > sizeof(literals))
                return -5;
            if (pal3_movie_read_exact(movie, literals, count) != 0)
                return -3;
            source += count;
            for (index = 0u; index < count; ++index) {
                movie->pixels[output + index] =
                    pal3_movie_rgb332_to_rgb565(
                        literals[index]
                    );
            }
        }
        output += count;
    }
    if (source != encoded_size ||
        output != pixel_count)
        return -6;
    return 0;
}

void pal3_movie_init(pal3_movie_t *movie)
{
    if (!movie)
        return;
    bda_memset(movie, 0, sizeof(*movie));
}

void pal3_movie_bind_framebuffer(u16 *pixels, u32 pixel_count)
{
    g_movie_framebuffer = pixel_count>=PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT ? pixels : 0;
}

void pal3_movie_unbind_framebuffer(const u16 *pixels)
{
    if(g_movie_framebuffer==pixels)g_movie_framebuffer=0;
}

void pal3_movie_close(pal3_movie_t *movie)
{
    if (!movie)
        return;
#ifdef H1PAL3_NATIVE
    pal3_h264_close(movie->decoder);
#endif
    if(movie->encoded_frame)pal3_memory_free(movie->encoded_frame);
    if (bda_fs_file_is_valid(movie->file))
        (void)bda_fs_close_raw(movie->file);
    if (movie->pixels && movie->owns_pixels)
        pal3_memory_free(movie->pixels);
    bda_memset(movie, 0, sizeof(*movie));
}

int pal3_movie_open(pal3_movie_t *movie, const char *name)
{
#if defined(H1PAL3_NATIVE) && defined(PAL3_LCD565_PRESENT) && PAL3_LCD565_PRESENT
    if(!h1pal3_video_native32())return -1;
#endif
    pal3_movie_header_t header;
    char path[PAL3_MOVIE_PATH_CAPACITY];
    char normalized[PAL3_MOVIE_NAME_CAPACITY];
    int file;
    int end;
    int result;
    u32 pixel_count;
    if (!movie ||
        pal3_movie_make_path(path, normalized, name) != 0)
        return -1;
    file = pal3_asset_open_file(path);
    if (!bda_fs_file_is_valid(file))
        return -2;
    if (bda_fs_read_raw(file, &header, sizeof(header)) !=
            (int)sizeof(header) ||
        header.magic != PAL3_MAGIC_MOVIE ||
        (header.format_version != PAL3_MOVIE_LEGACY_VERSION &&
         header.format_version != PAL3_MOVIE_VERSION
#ifdef H1PAL3_NATIVE
         && header.format_version != PAL3_MOVIE_AVC_VERSION
#endif
        ) ||
        header.header_size != sizeof(header) ||
        !pal3_movie_dimensions_supported(
            header.width, header.height
        ) ||
        (header.format_version==PAL3_MOVIE_AVC_VERSION &&
         (header.width!=PAL3_MOVIE_NATIVE_WIDTH || header.height!=PAL3_MOVIE_NATIVE_HEIGHT)) ||
        header.fps_numerator != PAL3_MOVIE_FPS ||
        header.fps_denominator != 1u ||
        header.frame_count == 0u ||
        header.max_frame_size == 0u ||
        header.max_frame_size >
            (header.format_version==PAL3_MOVIE_AVC_VERSION
                ? (u32)header.width*header.height*2u
                : (u32)header.width*header.height+((u32)header.width*header.height+63u)/64u) ||
        header.reserved != 0u) {
        (void)bda_fs_close_raw(file);
        return -3;
    }
    end = bda_fs_seek_raw(file, 0, BDA_SEEK_END);
    if (end < (int)(sizeof(header) + 4u) ||
        bda_fs_seek_raw(
            file, (s32)sizeof(header), BDA_SEEK_SET
        ) != (int)sizeof(header)) {
        (void)bda_fs_close_raw(file);
        return -4;
    }
    pixel_count = (u32)header.width * (u32)header.height;
    pal3_movie_close(movie);
    movie->file = file;
    movie->header = header;
    if (
        g_movie_framebuffer &&
        header.width == PAL3_LOGICAL_WIDTH &&
        header.height <= PAL3_LOGICAL_HEIGHT
    ) {
        movie->pixels = g_movie_framebuffer +
            ((PAL3_LOGICAL_HEIGHT - header.height) / 2u) *
                PAL3_LOGICAL_WIDTH;
        movie->owns_pixels = 0u;
    } else {
        movie->pixels = (u16 *)pal3_memory_alloc(
            pixel_count * (u32)sizeof(u16)
        );
        movie->owns_pixels = 1u;
    }
    if (!movie->pixels) {
        pal3_movie_close(movie);
        return -5;
    }
    bda_memset(
        movie->pixels,
        0,
        pixel_count * (u32)sizeof(u16)
    );
#ifdef H1PAL3_NATIVE
    if(header.format_version==PAL3_MOVIE_AVC_VERSION){
        movie->decoder=pal3_h264_open();
        movie->encoded_frame=pal3_memory_alloc(header.max_frame_size+32u);
        if(!movie->decoder || !movie->encoded_frame){pal3_movie_close(movie);return -5;}
    }
#endif
    movie->active = 1u;
    {
        u32 index;
        for (index = 0u; normalized[index] != '\0'; ++index)
            movie->name[index] = normalized[index];
        movie->name[index] = '\0';
    }
    result = pal3_movie_decode_frame(movie);
    if (result != 0) {
        pal3_movie_close(movie);
        return -6;
    }
    pal3_log_text(PAL3_LOG_MOVIE "VIDEO=OPEN");
    pal3_log_text(name);
    pal3_log_u32(PAL3_LOG_MOVIE "FRAMES=", header.frame_count);
    pal3_log_u32(PAL3_LOG_MOVIE "WIDTH=", header.width);
    pal3_log_u32(PAL3_LOG_MOVIE "HEIGHT=", header.height);
    pal3_log_u32(PAL3_LOG_MOVIE "FPS=", header.fps_numerator);
    pal3_log_text(header.format_version==PAL3_MOVIE_AVC_VERSION
        ? PAL3_LOG_MOVIE "CODEC=H264" : PAL3_LOG_MOVIE "CODEC=RGB332");
    return 0;
}

int pal3_movie_update(pal3_movie_t *movie, int skip)
{
    int result;
    if (!movie || !movie->active)
        return 1;
    if (skip) {
        pal3_log_text(PAL3_LOG_MOVIE "VIDEO=SKIPPED");
        pal3_movie_close(movie);
        return 1;
    }
    ++movie->ticks_on_frame;
    if (movie->ticks_on_frame < 2u)
        return 0;
    movie->ticks_on_frame = 0u;
    if (movie->frame_index + 1u >= movie->header.frame_count) {
        if (movie->crc32 != movie->header.data_crc32) {
            pal3_log_text(PAL3_LOG_MOVIE "VIDEO=CRC_ERROR");
            pal3_movie_close(movie);
            return -1;
        }
        pal3_log_text(PAL3_LOG_MOVIE "VIDEO=COMPLETE");
        pal3_movie_close(movie);
        return 1;
    }
    result = pal3_movie_decode_frame(movie);
    if (result != 0) {
        pal3_log_u32(PAL3_LOG_MOVIE "DECODE_ERROR=", (u32)(-result));
        pal3_movie_close(movie);
        return -2;
    }
    ++movie->frame_index;
    return 0;
}

const u16 *pal3_movie_pixels(const pal3_movie_t *movie)
{
    if (!movie || !movie->active)
        return 0;
    return movie->pixels;
}
