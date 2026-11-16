#include "bda_sdk.h"
#include "pal3_asset.h"
#include "pal3_diagnostics.h"
#include "pal3_memory.h"
#include "pal3_sce_vm.h"
#ifdef H1PAL3_NATIVE
#include "pal3_actor_uv_compat.inc"
#endif

int pal3_asset_model_uv_flip(const pal3_pack_t *pack)
{
#ifdef H1PAL3_NATIVE
    u32 lo=0u,hi=PAL3_LEGACY_UV_HASH_COUNT;
    if(!pack || !pack->header || (pack->header->flags & PAL3_MODEL_FLAG_UV_TOP_LEFT))return 0;
    while(lo<hi){
        u32 mid=lo+(hi-lo)/2u,i;int order=0;
        for(i=0;i<32u;++i){
            order=(int)pack->header->source_sha256[i]-(int)pal3_legacy_uv_hashes[mid][i];
            if(order)break;
        }
        if(!order)return 1;
        if(order<0)hi=mid;else lo=mid+1u;
    }
#else
    (void)pack;
#endif
    return 0;
}

#ifdef H1PAL3_NATIVE
/* Original large animated scenes already exceed the old 8 MiB limit. */
#define PAL3_MAX_PACK_SIZE (32u * 1024u * 1024u)
#else
#define PAL3_MAX_PACK_SIZE (8u * 1024u * 1024u)
#endif
#define PAL3_MANIFEST_PATH_CAPACITY 128u
#define PAL3_LAST_ASSET_PATH_CAPACITY 64u
#define PAL3_MANIFEST_ACTION_CAPACITY 12u
#define PAL3_STORAGE_HEADER_SIZE 16u
#define PAL3_STORAGE_VERSION 1u
#define PAL3_RESOURCE_BUNDLE_HEADER_SIZE 24u
#define PAL3_RESOURCE_BUNDLE_RECORD_SIZE 12u
#define PAL3_RESOURCE_BUNDLE_MAX_FILES 4096u

static char g_last_asset_path[PAL3_LAST_ASSET_PATH_CAPACITY];
/*
 * The verified 9588 firmware fread entry can reject a destination returned
 * by a large heap allocation even though fopen/fseek succeed and ferror stays
 * clear.  Keep firmware I/O in application-owned memory, then copy into the
 * pack allocation with the CPU.
 */
u8 g_pal3_asset_io_buffer[PAL3_ASSET_IO_BUFFER_SIZE];
#define g_asset_read_buffer g_pal3_asset_io_buffer

typedef struct pal3_resource_bundle_cache {
    int file;
    u32 file_size;
    u32 file_count;
    u32 data_offset;
#ifdef H1PAL3_NATIVE
    u8 *index;
#endif
    u8 open;
} pal3_resource_bundle_cache_t;

#if PAL3_ACTOR_LOD
static pal3_resource_bundle_cache_t g_resource_bundle_cache[8];
static u8 g_actor_lod_sidecar_missing;
static void (*g_actor_lod_pump)(void *);
static void *g_actor_lod_pump_context;
void pal3_asset_actor_lod_pump(void (*pump)(void *),void *context)
{g_actor_lod_pump=pump;g_actor_lod_pump_context=context;}
static int pal3_resource_is_lod(const char *path)
{
    static const char prefix[]="A:\\PAL3\\lod";
    u32 i;
    if(!path)return 0;
    for(i=0u;prefix[i];++i)if(path[i]!=prefix[i])return 0;
    return (path[i]=='1' || path[i]=='2') && path[i+1u]=='\\';
}
#else
static pal3_resource_bundle_cache_t g_resource_bundle_cache[8];
#endif
/* Presentation data has its own indexed sidecar; it never shadows the
 * established main or LOD bundles and follows the selected resource drive. */
static int pal3_resource_is_retail(const char *path)
{
    static const char prefix[]="A:\\PAL3\\retail\\";
    u32 i;
    if(!path)return 0;
    for(i=0u;prefix[i];++i)if(path[i]!=prefix[i])return 0;
    return 1;
}
static int pal3_resource_is_retail_ui(const char *path)
{
    static const char prefix[]="A:\\PAL3\\retail\\ui\\";
    u32 i;
    if(!path)return 0;
    for(i=0u;prefix[i];++i)if(path[i]!=prefix[i])return 0;
    return 1;
}
#ifdef H1PAL3_NATIVE
static char g_resource_drive;
#endif

static void pal3_resource_bundle_cache_close(
    pal3_resource_bundle_cache_t *cache
)
{
    if (!cache)
        return;
    if (cache->open && bda_fs_file_is_valid(cache->file))
        (void)bda_fs_close_raw(cache->file);
#ifdef H1PAL3_NATIVE
    if (cache->index)
        pal3_memory_free(cache->index);
#endif
    bda_memset(cache, 0, sizeof(*cache));
}

static void pal3_resource_bundle_cache_close_all(void)
{
    pal3_resource_bundle_cache_close(&g_resource_bundle_cache[0]);
    pal3_resource_bundle_cache_close(&g_resource_bundle_cache[1]);
    pal3_resource_bundle_cache_close(&g_resource_bundle_cache[4]);
    pal3_resource_bundle_cache_close(&g_resource_bundle_cache[5]);
    pal3_resource_bundle_cache_close(&g_resource_bundle_cache[6]);
    pal3_resource_bundle_cache_close(&g_resource_bundle_cache[7]);
#if PAL3_ACTOR_LOD
    pal3_resource_bundle_cache_close(&g_resource_bundle_cache[2]);
    pal3_resource_bundle_cache_close(&g_resource_bundle_cache[3]);
    g_actor_lod_sidecar_missing=0u;
#endif
}

typedef struct pal3_storage_reader {
    int file;
    u32 offset;
    u32 count;
    u32 remaining;
} pal3_storage_reader_t;

static u32 pal3_read_u32_le(const u8 *data);

static int pal3_storage_reader_fill(
    pal3_storage_reader_t *reader
)
{
    u32 request;
    int count;
    if (reader->offset < reader->count)
        return 1;
    if (reader->remaining == 0u)
        return 0;
    request = reader->remaining < sizeof(g_asset_read_buffer)
        ? reader->remaining : sizeof(g_asset_read_buffer);
#if PAL3_ACTOR_LOD
    /* The previous buffer is fully consumed here. PCM owns separate file
     * handles/buffers, so service it before the next bounded asset read. */
    if(g_actor_lod_pump)g_actor_lod_pump(g_actor_lod_pump_context);
#endif
    count = bda_fs_read_raw(
        reader->file, g_asset_read_buffer, request
    );
    if (count <= 0 || (u32)count > request)
        return 0;
    reader->offset = 0u;
    reader->count = (u32)count;
    reader->remaining -= (u32)count;
    return 1;
}

static int pal3_storage_read_byte(
    pal3_storage_reader_t *reader, u8 *value
)
{
    if (!pal3_storage_reader_fill(reader))
        return 0;
    *value = g_asset_read_buffer[reader->offset];
    ++reader->offset;
    return 1;
}

static int pal3_storage_read_bytes(
    pal3_storage_reader_t *reader, u8 *output, u32 size
)
{
    while (size > 0u) {
        u32 available;
        u32 copy_size;
        if (!pal3_storage_reader_fill(reader))
            return 0;
        available = reader->count - reader->offset;
        copy_size = size < available ? size : available;
        bda_memcpy(
            output,
            g_asset_read_buffer + reader->offset,
            copy_size
        );
        reader->offset += copy_size;
        output += copy_size;
        size -= copy_size;
    }
    return 1;
}

static int pal3_storage_read_length(
    pal3_storage_reader_t *reader,
    u32 initial,
    u32 *length
)
{
    u8 extra;
    *length = initial;
    if (initial != 15u)
        return 1;
    do {
        if (!pal3_storage_read_byte(reader, &extra) ||
            *length > 0xffffffffu - (u32)extra)
            return 0;
        *length += (u32)extra;
    } while (extra == 255u);
    return 1;
}

static int pal3_storage_decompress(
    pal3_storage_reader_t *reader, u8 *output, u32 output_size
)
{
    u32 total = 0u;
    while (total < output_size) {
        u8 token;
        u8 offset_low;
        u8 offset_high;
        u32 literal_length;
        u32 encoded_match_length;
        u32 match_length;
        u32 match_offset;
        u32 index;
        if (!pal3_storage_read_byte(reader, &token) ||
            !pal3_storage_read_length(
                reader, (u32)(token >> 4), &literal_length
            ) ||
            literal_length > output_size - total ||
            !pal3_storage_read_bytes(
                reader, output + total, literal_length
            ))
            return 0;
        total += literal_length;
        if (total == output_size)
            break;
        if (!pal3_storage_read_byte(reader, &offset_low) ||
            !pal3_storage_read_byte(reader, &offset_high))
            return 0;
        match_offset =
            (u32)offset_low | ((u32)offset_high << 8);
        if (match_offset == 0u || match_offset > total ||
            !pal3_storage_read_length(
                reader,
                (u32)(token & 15u),
                &encoded_match_length
            ) ||
            encoded_match_length > 0xffffffffu - 4u)
            return 0;
        match_length = encoded_match_length + 4u;
        if (match_length > output_size - total)
            return 0;
        for (index = 0u; index < match_length; ++index) {
            output[total + index] =
                output[total + index - match_offset];
        }
        total += match_length;
    }
    return
        total == output_size &&
        reader->remaining == 0u &&
        reader->offset == reader->count;
}

static u32 g_asset_crc_table[256];
static u8 g_asset_crc_ready;

static u32 pal3_crc32(const u8 *data, u32 size)
{
    u32 crc = 0xffffffffu;
    u32 index;
    if (!g_asset_crc_ready) {
        for (index = 0u; index < 256u; ++index) {
            u32 value = index;
            for (u32 bit = 0u; bit < 8u; ++bit)
                value = (value >> 1) ^ (0xedb88320u & (0u - (value & 1u)));
            g_asset_crc_table[index] = value;
        }
        g_asset_crc_ready = 1u;
    }
    for (index = 0u; index < size; ++index) {
        crc = (crc >> 8) ^ g_asset_crc_table[(crc ^ data[index]) & 255u];
    }
    return ~crc;
}

static int pal3_range_valid(u32 offset, u32 size, u32 file_size)
{
    return offset <= file_size && size <= file_size - offset;
}

static int pal3_resource_physical_path(
    const char *logical_path,
    char drive,
    char output[PAL3_MANIFEST_PATH_CAPACITY]
)
{
    static const char logical_prefix[] = "A:\\PAL3\\";
    static const char physical_tail[] =
        ":\\" "\xd3\xa6\xd3\xc3" "\\"
        "\xca\xfd\xbe\xdd" "\\"
        "\xd3\xce\xcf\xb7" "\\PAL3\\";
    u32 logical_index;
    u32 output_index = 0u;
    u32 index;
    if (!logical_path || !output || (drive != 'A' && drive != 'B'))
        return 0;
    for (logical_index = 0u;
         logical_prefix[logical_index] != '\0';
         ++logical_index) {
        if (logical_path[logical_index] !=
            logical_prefix[logical_index])
            return 0;
    }
    output[output_index++] = drive;
    for (index = 0u; physical_tail[index] != '\0'; ++index) {
        if (output_index + 1u >= PAL3_MANIFEST_PATH_CAPACITY)
            return 0;
        output[output_index++] = physical_tail[index];
    }
    while (logical_path[logical_index] != '\0') {
        if (output_index + 1u >= PAL3_MANIFEST_PATH_CAPACITY)
            return 0;
        output[output_index++] = logical_path[logical_index++];
    }
    output[output_index] = '\0';
    return 1;
}

static int pal3_resource_open_on_drive(
    const char *logical_path, char drive
)
{
    char physical_path[PAL3_MANIFEST_PATH_CAPACITY];
    int file;
    u32 alias=0u,index;
    if (!pal3_resource_physical_path(
            logical_path, drive, physical_path
        ))
        return -1;
    file=bda_fs_fopen_raw(physical_path,"rb");
#ifdef H1PAL3_NATIVE
    /* Accept DOS-style uppercase names on case-sensitive file APIs. Retry
       reads on the same drive; never change GBK bytes or write paths. */
    if(!bda_fs_file_is_valid(file)) {
        for(index=0u;physical_path[index];++index) {
            u8 c=(u8)physical_path[index];
            if(c>=(u8)'a' && c<=(u8)'z') {
                physical_path[index]=(char)(c-(u8)'a'+(u8)'A');alias=1u;
            }
        }
        if(alias)file=bda_fs_fopen_raw(physical_path,"rb");
    }
#else
    (void)index;
#endif
    /* Report startup probes only; ordinary missing loose files are expected
       when resources live inside PAK and must not flood the diagnostic log. */
    {
        static const char manifest[]="A:\\PAL3\\manifest.p3m";
        for(index=0u;manifest[index] && logical_path[index]==manifest[index];++index) {}
        if(!manifest[index] && !logical_path[index])
            pal3_log_u32(drive=='B' ? "RESOURCE_B_MANIFEST=" : "RESOURCE_A_MANIFEST=",
                bda_fs_file_is_valid(file) ? (alias ? 2u : 1u) : 0u);
    }
    return file;
}

char pal3_asset_resource_drive(void)
{
#ifdef H1PAL3_NATIVE
    if (!g_resource_drive) {
        int file = pal3_resource_open_on_drive(
            "A:\\PAL3\\manifest.p3m", 'B'
        );
        g_resource_drive = 'A';
        if (bda_fs_file_is_valid(file)) {
            (void)bda_fs_close_raw(file);
            g_resource_drive = 'B';
        }
    }
    return g_resource_drive;
#else
    return 0; /* Legacy firmware keeps its existing per-file drive search. */
#endif
}

int pal3_asset_open_file(const char *logical_path)
{
#ifdef H1PAL3_NATIVE
    return pal3_resource_open_on_drive(
        logical_path, pal3_asset_resource_drive()
    );
#else
    int file = pal3_resource_open_on_drive(logical_path, 'B');
    if (!bda_fs_file_is_valid(file))
        file = pal3_resource_open_on_drive(logical_path, 'A');
    return file;
#endif
}

static u32 pal3_resource_bundle_path_hash(const char *path)
{
    static const char prefix[] = "A:\\PAL3\\";
    u32 hash = 2166136261u;
    u32 index;
    if (!path)
        return 0u;
    for (index = 0u; prefix[index] != '\0'; ++index) {
        if (path[index] != prefix[index])
            return 0u;
    }
    while (path[index] != '\0') {
        u8 value = (u8)path[index++];
        if (value == (u8)'\\')
            value = (u8)'/';
        else if (value >= (u8)'A' && value <= (u8)'Z')
            value = (u8)(value - (u8)'A' + (u8)'a');
        hash = (hash ^ value) * 16777619u;
    }
    return hash;
}

static int pal3_resource_bundle_open(
    const char *path, char drive, u32 *stored_size
)
{
    static const char logical_bundle_path[] = "A:\\PAL3\\PAL3.PAK";
    pal3_resource_bundle_cache_t *cache;
    u32 path_hash = pal3_resource_bundle_path_hash(path);
    u32 low = 0u;
    u32 high;
    int file;
    if (!path_hash || !stored_size || (drive != 'A' && drive != 'B'))
        return -1;
    cache = &g_resource_bundle_cache[drive == 'B' ? 0u : 1u];
#if PAL3_ACTOR_LOD
    int is_lod=pal3_resource_is_lod(path);
    if(is_lod)cache=&g_resource_bundle_cache[(drive=='B'?0u:1u)+2u];
#endif
    int is_retail=pal3_resource_is_retail(path);
    if(is_retail)cache=&g_resource_bundle_cache[(drive=='B'?0u:1u)+4u];
    int is_retail_ui=pal3_resource_is_retail_ui(path);
    if(is_retail_ui)cache=&g_resource_bundle_cache[(drive=='B'?0u:1u)+6u];
    if (!cache->open) {
        int end;
        if(is_retail_ui)file=pal3_resource_open_on_drive("A:\\PAL3\\PAL3UI.PAK",drive);
        else if(is_retail)file=pal3_resource_open_on_drive("A:\\PAL3\\PAL3VIS.PAK",drive);
        else
#if PAL3_ACTOR_LOD
        if(is_lod) {
            u8 drive_bit=drive=='B'?1u:2u;
            if(g_actor_lod_sidecar_missing&drive_bit)return -1;
            file=pal3_resource_open_on_drive("A:\\PAL3\\PAL3LOD.PAK",drive);
            if(!bda_fs_file_is_valid(file))g_actor_lod_sidecar_missing|=drive_bit;
        } else
#endif
        file = pal3_resource_open_on_drive(logical_bundle_path, drive);
        if (!bda_fs_file_is_valid(file))
            return -1;
        end = bda_fs_seek_raw(file, 0, BDA_SEEK_END);
        if (end < (int)PAL3_RESOURCE_BUNDLE_HEADER_SIZE ||
            bda_fs_seek_raw(file, 0, BDA_SEEK_SET) != 0 ||
            bda_fs_read_raw(
                file, g_asset_read_buffer,
                PAL3_RESOURCE_BUNDLE_HEADER_SIZE
            ) != (int)PAL3_RESOURCE_BUNDLE_HEADER_SIZE ||
            pal3_read_u32_le(g_asset_read_buffer) !=
                PAL3_MAGIC_RESOURCE_BUNDLE ||
            pal3_read_u32_le(g_asset_read_buffer + 4u) !=
                PAL3_RESOURCE_BUNDLE_VERSION ||
            pal3_read_u32_le(g_asset_read_buffer + 12u) !=
                PAL3_RESOURCE_BUNDLE_HEADER_SIZE ||
            pal3_read_u32_le(g_asset_read_buffer + 20u) !=
                (u32)end) {
            (void)bda_fs_close_raw(file);
            return -1;
        }
        cache->file = file;
        cache->file_size = (u32)end;
        cache->file_count = pal3_read_u32_le(
            g_asset_read_buffer + 8u
        );
        cache->data_offset = pal3_read_u32_le(
            g_asset_read_buffer + 16u
        );
        cache->open = 1u;
        if (cache->file_count == 0u ||
            cache->file_count > PAL3_RESOURCE_BUNDLE_MAX_FILES ||
            cache->data_offset != (
                PAL3_RESOURCE_BUNDLE_HEADER_SIZE +
                cache->file_count *
                    PAL3_RESOURCE_BUNDLE_RECORD_SIZE + 3u
            ) / 4u * 4u ||
            cache->data_offset > cache->file_size) {
            pal3_resource_bundle_cache_close(cache);
            return -1;
        }
#ifdef H1PAL3_NATIVE
        /* Keep the small directory in cached RAM. Binary search used to
           require about eleven synchronous NAND seeks/reads per asset. */
        {
            u32 index_size = cache->file_count * PAL3_RESOURCE_BUNDLE_RECORD_SIZE;
            u32 copied = 0u;
            cache->index = (u8 *)pal3_memory_alloc(index_size);
            if (cache->index) {
                while (copied < index_size) {
                    u32 amount = index_size - copied;
                    int count;
                    if (amount > sizeof(g_asset_read_buffer))
                        amount = sizeof(g_asset_read_buffer);
                    count = bda_fs_read_raw(file, g_asset_read_buffer, amount);
                    if (count <= 0 || (u32)count > amount) {
                        pal3_resource_bundle_cache_close(cache);
                        return -1;
                    }
                    bda_memcpy(cache->index + copied, g_asset_read_buffer, (u32)count);
                    copied += (u32)count;
                }
                for (copied = 0u; copied < cache->file_count; ++copied) {
                    const u8 *record = cache->index + copied * PAL3_RESOURCE_BUNDLE_RECORD_SIZE;
                    u32 offset = pal3_read_u32_le(record + 4u);
                    u32 size = pal3_read_u32_le(record + 8u);
                    if ((copied && pal3_read_u32_le(record - PAL3_RESOURCE_BUNDLE_RECORD_SIZE) >= pal3_read_u32_le(record)) ||
                        (offset & 3u) || offset < cache->data_offset ||
                        size < PAL3_STORAGE_HEADER_SIZE ||
                        !pal3_range_valid(offset, size, cache->file_size)) {
                        pal3_resource_bundle_cache_close(cache);
                        return -1;
                    }
                }
            }
            /* On allocation failure retain the bounded on-disk search. */
        }
#endif
    }
    file = cache->file;
    high = cache->file_count;
    while (low < high) {
        u32 middle = low + (high - low) / 2u;
        u32 record_offset = PAL3_RESOURCE_BUNDLE_HEADER_SIZE +
            middle * PAL3_RESOURCE_BUNDLE_RECORD_SIZE;
        u32 record_hash;
        const u8 *record = g_asset_read_buffer;
#ifdef H1PAL3_NATIVE
        if (cache->index) {
            record = cache->index + middle * PAL3_RESOURCE_BUNDLE_RECORD_SIZE;
        } else
#endif
        {
        if (bda_fs_seek_raw(
                file, (s32)record_offset, BDA_SEEK_SET
            ) != (int)record_offset ||
            bda_fs_read_raw(
                file, g_asset_read_buffer,
                PAL3_RESOURCE_BUNDLE_RECORD_SIZE
            ) != (int)PAL3_RESOURCE_BUNDLE_RECORD_SIZE) {
            pal3_resource_bundle_cache_close(cache);
            return -1;
        }
        }
        record_hash = pal3_read_u32_le(record);
        if (record_hash < path_hash) {
            low = middle + 1u;
        } else if (record_hash > path_hash) {
            high = middle;
        } else {
            u32 offset = pal3_read_u32_le(
                record + 4u
            );
            u32 size = pal3_read_u32_le(
                record + 8u
            );
            if ((offset & 3u) != 0u ||
                offset < cache->data_offset ||
                size < PAL3_STORAGE_HEADER_SIZE ||
                !pal3_range_valid(
                    offset, size, cache->file_size
                ) ||
                bda_fs_seek_raw(
                    file, (s32)offset, BDA_SEEK_SET
                ) != (int)offset) {
                pal3_resource_bundle_cache_close(cache);
                return -1;
            }
            *stored_size = size;
            return file;
        }
    }
    return -1;
}

