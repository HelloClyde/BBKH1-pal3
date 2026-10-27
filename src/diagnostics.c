#include "bda_sdk.h"
#include "pal3_diagnostics.h"

static const char g_log_path[] = "A:\\PAL3PERF.LOG";
enum { PAL3_LOG_PREFIX_COUNT = 32 };
static const char g_log_prefixes[] =
    "\0"
    "SCE_KILL_FLY_\0"
    "SCE_WORLD_MAP_\0"
    "AUTOTEST_COMBAT_\0"
    "SCE_ENCAMP_\0"
    "SCE_SHOP_\0"
    "SCE_ROLE_\0"
    "SCE_SCENE_\0"
    "SCE_REST_\0"
    "SCE_DIALOG_\0"
    "AUTOTEST_SKILL_\0"
    "SCE_COMBAT_\0"
    "FINAL_SCE_\0"
    "SCE_ERROR_\0"
    "AUTOTEST_\0"
    "SCE_\0"
    "FINAL_\0"
    "AUDIO_\0"
    "COMBAT_\0"
    "MOVIE_\0"
    "CONFIG_\0"
    "MENU_\0"
    "TRIGGER_\0"
    "MEM_\0"
    "INPUT=\0"
    "RESULT=\0"
    "STATE=\0"
    "LOAD_\0"
    "SAVE_\0"
    "ROLE_\0"
    "FORMATION_\0"
    "SKILL_";
/*
 * Natural cross-city story runs now exceed the former 128 KiB trace.  Keep
 * a large fixed-size budget in memory while avoiding zero-padding on FAT;
 * leave room in the payload image for save/camera recovery code while
 * reserving enough payload space for optional renderer hot paths.
 */
static char g_log_buffer[251904];
static u32 g_log_offset;
static u32 g_log_flushed_offset;
static u8 g_log_file_started;

static u32 pal3_text_length(const char *text)
{
    u32 length = 0u;
    while (text && text[length])
        ++length;
    return length;
}

static void pal3_append_number(char *buffer, u32 *offset, u32 value)
{
    char reverse[10];
    u32 count = 0u;
    do {
        reverse[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0u);
    while (count != 0u)
        buffer[(*offset)++] = reverse[--count];
}

static void pal3_append_bytes(const char *data, u32 length)
{
    u32 available;
    if (!data || g_log_offset >= sizeof(g_log_buffer))
        return;
    available = sizeof(g_log_buffer) - g_log_offset;
    if (length > available)
        length = available;
    bda_memcpy(g_log_buffer + g_log_offset, data, length);
    g_log_offset += length;
}

static const char *pal3_append_log_prefix(const char *text)
{
    u32 code;
    const char *prefix;
    if (!text)
        return 0;
    for (;;) {
        u32 prefix_index;
        code = (u8)text[0];
        if (code == 0u || code >= PAL3_LOG_PREFIX_COUNT)
            return text;
        prefix = g_log_prefixes;
        for (prefix_index = 0u; prefix_index < code; ++prefix_index) {
            while (*prefix++) {
            }
        }
        pal3_append_bytes(prefix, pal3_text_length(prefix));
        ++text;
    }
}

void pal3_log_reset(void)
{
    g_log_offset = 0u;
    g_log_flushed_offset = 0u;
    g_log_file_started = 0u;
    pal3_append_bytes(
        "PAL3 FOR H1\r\n",
        sizeof("PAL3 FOR H1\r\n") - 1u
    );
}

void pal3_log_text(const char *text)
{
    u32 length;
    text = pal3_append_log_prefix(text);
    length = pal3_text_length(text);
    pal3_append_bytes(text, length);
    pal3_append_bytes("\r\n", 2u);
}

void pal3_log_u32(const char *label, u32 value)
{
    char line[64];
    u32 offset = 0u;
    label = pal3_append_log_prefix(label);
    while (label && *label && offset + 1u < sizeof(line))
        line[offset++] = *label++;
    pal3_append_number(line, &offset, value);
    line[offset++] = '\r';
    line[offset++] = '\n';
    pal3_append_bytes(line, offset);
}

void pal3_log_flush(void)
{
    char write_buffer[1024];
    const u32 write_chunk_capacity = sizeof(write_buffer);
    int file;
    u32 total = g_log_flushed_offset;
    if (total >= g_log_offset)
        return;
    if (!g_log_file_started) {
        file = bda_fs_fopen_raw(g_log_path, "wb");
        total = 0u;
    } else {
        file = bda_fs_fopen_raw(g_log_path, "r+b");
        if (!bda_fs_file_is_valid(file)) {
            file = bda_fs_fopen_raw(g_log_path, "wb");
            total = 0u;
        }
    }
    if (!bda_fs_file_is_valid(file))
        return;
    if (total != 0u &&
        bda_fs_seek_raw(file, (s32)total, BDA_SEEK_SET) !=
            (int)total) {
        total = 0u;
        if (bda_fs_seek_raw(file, 0, BDA_SEEK_SET) != 0) {
            (void)bda_fs_close_raw(file);
            return;
        }
    }
    while (total < g_log_offset) {
        u32 remaining = g_log_offset - total;
        u32 request = remaining < write_chunk_capacity
            ? remaining : write_chunk_capacity;
        bda_memcpy(write_buffer, g_log_buffer + total, request);
        int written = bda_fs_write_raw(
            file, write_buffer, request
        );
        if (written <= 0 || (u32)written > request)
            break;
        total += (u32)written;
    }
    g_log_flushed_offset = total;
    if (total != 0u)
        g_log_file_started = 1u;
    (void)bda_fs_close_raw(file);
}