static int pal3_resource_pack_open(
    const char *path,
    u32 *stored_size,
    pal3_asset_result_t *open_result,
    u8 *shared_file
)
{
#ifdef H1PAL3_NATIVE
    const char drives[] = {pal3_asset_resource_drive()};
#else
    static const char drives[] = {'B', 'A'};
#endif
    u32 drive_index;
    if (!path || !stored_size || !open_result || !shared_file)
        return -1;
    *open_result = PAL3_ASSET_ERR_OPEN;
    *shared_file = 0u;
    /* Once a drive's random-access bundle is validated, search its cached
       handle before probing thousands of intentionally absent loose files.
       The release layout contains PAL3.PAK, so those failed opens would
       otherwise reintroduce the same synchronous NAND stall per portrait. */
    for (drive_index = 0u;
         drive_index < sizeof(drives);
         ++drive_index) {
        pal3_resource_bundle_cache_t *cache =
            &g_resource_bundle_cache[drives[drive_index] == 'B' ? 0u : 1u];
#if PAL3_ACTOR_LOD
        if(pal3_resource_is_lod(path))
            cache=&g_resource_bundle_cache[(drives[drive_index]=='B'?0u:1u)+2u];
#endif
        if(pal3_resource_is_retail(path))
            cache=&g_resource_bundle_cache[(drives[drive_index]=='B'?0u:1u)+4u];
        if(pal3_resource_is_retail_ui(path))
            cache=&g_resource_bundle_cache[(drives[drive_index]=='B'?0u:1u)+6u];
        int file;
        if (!cache->open)
            continue;
        file = pal3_resource_bundle_open(
            path, drives[drive_index], stored_size
        );
        if (!bda_fs_file_is_valid(file))
            continue;
        if (*stored_size < PAL3_STORAGE_HEADER_SIZE ||
            *stored_size > PAL3_MAX_PACK_SIZE) {
            *open_result = PAL3_ASSET_ERR_SIZE;
            return -1;
        }
        *shared_file = 1u;
        *open_result = PAL3_ASSET_OK;
        return file;
    }
    for (drive_index = 0u;
         drive_index < sizeof(drives);
         ++drive_index) {
        char drive = drives[drive_index];
        int file = pal3_resource_open_on_drive(path, drive);
        if (bda_fs_file_is_valid(file)) {
            int end = bda_fs_seek_raw(file, 0, BDA_SEEK_END);
            if (end < (int)PAL3_STORAGE_HEADER_SIZE ||
                (u32)end > PAL3_MAX_PACK_SIZE) {
                (void)bda_fs_close_raw(file);
                *open_result = PAL3_ASSET_ERR_SIZE;
                return -1;
            }
            if (bda_fs_seek_raw(file, 0, BDA_SEEK_SET) != 0) {
                (void)bda_fs_close_raw(file);
                return -1;
            }
            *stored_size = (u32)end;
            *open_result = PAL3_ASSET_OK;
            return file;
        }
        file = pal3_resource_bundle_open(path, drive, stored_size);
        if (bda_fs_file_is_valid(file)) {
            if (*stored_size < PAL3_STORAGE_HEADER_SIZE ||
                *stored_size > PAL3_MAX_PACK_SIZE) {
                *open_result = PAL3_ASSET_ERR_SIZE;
                return -1;
            }
            *shared_file = 1u;
            *open_result = PAL3_ASSET_OK;
            return file;
        }
    }
    return -1;
}

static void pal3_resource_pack_close(int file, u8 shared_file)
{
    if (!shared_file && bda_fs_file_is_valid(file))
        (void)bda_fs_close_raw(file);
}

static int pal3_actor_action_equal(
    const char *left, const char *right
)
{
    if (!left || !right)
        return 0;
    while (*left && *right) {
        char left_value = *left;
        char right_value = *right;
        if (left_value >= 'a' && left_value <= 'z')
            left_value = (char)(left_value - 'a' + 'A');
        if (right_value >= 'a' && right_value <= 'z')
            right_value = (char)(right_value - 'a' + 'A');
        if (left_value != right_value)
            return 0;
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

static pal3_asset_result_t pal3_pack_validate(
    pal3_pack_t *pack, u32 expected_magic
)
{
    const pal3_pack_header_t *header;
    const pal3_pack_section_t *sections;
    u32 table_size;
    u32 index;
    u32 actual_crc;

    if (!pack || !pack->data || pack->size < PAL3_PACK_HEADER_SIZE)
        return PAL3_ASSET_ERR_SIZE;
    header = (const pal3_pack_header_t *)pack->data;
    if (header->magic != expected_magic)
        return PAL3_ASSET_ERR_MAGIC;
    if (header->format_version != PAL3_PACK_VERSION)
        return PAL3_ASSET_ERR_VERSION;
    if (header->header_size != PAL3_PACK_HEADER_SIZE ||
        header->section_table_offset != PAL3_PACK_HEADER_SIZE ||
        header->file_size != pack->size || header->reserved != 0u ||
        header->section_count == 0u ||
        header->section_count > 1024u)
        return PAL3_ASSET_ERR_LAYOUT;
    table_size = header->section_count * PAL3_PACK_SECTION_SIZE;
    if (!pal3_range_valid(
            header->section_table_offset, table_size, pack->size
        ))
        return PAL3_ASSET_ERR_LAYOUT;
    actual_crc = pal3_crc32(
            pack->data + PAL3_PACK_HEADER_SIZE,
            pack->size - PAL3_PACK_HEADER_SIZE
        );
    if (actual_crc != header->payload_crc32) {
#if defined(H1PAL3_NATIVE) && defined(PAL3_BOOT_TRACE) && PAL3_BOOT_TRACE
        pal3_log_u32("ASSET_DECODED_SIZE=", pack->size);
        pal3_log_u32("ASSET_EXPECTED_CRC=", header->payload_crc32);
        pal3_log_u32("ASSET_ACTUAL_CRC=", actual_crc);
        pal3_boot_checkpoint("STARTUP=ASSET_CRC_FAILED");
#endif
        return PAL3_ASSET_ERR_CRC;
    }

    sections = (const pal3_pack_section_t *)(
        pack->data + header->section_table_offset
    );
    for (index = 0u; index < header->section_count; ++index) {
        const pal3_pack_section_t *section = &sections[index];
        u32 other_index;
        if (section->type == 0u || (section->offset & 3u) != 0u ||
            section->offset < PAL3_PACK_HEADER_SIZE + table_size ||
            !pal3_range_valid(section->offset, section->size, pack->size) ||
            (section->stride != 0u &&
             (section->count > 0xffffffffu / section->stride ||
              section->count * section->stride != section->size)))
            return PAL3_ASSET_ERR_SECTION;
        for (other_index = 0u; other_index < index; ++other_index) {
            const pal3_pack_section_t *other = &sections[other_index];
            u32 section_end;
            u32 other_end;
            if (other->type == section->type)
                return PAL3_ASSET_ERR_SECTION;
            section_end = section->offset + section->size;
            other_end = other->offset + other->size;
            if (section->offset < other_end &&
                other->offset < section_end)
                return PAL3_ASSET_ERR_SECTION;
        }
    }
    pack->header = header;
    pack->sections = sections;
    return PAL3_ASSET_OK;
}

pal3_asset_result_t pal3_pack_load(
    pal3_pack_t *pack, const char *path, u32 expected_magic
)
{
    const u32 read_chunk_capacity = sizeof(g_asset_read_buffer);
    pal3_storage_reader_t storage_reader;
    int file;
    u32 total = 0u;
    u32 stored_size;
    u32 path_index = 0u;
    pal3_asset_result_t result = PAL3_ASSET_ERR_OPEN;
    int is_compressed;
    u8 shared_file;

    while (path && path[path_index] != '\0' &&
           path_index + 1u < sizeof(g_last_asset_path)) {
        g_last_asset_path[path_index] = path[path_index];
        ++path_index;
    }
    g_last_asset_path[path_index] = '\0';
    if (!pack)
        return PAL3_ASSET_ERR_LAYOUT;
    bda_memset(pack, 0, sizeof(*pack));
    file = pal3_resource_pack_open(
        path, &stored_size, &result, &shared_file
    );
    if (!bda_fs_file_is_valid(file))
        return result;
    while (total < PAL3_STORAGE_HEADER_SIZE) {
        u32 request = PAL3_STORAGE_HEADER_SIZE - total;
        int count = bda_fs_read_raw(
            file, g_asset_read_buffer + total, request
        );
        if (count <= 0 || (u32)count > request) {
            pal3_resource_pack_close(file, shared_file);
            return PAL3_ASSET_ERR_READ;
        }
        total += (u32)count;
    }
    is_compressed =
        g_asset_read_buffer[0] == (u8)'P' &&
        g_asset_read_buffer[1] == (u8)'3' &&
        g_asset_read_buffer[2] == (u8)'Z' &&
        g_asset_read_buffer[3] == (u8)'1';
    if (is_compressed) {
        u32 version = pal3_read_u32_le(
            g_asset_read_buffer + 4u
        );
        u32 output_size = pal3_read_u32_le(
            g_asset_read_buffer + 8u
        );
        u32 payload_size = pal3_read_u32_le(
            g_asset_read_buffer + 12u
        );
        if (version != PAL3_STORAGE_VERSION ||
            output_size < PAL3_PACK_HEADER_SIZE ||
            output_size > PAL3_MAX_PACK_SIZE ||
            payload_size !=
                stored_size - PAL3_STORAGE_HEADER_SIZE) {
            pal3_resource_pack_close(file, shared_file);
            return PAL3_ASSET_ERR_SIZE;
        }
        pack->size = output_size;
    } else {
        if (stored_size < PAL3_PACK_HEADER_SIZE) {
            pal3_resource_pack_close(file, shared_file);
            return PAL3_ASSET_ERR_SIZE;
        }
        pack->size = stored_size;
    }
    pack->data = (u8 *)pal3_memory_alloc(pack->size);
    if (!pack->data || (u32)pack->data == 0xffffffffu) {
        pack->data = 0;
        pal3_resource_pack_close(file, shared_file);
        return PAL3_ASSET_ERR_MEMORY;
    }
    if (is_compressed) {
        storage_reader.file = file;
        storage_reader.offset = 0u;
        storage_reader.count = 0u;
        storage_reader.remaining =
            stored_size - PAL3_STORAGE_HEADER_SIZE;
        if (!pal3_storage_decompress(
                &storage_reader, pack->data, pack->size
            )) {
            pal3_pack_unload(pack);
            pal3_resource_pack_close(file, shared_file);
            return PAL3_ASSET_ERR_READ;
        }
        total = pack->size;
    } else {
        bda_memcpy(
            pack->data,
            g_asset_read_buffer,
            PAL3_STORAGE_HEADER_SIZE
        );
        total = PAL3_STORAGE_HEADER_SIZE;
    }
    while (total < pack->size) {
        u32 remaining = pack->size - total;
        u32 request = remaining < read_chunk_capacity
            ? remaining : read_chunk_capacity;
#if PAL3_ACTOR_LOD
        if(g_actor_lod_pump)g_actor_lod_pump(g_actor_lod_pump_context);
#endif
        int count = bda_fs_read_raw(
            file, g_asset_read_buffer, request
        );
        if (count <= 0 || (u32)count > request) {
            pal3_pack_unload(pack);
            pal3_resource_pack_close(file, shared_file);
            return PAL3_ASSET_ERR_READ;
        }
        bda_memcpy(
            pack->data + total, g_asset_read_buffer, (u32)count
        );
        total += (u32)count;
    }
    pal3_resource_pack_close(file, shared_file);
    result = pal3_pack_validate(pack, expected_magic);
    if (result != PAL3_ASSET_OK)
        pal3_pack_unload(pack);
    return result;
}

void pal3_pack_unload(pal3_pack_t *pack)
{
    if (!pack)
        return;
    if (pack->data)
        pal3_memory_free(pack->data);
    bda_memset(pack, 0, sizeof(*pack));
}

#ifdef PAL3_STORAGE_BENCH
/* Test-only hook inside the ordinary complete game, before its normal title.
 * Same allocator/reader/CRC and 408 MHz lifecycle as the shipped application.
 * Raw and compressed versions never occupy RAM simultaneously. */
#include "pal3_platform.h"
volatile u32 pal3_storage_probe[4u+18u*8u];
int pal3_asset_storage_benchmark(void)
{
    const char *paths[3][2]={
        {"A:\\PAL3\\scene\\Q01_b.p3s","A:\\PAL3\\benchExact\\q01.p3s"},
        {"A:\\PAL3\\scene\\Q09_c.p3s","A:\\PAL3\\benchExact\\q09.p3s"},
        {"A:\\PAL3\\scene\\M01_2.p3s","A:\\PAL3\\benchExact\\m01.p3s"}
    };
    u32 row=0u;
    bda_memset((void *)pal3_storage_probe,0,sizeof(pal3_storage_probe));
    pal3_storage_probe[0]=0x53545a31u;pal3_storage_probe[1]=1u;
    for(u32 scene=0u;scene<3u;++scene){
        u32 expected_crc=0u,expected_size=0u;
        for(u32 round=0u;round<4u;++round)for(u32 packed=0u;packed<2u;++packed){
            pal3_pack_t pack;
            u32 start=pal3_platform_time_ms();
            u32 result=pal3_pack_load(&pack,paths[scene][packed],PAL3_MAGIC_SCENE);
            u32 elapsed=pal3_platform_time_ms()-start;
            u32 size=result?0u:pack.size,crc=result?0u:pal3_crc32(pack.data,pack.size);
            if(!round && !packed){expected_crc=crc;expected_size=size;}
            if(result || crc!=expected_crc || size!=expected_size)pal3_storage_probe[3]=1u+scene;
            pal3_pack_unload(&pack);
            if(round){
                volatile u32 *r=&pal3_storage_probe[4u+row*8u];
                r[0]=scene;r[1]=round;r[2]=packed;r[3]=result;
                r[4]=elapsed;r[5]=size;r[6]=crc;r[7]=pal3_memory_current();
                pal3_storage_probe[2]=++row;
            }
            if(pal3_storage_probe[3])goto finished;
        }
    }
finished:
    pal3_resource_bundle_cache_close_all();g_resource_drive=0;
    if(pal3_memory_current())pal3_storage_probe[3]=4u;
    pal3_storage_probe[1]=2u;
    return (int)pal3_storage_probe[3];
}
#endif

const pal3_pack_section_t *pal3_pack_find_section(
    const pal3_pack_t *pack, u32 type
)
{
    u32 index;
    if (!pack || !pack->header || !pack->sections)
        return 0;
    for (index = 0u; index < pack->header->section_count; ++index) {
        if (pack->sections[index].type == type)
            return &pack->sections[index];
    }
    return 0;
}

static int pal3_manifest_string_valid(
    const pal3_manifest_asset_t *manifest,
    u32 offset,
    u32 length
)
{
    u32 index;
    if (!manifest || length == 0u ||
        offset >= manifest->strings_size ||
        length >= manifest->strings_size - offset ||
        manifest->strings[offset + length] != '\0')
        return 0;
    for (index = 0u; index < length; ++index) {
        if (manifest->strings[offset + index] == '\0')
            return 0;
    }
    return 1;
}

static int pal3_manifest_relative_path_valid(
    const char *path, u32 length
)
{
    u32 component_start = 0u;
    u32 index;
    if (!path || length == 0u ||
        length + 8u >= PAL3_MANIFEST_PATH_CAPACITY ||
        path[0] == '/')
        return 0;
    for (index = 0u; index <= length; ++index) {
        char value = index < length ? path[index] : '/';
        if (value == '\\' || value == ':' ||
            (value != '/' &&
             !(value >= 'a' && value <= 'z') &&
             !(value >= 'A' && value <= 'Z') &&
             !(value >= '0' && value <= '9') &&
             value != '_' && value != '-' && value != '.'))
            return 0;
        if (value == '/') {
            u32 component_length = index - component_start;
            if (component_length == 0u ||
                (component_length == 1u &&
                 path[component_start] == '.') ||
                (component_length == 2u &&
                 path[component_start] == '.' &&
                 path[component_start + 1u] == '.'))
                return 0;
            component_start = index + 1u;
        }
    }
    return 1;
}

static int pal3_manifest_action_valid(
    const char *action, u32 length
)
{
    u32 index;
    if (!action || length == 0u ||
        length >= PAL3_MANIFEST_ACTION_CAPACITY)
        return 0;
    for (index = 0u; index < length; ++index) {
        char value = action[index];
        if (!(value >= 'a' && value <= 'z') &&
            !(value >= 'A' && value <= 'Z') &&
            !(value >= '0' && value <= '9'))
            return 0;
    }
    return 1;
}

static pal3_asset_result_t pal3_manifest_bind(
    pal3_manifest_asset_t *manifest
)
{
    const pal3_pack_section_t *info_section;
    const pal3_pack_section_t *entries;
    const pal3_pack_section_t *strings;
    u32 index;
    if (!manifest)
        return PAL3_ASSET_ERR_LAYOUT;
    info_section = pal3_pack_find_section(
        &manifest->pack, PAL3_SECTION_MANIFEST_INFO
    );
    entries = pal3_pack_find_section(
        &manifest->pack, PAL3_SECTION_MANIFEST_ENTRIES
    );
    strings = pal3_pack_find_section(
        &manifest->pack, PAL3_SECTION_STRINGS
    );
    if (!info_section || !entries || !strings ||
        info_section->count != 1u ||
        info_section->stride !=
            sizeof(pal3_manifest_info_disk_t) ||
        info_section->size !=
            sizeof(pal3_manifest_info_disk_t) ||
        entries->count == 0u ||
        entries->stride !=
            sizeof(pal3_manifest_entry_disk_t) ||
        strings->count == 0u || strings->stride != 1u)
        return PAL3_ASSET_ERR_CONTENT;
    manifest->info = (const pal3_manifest_info_disk_t *)(
        manifest->pack.data + info_section->offset
    );
    manifest->entries = (const pal3_manifest_entry_disk_t *)(
        manifest->pack.data + entries->offset
    );
    manifest->strings = (const char *)(
        manifest->pack.data + strings->offset
    );
    manifest->entry_count = entries->count;
    manifest->strings_size = strings->count;
    if (manifest->info->logical_width != PAL3_LOGICAL_WIDTH ||
        manifest->info->logical_height != PAL3_LOGICAL_HEIGHT ||
        manifest->info->entry_count != manifest->entry_count ||
        manifest->info->manifest_version !=
            PAL3_MANIFEST_VERSION)
        return PAL3_ASSET_ERR_CONTENT;
    for (index = 0u; index < manifest->entry_count; ++index) {
        const pal3_manifest_entry_disk_t *entry =
            &manifest->entries[index];
        const char *path;
        if (entry->kind < PAL3_MANIFEST_ENTRY_SCENE ||
            entry->kind > PAL3_MANIFEST_ENTRY_MOVIE ||
            entry->file_size == 0u ||
            !pal3_manifest_string_valid(
                manifest,
                entry->path_offset,
                entry->path_length
            ))
            return PAL3_ASSET_ERR_CONTENT;
        path = manifest->strings + entry->path_offset;
        if (!pal3_manifest_relative_path_valid(
                path, entry->path_length
            ))
            return PAL3_ASSET_ERR_CONTENT;
        if (entry->kind == PAL3_MANIFEST_ENTRY_ACTOR) {
            const char *action;
            u32 previous_index;
            if (entry->actor_id == 0u ||
                entry->actor_id > 0xffffu ||
                entry->actor_vertex_count == 0u ||
                entry->actor_vertex_count > 0xffffu ||
                (entry->flags &
                 ~PAL3_MANIFEST_ACTOR_FLAG_PRELOAD) != 0u ||
                !pal3_manifest_string_valid(
                    manifest,
                    entry->action_offset,
                    entry->action_length
                ))
                return PAL3_ASSET_ERR_CONTENT;
            action =
                manifest->strings + entry->action_offset;
            if (!pal3_manifest_action_valid(
                    action, entry->action_length
                ))
                return PAL3_ASSET_ERR_CONTENT;
            for (previous_index = 0u;
                 previous_index < index;
                 ++previous_index) {
                const pal3_manifest_entry_disk_t *previous =
                    &manifest->entries[previous_index];
                if (previous->kind ==
                        PAL3_MANIFEST_ENTRY_ACTOR &&
                    previous->actor_id == entry->actor_id &&
                    pal3_actor_action_equal(
                        manifest->strings +
                            previous->action_offset,
                        action
                    ))
                    return PAL3_ASSET_ERR_CONTENT;
            }
        } else if (
            entry->actor_id != 0u ||
            entry->action_offset != 0u ||
            entry->action_length != 0u ||
            entry->flags != 0u ||
            entry->actor_vertex_count != 0u
        ) {
            return PAL3_ASSET_ERR_CONTENT;
        }
    }
    return PAL3_ASSET_OK;
}

static pal3_asset_result_t pal3_scene_bind(pal3_scene_asset_t *scene)
{
    const pal3_pack_section_t *info_section;
    const pal3_pack_section_t *triangles;
    const pal3_pack_section_t *textures;
    const pal3_pack_section_t *nav_layers;
    const pal3_pack_section_t *nav_cells;
    const pal3_pack_section_t *sectors;
    const pal3_pack_section_t *scn_info;
    const pal3_pack_section_t *roles;
    const pal3_pack_section_t *encounters;
    const pal3_pack_section_t *pickups;
    const pal3_pack_section_t *nodes;
    const pal3_pack_section_t *waypoints;
    const pal3_pack_section_t *strings;
    const pal3_pack_section_t *light_info;
    const pal3_pack_section_t *lights;
    const pal3_pack_section_t *object_animations;
    const pal3_pack_section_t *object_animation_vertices;
    const pal3_pack_section_t *ski_path;
    const pal3_pack_section_t *ski_rewards;
    u32 expected_texture_stride;

    info_section = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_INFO
    );
    triangles = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_TRIANGLES
    );
    textures = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_TEXTURES
    );
    nav_layers = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_NAV_LAYERS
    );
    nav_cells = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_NAV_CELLS
    );
    sectors = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_SECTORS
    );
    scn_info = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_SCN_INFO
    );
    roles = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_ROLES
    );
    encounters = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_ENCOUNTERS
    );
    pickups = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_PICKUPS
    );
    if ((encounters && (encounters->stride !=
            sizeof(pal3_scene_encounter_disk_t) || encounters->count > 256u)) ||
        (pickups && (pickups->stride !=
            sizeof(pal3_scene_pickup_disk_t) || pickups->count > 256u)))
        return PAL3_ASSET_ERR_CONTENT;
    nodes = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_NODES
    );
    waypoints = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_WAYPOINTS
    );
    strings = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_STRINGS
    );
    light_info = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_LIGHT_INFO
    );
    lights = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_LIGHTS
    );
    object_animations = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_OBJECT_ANIMATIONS
    );
    object_animation_vertices = pal3_pack_find_section(
        &scene->pack,
        PAL3_SECTION_SCENE_OBJECT_ANIMATION_VERTICES
    );
    ski_path = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_SKI_PATH
    );
    ski_rewards = pal3_pack_find_section(
        &scene->pack, PAL3_SECTION_SCENE_SKI_REWARDS
    );
    if (!info_section || !triangles || !textures ||
        !nav_layers || !nav_cells || !sectors || !scn_info ||
        !roles || !nodes || !waypoints || !strings ||
        !light_info || !lights || !object_animations ||
        !object_animation_vertices ||
        info_section->count != 1u ||
        info_section->stride != sizeof(pal3_scene_info_t) ||
        info_section->size != sizeof(pal3_scene_info_t))
        return PAL3_ASSET_ERR_CONTENT;
    scene->info = (const pal3_scene_info_t *)(
        scene->pack.data + info_section->offset
    );
    if (scene->info->logical_width != PAL3_LOGICAL_WIDTH ||
        scene->info->logical_height != PAL3_LOGICAL_HEIGHT ||
        scene->info->triangle_count == 0u ||
        scene->info->triangle_count != triangles->count ||
        triangles->stride != sizeof(pal3_map_triangle_disk_t) ||
        scene->info->texture_count == 0u ||
        scene->info->texture_count > 255u ||
        scene->info->texture_count != textures->count ||
        scene->info->texture_width == 0u ||
        scene->info->texture_height == 0u ||
        scene->info->texture_width != scene->info->texture_height ||
        (scene->info->texture_width &
         (scene->info->texture_width - 1u)) != 0u ||
        scene->info->texture_width >
            0xffffffffu / scene->info->texture_height / 2u)
        return PAL3_ASSET_ERR_CONTENT;
    if ((scene->pack.header->flags &
         PAL3_SCENE_FLAG_WORLD_SPACE) == 0u)
        return PAL3_ASSET_ERR_CONTENT;
    expected_texture_stride =
        scene->info->texture_width * scene->info->texture_height * 2u;
    if (textures->stride != expected_texture_stride)
        return PAL3_ASSET_ERR_CONTENT;
    if (nav_layers->count == 0u ||
        nav_layers->stride != sizeof(pal3_nav_layer_disk_t) ||
        nav_cells->count == 0u ||
        nav_cells->stride != sizeof(pal3_nav_cell_disk_t) ||
        sectors->count == 0u ||
        sectors->stride != sizeof(pal3_scene_sector_disk_t) ||
        scn_info->count != 1u ||
        scn_info->stride != sizeof(pal3_scn_info_disk_t) ||
        roles->stride != sizeof(pal3_scn_role_disk_t) ||
        nodes->stride != sizeof(pal3_scn_node_disk_t) ||
        waypoints->stride != sizeof(pal3_scn_waypoint_disk_t) ||
        light_info->count != 1u ||
        light_info->stride != sizeof(pal3_scene_light_info_disk_t) ||
        lights->stride != sizeof(pal3_scene_light_disk_t) ||
        object_animations->stride !=
            sizeof(pal3_scene_object_animation_disk_t) ||
        object_animation_vertices->stride !=
            sizeof(pal3_scene_object_animation_vertex_disk_t) ||
        strings->count == 0u || strings->stride != 1u)
        return PAL3_ASSET_ERR_CONTENT;
    if ((ski_path && (
            ski_path->stride != sizeof(pal3_ski_path_point_disk_t) ||
            ski_path->count == 1u || ski_path->count > 0xffffu
        )) || (ski_rewards && (
            ski_rewards->stride != sizeof(u16) ||
            (ski_rewards->count != 0u && ski_rewards->count != 3u)
        )))
        return PAL3_ASSET_ERR_CONTENT;
    if ((ski_path && ski_path->count != 0u) !=
        (ski_rewards && ski_rewards->count != 0u))
        return PAL3_ASSET_ERR_CONTENT;
    scene->triangles = (const pal3_map_triangle_disk_t *)(
        scene->pack.data + triangles->offset
    );
    scene->textures = (const u16 *)(
        scene->pack.data + textures->offset
    );
    scene->nav_layers = (const pal3_nav_layer_disk_t *)(
        scene->pack.data + nav_layers->offset
    );
    scene->nav_cells = (const pal3_nav_cell_disk_t *)(
        scene->pack.data + nav_cells->offset
    );
    scene->sectors = (const pal3_scene_sector_disk_t *)(
        scene->pack.data + sectors->offset
    );
    scene->scn_info = (const pal3_scn_info_disk_t *)(
        scene->pack.data + scn_info->offset
    );
    scene->roles = (const pal3_scn_role_disk_t *)(
        scene->pack.data + roles->offset
    );
    scene->encounters = encounters ? (const pal3_scene_encounter_disk_t *)(
        scene->pack.data + encounters->offset) : 0;
    scene->pickups = pickups ? (const pal3_scene_pickup_disk_t *)(
        scene->pack.data + pickups->offset) : 0;
    scene->encounter_count = encounters ? encounters->count : 0u;
    scene->pickup_count = pickups ? pickups->count : 0u;
    {
        u32 i;
        for (i = 0u; i < scene->encounter_count; ++i) {
            const pal3_scene_encounter_disk_t *e = &scene->encounters[i];
            if (e->role_id > 255u || e->persistent_slot == 0u ||
                e->persistent_slot > 1024u || e->monster_count == 0u ||
                e->monster_count > 6u || e->can_respawn > 1u || e->reserved ||
                !(e->monster_ids[0] || e->monster_ids[1] || e->monster_ids[2]))
                return PAL3_ASSET_ERR_CONTENT;
        }
        for (i = 0u; i < scene->pickup_count; ++i) {
            const pal3_scene_pickup_disk_t *p = &scene->pickups[i];
            if (p->object_id > 255u || p->persistent_slot == 0u ||
                p->persistent_slot > 1024u)
                return PAL3_ASSET_ERR_CONTENT;
        }
    }
    scene->nodes = (const pal3_scn_node_disk_t *)(
        scene->pack.data + nodes->offset
    );
    scene->waypoints = (const pal3_scn_waypoint_disk_t *)(
        scene->pack.data + waypoints->offset
    );
    scene->scn_strings = (const char *)(
        scene->pack.data + strings->offset
    );
    scene->light_info = (const pal3_scene_light_info_disk_t *)(
        scene->pack.data + light_info->offset
    );
    scene->lights = (const pal3_scene_light_disk_t *)(
        scene->pack.data + lights->offset
    );
    scene->object_animations =
        (const pal3_scene_object_animation_disk_t *)(
            scene->pack.data + object_animations->offset
        );
    scene->object_animation_vertices =
        (const pal3_scene_object_animation_vertex_disk_t *)(
            scene->pack.data + object_animation_vertices->offset
        );
    scene->ski_path = ski_path && ski_path->count != 0u
        ? (const pal3_ski_path_point_disk_t *)(
            scene->pack.data + ski_path->offset
        ) : 0;
    scene->ski_rewards = ski_rewards && ski_rewards->count != 0u
        ? (const u16 *)(scene->pack.data + ski_rewards->offset)
        : 0;
    scene->nav_layer_count = nav_layers->count;
    scene->nav_cell_count = nav_cells->count;
    scene->sector_count = sectors->count;
    scene->role_count = roles->count;
    scene->node_count = nodes->count;
    scene->waypoint_count = waypoints->count;
    scene->scn_strings_size = strings->count;
    scene->light_count = lights->count;
    scene->object_animation_count = object_animations->count;
    scene->object_animation_vertex_count =
        object_animation_vertices->count;
    scene->ski_path_count = ski_path ? ski_path->count : 0u;
    scene->ski_reward_count = ski_rewards
        ? ski_rewards->count : 0u;
    if (scene->scn_info->reserved != 0u ||
        scene->scn_info->is_night > 1u ||
        scene->scn_info->role_count != scene->role_count ||
        scene->scn_info->node_count != scene->node_count ||
        scene->scn_info->waypoint_count != scene->waypoint_count ||
        scene->scn_info->strings_size != scene->scn_strings_size)
        return PAL3_ASSET_ERR_CONTENT;
    if (scene->light_info->light_count != scene->light_count ||
        scene->light_info->alpha_triangle_count >
            scene->info->triangle_count ||
        scene->light_info->effect_placeholder_count >
            scene->node_count ||
        scene->light_info->ambient_rgb565 > 0xffffu)
        return PAL3_ASSET_ERR_CONTENT;
    {
        u32 layer_index;
        for (layer_index = 0u;
             layer_index < scene->nav_layer_count;
             ++layer_index) {
            const pal3_nav_layer_disk_t *layer =
                &scene->nav_layers[layer_index];
            if (layer->width == 0u || layer->height == 0u ||
                layer->step_x_q16 <= 0 || layer->step_z_q16 <= 0 ||
                layer->width > 0xffffffffu / layer->height ||
                layer->cell_count != layer->width * layer->height ||
                layer->first_cell > scene->nav_cell_count ||
                layer->cell_count >
                    scene->nav_cell_count - layer->first_cell)
                return PAL3_ASSET_ERR_CONTENT;
        }
    }
    {
        u32 sector_index;
        u32 expected_first = 0u;
        for (sector_index = 0u;
             sector_index < scene->sector_count;
             ++sector_index) {
            const pal3_scene_sector_disk_t *sector =
                &scene->sectors[sector_index];
            int object_found =
                sector->object_id ==
                PAL3_SCENE_SECTOR_NO_OBJECT;
            u32 node_index;
            if (!object_found) {
                for (node_index = 0u;
                     node_index < scene->node_count;
                     ++node_index) {
                    if (scene->nodes[node_index].index ==
                        sector->object_id) {
                        object_found = 1;
                        break;
                    }
                }
            }
            if (sector->triangle_count == 0u ||
                sector->first_triangle != expected_first ||
                expected_first > scene->info->triangle_count ||
                sector->triangle_count >
                    scene->info->triangle_count - expected_first ||
                !object_found ||
                sector->flags != 0u)
                return PAL3_ASSET_ERR_CONTENT;
            expected_first += sector->triangle_count;
        }
        if (expected_first != scene->info->triangle_count)
            return PAL3_ASSET_ERR_CONTENT;
    }
    {
        u32 role_index;
        for (role_index = 0u;
             role_index < scene->role_count;
             ++role_index) {
            const pal3_scn_role_disk_t *role =
                &scene->roles[role_index];
            u32 end;
            u32 string_index;
            int name_terminated = 0;
            int action_terminated = 0;
            if (role->reserved != 0u &&
                (!PAL3_SCN_ROLE_HAS_HOLD_METADATA(role) ||
                 (role->reserved & 0x7ffe0000u) != 0u))
                return PAL3_ASSET_ERR_CONTENT;
            if (role->nav_layer >= scene->nav_layer_count ||
                role->first_waypoint > scene->waypoint_count ||
                role->waypoint_count >
                    scene->waypoint_count - role->first_waypoint ||
                role->name_offset >= scene->scn_strings_size ||
                role->action_offset >= scene->scn_strings_size)
                return PAL3_ASSET_ERR_CONTENT;
            end = scene->scn_strings_size;
            for (string_index = role->name_offset;
                 string_index < end;
                 ++string_index) {
                if (scene->scn_strings[string_index] == '\0') {
                    name_terminated = 1;
                    break;
                }
            }
            for (string_index = role->action_offset;
                 string_index < end;
                 ++string_index) {
                if (scene->scn_strings[string_index] == '\0') {
                    action_terminated = 1;
                    break;
                }
            }
            if (!name_terminated || !action_terminated)
                return PAL3_ASSET_ERR_CONTENT;
        }
    }
    {
        u32 node_index;
        for (node_index = 0u;
             node_index < scene->node_count;
             ++node_index) {
            const pal3_scn_node_disk_t *node =
                &scene->nodes[node_index];
            u32 string_index;
            u32 previous_index;
            int terminated = 0;
            if (node->init_active > 1u ||
                node->name_offset >= scene->scn_strings_size ||
                node->first_waypoint > scene->waypoint_count ||
                node->waypoint_count >
                    scene->waypoint_count - node->first_waypoint)
                return PAL3_ASSET_ERR_CONTENT;
            for (previous_index = 0u;
                 previous_index < node_index;
                 ++previous_index) {
                if (scene->nodes[previous_index].index ==
                    node->index)
                    return PAL3_ASSET_ERR_CONTENT;
            }
            for (string_index = node->name_offset;
                 string_index < scene->scn_strings_size;
                 ++string_index) {
                if (scene->scn_strings[string_index] == '\0') {
                    terminated = 1;
                    break;
                }
            }
            if (!terminated)
                return PAL3_ASSET_ERR_CONTENT;
        }
    }
    {
        u32 animation_index;
        u32 expected_first_vertex = 0u;
        for (animation_index = 0u;
             animation_index < scene->object_animation_count;
             ++animation_index) {
            const pal3_scene_object_animation_disk_t *animation =
                &scene->object_animations[animation_index];
            u32 previous_index;
            u32 node_index;
            u32 sector_index;
            u32 covered_triangle;
            u32 end_triangle;
            u32 expected_vertex_count;
            int object_found = 0;
            if (animation->frame_count < 2u ||
                animation->duration_ticks == 0u ||
                animation->triangle_count == 0u ||
                animation->first_triangle >
                    scene->info->triangle_count ||
                animation->triangle_count >
                    scene->info->triangle_count -
                    animation->first_triangle ||
                animation->triangle_count >
                    0xffffffffu / 3u /
                    animation->frame_count ||
                animation->reserved >
                    animation->triangle_count * 3u)
                return PAL3_ASSET_ERR_CONTENT;
            expected_vertex_count =
                animation->triangle_count * 3u *
                animation->frame_count;
            if (animation->first_vertex != expected_first_vertex ||
                animation->vertex_count != expected_vertex_count ||
                expected_first_vertex >
                    scene->object_animation_vertex_count ||
                expected_vertex_count >
                    scene->object_animation_vertex_count -
                    expected_first_vertex)
                return PAL3_ASSET_ERR_CONTENT;
            for (node_index = 0u;
                 node_index < scene->node_count;
                 ++node_index) {
                if (scene->nodes[node_index].index ==
                    animation->object_id) {
                    object_found = 1;
                    break;
                }
            }
            if (!object_found)
                return PAL3_ASSET_ERR_CONTENT;
            for (previous_index = 0u;
                 previous_index < animation_index;
                 ++previous_index) {
                if (scene->object_animations[
                        previous_index
                    ].object_id == animation->object_id)
                    return PAL3_ASSET_ERR_CONTENT;
            }
            covered_triangle = animation->first_triangle;
            end_triangle = animation->first_triangle +
                animation->triangle_count;
            for (sector_index = 0u;
                 sector_index < scene->sector_count &&
                 covered_triangle < end_triangle;
                 ++sector_index) {
                const pal3_scene_sector_disk_t *sector =
                    &scene->sectors[sector_index];
                u32 sector_end =
                    sector->first_triangle +
                    sector->triangle_count;
                if (sector_end <= covered_triangle)
                    continue;
                if (sector->first_triangle > covered_triangle ||
                    sector->object_id != animation->object_id)
                    return PAL3_ASSET_ERR_CONTENT;
                covered_triangle = sector_end < end_triangle
                    ? sector_end : end_triangle;
            }
            if (covered_triangle != end_triangle)
                return PAL3_ASSET_ERR_CONTENT;
            expected_first_vertex += expected_vertex_count;
        }
        if (expected_first_vertex !=
            scene->object_animation_vertex_count)
            return PAL3_ASSET_ERR_CONTENT;
    }
    return PAL3_ASSET_OK;
}

static u32 pal3_read_u32_le(const u8 *data);

#if defined(PAL3_ACTOR_CLIP_BOUNDS_CULL) && PAL3_ACTOR_CLIP_BOUNDS_CULL
static void pal3_actor_clip_bounds_bind(pal3_actor_asset_t *actor,u32 count)
{
    const pal3_vec3_disk_t *v=actor->frames;
    actor->clip_bounds_valid=0u;
    for(u32 axis=0;axis<3u;++axis){
        s16 value=axis==0u?v[0].x:axis==1u?v[0].y:v[0].z;
        actor->clip_bounds_min[axis]=actor->clip_bounds_max[axis]=value;
    }
    for(u32 i=1u;i<count;++i){
        s16 p[3]={v[i].x,v[i].y,v[i].z};
        for(u32 axis=0;axis<3u;++axis){
            if(p[axis]<actor->clip_bounds_min[axis])actor->clip_bounds_min[axis]=p[axis];
            if(p[axis]>actor->clip_bounds_max[axis])actor->clip_bounds_max[axis]=p[axis];
        }
    }
    actor->clip_bounds_frames=actor->frames;
    actor->clip_bounds_frame_count=actor->info->frame_count;
    actor->clip_bounds_vertex_count=actor->info->vertex_count;
    actor->clip_bounds_valid=1u;
}
#endif

static pal3_asset_result_t pal3_actor_bind(pal3_actor_asset_t *actor)
{
    const pal3_pack_section_t *info_section;
    const pal3_pack_section_t *frames;
    const pal3_pack_section_t *triangles;
    const pal3_pack_section_t *texture;
    const pal3_pack_section_t *timing;
    u32 frame_vertex_count;
    u32 texture_size;

#if defined(PAL3_ACTOR_CLIP_BOUNDS_CULL) && PAL3_ACTOR_CLIP_BOUNDS_CULL
    actor->clip_bounds_valid=0u;actor->clip_bounds_frames=0;
#endif
    info_section = pal3_pack_find_section(
        &actor->pack, PAL3_SECTION_ACTOR_INFO
    );
    frames = pal3_pack_find_section(
        &actor->pack, PAL3_SECTION_ACTOR_FRAMES
    );
    triangles = pal3_pack_find_section(
        &actor->pack, PAL3_SECTION_ACTOR_TRIANGLES
    );
    texture = pal3_pack_find_section(
        &actor->pack, PAL3_SECTION_ACTOR_TEXTURE
    );
    timing = pal3_pack_find_section(
        &actor->pack, PAL3_SECTION_ACTOR_TIMING
    );
    if (!info_section || !frames || !triangles || !texture ||
        info_section->count != 1u ||
        info_section->stride != sizeof(pal3_actor_info_t) ||
        info_section->size != sizeof(pal3_actor_info_t))
        return PAL3_ASSET_ERR_CONTENT;
    actor->info = (const pal3_actor_info_t *)(
        actor->pack.data + info_section->offset
    );
    if (actor->info->frame_count == 0u ||
        actor->info->vertex_count == 0u ||
        actor->info->frame_count >
            0xffffffffu / actor->info->vertex_count)
        return PAL3_ASSET_ERR_CONTENT;
    frame_vertex_count =
        actor->info->frame_count * actor->info->vertex_count;
    if (frames->count != frame_vertex_count ||
        frames->stride != sizeof(pal3_vec3_disk_t) ||
        triangles->count != actor->info->triangle_count ||
        triangles->stride != sizeof(pal3_actor_triangle_disk_t) ||
        actor->info->texture_width == 0u ||
        actor->info->texture_height == 0u ||
        actor->info->texture_count == 0u ||
        actor->info->texture_width >
            0xffffffffu / actor->info->texture_height / 2u)
        return PAL3_ASSET_ERR_CONTENT;
    texture_size =
        actor->info->texture_width * actor->info->texture_height * 2u;
    if (texture->count != actor->info->texture_count ||
        texture->stride != texture_size)
        return PAL3_ASSET_ERR_CONTENT;
    actor->frames = (const pal3_vec3_disk_t *)(
        actor->pack.data + frames->offset
    );
    actor->triangles = (const pal3_actor_triangle_disk_t *)(
        actor->pack.data + triangles->offset
    );
    actor->texture = (const u16 *)(
        actor->pack.data + texture->offset
    );
    actor->flip_v=(u8)pal3_asset_model_uv_flip(&actor->pack);
    actor->duration_ticks = actor->info->frame_count * 2u;
    if (timing) {
        if (timing->count != 1u || timing->stride != sizeof(u32) ||
            timing->size != sizeof(u32))
            return PAL3_ASSET_ERR_CONTENT;
        actor->duration_ticks = pal3_read_u32_le(
            actor->pack.data + timing->offset
        );
        if (actor->duration_ticks == 0u)
            return PAL3_ASSET_ERR_CONTENT;
    }
#if defined(PAL3_ACTOR_CLIP_BOUNDS_CULL) && PAL3_ACTOR_CLIP_BOUNDS_CULL
    pal3_actor_clip_bounds_bind(actor,frame_vertex_count);
#endif
#if PAL3_ACTOR_LOD
    for(u32 k=0u;k<3u;++k) {
        s16 p=k==0u?actor->frames[0].x:k==1u?actor->frames[0].y:actor->frames[0].z;
        actor->lod_low[k]=actor->lod_high[k]=p;
    }
    for(u32 i=1u;i<frame_vertex_count;++i) {
        s16 p[3]={actor->frames[i].x,actor->frames[i].y,actor->frames[i].z};
        for(u32 k=0u;k<3u;++k) {
            if(p[k]<actor->lod_low[k])actor->lod_low[k]=p[k];
            if(p[k]>actor->lod_high[k])actor->lod_high[k]=p[k];
        }
    }
#endif
    return PAL3_ASSET_OK;
}

/* A role's animation clips usually contain identical atlas pixels. Keep one
 * reference-counted atlas and compact each validated clip to geometry/timing.
 * The compact pack remains structurally valid; its texture bytes live in the
 * shared allocation, accessible through actor->texture, not a file section. */
static pal3_asset_result_t pal3_actor_share_texture(
    pal3_asset_bundle_t *bundle, pal3_actor_asset_t *actor)
{
#ifdef H1PAL3_NATIVE
    const pal3_pack_section_t *tex = pal3_pack_find_section(&actor->pack, PAL3_SECTION_ACTOR_TEXTURE);
    pal3_shared_texture_t *shared=0,*available=0;
    u32 i,j,hash=2166136261u,offset,bytes,end,size;
    u8 *compact,*original=actor->pack.data;
    pal3_pack_header_t *header;
    pal3_pack_section_t *sections;
    if(actor->shared_texture)return PAL3_ASSET_OK;
    if(!tex || !tex->size || (tex->size&3u))return PAL3_ASSET_ERR_CONTENT;
    offset=tex->offset;bytes=tex->size;end=offset+bytes;size=actor->pack.size-bytes;
    for(i=0;i<bytes/4u;++i)hash=(hash^((const u32 *)actor->texture)[i])*16777619u;
    for(i=0;i<PAL3_ACTOR_CLIP_CACHE_CAPACITY+1u;++i) {
        pal3_shared_texture_t *candidate=&bundle->actor_textures[i];
        if(!candidate->references) {if(!available)available=candidate;continue;}
        if(candidate->hash!=hash || candidate->bytes!=bytes ||
            candidate->width!=actor->info->texture_width || candidate->height!=actor->info->texture_height ||
            candidate->count!=actor->info->texture_count)continue;
        for(j=0;j<bytes/4u;++j)if(((const u32 *)candidate->pixels)[j]!=((const u32 *)actor->texture)[j])break;
        if(j==bytes/4u){shared=candidate;break;}
    }
    if(!shared && !available)return PAL3_ASSET_ERR_MEMORY;
    compact=pal3_memory_alloc(size);
    if(!compact)return PAL3_ASSET_ERR_MEMORY;
    if(!shared) {
        u16 *pixels=pal3_memory_alloc(bytes);
        if(!pixels){pal3_memory_free(compact);return PAL3_ASSET_ERR_MEMORY;}
        bda_memcpy(pixels,actor->texture,bytes);
        shared=available;shared->pixels=pixels;shared->bytes=bytes;shared->hash=hash;
        shared->width=actor->info->texture_width;shared->height=actor->info->texture_height;
        shared->count=actor->info->texture_count;
    }
    bda_memcpy(compact,original,offset);
    bda_memcpy(compact+offset,original+end,actor->pack.size-end);
    header=(pal3_pack_header_t *)compact;
    sections=(pal3_pack_section_t *)(compact+header->section_table_offset);
    for(i=0;i<header->section_count;++i) {
        pal3_pack_section_t *s=&sections[i];
        if(s->type==PAL3_SECTION_ACTOR_TEXTURE) {
            s->offset=size;s->size=s->count=s->stride=0;
        } else if(s->offset>=end)s->offset-=bytes;
    }
    header->file_size=size;
    header->payload_crc32=pal3_crc32(compact+header->header_size,size-header->header_size);
    actor->pack.data=compact;actor->pack.size=size;actor->pack.header=header;actor->pack.sections=sections;
    actor->info=(const pal3_actor_info_t *)(compact+pal3_pack_find_section(&actor->pack,PAL3_SECTION_ACTOR_INFO)->offset);
    actor->frames=(const pal3_vec3_disk_t *)(compact+pal3_pack_find_section(&actor->pack,PAL3_SECTION_ACTOR_FRAMES)->offset);
    actor->triangles=(const pal3_actor_triangle_disk_t *)(compact+pal3_pack_find_section(&actor->pack,PAL3_SECTION_ACTOR_TRIANGLES)->offset);
    actor->texture=shared->pixels;actor->shared_texture=shared;++shared->references;
#if defined(PAL3_ACTOR_CLIP_BOUNDS_CULL) && PAL3_ACTOR_CLIP_BOUNDS_CULL
    /* Texture compaction moved the unchanged frames into its new owner. */
    if(actor->clip_bounds_valid)actor->clip_bounds_frames=actor->frames;
#endif
    pal3_memory_free(original);
#else
    (void)bundle;(void)actor;
#endif
    return PAL3_ASSET_OK;
}

static void pal3_actor_unload(pal3_actor_asset_t *actor)
{
#if defined(PAL3_ACTOR_CLIP_BOUNDS_CULL) && PAL3_ACTOR_CLIP_BOUNDS_CULL
    actor->clip_bounds_valid=0u;actor->clip_bounds_frames=0;
    actor->clip_bounds_frame_count=actor->clip_bounds_vertex_count=0u;
#endif
#ifdef H1PAL3_NATIVE
    pal3_shared_texture_t *shared=actor->shared_texture;
    if(shared && shared->references && !--shared->references) {
        pal3_memory_free(shared->pixels);bda_memset(shared,0,sizeof(*shared));
    }
    actor->shared_texture=0;actor->texture=0;
#endif
    pal3_pack_unload(&actor->pack);
}

static u32 pal3_read_u32_le(const u8 *data)
{
    return (u32)data[0] |
        ((u32)data[1] << 8) |
        ((u32)data[2] << 16) |
        ((u32)data[3] << 24);
}

static int pal3_script_string_valid(
    const pal3_script_asset_t *script, u32 offset
)
{
    if (!script || offset >= script->constants_size)
        return 0;
    while (offset < script->constants_size) {
        if (script->constants[offset] == 0u)
            return 1;
        ++offset;
    }
    return 0;
}

static int pal3_script_list_valid(
    const pal3_script_asset_t *script, u32 offset
)
{
    u32 count;
    u32 index;
    if (!script || (offset & 3u) != 0u ||
        !pal3_range_valid(offset, 4u, script->constants_size))
        return 0;
    count = pal3_read_u32_le(script->constants + offset);
    offset += 4u;
    if (count > 0x4000u ||
        count > 0xffffffffu / 8u ||
        !pal3_range_valid(
            offset, count * 8u, script->constants_size
        ))
        return 0;
    for (index = 0u; index < count; ++index) {
        u32 tag = pal3_read_u32_le(
            script->constants + offset + index * 8u
        );
        u32 string_offset = pal3_read_u32_le(
            script->constants + offset + index * 8u + 4u
        );
        if (tag != 3u ||
            !pal3_script_string_valid(script, string_offset))
            return 0;
    }
    return 1;
}

static pal3_asset_result_t pal3_script_bind(
    pal3_script_asset_t *script
)
{
    const pal3_pack_section_t *info_section;
    const pal3_pack_section_t *procedures;
    const pal3_pack_section_t *instructions;
    const pal3_pack_section_t *locals;
    const pal3_pack_section_t *constants;
    const pal3_pack_section_t *rests;
    const pal3_pack_section_t *shops;
    const pal3_pack_section_t *shop_items;
    u32 procedure_index;
    u32 rest_index;
    u32 shop_index;
    u32 expected_shop_item = 0u;
    u32 expected_instruction = 0u;
    u32 expected_local = 0u;

    info_section = pal3_pack_find_section(
        &script->pack, PAL3_SECTION_SCRIPT_INFO
    );
    procedures = pal3_pack_find_section(
        &script->pack, PAL3_SECTION_SCRIPT_PROCEDURES
    );
    instructions = pal3_pack_find_section(
        &script->pack, PAL3_SECTION_SCRIPT_CODE
    );
    locals = pal3_pack_find_section(
        &script->pack, PAL3_SECTION_SCRIPT_LOCALS
    );
    constants = pal3_pack_find_section(
        &script->pack, PAL3_SECTION_SCRIPT_CONSTANTS
    );
    rests = pal3_pack_find_section(
        &script->pack, PAL3_SECTION_SCRIPT_RESTS
    );
    shops = pal3_pack_find_section(
        &script->pack, PAL3_SECTION_SCRIPT_SHOPS
    );
    shop_items = pal3_pack_find_section(
        &script->pack, PAL3_SECTION_SCRIPT_SHOP_ITEMS
    );
    if (!info_section || !procedures || !instructions ||
        !locals || !constants || !rests || !shops || !shop_items ||
        info_section->count != 1u ||
        info_section->stride != sizeof(pal3_script_info_disk_t) ||
        info_section->size != sizeof(pal3_script_info_disk_t) ||
        procedures->stride !=
            sizeof(pal3_script_procedure_disk_t) ||
        instructions->stride !=
            sizeof(pal3_script_instruction_disk_t) ||
        locals->stride != sizeof(pal3_script_local_disk_t) ||
        rests->stride != sizeof(pal3_script_rest_disk_t) ||
        shops->stride != sizeof(pal3_script_shop_disk_t) ||
        shop_items->stride !=
            sizeof(pal3_script_shop_item_disk_t) ||
        constants->stride != 1u ||
        constants->count != constants->size)
        return PAL3_ASSET_ERR_CONTENT;

    script->info = (const pal3_script_info_disk_t *)(
        script->pack.data + info_section->offset
    );
    if (script->info->instruction_count != instructions->count ||
        script->info->procedure_count != procedures->count ||
        script->info->local_count != locals->count ||
        script->info->constants_size != constants->size ||
        script->info->instruction_stride !=
            sizeof(pal3_script_instruction_disk_t) ||
        script->info->procedure_stride !=
            sizeof(pal3_script_procedure_disk_t) ||
        script->info->flags != 0u)
        return PAL3_ASSET_ERR_CONTENT;

    script->procedures = (
        const pal3_script_procedure_disk_t *
    )(script->pack.data + procedures->offset);
    script->instructions = (
        const pal3_script_instruction_disk_t *
    )(script->pack.data + instructions->offset);
    script->locals = (const pal3_script_local_disk_t *)(
        script->pack.data + locals->offset
    );
    script->rests = (const pal3_script_rest_disk_t *)(
        script->pack.data + rests->offset
    );
    script->shops = (const pal3_script_shop_disk_t *)(
        script->pack.data + shops->offset
    );
    script->shop_items = (
        const pal3_script_shop_item_disk_t *
    )(script->pack.data + shop_items->offset);
    script->constants = script->pack.data + constants->offset;
    script->procedure_count = procedures->count;
    script->instruction_count = instructions->count;
    script->local_count = locals->count;
    script->rest_count = rests->count;
    script->shop_count = shops->count;
    script->shop_item_count = shop_items->count;
    script->constants_size = constants->size;

    for (rest_index = 0u;
         rest_index < script->rest_count;
         ++rest_index) {
        const pal3_script_rest_disk_t *rest =
            &script->rests[rest_index];
        if (rest->price > 0x7fffffffu ||
            !pal3_script_string_valid(script, rest->path_offset) ||
            !pal3_script_string_valid(
                script, rest->npc_name_offset
            ) ||
            !pal3_script_string_valid(script, rest->prompt_offset) ||
            !pal3_script_string_valid(script, rest->enough_offset) ||
            !pal3_script_string_valid(
                script, rest->not_enough_offset
            ) ||
            !pal3_script_string_valid(script, rest->end_offset))
            return PAL3_ASSET_ERR_CONTENT;
    }
    for (shop_index = 0u;
         shop_index < script->shop_count;
         ++shop_index) {
        const pal3_script_shop_disk_t *shop =
            &script->shops[shop_index];
        u32 item_index;
        if (shop->first_item != expected_shop_item ||
            shop->item_count == 0u ||
            shop->item_count >
                script->shop_item_count - expected_shop_item ||
            shop->shop_type > 3u ||
            shop->bargaining > 1u ||
            shop->merchant_character > 5u ||
            shop->reserved != 0u ||
            !pal3_script_string_valid(
                script, shop->path_offset
            ) ||
            !pal3_script_string_valid(
                script, shop->merchant_name_offset
            ) ||
            !pal3_script_string_valid(
                script, shop->begin_talk_offset
            ) ||
            !pal3_script_string_valid(
                script, shop->entry_buy_offset
            ) ||
            !pal3_script_string_valid(
                script, shop->entry_sale_offset
            ) ||
            !pal3_script_string_valid(
                script, shop->normal_accept_offset
            ) ||
            !pal3_script_string_valid(
                script, shop->normal_cancel_offset
            ) ||
            !pal3_script_string_valid(
                script, shop->no_money_offset
            ) ||
            !pal3_script_string_valid(
                script, shop->leave_offset
            ))
            return PAL3_ASSET_ERR_CONTENT;
        for (item_index = 0u;
             item_index < shop->item_count;
             ++item_index) {
            u32 other;
            u32 item_id = script->shop_items[
                shop->first_item + item_index
            ].item_id;
            if (item_id == 0u)
                return PAL3_ASSET_ERR_CONTENT;
            for (other = 0u; other < item_index; ++other) {
                if (script->shop_items[
                        shop->first_item + other
                    ].item_id == item_id)
                    return PAL3_ASSET_ERR_CONTENT;
            }
        }
        expected_shop_item += shop->item_count;
    }
    if (expected_shop_item != script->shop_item_count)
        return PAL3_ASSET_ERR_CONTENT;

    for (procedure_index = 0u;
         procedure_index < script->procedure_count;
         ++procedure_index) {
        const pal3_script_procedure_disk_t *procedure =
            &script->procedures[procedure_index];
        u32 local_index;
        u32 instruction_index;
        u32 previous_pc = 0u;
        if (procedure->first_instruction != expected_instruction ||
            procedure->instruction_count >
                script->instruction_count - expected_instruction ||
            procedure->first_local != expected_local ||
            procedure->local_count >
                script->local_count - expected_local ||
            procedure->flags != 0u ||
            !pal3_script_string_valid(
                script, procedure->name_offset
            ))
            return PAL3_ASSET_ERR_CONTENT;
        for (local_index = 0u;
             local_index < procedure->local_count;
             ++local_index) {
            const pal3_script_local_disk_t *local =
                &script->locals[
                    procedure->first_local + local_index
                ];
            if (local->kind > 0xffu || local->flags != 0u ||
                !pal3_range_valid(
                    local->payload_offset,
                    local->payload_size,
                    script->constants_size
                ))
                return PAL3_ASSET_ERR_CONTENT;
        }
        for (instruction_index = 0u;
             instruction_index < procedure->instruction_count;
             ++instruction_index) {
            const pal3_script_instruction_disk_t *instruction =
                &script->instructions[
                    procedure->first_instruction + instruction_index
                ];
            u32 operand_index;
            u32 operand_mask;
            if (instruction->operand_count > 6u)
                return PAL3_ASSET_ERR_CONTENT;
            operand_mask = instruction->operand_count == 0u
                ? 0u
                : (1u << instruction->operand_count) - 1u;
            if ((instruction->access_mask & ~operand_mask) != 0u ||
                (instruction->operand_kinds >>
                 (instruction->operand_count * 2u)) != 0u ||
                (instruction_index != 0u &&
                 instruction->source_pc <= previous_pc))
                return PAL3_ASSET_ERR_CONTENT;
            previous_pc = instruction->source_pc;
            for (operand_index = 0u;
                 operand_index < instruction->operand_count;
                 ++operand_index) {
                u32 kind = (
                    instruction->operand_kinds >>
                    (operand_index * 2u)
                ) & 3u;
                u32 value = instruction->operands[operand_index];
                if (kind == 2u &&
                    !pal3_script_string_valid(script, value))
                    return PAL3_ASSET_ERR_CONTENT;
                if (kind == 3u &&
                    !pal3_script_list_valid(script, value))
                    return PAL3_ASSET_ERR_CONTENT;
            }
            if ((instruction->opcode == 3u ||
                 instruction->opcode == 12u) &&
                (instruction->operand_count != 1u ||
                 (instruction->operand_kinds & 3u) != 0u ||
                 instruction->operands[0] >
                    procedure->instruction_count))
                return PAL3_ASSET_ERR_CONTENT;
        }
        expected_instruction += procedure->instruction_count;
        expected_local += procedure->local_count;
    }
    if (expected_instruction != script->instruction_count ||
        expected_local != script->local_count)
        return PAL3_ASSET_ERR_CONTENT;
    return PAL3_ASSET_OK;
}

static char pal3_script_rest_path_character(char value)
{
    if (value == '\\')
        return '/';
    if (value >= 'A' && value <= 'Z')
        return (char)(value + ('a' - 'A'));
    return value;
}

static int pal3_script_rest_path_equal(
    const char *left, const char *right
)
{
    if (!left || !right)
        return 0;
    while (*left && *right) {
        if (pal3_script_rest_path_character(*left) !=
            pal3_script_rest_path_character(*right))
            return 0;
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

const pal3_script_rest_disk_t *pal3_asset_find_script_rest(
    const pal3_script_asset_t *script,
    const char *source_path
)
{
    u32 index;
    if (!script || !source_path)
        return 0;
    for (index = 0u; index < script->rest_count; ++index) {
        const pal3_script_rest_disk_t *rest =
            &script->rests[index];
        const char *path = (const char *)(
            script->constants + rest->path_offset
        );
        if (pal3_script_rest_path_equal(path, source_path))
            return rest;
    }
    return 0;
}

const pal3_script_shop_disk_t *pal3_asset_find_script_shop(
    const pal3_script_asset_t *script,
    const char *source_path
)
{
    u32 index;
    if (!script || !source_path)
        return 0;
    for (index = 0u; index < script->shop_count; ++index) {
        const pal3_script_shop_disk_t *shop =
            &script->shops[index];
        const char *path = (const char *)(
            script->constants + shop->path_offset
        );
        if (pal3_script_rest_path_equal(path, source_path))
            return shop;
    }
    return 0;
}

static pal3_asset_result_t pal3_font_bind(
    pal3_font_asset_t *font
)
{
    const pal3_pack_section_t *info_section;
    const pal3_pack_section_t *glyphs;
    const pal3_pack_section_t *bitmaps;
    u32 expected_size;
    u32 index;
    if (!font)
        return PAL3_ASSET_ERR_LAYOUT;
    info_section = pal3_pack_find_section(
        &font->pack, PAL3_SECTION_FONT_INFO
    );
    glyphs = pal3_pack_find_section(
        &font->pack, PAL3_SECTION_FONT_GLYPHS
    );
    bitmaps = pal3_pack_find_section(
        &font->pack, PAL3_SECTION_FONT_BITMAPS
    );
    if (!info_section || !glyphs || !bitmaps ||
        info_section->count != 1u ||
        info_section->stride != sizeof(pal3_font_info_disk_t) ||
        info_section->size != sizeof(pal3_font_info_disk_t) ||
        glyphs->stride != sizeof(pal3_font_glyph_disk_t) ||
        bitmaps->stride != 1u ||
        bitmaps->count != bitmaps->size)
        return PAL3_ASSET_ERR_CONTENT;
    font->info = (const pal3_font_info_disk_t *)(
        font->pack.data + info_section->offset
    );
    if (font->info->glyph_count != glyphs->count ||
        font->info->glyph_width == 0u ||
        font->info->glyph_width > 32u ||
        font->info->glyph_height == 0u ||
        font->info->glyph_height > 32u ||
        font->info->row_bytes !=
            (font->info->glyph_width + 7u) / 8u ||
        font->info->row_bytes >
            0xffffffffu / font->info->glyph_height ||
        font->info->glyph_size !=
            font->info->row_bytes * font->info->glyph_height ||
        font->info->reserved != 0u ||
        font->info->glyph_count >
            0xffffffffu / font->info->glyph_size)
        return PAL3_ASSET_ERR_CONTENT;
    expected_size =
        font->info->glyph_count * font->info->glyph_size;
    if (bitmaps->size != expected_size)
        return PAL3_ASSET_ERR_CONTENT;
    font->glyphs = (const pal3_font_glyph_disk_t *)(
        font->pack.data + glyphs->offset
    );
    font->bitmaps = font->pack.data + bitmaps->offset;
    font->glyph_count = glyphs->count;
    font->bitmap_size = bitmaps->size;
    for (index = 0u; index < font->glyph_count; ++index) {
        const pal3_font_glyph_disk_t *glyph = &font->glyphs[index];
        if (glyph->codepoint < 0x80u ||
            glyph->codepoint > 0x10ffffu ||
            glyph->bitmap_offset !=
                index * font->info->glyph_size ||
            (index != 0u &&
             glyph[-1].codepoint >= glyph->codepoint))
            return PAL3_ASSET_ERR_CONTENT;
    }
    return PAL3_ASSET_OK;
}

static pal3_asset_result_t pal3_image_bind(
    pal3_image_asset_t *image
)
{
    const pal3_pack_section_t *info_section;
    const pal3_pack_section_t *pixels;
    const pal3_pack_section_t *alpha;
    u32 pixel_count;
    u32 alpha_size;
    if (!image)
        return PAL3_ASSET_ERR_LAYOUT;
    info_section = pal3_pack_find_section(
        &image->pack, PAL3_SECTION_IMAGE_INFO
    );
    pixels = pal3_pack_find_section(
        &image->pack, PAL3_SECTION_IMAGE_PIXELS
    );
    alpha = pal3_pack_find_section(
        &image->pack, PAL3_SECTION_IMAGE_ALPHA
    );
    if (!info_section || !pixels || !alpha ||
        info_section->count != 1u ||
        info_section->stride != sizeof(pal3_image_info_disk_t) ||
        info_section->size != sizeof(pal3_image_info_disk_t))
        return PAL3_ASSET_ERR_CONTENT;
    image->info = (const pal3_image_info_disk_t *)(
        image->pack.data + info_section->offset
    );
    if (image->info->width == 0u ||
        image->info->width >
            ((image->info->flags & PAL3_IMAGE_FLAG_ALPHA8) ? 1024u : PAL3_LOGICAL_WIDTH) ||
        image->info->height == 0u ||
        image->info->height >
            ((image->info->flags & PAL3_IMAGE_FLAG_ALPHA8) ? 2048u : PAL3_LOGICAL_HEIGHT) ||
        image->info->width >
            0xffffffffu / image->info->height ||
        image->info->row_bytes != image->info->width * 2u ||
        image->info->alpha_row_bytes !=
            ((image->info->flags & PAL3_IMAGE_FLAG_ALPHA8)
                ? image->info->width : (image->info->width + 7u) / 8u) ||
        image->info->pixel_format != PAL3_IMAGE_PIXEL_RGB565 ||
        (image->info->flags != PAL3_IMAGE_FLAG_ALPHA &&
         image->info->flags != (PAL3_IMAGE_FLAG_ALPHA | PAL3_IMAGE_FLAG_ALPHA8)))
        return PAL3_ASSET_ERR_CONTENT;
    pixel_count = image->info->width * image->info->height;
    alpha_size =
        image->info->alpha_row_bytes * image->info->height;
    if (pixels->count != pixel_count ||
        pixels->stride != 2u ||
        pixels->size != pixel_count * 2u ||
        alpha->count != alpha_size ||
        alpha->stride != 1u ||
        alpha->size != alpha_size)
        return PAL3_ASSET_ERR_CONTENT;
    image->pixels = (const u16 *)(
        image->pack.data + pixels->offset
    );
    image->alpha = image->pack.data + alpha->offset;
    image->alpha_size = alpha_size;
    return PAL3_ASSET_OK;
}

static int pal3_combat_string_valid(
    const pal3_combat_asset_t *combat, u32 offset
)
{
    u32 index;
    if (!combat || !combat->strings ||
        offset >= combat->strings_size)
        return 0;
    for (index = offset; index < combat->strings_size; ++index) {
        if (combat->strings[index] == '\0')
            return 1;
    }
    return 0;
}

static pal3_asset_result_t pal3_combat_bind(
    pal3_combat_asset_t *combat
)
{
    const pal3_pack_section_t *info_section;
    const pal3_pack_section_t *actors;
    const pal3_pack_section_t *strings;
    const pal3_pack_section_t *skills;
    const pal3_pack_section_t *items;
    const pal3_pack_section_t *formation;
    const pal3_pack_section_t *level_experience;
    const pal3_pack_section_t *effects;
    const pal3_pack_section_t *effect_sfx;
    const pal3_pack_section_t *effect_groups;
    const pal3_pack_section_t *effect_visual_groups;
    const pal3_pack_section_t *effect_visual_objects;
    const pal3_pack_section_t *effect_visual_tasks;
    const pal3_pack_section_t *effect_visual_textures;
    const pal3_pack_section_t *effect_visual_pixels;
    const pal3_pack_section_t *effect_visual_alpha;
    u32 index;
    if (!combat)
        return PAL3_ASSET_ERR_LAYOUT;
    info_section = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_INFO
    );
    actors = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_ACTORS
    );
    strings = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_STRINGS
    );
    skills = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_SKILLS
    );
    items = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_ITEMS
    );
    formation = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_FORMATION
    );
    level_experience = pal3_pack_find_section(
        &combat->pack,
        PAL3_SECTION_COMBAT_LEVEL_EXPERIENCE
    );
    effects = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_EFFECTS
    );
    effect_sfx = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_EFFECT_SFX
    );
    effect_groups = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_EFFECT_GROUPS
    );
    effect_visual_groups = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_EFFECT_VISUAL_GROUPS
    );
    effect_visual_objects = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_EFFECT_VISUAL_OBJECTS
    );
    effect_visual_tasks = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_EFFECT_VISUAL_TASKS
    );
    effect_visual_textures = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_EFFECT_VISUAL_TEXTURES
    );
    effect_visual_pixels = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_EFFECT_VISUAL_PIXELS
    );
    effect_visual_alpha = pal3_pack_find_section(
        &combat->pack, PAL3_SECTION_COMBAT_EFFECT_VISUAL_ALPHA
    );
    if (!info_section || !actors || !strings || !skills || !items ||
        !formation || !level_experience || !effects || !effect_sfx ||
        !effect_groups || !effect_visual_groups ||
        !effect_visual_objects || !effect_visual_tasks ||
        !effect_visual_textures || !effect_visual_pixels ||
        !effect_visual_alpha ||
        info_section->count != 1u ||
        info_section->stride != sizeof(pal3_combat_info_disk_t) ||
        info_section->size != sizeof(pal3_combat_info_disk_t) ||
        actors->stride != sizeof(pal3_combat_actor_disk_t) ||
        skills->stride != sizeof(pal3_combat_skill_disk_t) ||
        items->stride != sizeof(pal3_game_item_disk_t) ||
        formation->count != 1u ||
        formation->stride !=
            sizeof(pal3_combat_formation_disk_t) ||
        formation->size !=
            sizeof(pal3_combat_formation_disk_t) ||
        level_experience->count != PAL3_COMBAT_LEVEL_COUNT ||
        level_experience->stride != sizeof(u32) ||
        level_experience->size !=
            PAL3_COMBAT_LEVEL_COUNT * sizeof(u32) ||
        effects->stride != sizeof(pal3_combat_effect_disk_t) ||
        effects->size !=
            effects->count * sizeof(pal3_combat_effect_disk_t) ||
        effect_sfx->stride !=
            sizeof(pal3_combat_effect_sfx_disk_t) ||
        effect_sfx->size != effect_sfx->count *
            sizeof(pal3_combat_effect_sfx_disk_t) ||
        effect_groups->stride !=
            sizeof(pal3_combat_effect_group_disk_t) ||
        effect_groups->size != effect_groups->count *
            sizeof(pal3_combat_effect_group_disk_t) ||
        effect_visual_groups->stride !=
            sizeof(pal3_combat_effect_visual_group_disk_t) ||
        effect_visual_groups->size != effect_visual_groups->count *
            sizeof(pal3_combat_effect_visual_group_disk_t) ||
        effect_visual_objects->stride !=
            sizeof(pal3_combat_effect_visual_object_disk_t) ||
        effect_visual_objects->size != effect_visual_objects->count *
            sizeof(pal3_combat_effect_visual_object_disk_t) ||
        effect_visual_tasks->stride !=
            sizeof(pal3_combat_effect_visual_task_disk_t) ||
        effect_visual_tasks->size != effect_visual_tasks->count *
            sizeof(pal3_combat_effect_visual_task_disk_t) ||
        effect_visual_textures->stride !=
            sizeof(pal3_combat_effect_visual_texture_disk_t) ||
        effect_visual_textures->size != effect_visual_textures->count *
            sizeof(pal3_combat_effect_visual_texture_disk_t) ||
        effect_visual_pixels->stride != sizeof(u16) ||
        effect_visual_pixels->size != effect_visual_pixels->count *
            sizeof(u16) ||
        effect_visual_alpha->stride != sizeof(u8) ||
        effect_visual_alpha->size != effect_visual_alpha->count ||
        strings->stride != 1u ||
        strings->count != strings->size)
        return PAL3_ASSET_ERR_CONTENT;
    combat->info = (const pal3_combat_info_disk_t *)(
        combat->pack.data + info_section->offset
    );
    if (combat->info->actor_count == 0u ||
        combat->info->actor_count != actors->count ||
        combat->info->strings_size != strings->size ||
        combat->info->actor_stride !=
            sizeof(pal3_combat_actor_disk_t) ||
        combat->info->reserved != 0u ||
        strings->size == 0u)
        return PAL3_ASSET_ERR_CONTENT;
    combat->actors = (const pal3_combat_actor_disk_t *)(
        combat->pack.data + actors->offset
    );
    combat->skills = (const pal3_combat_skill_disk_t *)(
        combat->pack.data + skills->offset
    );
    combat->items = (const pal3_game_item_disk_t *)(
        combat->pack.data + items->offset
    );
    combat->effects = (const pal3_combat_effect_disk_t *)(
        combat->pack.data + effects->offset
    );
    combat->effect_sfx =
        (const pal3_combat_effect_sfx_disk_t *)(
            combat->pack.data + effect_sfx->offset
        );
    combat->effect_groups =
        (const pal3_combat_effect_group_disk_t *)(
            combat->pack.data + effect_groups->offset
        );
    combat->effect_visual_groups =
        (const pal3_combat_effect_visual_group_disk_t *)(
            combat->pack.data + effect_visual_groups->offset
        );
    combat->effect_visual_objects =
        (const pal3_combat_effect_visual_object_disk_t *)(
            combat->pack.data + effect_visual_objects->offset
        );
    combat->effect_visual_tasks =
        (const pal3_combat_effect_visual_task_disk_t *)(
            combat->pack.data + effect_visual_tasks->offset
        );
    combat->effect_visual_textures =
        (const pal3_combat_effect_visual_texture_disk_t *)(
            combat->pack.data + effect_visual_textures->offset
        );
    combat->effect_visual_pixels = (const u16 *)(
        combat->pack.data + effect_visual_pixels->offset
    );
    combat->effect_visual_alpha = (const u8 *)(
        combat->pack.data + effect_visual_alpha->offset
    );
    combat->formation =
        (const pal3_combat_formation_disk_t *)(
            combat->pack.data + formation->offset
        );
    combat->level_experience = (const u32 *)(
        combat->pack.data + level_experience->offset
    );
    combat->strings = (const char *)(
        combat->pack.data + strings->offset
    );
    combat->actor_count = actors->count;
    combat->skill_count = skills->count;
    combat->item_count = items->count;
    combat->effect_count = effects->count;
    combat->effect_sfx_count = effect_sfx->count;
    combat->effect_group_count = effect_groups->count;
    combat->effect_visual_group_count = effect_visual_groups->count;
    combat->effect_visual_object_count = effect_visual_objects->count;
    combat->effect_visual_task_count = effect_visual_tasks->count;
    combat->effect_visual_texture_count = effect_visual_textures->count;
    combat->effect_visual_pixel_count = effect_visual_pixels->count;
    combat->effect_visual_alpha_size = effect_visual_alpha->count;
    combat->level_count = level_experience->count;
    combat->strings_size = strings->size;
    if (combat->strings[0] != '\0')
        return PAL3_ASSET_ERR_CONTENT;
    if (combat->level_experience[0] != 0u)
        return PAL3_ASSET_ERR_CONTENT;
    for (index = 1u; index < combat->level_count; ++index) {
        if (combat->level_experience[index - 1u] >=
            combat->level_experience[index])
            return PAL3_ASSET_ERR_CONTENT;
    }
    if (combat->formation->ally_radius_q16 <= 0 ||
        combat->formation->enemy_radius_q16 <= 0 ||
        combat->formation->scene_element >= 5u ||
        combat->formation->padding[0] != 0u ||
        combat->formation->padding[1] != 0u ||
        combat->formation->padding[2] != 0u)
        return PAL3_ASSET_ERR_CONTENT;
    for (index = 0u;
         index < PAL3_COMBAT_FORMATION_POSITION_COUNT;
         ++index) {
        const pal3_combat_position_disk_t *ally =
            &combat->formation->ally[index];
        const pal3_combat_position_disk_t *enemy =
            &combat->formation->enemy[index];
        const s32 limit = 4096 * 65536;
        if (ally->x_q16 < -limit || ally->x_q16 > limit ||
            ally->z_q16 < -limit || ally->z_q16 > limit ||
            enemy->x_q16 < -limit || enemy->x_q16 > limit ||
            enemy->z_q16 < -limit || enemy->z_q16 > limit)
            return PAL3_ASSET_ERR_CONTENT;
    }
    for (index = 0u; index < combat->actor_count; ++index) {
        const pal3_combat_actor_disk_t *actor =
            &combat->actors[index];
        u32 state_index;
        if (actor->actor_id == 0u ||
            (index != 0u &&
             actor[-1].actor_id >= actor->actor_id) ||
            actor->padding_2 != 0u ||
            actor->stealable_money_amount < 0 ||
            actor->stealable_item_count < 0 ||
            !pal3_combat_string_valid(
                combat, actor->model_offset
            ) ||
            !pal3_combat_string_valid(
                combat, actor->name_offset
            ) ||
            !pal3_combat_string_valid(
                combat, actor->icon_offset
            ))
            return PAL3_ASSET_ERR_CONTENT;
        for (state_index = 0u; state_index < 31u; ++state_index) {
            if (actor->combat_state_impact_types[state_index] > 2u)
                return PAL3_ASSET_ERR_CONTENT;
        }
    }
    for (index = 0u; index < combat->skill_count; ++index) {
        const pal3_combat_skill_disk_t *skill =
            &combat->skills[index];
        if (skill->skill_id == 0u ||
            (index != 0u &&
             skill[-1].skill_id >= skill->skill_id) ||
            skill->skill_type > 4u ||
            skill->target_range > 6u ||
            skill->padding_0[0] != 0u ||
            skill->padding_0[1] != 0u ||
            skill->padding_1 != 0u ||
            skill->padding_2[0] != 0u ||
            skill->padding_2[1] != 0u ||
            skill->padding_2[2] != 0u ||
            !pal3_combat_string_valid(
                combat, skill->name_offset
            ))
            return PAL3_ASSET_ERR_CONTENT;
    }
    for (index = 0u; index < combat->item_count; ++index) {
        const pal3_game_item_disk_t *item =
            &combat->items[index];
        if (item->item_id == 0u ||
            (index != 0u &&
             item[-1].item_id >= item->item_id) ||
            item->item_type > 12u ||
            item->target_range > 6u ||
            item->place_of_use > 3u ||
            item->padding_0 != 0u ||
            item->padding_1 != 0u ||
            item->padding_2[0] != 0u ||
            item->padding_2[1] != 0u ||
            item->padding_3[0] != 0u ||
            item->padding_3[1] != 0u ||
            item->padding_3[2] != 0u ||
            item->padding_3[3] != 0u ||
            !pal3_combat_string_valid(
                combat, item->name_offset
            ))
            return PAL3_ASSET_ERR_CONTENT;
    }
    for (index = 0u; index < combat->effect_count; ++index) {
        const pal3_combat_effect_disk_t *effect =
            &combat->effects[index];
        u32 group;
        if (effect->action_id == 0u ||
            (index != 0u &&
             effect[-1].action_id >= effect->action_id))
            return PAL3_ASSET_ERR_CONTENT;
        for (group = 0u; group < 2u; ++group) {
            if ((effect->flags[group] & ~0x0fu) != 0u ||
                (effect->effect_ids[group] == 0xffffu &&
                 (effect->flags[group] != 0u ||
                  effect->wait_q4[group] != 0u ||
                  effect->duration_q4[group] != 0u)))
                return PAL3_ASSET_ERR_CONTENT;
        }
    }
    for (index = 0u; index < combat->effect_sfx_count; ++index) {
        const pal3_combat_effect_sfx_disk_t *sfx =
            &combat->effect_sfx[index];
        if ((index != 0u &&
             sfx[-1].effect_group_id >= sfx->effect_group_id) ||
            !pal3_combat_string_valid(combat, sfx->name_offset))
            return PAL3_ASSET_ERR_CONTENT;
    }
    for (index = 0u; index < combat->effect_group_count; ++index) {
        const pal3_combat_effect_group_disk_t *group =
            &combat->effect_groups[index];
        if ((index != 0u &&
             group[-1].effect_group_id >= group->effect_group_id) ||
            group->duration_ticks == 0u ||
            group->object_count == 0u ||
            group->object_count > 16u ||
            group->task_count == 0u)
            return PAL3_ASSET_ERR_CONTENT;
    }
    {
        u32 next_object = 0u;
        for (index = 0u;
             index < combat->effect_visual_group_count;
             ++index) {
            const pal3_combat_effect_visual_group_disk_t *group =
                &combat->effect_visual_groups[index];
            if ((index != 0u &&
                 group[-1].effect_group_id >= group->effect_group_id) ||
                group->object_count == 0u ||
                group->first_object != next_object ||
                group->object_count >
                    combat->effect_visual_object_count - next_object)
                return PAL3_ASSET_ERR_CONTENT;
            next_object += group->object_count;
        }
        if (next_object != combat->effect_visual_object_count)
            return PAL3_ASSET_ERR_CONTENT;
    }
    {
        u32 next_task = 0u;
        for (index = 0u;
             index < combat->effect_visual_object_count;
             ++index) {
            const pal3_combat_effect_visual_object_disk_t *object =
                &combat->effect_visual_objects[index];
            if (object->texture_index >=
                    combat->effect_visual_texture_count ||
                object->size == 0u || object->flags != 1u ||
                object->task_count == 0u || object->reserved != 0u ||
                object->first_task != next_task ||
                object->task_count >
                    combat->effect_visual_task_count - next_task)
                return PAL3_ASSET_ERR_CONTENT;
            next_task += object->task_count;
        }
        if (next_task != combat->effect_visual_task_count)
            return PAL3_ASSET_ERR_CONTENT;
    }
    for (index = 0u;
         index < combat->effect_visual_task_count;
         ++index) {
        if (combat->effect_visual_tasks[index].duration_ticks == 0u)
            return PAL3_ASSET_ERR_CONTENT;
    }
    {
        u32 next_pixel = 0u;
        u32 next_alpha = 0u;
        for (index = 0u;
             index < combat->effect_visual_texture_count;
             ++index) {
            const pal3_combat_effect_visual_texture_disk_t *texture =
                &combat->effect_visual_textures[index];
            u32 pixel_count;
            if (texture->width == 0u || texture->width > 64u ||
                texture->height == 0u || texture->height > 64u ||
                texture->alpha_row_stride != texture->width ||
                texture->reserved != 0u ||
                texture->first_pixel != next_pixel ||
                texture->first_alpha != next_alpha)
                return PAL3_ASSET_ERR_CONTENT;
            pixel_count = (u32)texture->width * texture->height;
            if (pixel_count > combat->effect_visual_pixel_count -
                    next_pixel ||
                pixel_count > combat->effect_visual_alpha_size -
                    next_alpha)
                return PAL3_ASSET_ERR_CONTENT;
            next_pixel += pixel_count;
            next_alpha += pixel_count;
        }
        if (next_pixel != combat->effect_visual_pixel_count ||
            next_alpha != combat->effect_visual_alpha_size)
            return PAL3_ASSET_ERR_CONTENT;
    }
    return PAL3_ASSET_OK;
}

#include "pal3_combat_deferred.inc"

static u16 pal3_asset_scene_role_actor_id(
    const pal3_scene_asset_t *scene,
    const pal3_scn_role_disk_t *role
)
{
    const char *name;
    u32 value = 0u;
    u32 count = 0u;
    if (!scene || !role ||
        role->name_offset >= scene->scn_strings_size)
        return 0u;
    name = scene->scn_strings + role->name_offset;
    if ((name[0] == 'b' || name[0] == 'B') &&
        name[1] >= '0' && name[1] <= '9' &&
        name[2] >= '0' && name[2] <= '9' &&
        name[3] == '\0') {
        return (u16)(
            0xb000u +
            (u16)(name[1] - '0') * 10u +
            (u16)(name[2] - '0')
        );
    }
    while (*name >= '0' && *name <= '9' && count < 5u) {
        value = value * 10u + (u32)(*name - '0');
        ++name;
        ++count;
    }
    return count != 0u && value <= 0xffffu ? (u16)value : 0u;
}

static const char *pal3_asset_default_actor_action(u16 actor_id)
{
    if (actor_id == 101u || actor_id == 102u ||
        actor_id == 104u || actor_id == 105u ||
        actor_id == 107u || actor_id == 109u)
        return "J01";
    if (actor_id == 106u)
        return "Z04";
    if (actor_id == 108u)
        return "C01";
    if (actor_id == 110u)
        return "J02";
    if (actor_id == 259u)
        return "Z2";
    if (actor_id == 289u)
        return "30";
    return "Z1";
}

static void pal3_asset_bundle_pin_scene_actor_clip(
    pal3_asset_bundle_t *bundle, u16 actor_id, const char *action
);

static pal3_asset_result_t pal3_asset_bundle_load_scene_actors(
    pal3_asset_bundle_t *bundle,
    const pal3_scene_asset_t *scene
)
{
    u32 role_index;
    u32 loaded = 0u;
    u32 missing = 0u;
    if (!bundle || !scene)
        return PAL3_ASSET_ERR_LAYOUT;
    for (role_index = 0u;
         role_index < scene->role_count;
         ++role_index) {
        const pal3_scn_role_disk_t *role =
            &scene->roles[role_index];
        const char *default_action;
        const char *scene_action;
        u16 actor_id =
            pal3_asset_scene_role_actor_id(scene, role);
        pal3_asset_result_t result;
        if (actor_id == 0u || role->flag_0x54 == 0u)
            continue;
        default_action = pal3_asset_default_actor_action(actor_id);
        result = pal3_asset_bundle_load_actor_clip(
            bundle, actor_id, default_action
        );
        if (result == PAL3_ASSET_ERR_OPEN) {
            ++missing;
        } else if (result != PAL3_ASSET_OK) {
            return result;
        } else {
            pal3_asset_bundle_pin_scene_actor_clip(
                bundle, actor_id, default_action
            );
            ++loaded;
        }
        if (role->action_offset >= scene->scn_strings_size)
            return PAL3_ASSET_ERR_CONTENT;
        scene_action = scene->scn_strings + role->action_offset;
        if (scene_action[0] == '\0' ||
            pal3_actor_action_equal(
                scene_action, default_action
            ))
            continue;
        result = pal3_asset_bundle_load_actor_clip(
            bundle, actor_id, scene_action
        );
        if (result == PAL3_ASSET_ERR_OPEN) {
            ++missing;
        } else if (result != PAL3_ASSET_OK) {
            return result;
        } else {
            pal3_asset_bundle_pin_scene_actor_clip(
                bundle, actor_id, scene_action
            );
            ++loaded;
        }
    }
    (void)loaded;
    (void)missing;
    return PAL3_ASSET_OK;
}

pal3_asset_result_t pal3_asset_bundle_load_title(pal3_asset_bundle_t *bundle)
{
    pal3_asset_result_t result;
    if (!bundle)
        return PAL3_ASSET_ERR_LAYOUT;
    pal3_resource_bundle_cache_close_all();
#ifdef H1PAL3_NATIVE
    /* Choose one installation for its entire lifetime. An incomplete SD copy
       must not mix a B manifest with A scenes, movies or performance slices. */
    g_resource_drive = 0;
#endif
    bda_memset(bundle, 0, sizeof(*bundle));
    bundle->script = &bundle->script_slots[0];
    bundle->script_slot_used[0] = 1u;
    result = pal3_pack_load(
        &bundle->manifest.pack, "A:\\PAL3\\manifest.p3m",
        PAL3_MAGIC_MANIFEST
    );
    if (result != PAL3_ASSET_OK)
        goto fail;
    result = pal3_manifest_bind(&bundle->manifest);
    if (result != PAL3_ASSET_OK)
        goto fail;
    result = pal3_pack_load(
        &bundle->font.pack, "A:\\PAL3\\ui\\PAL3.p3f",
        PAL3_MAGIC_FONT
    );
    if (result != PAL3_ASSET_OK)
        goto fail;
    result = pal3_font_bind(&bundle->font);
    if (result != PAL3_ASSET_OK)
        goto fail;
    return PAL3_ASSET_OK;

fail:
    pal3_asset_bundle_unload(bundle);
    return result;
}

/* Title startup owns only the manifest/font. Gameplay is prepared once on
 * selection; returning home retains its catalog without rereading it. */
pal3_asset_result_t pal3_asset_bundle_prepare_gameplay(pal3_asset_bundle_t *bundle)
{
    pal3_asset_result_t result;
    u32 manifest_index;
    if (!bundle || !bundle->manifest.pack.data || !bundle->font.info)
        return PAL3_ASSET_ERR_LAYOUT;
    if (bundle->scene.info && bundle->actor.info && bundle->combat.pack.data)
        return PAL3_ASSET_OK;
    result = pal3_pack_load(
        &bundle->scene.pack, "A:\\PAL3\\scene\\M01_1.p3s",
        PAL3_MAGIC_SCENE
    );
    if (result != PAL3_ASSET_OK)
        goto fail;
    result = pal3_scene_bind(&bundle->scene);
    if (result != PAL3_ASSET_OK)
        goto fail;
    result = pal3_pack_load(
        &bundle->actor.pack, "A:\\PAL3\\role\\101_J01.p3a",
        PAL3_MAGIC_ACTOR
    );
    if (result != PAL3_ASSET_OK)
        goto fail;
    result = pal3_actor_bind(&bundle->actor);
    if (result != PAL3_ASSET_OK)
        goto fail;
    result = pal3_actor_share_texture(bundle, &bundle->actor);
    if (result != PAL3_ASSET_OK)
        goto fail;
    result = pal3_pack_load(
        &bundle->script->pack, "A:\\PAL3\\script\\M01.p3c",
        PAL3_MAGIC_SCRIPT
    );
    if (result != PAL3_ASSET_OK)
        goto fail;
    result = pal3_script_bind(bundle->script);
    if (result != PAL3_ASSET_OK)
        goto fail;
    result = pal3_pack_load(
        &bundle->combat.pack, "A:\\PAL3\\combat\\PAL3.p3b",
        PAL3_MAGIC_COMBAT
    );
    if (result != PAL3_ASSET_OK)
        goto fail;
    result = pal3_combat_bind(&bundle->combat);
    if (result != PAL3_ASSET_OK)
        goto fail;
#if PAL3_DEFER_COMBO_DATA
    /* Compaction is optional; a failed allocation retains the validated full pack. */
    (void)pal3_asset_bundle_compact_combat(bundle);
#endif
    for (manifest_index = 0u;
         manifest_index < bundle->manifest.entry_count;
         ++manifest_index) {
        const pal3_manifest_entry_disk_t *entry =
            &bundle->manifest.entries[manifest_index];
        if (entry->kind != PAL3_MANIFEST_ENTRY_ACTOR ||
            (entry->flags &
             PAL3_MANIFEST_ACTOR_FLAG_PRELOAD) == 0u)
            continue;
        result = pal3_asset_bundle_load_actor_clip(
            bundle,
            (u16)entry->actor_id,
            bundle->manifest.strings + entry->action_offset
        );
        if (result != PAL3_ASSET_OK)
            goto fail;
    }
    result = pal3_asset_bundle_load_scene_actors(
        bundle, &bundle->scene
    );
    if (result != PAL3_ASSET_OK)
        goto fail;
    bundle->current_scene[0] = 'M';
    bundle->current_scene[1] = '0';
    bundle->current_scene[2] = '1';
    bundle->current_scene[3] = '\0';
    bundle->current_subscene[0] = '1';
    bundle->current_subscene[1] = '\0';
    return PAL3_ASSET_OK;

fail:
    pal3_asset_bundle_unload(bundle);
    return result;
}

pal3_asset_result_t pal3_asset_bundle_load(pal3_asset_bundle_t *bundle)
{
    pal3_asset_result_t result = pal3_asset_bundle_load_title(bundle);
    return result == PAL3_ASSET_OK
        ? pal3_asset_bundle_prepare_gameplay(bundle) : result;
}

static const char *pal3_manifest_entry_action(
    const pal3_asset_bundle_t *bundle,
    const pal3_manifest_entry_disk_t *entry
)
{
    if (!bundle || !entry ||
        entry->kind != PAL3_MANIFEST_ENTRY_ACTOR)
        return 0;
    return bundle->manifest.strings + entry->action_offset;
}

static int pal3_manifest_entry_is_main_actor(
    const pal3_asset_bundle_t *bundle,
    const pal3_manifest_entry_disk_t *entry
)
{
    return entry && entry->actor_id == 101u &&
        pal3_actor_action_equal(
            pal3_manifest_entry_action(bundle, entry), "J01"
        );
}

static int pal3_manifest_entry_path(
    const pal3_asset_bundle_t *bundle,
    const pal3_manifest_entry_disk_t *entry,
    char path[PAL3_MANIFEST_PATH_CAPACITY]
)
{
    static const char prefix[] = "A:\\PAL3\\";
    const char *relative;
    u32 output = 0u;
    u32 index;
    if (!bundle || !entry || !path ||
        entry->path_length + sizeof(prefix) >
            PAL3_MANIFEST_PATH_CAPACITY)
        return 0;
    relative = bundle->manifest.strings + entry->path_offset;
    for (index = 0u; prefix[index] != '\0'; ++index)
        path[output++] = prefix[index];
    for (index = 0u; index < entry->path_length; ++index) {
        char value = relative[index];
        path[output++] = value == '/' ? '\\' : value;
    }
    path[output] = '\0';
    return 1;
}

pal3_asset_result_t pal3_asset_load_font(pal3_font_asset_t *font,const char *path)
{
    pal3_font_asset_t replacement;
    pal3_asset_result_t result;
    if (!font || !path) return PAL3_ASSET_ERR_LAYOUT;
    bda_memset(&replacement,0,sizeof(replacement));
    result=pal3_pack_load(&replacement.pack,path,PAL3_MAGIC_FONT);
    if (result!=PAL3_ASSET_OK) return result;
    result=pal3_font_bind(&replacement);
    if (result!=PAL3_ASSET_OK) {pal3_pack_unload(&replacement.pack);return result;}
    pal3_asset_unload_font(font);*font=replacement;return PAL3_ASSET_OK;
}

void pal3_asset_unload_font(pal3_font_asset_t *font)
{
    if (!font) return;
    pal3_pack_unload(&font->pack);bda_memset(font,0,sizeof(*font));
}

pal3_asset_result_t pal3_asset_load_image(
    const pal3_asset_bundle_t *bundle, pal3_image_asset_t *image,
    const char *relative_path
)
{
    u32 index;
    char path[PAL3_MANIFEST_PATH_CAPACITY];
    pal3_asset_result_t result;
    pal3_image_asset_t replacement;
    if (!bundle || !image || !relative_path)
        return PAL3_ASSET_ERR_LAYOUT;
    for (index = 0u; index < bundle->manifest.entry_count; ++index) {
        const pal3_manifest_entry_disk_t *entry = &bundle->manifest.entries[index];
        if (entry->kind != PAL3_MANIFEST_ENTRY_IMAGE ||
            !pal3_actor_action_equal(
                bundle->manifest.strings + entry->path_offset, relative_path))
            continue;
        if (!pal3_manifest_entry_path(bundle, entry, path))
            return PAL3_ASSET_ERR_CONTENT;
        bda_memset(&replacement, 0, sizeof(replacement));
        result = pal3_pack_load(&replacement.pack, path, PAL3_MAGIC_IMAGE);
        if (result != PAL3_ASSET_OK)
            return result;
        result = replacement.pack.size == entry->file_size
            ? pal3_image_bind(&replacement) : PAL3_ASSET_ERR_CONTENT;
        if (result != PAL3_ASSET_OK) {
            pal3_pack_unload(&replacement.pack);
            return result;
        }
        pal3_asset_unload_image(image);
        *image = replacement;
        return PAL3_ASSET_OK;
    }
    return PAL3_ASSET_ERR_OPEN;
}

void pal3_asset_unload_image(pal3_image_asset_t *image)
{
    if (!image) return;
    pal3_pack_unload(&image->pack);
    bda_memset(image, 0, sizeof(*image));
}

static u32 pal3_actor_clip_cache_find(
    const pal3_asset_bundle_t *bundle,
    const pal3_manifest_entry_disk_t *entry
)
{
    u32 index;
    for (index = 0u;
         index < PAL3_ACTOR_CLIP_CACHE_CAPACITY;
         ++index) {
        if (bundle->actor_clip_entries[index] == entry)
            return index;
    }
    return PAL3_ACTOR_CLIP_CACHE_CAPACITY;
}

static u32 pal3_actor_clip_cache_free(
    const pal3_asset_bundle_t *bundle
)
{
    u32 index;
    for (index = 0u;
         index < PAL3_ACTOR_CLIP_CACHE_CAPACITY;
         ++index) {
        if (!bundle->actor_clip_entries[index])
            return index;
    }
    return PAL3_ACTOR_CLIP_CACHE_CAPACITY;
}

static const pal3_manifest_entry_disk_t *
pal3_manifest_find_actor_entry(
    const pal3_asset_bundle_t *bundle,
    u16 actor_id,
    const char *action
)
{
    u32 index;
    if (!bundle || actor_id == 0u || !action)
        return 0;
    for (index = 0u;
         index < bundle->manifest.entry_count;
         ++index) {
        const pal3_manifest_entry_disk_t *entry =
            &bundle->manifest.entries[index];
        if (entry->kind == PAL3_MANIFEST_ENTRY_ACTOR &&
            entry->actor_id == actor_id &&
            pal3_actor_action_equal(
                pal3_manifest_entry_action(bundle, entry),
                action
            ))
            return entry;
    }
    return 0;
}

#if PAL3_ACTOR_LOD
#define PAL3_SECTION_ACTOR_LOD 0x00030006u
#define PAL3_ACTOR_LOD_META_SIZE 96u

void pal3_asset_actor_lod_bounds(const pal3_actor_asset_t *actor,s32 low[3],s32 high[3])
{
    for(u32 k=0u;k<3u;++k){low[k]=actor->lod_low[k];high[k]=actor->lod_high[k];}
}

int pal3_asset_actor_lod_replace(pal3_asset_bundle_t *bundle,u32 slot,u8 level)
{
    pal3_actor_asset_t replacement,*old;
    const pal3_manifest_entry_disk_t *entry;
    const pal3_pack_section_t *section;
    char path[PAL3_MANIFEST_PATH_CAPACITY],lod_path[PAL3_MANIFEST_PATH_CAPACITY];
    pal3_asset_result_t result;
    u32 old_size;
    if(!bundle || slot>=PAL3_ACTOR_CLIP_CACHE_CAPACITY || level>2u)return 0;
    old=&bundle->actor_clip_cache[slot];entry=bundle->actor_clip_entries[slot];
    if(!entry || !old->info || old->lod_level==level || (level && (old->lod_unavailable&(1u<<level))))return 0;
    if(!pal3_manifest_entry_path(bundle,entry,path))return 0;
    if(level) {
        u32 i;
        for(i=0u;i<8u;++i)lod_path[i]=path[i];
        lod_path[8]='l';lod_path[9]='o';lod_path[10]='d';lod_path[11]=(char)('0'+level);lod_path[12]='\\';
        for(i=8u;path[i] && i+5u+1u<sizeof(lod_path);++i)lod_path[i+5u]=path[i];
        if(path[i])return 0;
        lod_path[i+5u]='\0';
    }
    bda_memset(&replacement,0,sizeof(replacement));
    result=pal3_pack_load(&replacement.pack,level?lod_path:path,PAL3_MAGIC_ACTOR);
    if(result!=PAL3_ASSET_OK) {
        /* Missing/corrupt assets stay disabled until the scene reloads.
         * Transient allocation failures retain a retryable valid old clip. */
        if(result==PAL3_ASSET_ERR_MEMORY)old->lod_retry_frames=30u;
        else if(level)old->lod_unavailable|=(u8)(1u<<level);
        ++bundle->actor_lod_failures;return 0;
    }
    if(pal3_actor_bind(&replacement)!=PAL3_ASSET_OK)goto invalid;
    if(replacement.duration_ticks!=old->duration_ticks ||
        replacement.info->frame_count!=old->info->frame_count)goto invalid;
    if(level) {
        const u8 *meta;
        section=pal3_pack_find_section(&replacement.pack,PAL3_SECTION_ACTOR_LOD);
        if(!section || section->count!=1u || section->stride!=PAL3_ACTOR_LOD_META_SIZE ||
            section->size!=PAL3_ACTOR_LOD_META_SIZE)goto invalid;
        meta=replacement.pack.data+section->offset;
        if(pal3_read_u32_le(meta)!=1u || pal3_read_u32_le(meta+4u)!=level ||
            pal3_read_u32_le(meta+8u)!=entry->file_size ||
            pal3_read_u32_le(meta+12u)!=entry->actor_vertex_count ||
            pal3_read_u32_le(meta+16u)!=replacement.info->frame_count ||
            pal3_read_u32_le(meta+20u)<replacement.info->triangle_count ||
            pal3_read_u32_le(meta+24u)<replacement.info->texture_width ||
            pal3_read_u32_le(meta+28u)<replacement.info->texture_height ||
            pal3_read_u32_le(meta+32u)!=replacement.info->texture_count ||
            replacement.info->vertex_count>entry->actor_vertex_count)goto invalid;
        for(u32 i=0u;i<32u;++i)if(meta[64u+i]!=entry->sha256[i])goto invalid;
        /* Source bounds prevent the LOD itself from changing its threshold. */
        for(u32 k=0u;k<3u;++k) {
            s32 lo=(s32)pal3_read_u32_le(meta+40u+k*4u);
            s32 hi=(s32)pal3_read_u32_le(meta+52u+k*4u);
            if(lo<-32768 || hi>32767 || lo>hi || lo!=old->lod_low[k] || hi!=old->lod_high[k])goto invalid;
            replacement.lod_low[k]=(s16)lo;replacement.lod_high[k]=(s16)hi;
        }
    } else if(replacement.pack.size!=entry->file_size ||
              replacement.info->vertex_count!=entry->actor_vertex_count)goto invalid;
#ifdef H1PAL3_NATIVE
    if(level>old->lod_level) {
        u32 texture_bytes=replacement.info->texture_width*replacement.info->texture_height*2u*replacement.info->texture_count;
        u32 old_texture_bytes=old->info->texture_width*old->info->texture_height*2u*old->info->texture_count;
        /* Tiny original meshes/atlases can already be cheaper than an LOD
         * plus its validation metadata. Keep those originals resident. */
        if(replacement.pack.size-texture_bytes>=old->pack.size && texture_bytes>=old_texture_bytes) {
            pal3_actor_unload(&replacement);old->lod_unavailable|=(u8)(1u<<level);return 0;
        }
    }
#endif
    result=pal3_actor_share_texture(bundle,&replacement);
    if(result!=PAL3_ASSET_OK) {
        pal3_actor_unload(&replacement);old->lod_retry_frames=30u;++bundle->actor_lod_failures;return 0;
    }
    old_size=old->pack.size;
    /* Atomic commit: renderer never observes an empty or half-loaded actor.
     * Shared full-resolution textures free on their final clip reference. */
    pal3_actor_unload(old);
    replacement.lod_level=level;
    replacement.lod_unavailable=old->lod_unavailable;
    *old=replacement;
    ++bundle->actor_lod_swaps;
    if(level && old_size>replacement.pack.size)bundle->actor_lod_saved_bytes+=old_size-replacement.pack.size;
    return 1;
invalid:
    pal3_actor_unload(&replacement);
    if(level)old->lod_unavailable|=(u8)(1u<<level);
    ++bundle->actor_lod_failures;return 0;
}
#endif

static pal3_asset_result_t pal3_asset_bundle_load_actor_entry(
    pal3_asset_bundle_t *bundle,
    const pal3_manifest_entry_disk_t *entry
)
{
    pal3_actor_asset_t replacement;
    pal3_asset_result_t result;
    char path[PAL3_MANIFEST_PATH_CAPACITY];
    u32 slot;
    if (!bundle || !entry ||
        entry->kind != PAL3_MANIFEST_ENTRY_ACTOR)
        return PAL3_ASSET_ERR_LAYOUT;
    if (pal3_manifest_entry_is_main_actor(bundle, entry) ||
        pal3_actor_clip_cache_find(bundle, entry) <
            PAL3_ACTOR_CLIP_CACHE_CAPACITY)
        return PAL3_ASSET_OK;
    slot = pal3_actor_clip_cache_free(bundle);
    if (slot == PAL3_ACTOR_CLIP_CACHE_CAPACITY)
        return PAL3_ASSET_ERR_MEMORY;
    if (!pal3_manifest_entry_path(bundle, entry, path))
        return PAL3_ASSET_ERR_CONTENT;
    bda_memset(&replacement, 0, sizeof(replacement));
    result = pal3_pack_load(
        &replacement.pack, path, PAL3_MAGIC_ACTOR
    );
    if (result != PAL3_ASSET_OK)
        return result;
    if (replacement.pack.size != entry->file_size) {
        pal3_pack_unload(&replacement.pack);
        return PAL3_ASSET_ERR_CONTENT;
    }
    result = pal3_actor_bind(&replacement);
    if (result != PAL3_ASSET_OK) {
        pal3_pack_unload(&replacement.pack);
        return result;
    }
    if (replacement.info->vertex_count !=
        entry->actor_vertex_count) {
        pal3_pack_unload(&replacement.pack);
        return PAL3_ASSET_ERR_CONTENT;
    }
    result = pal3_actor_share_texture(bundle, &replacement);
    if (result != PAL3_ASSET_OK) {
        pal3_actor_unload(&replacement);
        return result;
    }
    bundle->actor_clip_cache[slot] = replacement;
    bundle->actor_clip_entries[slot] = entry;
    bundle->actor_clip_pinned[slot] = (u8)(
        (entry->flags &
         PAL3_MANIFEST_ACTOR_FLAG_PRELOAD) != 0u
            ? PAL3_ACTOR_CLIP_PIN_PRELOAD
            : PAL3_ACTOR_CLIP_PIN_NONE
    );
    return PAL3_ASSET_OK;
}

pal3_asset_result_t pal3_asset_bundle_load_actor_clip(
    pal3_asset_bundle_t *bundle,
    u16 actor_id,
    const char *action
)
{
    const pal3_manifest_entry_disk_t *entry;
    if (!bundle || actor_id == 0u || !action)
        return PAL3_ASSET_ERR_LAYOUT;
    entry = pal3_manifest_find_actor_entry(
        bundle, actor_id, action
    );
    if (!entry)
        return PAL3_ASSET_ERR_OPEN;
    return pal3_asset_bundle_load_actor_entry(bundle, entry);
}

static void pal3_asset_bundle_pin_scene_actor_clip(
    pal3_asset_bundle_t *bundle, u16 actor_id, const char *action
)
{
    const pal3_manifest_entry_disk_t *entry;
    u32 slot;
    if (!bundle || actor_id == 0u || !action)
        return;
    entry = pal3_manifest_find_actor_entry(bundle, actor_id, action);
    if (!entry || pal3_manifest_entry_is_main_actor(bundle, entry))
        return;
    slot = pal3_actor_clip_cache_find(bundle, entry);
    if (slot < PAL3_ACTOR_CLIP_CACHE_CAPACITY &&
        bundle->actor_clip_pinned[slot] == PAL3_ACTOR_CLIP_PIN_NONE)
        bundle->actor_clip_pinned[slot] = PAL3_ACTOR_CLIP_PIN_SCENE;
}

void pal3_asset_bundle_unload_actor_clip(
    pal3_asset_bundle_t *bundle, u16 actor_id, const char *action
)
{
    const pal3_manifest_entry_disk_t *entry;
    u32 slot;
    if (!bundle || actor_id == 0u || !action)
        return;
    entry = pal3_manifest_find_actor_entry(bundle, actor_id, action);
    if (!entry || pal3_manifest_entry_is_main_actor(bundle, entry))
        return;
    slot = pal3_actor_clip_cache_find(bundle, entry);
    if (slot >= PAL3_ACTOR_CLIP_CACHE_CAPACITY ||
        bundle->actor_clip_pinned[slot] != PAL3_ACTOR_CLIP_PIN_NONE)
        return;
    pal3_actor_unload(&bundle->actor_clip_cache[slot]);
    bda_memset(
        &bundle->actor_clip_cache[slot], 0,
        sizeof(bundle->actor_clip_cache[slot])
    );
    bundle->actor_clip_entries[slot] = 0;
    bundle->actor_clip_pinned[slot] = PAL3_ACTOR_CLIP_PIN_NONE;
}

pal3_asset_result_t pal3_asset_bundle_load_actor_clips(
    pal3_asset_bundle_t *bundle, u16 actor_id
)
{
    u8 newly_loaded[PAL3_ACTOR_CLIP_CACHE_CAPACITY];
    pal3_asset_result_t result = PAL3_ASSET_OK;
    u32 index;
    if (!bundle || actor_id == 0u)
        return PAL3_ASSET_ERR_LAYOUT;
    bda_memset(newly_loaded, 0, sizeof(newly_loaded));
    for (index = 0u; index < bundle->manifest.entry_count; ++index) {
        const pal3_manifest_entry_disk_t *entry =
            &bundle->manifest.entries[index];
        u32 slot;
        if (entry->kind != PAL3_MANIFEST_ENTRY_ACTOR ||
            entry->actor_id != actor_id ||
            pal3_manifest_entry_is_main_actor(bundle, entry))
            continue;
        if (pal3_actor_clip_cache_find(bundle, entry) <
            PAL3_ACTOR_CLIP_CACHE_CAPACITY)
            continue;
        result = pal3_asset_bundle_load_actor_entry(
            bundle, entry
        );
        if (result != PAL3_ASSET_OK)
            goto fail;
        slot = pal3_actor_clip_cache_find(bundle, entry);
        if (slot >= PAL3_ACTOR_CLIP_CACHE_CAPACITY) {
            result = PAL3_ASSET_ERR_CONTENT;
            goto fail;
        }
        newly_loaded[slot] = 1u;
    }
    return PAL3_ASSET_OK;

fail:
    for (index = 0u;
         index < PAL3_ACTOR_CLIP_CACHE_CAPACITY;
         ++index) {
        if (!newly_loaded[index])
            continue;
        pal3_actor_unload(&bundle->actor_clip_cache[index]);
        bda_memset(
            &bundle->actor_clip_cache[index], 0,
            sizeof(bundle->actor_clip_cache[index])
        );
        bundle->actor_clip_entries[index] = 0;
        bundle->actor_clip_pinned[index] = 0u;
    }
    return result;
}

static const pal3_manifest_entry_disk_t *
pal3_manifest_find_portrait(
    const pal3_asset_bundle_t *bundle, const char *name
)
{
    static const char prefix[] = "ui/portrait/";
    static const char suffix[] = ".p3i";
    char expected[40];
    u32 output = 0u;
    u32 index;
    if (!bundle || !name)
        return 0;
    for (index = 0u; prefix[index] != '\0'; ++index)
        expected[output++] = prefix[index];
    for (index = 0u; name[index] != '\0'; ++index) {
        char value = name[index];
        if (index + 1u >= PAL3_PORTRAIT_NAME_CAPACITY ||
            !((value >= 'A' && value <= 'Z') ||
              (value >= 'a' && value <= 'z') ||
              (value >= '0' && value <= '9')))
            return 0;
        expected[output++] = value;
    }
    if (index < 4u)
        return 0;
    for (index = 0u; suffix[index] != '\0'; ++index)
        expected[output++] = suffix[index];
    expected[output] = '\0';
    for (index = 0u;
         index < bundle->manifest.entry_count;
         ++index) {
        const pal3_manifest_entry_disk_t *entry =
            &bundle->manifest.entries[index];
        if (entry->kind == PAL3_MANIFEST_ENTRY_IMAGE &&
            entry->path_length == output &&
            pal3_actor_action_equal(
                bundle->manifest.strings + entry->path_offset,
                expected
            ))
            return entry;
    }
    return 0;
}

pal3_asset_result_t pal3_asset_bundle_load_portrait(
    pal3_asset_bundle_t *bundle, const char *name
)
{
    const pal3_manifest_entry_disk_t *entry;
    pal3_image_asset_t replacement;
    pal3_asset_result_t result;
    char path[PAL3_MANIFEST_PATH_CAPACITY];
    u32 slot;
    u32 index;
    if (!bundle || !name)
        return PAL3_ASSET_ERR_LAYOUT;
    if (pal3_asset_find_portrait(bundle, name))
        return PAL3_ASSET_OK;
    entry = pal3_manifest_find_portrait(bundle, name);
    if (!entry)
        return PAL3_ASSET_ERR_OPEN;
    for (slot = 0u;
         slot < PAL3_PORTRAIT_CACHE_CAPACITY;
         ++slot) {
        if (!bundle->portrait_slot_used[slot])
            break;
    }
    if (slot == PAL3_PORTRAIT_CACHE_CAPACITY)
        slot = bundle->portrait_next_slot;
    if (!pal3_manifest_entry_path(bundle, entry, path))
        return PAL3_ASSET_ERR_CONTENT;
    bda_memset(&replacement, 0, sizeof(replacement));
    result = pal3_pack_load(
        &replacement.pack, path, PAL3_MAGIC_IMAGE
    );
    if (result != PAL3_ASSET_OK)
        return result;
    if (replacement.pack.size != entry->file_size) {
        pal3_pack_unload(&replacement.pack);
        return PAL3_ASSET_ERR_CONTENT;
    }
    result = pal3_image_bind(&replacement);
    if (result != PAL3_ASSET_OK) {
        pal3_pack_unload(&replacement.pack);
        return result;
    }
    if (bundle->portrait_slot_used[slot])
        pal3_pack_unload(&bundle->portraits[slot].pack);
    bundle->portraits[slot] = replacement;
    for (index = 0u;
         name[index] != '\0' &&
         index + 1u < PAL3_PORTRAIT_NAME_CAPACITY;
         ++index)
        bundle->portrait_names[slot][index] = name[index];
    bundle->portrait_names[slot][index] = '\0';
    while (++index < PAL3_PORTRAIT_NAME_CAPACITY)
        bundle->portrait_names[slot][index] = '\0';
    bundle->portrait_slot_used[slot] = 1u;
    bundle->portrait_next_slot = (u8)(
        (slot + 1u) % PAL3_PORTRAIT_CACHE_CAPACITY
    );
    return PAL3_ASSET_OK;
}

static void pal3_asset_bundle_unload_dynamic_actor_clips(
    pal3_asset_bundle_t *bundle
)
{
    u32 index;
    if (!bundle)
        return;
    for (index = 0u;
         index < PAL3_ACTOR_CLIP_CACHE_CAPACITY;
         ++index) {
        pal3_actor_asset_t *clip =
            &bundle->actor_clip_cache[index];
        if (!bundle->actor_clip_entries[index] ||
            bundle->actor_clip_pinned[index] ==
                PAL3_ACTOR_CLIP_PIN_PRELOAD)
            continue;
        pal3_actor_unload(clip);
        bda_memset(clip, 0, sizeof(*clip));
        bundle->actor_clip_entries[index] = 0;
        bundle->actor_clip_pinned[index] = PAL3_ACTOR_CLIP_PIN_NONE;
    }
}

static int pal3_text_equal(const char *left, const char *right)
{
    if (!left || !right)
        return 0;
    while (*left && *right) {
        if (*left != *right)
            return 0;
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

static void pal3_asset_copy_scene_name(
    char destination[8], const char *source
)
{
    u32 index = 0u;
    if (!destination)
        return;
    while (source && source[index] != '\0' && index < 7u) {
        destination[index] = source[index];
        ++index;
    }
    destination[index] = '\0';
    while (++index < 8u)
        destination[index] = '\0';
}

static int pal3_asset_path_component_valid(const char *value)
{
    u32 length = 0u;
    if (!value)
        return 0;
    while (value[length] != '\0') {
        char character = value[length];
        if (length >= 7u ||
            !(character == '_' ||
              (character >= 'A' && character <= 'Z') ||
              (character >= 'a' && character <= 'z') ||
              (character >= '0' && character <= '9')))
            return 0;
        ++length;
    }
    return length != 0u;
}

static int pal3_asset_scene_path(
    char path[40],
    const char *scene_name,
    const char *subscene_name
)
{
    static const char prefix[] = "A:\\PAL3\\scene\\";
    static const char suffix[] = ".p3s";
    u32 output = 0u;
    u32 index;
    if (!path ||
        !pal3_asset_path_component_valid(scene_name) ||
        !pal3_asset_path_component_valid(subscene_name))
        return 0;
    for (index = 0u; prefix[index] != '\0'; ++index)
        path[output++] = prefix[index];
    for (index = 0u; scene_name[index] != '\0'; ++index)
        path[output++] = scene_name[index];
    path[output++] = '_';
    for (index = 0u; subscene_name[index] != '\0'; ++index)
        path[output++] = subscene_name[index];
    for (index = 0u; suffix[index] != '\0'; ++index)
        path[output++] = suffix[index];
    path[output] = '\0';
    return 1;
}

static int pal3_asset_script_path(
    char path[40], const char *scene_name
)
{
    static const char prefix[] = "A:\\PAL3\\script\\";
    static const char suffix[] = ".p3c";
    u32 output = 0u;
    u32 index;
    if (!path || !pal3_asset_path_component_valid(scene_name))
        return 0;
    for (index = 0u; prefix[index] != '\0'; ++index)
        path[output++] = prefix[index];
    for (index = 0u; scene_name[index] != '\0'; ++index)
        path[output++] = scene_name[index];
    for (index = 0u; suffix[index] != '\0'; ++index)
        path[output++] = suffix[index];
    path[output] = '\0';
    return 1;
}

pal3_asset_result_t pal3_asset_bundle_load_script(
    pal3_asset_bundle_t *bundle,
    const char *name,
    const pal3_script_asset_t **script
)
{
    pal3_script_asset_t *replacement;
    pal3_asset_result_t result;
    char path[40];
    u32 slot;
    if (!bundle || !name || !script)
        return PAL3_ASSET_ERR_LAYOUT;
    *script = 0;
    if (!pal3_asset_script_path(path, name))
        return PAL3_ASSET_ERR_OPEN;
    for (slot = 0u; slot < PAL3_SCRIPT_SLOT_COUNT; ++slot) {
        if (!bundle->script_slot_used[slot])
            break;
    }
    if (slot == PAL3_SCRIPT_SLOT_COUNT)
        return PAL3_ASSET_ERR_MEMORY;
    replacement = &bundle->script_slots[slot];
    bda_memset(replacement, 0, sizeof(*replacement));
    result = pal3_pack_load(
        &replacement->pack, path, PAL3_MAGIC_SCRIPT
    );
    if (result != PAL3_ASSET_OK)
        return result;
    result = pal3_script_bind(replacement);
    if (result != PAL3_ASSET_OK) {
        pal3_pack_unload(&replacement->pack);
        bda_memset(replacement, 0, sizeof(*replacement));
        return result;
    }
    bundle->script_slot_used[slot] = 1u;
    *script = replacement;
    return PAL3_ASSET_OK;
}

pal3_asset_result_t pal3_asset_bundle_switch_scene(
    pal3_asset_bundle_t *bundle,
    const char *scene_name,
    const char *subscene_name
)
{
    pal3_scene_asset_t replacement;
    pal3_script_asset_t *replacement_script = 0;
    char path[40];
    pal3_asset_result_t result;
    u32 script_slot = PAL3_SCRIPT_SLOT_COUNT;
    u32 index;
    int major_change;
    if (!bundle || !scene_name || !subscene_name)
        return PAL3_ASSET_ERR_LAYOUT;
    if (bundle->combat_scene_loaded)
        return PAL3_ASSET_ERR_CONTENT;
    /*
     * BigMap destinations may intentionally target the current scene and
     * subscene (for example Q03/Q03).  The caller still applies the selected
     * entry point and reruns the scene initializer, so reloading identical
     * immutable packs has no semantic value and would temporarily require a
     * second copy of a large hub on the 9588 heap.
     */
    if (pal3_text_equal(scene_name, bundle->current_scene) &&
        pal3_text_equal(subscene_name, bundle->current_subscene))
        return PAL3_ASSET_OK;
    if (!pal3_asset_scene_path(path, scene_name, subscene_name))
        return PAL3_ASSET_ERR_OPEN;
    major_change =
        !pal3_text_equal(scene_name, bundle->current_scene);
    pal3_asset_bundle_unload_dynamic_actor_clips(bundle);
    /*
     * Scene payloads are immutable and no VM frame points into them.  Release
     * the old map before allocating the replacement so two multi-megabyte
     * hubs never have to coexist under the 8 MiB application heap budget.
     * Script packs remain alive separately for callers that resume after the
     * scene switch.
     */
    pal3_pack_unload(&bundle->scene.pack);
    bda_memset(&bundle->scene, 0, sizeof(bundle->scene));
    bda_memset(&replacement, 0, sizeof(replacement));
    result = pal3_pack_load(
        &replacement.pack, path, PAL3_MAGIC_SCENE
    );
    if (result != PAL3_ASSET_OK)
        return result;
    result = pal3_scene_bind(&replacement);
    if (result != PAL3_ASSET_OK) {
        pal3_pack_unload(&replacement.pack);
        return result;
    }
    if (major_change) {
        char script_path[40];
        for (index = 0u; index < PAL3_SCRIPT_SLOT_COUNT; ++index) {
            if (!bundle->script_slot_used[index]) {
                script_slot = index;
                break;
            }
        }
        if (script_slot == PAL3_SCRIPT_SLOT_COUNT) {
            pal3_pack_unload(&replacement.pack);
            return PAL3_ASSET_ERR_MEMORY;
        }
        if (!pal3_asset_script_path(script_path, scene_name)) {
            pal3_pack_unload(&replacement.pack);
            return PAL3_ASSET_ERR_OPEN;
        }
        replacement_script = &bundle->script_slots[script_slot];
        bda_memset(
            replacement_script, 0, sizeof(*replacement_script)
        );
        result = pal3_pack_load(
            &replacement_script->pack,
            script_path,
            PAL3_MAGIC_SCRIPT
        );
        if (result != PAL3_ASSET_OK) {
            pal3_pack_unload(&replacement.pack);
            return result;
        }
        result = pal3_script_bind(replacement_script);
        if (result != PAL3_ASSET_OK) {
            pal3_pack_unload(&replacement_script->pack);
            bda_memset(
                replacement_script, 0,
                sizeof(*replacement_script)
            );
            pal3_pack_unload(&replacement.pack);
            return result;
        }
    }
    result = pal3_asset_bundle_load_scene_actors(
        bundle, &replacement
    );
    if (result != PAL3_ASSET_OK) {
        if (replacement_script) {
            pal3_pack_unload(&replacement_script->pack);
            bda_memset(
                replacement_script, 0,
                sizeof(*replacement_script)
            );
        }
        pal3_pack_unload(&replacement.pack);
        return result;
    }
    bundle->scene = replacement;
    if (replacement_script) {
        bundle->script_slot_used[script_slot] = 1u;
        bundle->script = replacement_script;
    }
    pal3_asset_copy_scene_name(
        bundle->current_scene, scene_name
    );
    pal3_asset_copy_scene_name(
        bundle->current_subscene, subscene_name
    );
    return PAL3_ASSET_OK;
}

pal3_asset_result_t pal3_asset_bundle_enter_combat_scene(
    pal3_asset_bundle_t *bundle, const char *scene_name
)
{
    static const char prefix[] =
        "A:\\PAL3\\combat\\scene\\";
    static const char suffix[] = ".p3s";
    pal3_scene_asset_t replacement;
    pal3_asset_result_t result;
    char path[48];
    u32 output = 0u;
    u32 index;
    if (!bundle || !scene_name)
        return PAL3_ASSET_ERR_LAYOUT;
    if (bundle->combat_scene_loaded)
#if PAL3_DEFER_COMBO_DATA
        return pal3_asset_bundle_ensure_combat_full(bundle);
#else
        return PAL3_ASSET_OK;
#endif
    if (!pal3_asset_path_component_valid(scene_name))
        return PAL3_ASSET_ERR_OPEN;
    for (index = 0u; prefix[index] != '\0'; ++index)
        path[output++] = prefix[index];
    for (index = 0u; scene_name[index] != '\0'; ++index)
        path[output++] = scene_name[index];
    for (index = 0u; suffix[index] != '\0'; ++index)
        path[output++] = suffix[index];
    path[output] = '\0';
    pal3_asset_bundle_unload_dynamic_actor_clips(bundle);
#if PAL3_DEFER_COMBO_DATA
    /* The caller releases renderer map caches before this boundary. Keep no
     * old field scene alive while restoring the complete original combo pack. */
    pal3_pack_unload(&bundle->scene.pack);
    bda_memset(&bundle->scene,0,sizeof(bundle->scene));
    result=pal3_asset_bundle_ensure_combat_full(bundle);
    if(result!=PAL3_ASSET_OK)return result;
#endif
    bda_memset(&replacement, 0, sizeof(replacement));
    result = pal3_pack_load(
        &replacement.pack, path, PAL3_MAGIC_SCENE
    );
    if (result != PAL3_ASSET_OK)
        return result;
    result = pal3_scene_bind(&replacement);
    if (result != PAL3_ASSET_OK) {
        pal3_pack_unload(&replacement.pack);
        return result;
    }
#if !PAL3_DEFER_COMBO_DATA
    pal3_pack_unload(&bundle->scene.pack);
#endif
    bundle->scene = replacement;
    bundle->combat_scene_loaded = 1u;
    return PAL3_ASSET_OK;
}

pal3_asset_result_t pal3_asset_bundle_exit_combat_scene(
    pal3_asset_bundle_t *bundle
)
{
    pal3_scene_asset_t replacement;
    pal3_asset_result_t result;
    char path[40];
    if (!bundle)
        return PAL3_ASSET_ERR_LAYOUT;
    if (!bundle->combat_scene_loaded)
        return PAL3_ASSET_OK;
    if (!pal3_asset_scene_path(
            path,
            bundle->current_scene,
            bundle->current_subscene
        ))
        return PAL3_ASSET_ERR_OPEN;
    pal3_asset_bundle_unload_dynamic_actor_clips(bundle);
#if PAL3_DEFER_COMBO_DATA
    pal3_pack_unload(&bundle->scene.pack);
    bda_memset(&bundle->scene,0,sizeof(bundle->scene));
    /* Active performance state has been released by combat_end. If compact
     * allocation fails, full data remains valid and field load can still try. */
    (void)pal3_asset_bundle_compact_combat(bundle);
#endif
    bda_memset(&replacement, 0, sizeof(replacement));
    result = pal3_pack_load(
        &replacement.pack, path, PAL3_MAGIC_SCENE
    );
    if (result != PAL3_ASSET_OK)
        return result;
    result = pal3_scene_bind(&replacement);
    if (result != PAL3_ASSET_OK) {
        pal3_pack_unload(&replacement.pack);
        return result;
    }
    result = pal3_asset_bundle_load_scene_actors(
        bundle, &replacement
    );
    if (result != PAL3_ASSET_OK) {
        pal3_pack_unload(&replacement.pack);
        return result;
    }
#if !PAL3_DEFER_COMBO_DATA
    pal3_pack_unload(&bundle->scene.pack);
#endif
    bundle->scene = replacement;
    bundle->combat_scene_loaded = 0u;
    return PAL3_ASSET_OK;
}

static char pal3_asset_ascii_lower(char value)
{
    if (value >= 'A' && value <= 'Z')
        return (char)(value - 'A' + 'a');
    return value;
}

static int pal3_asset_name_equal_folded(
    const char *left, const char *right
)
{
    if (!left || !right)
        return 0;
    while (*left && *right) {
        if (pal3_asset_ascii_lower(*left) !=
            pal3_asset_ascii_lower(*right))
            return 0;
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

static u32 pal3_asset_scene_named_procedure(
    const pal3_asset_bundle_t *bundle, const char *prefix
)
{
    char expected[24];
    u32 output = 0u;
    u32 index;
    if (!bundle || !bundle->script ||
        !bundle->script->constants ||
        !prefix || prefix[0] == '\0' ||
        !pal3_asset_path_component_valid(bundle->current_scene) ||
        !pal3_asset_path_component_valid(bundle->current_subscene))
        return 0u;
    for (index = 0u; prefix[index] != '\0'; ++index) {
        if (output + 1u >= sizeof(expected))
            return 0u;
        expected[output++] = prefix[index];
    }
    for (index = 0u;
         bundle->current_scene[index] != '\0';
         ++index) {
        if (output + 1u >= sizeof(expected))
            return 0u;
        expected[output++] = pal3_asset_ascii_lower(
            bundle->current_scene[index]
        );
    }
    if (output + 1u >= sizeof(expected))
        return 0u;
    expected[output++] = '_';
    for (index = 0u;
         bundle->current_subscene[index] != '\0';
         ++index) {
        if (output + 1u >= sizeof(expected))
            return 0u;
        expected[output++] = pal3_asset_ascii_lower(
            bundle->current_subscene[index]
        );
    }
    expected[output] = '\0';
    for (index = 0u;
         index < bundle->script->procedure_count;
         ++index) {
        const pal3_script_procedure_disk_t *procedure =
            &bundle->script->procedures[index];
        const char *name = (const char *)(
            bundle->script->constants + procedure->name_offset
        );
        if (pal3_asset_name_equal_folded(name, expected))
            return procedure->procedure_id;
    }
    return 0u;
}

u32 pal3_asset_scene_initializer(
    const pal3_asset_bundle_t *bundle
)
{
    return pal3_asset_scene_named_procedure(bundle, "_");
}

u32 pal3_asset_scene_navigation_hint(
    const pal3_asset_bundle_t *bundle
)
{
    return pal3_asset_scene_named_procedure(bundle, "_ylf_");
}

u32 pal3_asset_scene_maze_entrance(
    const pal3_asset_bundle_t *bundle
)
{
    char expected[24] = "T_";
    u32 index;
    u32 length = 2u;
    if (!bundle || !bundle->script || !bundle->script->constants ||
        !pal3_asset_path_component_valid(bundle->current_scene))
        return 0u;
    /* Retail Earth Spirit Orb procedures are T_m01, T_m06, etc. They
     * contain the authored destination, positioning and party reset.
     * Their IDs and destinations must not be inferred from another maze. */
    for (index = 0u; bundle->current_scene[index] != '\0'; ++index) {
        if (length + 1u >= sizeof(expected)) return 0u;
        expected[length++] = bundle->current_scene[index];
    }
    expected[length] = '\0';
    for (index = 0u; index < bundle->script->procedure_count; ++index) {
        const pal3_script_procedure_disk_t *procedure =
            &bundle->script->procedures[index];
        const char *name = (const char *)(
            bundle->script->constants + procedure->name_offset
        );
        if (pal3_asset_name_equal_folded(name, expected))
            return procedure->procedure_id;
    }
    return 0u;
}

void pal3_asset_bundle_collect_scripts(
    pal3_asset_bundle_t *bundle,
    const struct pal3_sce_vm *vm
)
{
    u32 index;
    if (!bundle)
        return;
    for (index = 0u; index < PAL3_SCRIPT_SLOT_COUNT; ++index) {
        pal3_script_asset_t *script =
            &bundle->script_slots[index];
        if (!bundle->script_slot_used[index] ||
            script == bundle->script ||
            pal3_sce_vm_uses_script(vm, script))
            continue;
        pal3_pack_unload(&script->pack);
        bda_memset(script, 0, sizeof(*script));
        bundle->script_slot_used[index] = 0u;
    }
}

void pal3_asset_bundle_unload(pal3_asset_bundle_t *bundle)
{
    u32 clip_index;
    u32 portrait_index;
    u32 script_index;
    if (!bundle)
        return;
    for (clip_index = 0u;
         clip_index < PAL3_ACTOR_CLIP_CACHE_CAPACITY;
         ++clip_index)
        pal3_actor_unload(&bundle->actor_clip_cache[clip_index]);
    for (portrait_index = 0u;
         portrait_index < PAL3_PORTRAIT_CACHE_CAPACITY;
         ++portrait_index)
        pal3_pack_unload(&bundle->portraits[portrait_index].pack);
    pal3_pack_unload(&bundle->combat.pack);
    pal3_pack_unload(&bundle->font.pack);
    for (script_index = 0u;
         script_index < PAL3_SCRIPT_SLOT_COUNT;
         ++script_index) {
        if (bundle->script_slot_used[script_index])
            pal3_pack_unload(
                &bundle->script_slots[script_index].pack
            );
    }
    pal3_actor_unload(&bundle->actor);
    pal3_pack_unload(&bundle->scene.pack);
    pal3_pack_unload(&bundle->manifest.pack);
    pal3_resource_bundle_cache_close_all();
    bda_memset(bundle, 0, sizeof(*bundle));
}

const pal3_actor_asset_t *pal3_asset_find_actor_clip(
    const pal3_asset_bundle_t *bundle,
    u16 actor_id,
    const char *action
)
{
    u32 index;
    if (!bundle || !action)
        return 0;
    if (actor_id == 101u &&
        pal3_actor_action_equal(action, "J01"))
        return &bundle->actor;
    for (index = 0u;
         index < PAL3_ACTOR_CLIP_CACHE_CAPACITY;
         ++index) {
        const pal3_manifest_entry_disk_t *entry =
            bundle->actor_clip_entries[index];
        if (entry && entry->actor_id == actor_id &&
            pal3_actor_action_equal(
                pal3_manifest_entry_action(bundle, entry),
                action
            ) &&
            bundle->actor_clip_cache[index].info)
            return &bundle->actor_clip_cache[index];
    }
    return 0;
}

const pal3_actor_asset_t *pal3_asset_default_actor_clip(
    const pal3_asset_bundle_t *bundle, u16 actor_id
)
{
    const char *action;
    if (!bundle)
        return 0;
    if (actor_id == 101u)
        return &bundle->actor;
    /* Keep lookup identical to scene preload. 108/110/289 have authored
     * defaults C01/J02/30, so falling back to Z1 made them disappear. */
    action = pal3_asset_default_actor_action(actor_id);
    return pal3_asset_find_actor_clip(bundle, actor_id, action);
}

const pal3_actor_asset_t *pal3_asset_find_npc_actor(
    const pal3_asset_bundle_t *bundle, u16 role_id
)
{
    return pal3_asset_default_actor_clip(bundle, role_id);
}

u32 pal3_asset_max_actor_vertices(
    const pal3_asset_bundle_t *bundle
)
{
    u32 maximum;
    u32 index;
    if (!bundle)
        return 0u;
    maximum = bundle->actor.info ? bundle->actor.info->vertex_count : 0u;
    for (index = 0u; index < bundle->manifest.entry_count; ++index) {
        const pal3_manifest_entry_disk_t *entry =
            &bundle->manifest.entries[index];
        if (entry->kind == PAL3_MANIFEST_ENTRY_ACTOR &&
            entry->actor_vertex_count > maximum)
            maximum = entry->actor_vertex_count;
    }
    return maximum;
}

const pal3_image_asset_t *pal3_asset_find_portrait(
    const pal3_asset_bundle_t *bundle,
    const char *name
)
{
    u32 index;
    if (!bundle || !name)
        return 0;
    for (index = 0u;
         index < PAL3_PORTRAIT_CACHE_CAPACITY;
         ++index) {
        if (bundle->portrait_slot_used[index] &&
            pal3_actor_action_equal(
                bundle->portrait_names[index], name
            ))
            return &bundle->portraits[index];
    }
    return 0;
}

const pal3_combat_actor_disk_t *pal3_asset_find_combat_actor(
    const pal3_asset_bundle_t *bundle, u32 actor_id
)
{
    u32 left;
    u32 right;
    if (!bundle || !bundle->combat.actors || actor_id == 0u)
        return 0;
    left = 0u;
    right = bundle->combat.actor_count;
    while (left < right) {
        u32 middle = left + (right - left) / 2u;
        const pal3_combat_actor_disk_t *actor =
            &bundle->combat.actors[middle];
        if (actor->actor_id < actor_id)
            left = middle + 1u;
        else
            right = middle;
    }
    if (left < bundle->combat.actor_count &&
        bundle->combat.actors[left].actor_id == actor_id)
        return &bundle->combat.actors[left];
    return 0;
}

const pal3_combat_skill_disk_t *pal3_asset_find_combat_skill(
    const pal3_asset_bundle_t *bundle, u32 skill_id
)
{
    u32 left = 0u;
    u32 right;
    if (!bundle || !bundle->combat.skills || skill_id == 0u)
        return 0;
    right = bundle->combat.skill_count;
    while (left < right) {
        u32 middle = left + (right - left) / 2u;
        const pal3_combat_skill_disk_t *skill =
            &bundle->combat.skills[middle];
        if (skill->skill_id < skill_id)
            left = middle + 1u;
        else
            right = middle;
    }
    if (left < bundle->combat.skill_count &&
        bundle->combat.skills[left].skill_id == skill_id)
        return &bundle->combat.skills[left];
    return 0;
}

const pal3_game_item_disk_t *pal3_asset_find_game_item(
    const pal3_asset_bundle_t *bundle, u32 item_id
)
{
    u32 left = 0u;
    u32 right;
    if (!bundle || !bundle->combat.items || item_id == 0u)
        return 0;
    right = bundle->combat.item_count;
    while (left < right) {
        u32 middle = left + (right - left) / 2u;
        const pal3_game_item_disk_t *item =
            &bundle->combat.items[middle];
        if (item->item_id < item_id)
            left = middle + 1u;
        else
            right = middle;
    }
    if (left < bundle->combat.item_count &&
        bundle->combat.items[left].item_id == item_id)
        return &bundle->combat.items[left];
    return 0;
}

const pal3_combat_effect_disk_t *pal3_asset_find_combat_effect(
    const pal3_asset_bundle_t *bundle, u32 action_id
)
{
    u32 left = 0u;
    u32 right;
    if (!bundle || !bundle->combat.effects || action_id == 0u)
        return 0;
    right = bundle->combat.effect_count;
    while (left < right) {
        u32 middle = left + (right - left) / 2u;
        const pal3_combat_effect_disk_t *effect =
            &bundle->combat.effects[middle];
        if (effect->action_id < action_id)
            left = middle + 1u;
        else
            right = middle;
    }
    if (left < bundle->combat.effect_count &&
        bundle->combat.effects[left].action_id == action_id)
        return &bundle->combat.effects[left];
    return 0;
}

const char *pal3_asset_find_effect_sfx_name(
    const pal3_asset_bundle_t *bundle, u32 effect_group_id
)
{
    u32 left = 0u;
    u32 right;
    if (!bundle || !bundle->combat.effect_sfx)
        return 0;
    right = bundle->combat.effect_sfx_count;
    while (left < right) {
        u32 middle = left + (right - left) / 2u;
        const pal3_combat_effect_sfx_disk_t *sfx =
            &bundle->combat.effect_sfx[middle];
        if (sfx->effect_group_id < effect_group_id)
            left = middle + 1u;
        else
            right = middle;
    }
    if (left < bundle->combat.effect_sfx_count &&
        bundle->combat.effect_sfx[left].effect_group_id ==
            effect_group_id)
        return pal3_asset_combat_string(
            bundle, bundle->combat.effect_sfx[left].name_offset
        );
    return 0;
}

const pal3_combat_effect_group_disk_t *pal3_asset_find_effect_group(
    const pal3_asset_bundle_t *bundle, u32 effect_group_id
)
{
    u32 left = 0u;
    u32 right;
    if (!bundle || !bundle->combat.effect_groups)
        return 0;
    right = bundle->combat.effect_group_count;
    while (left < right) {
        u32 middle = left + (right - left) / 2u;
        const pal3_combat_effect_group_disk_t *group =
            &bundle->combat.effect_groups[middle];
        if (group->effect_group_id < effect_group_id)
            left = middle + 1u;
        else
            right = middle;
    }
    if (left < bundle->combat.effect_group_count &&
        bundle->combat.effect_groups[left].effect_group_id ==
            effect_group_id)
        return &bundle->combat.effect_groups[left];
    return 0;
}

const pal3_combat_effect_visual_group_disk_t *
pal3_asset_find_effect_visual_group(
    const pal3_asset_bundle_t *bundle, u32 effect_group_id
)
{
    u32 left = 0u;
    u32 right;
    if (!bundle || !bundle->combat.effect_visual_groups)
        return 0;
    right = bundle->combat.effect_visual_group_count;
    while (left < right) {
        u32 middle = left + (right - left) / 2u;
        const pal3_combat_effect_visual_group_disk_t *group =
            &bundle->combat.effect_visual_groups[middle];
        if (group->effect_group_id < effect_group_id)
            left = middle + 1u;
        else
            right = middle;
    }
    if (left < bundle->combat.effect_visual_group_count &&
        bundle->combat.effect_visual_groups[left].effect_group_id ==
            effect_group_id)
        return &bundle->combat.effect_visual_groups[left];
    return 0;
}

const pal3_scene_object_animation_disk_t *
pal3_asset_find_object_animation(
    const pal3_scene_asset_t *scene, u16 object_id
)
{
    u32 index;
    if (!scene)
        return 0;
    for (index = 0u;
         index < scene->object_animation_count;
         ++index) {
        if (scene->object_animations[index].object_id == object_id)
            return &scene->object_animations[index];
    }
    return 0;
}

const char *pal3_asset_combat_string(
    const pal3_asset_bundle_t *bundle, u32 offset
)
{
    if (!bundle ||
        !pal3_combat_string_valid(&bundle->combat, offset))
        return 0;
    return bundle->combat.strings + offset;
}

u8 pal3_asset_combat_level_for_experience(
    const pal3_asset_bundle_t *bundle, u32 experience
)
{
    u32 left = 0u;
    u32 right;
    if (!bundle || !bundle->combat.level_experience ||
        bundle->combat.level_count != PAL3_COMBAT_LEVEL_COUNT)
        return 1u;
    right = bundle->combat.level_count;
    while (left < right) {
        u32 middle = left + (right - left) / 2u;
        if (bundle->combat.level_experience[middle] <= experience)
            left = middle + 1u;
        else
            right = middle;
    }
    if (left == 0u)
        return 1u;
    return (u8)(
        left > PAL3_COMBAT_LEVEL_COUNT
            ? PAL3_COMBAT_LEVEL_COUNT : left
    );
}

const char *pal3_asset_result_text(pal3_asset_result_t result)
{
    switch (result) {
        case PAL3_ASSET_OK: return "OK";
        case PAL3_ASSET_ERR_OPEN: return "OPEN FAILED";
        case PAL3_ASSET_ERR_SIZE: return "BAD SIZE";
        case PAL3_ASSET_ERR_MEMORY: return "OUT OF MEMORY";
        case PAL3_ASSET_ERR_READ: return "SHORT READ";
        case PAL3_ASSET_ERR_MAGIC: return "BAD MAGIC";
        case PAL3_ASSET_ERR_VERSION: return "BAD VERSION";
        case PAL3_ASSET_ERR_LAYOUT: return "BAD LAYOUT";
        case PAL3_ASSET_ERR_CRC: return "CRC FAILED";
        case PAL3_ASSET_ERR_SECTION: return "BAD SECTION";
        case PAL3_ASSET_ERR_CONTENT: return "BAD CONTENT";
        default: return "UNKNOWN";
    }
}

const char *pal3_asset_last_path(void)
{
    return g_last_asset_path;
}

int pal3_asset_read_slice(const char *logical_path, u32 offset,
                          void *output, u32 size, u32 *total_size)
{
#ifdef H1PAL3_NATIVE
    const char drives[] = {pal3_asset_resource_drive()};
#else
    static const char drives[] = {'B', 'A'};
#endif
    u32 drive_index;
    if (!logical_path || (!output && size) || size > 1024u * 1024u)
        return 0;
    for (drive_index = 0u; drive_index < sizeof(drives); ++drive_index) {
        u32 stored_size = 0u, done = 0u;
        u8 shared = 1u;
        int base, file = pal3_resource_bundle_open(
            logical_path, drives[drive_index], &stored_size);
        if (!bda_fs_file_is_valid(file)) {
            int end;
            shared = 0u;
            file = pal3_resource_open_on_drive(logical_path, drives[drive_index]);
            if (!bda_fs_file_is_valid(file)) continue;
            end = bda_fs_seek_raw(file, 0, BDA_SEEK_END);
            if (end < 0 || bda_fs_seek_raw(file, 0, BDA_SEEK_SET) != 0) {
                pal3_resource_pack_close(file, shared);
                return 0;
            }
            stored_size = (u32)end;
        }
        base = bda_fs_tell_raw(file);
        if (base < 0 || stored_size > 256u * 1024u * 1024u ||
            offset > stored_size || size > stored_size - offset ||
            (u32)base > 0x7fffffffu - offset ||
            bda_fs_seek_raw(file, base + (s32)offset, BDA_SEEK_SET) !=
                base + (s32)offset) {
            pal3_resource_pack_close(file, shared);
            return 0;
        }
        while (done < size) {
            u32 request = size - done;
            int count;
            if (request > 32768u) request = 32768u;
            count = bda_fs_read_raw(file, (u8 *)output + done, request);
            if (count <= 0 || (u32)count > request) {
                pal3_resource_pack_close(file, shared);
                return 0;
            }
            done += (u32)count;
        }
        pal3_resource_pack_close(file, shared);
        if (total_size) *total_size = stored_size;
        return 1;
    }
    return 0;
}
