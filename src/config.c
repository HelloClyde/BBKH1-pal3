#include "bda_sdk.h"
#include "pal3_config.h"
#include "pal3_asset.h"

#define PAL3_CONFIG_MAGIC PAL3_FOURCC('P', '3', 'G', '\0')
#define PAL3_CONFIG_VERSION 3u
#define PAL3_CONFIG_PAYLOAD_OFFSET 12u

typedef struct __attribute__((packed, aligned(4)))
pal3_config_disk {
    u32 magic;
    u16 format_version;
    u16 size;
    u32 payload_crc32;
    u32 rotation;
    u32 touch_opacity;
    u32 edge_aa;
    u32 bilinear_filter;
    u32 music_volume;
    u32 sfx_volume;
    u32 cpu_clock_level;
} pal3_config_disk_t;

_Static_assert(
    sizeof(pal3_config_disk_t) == 40u,
    "PAL3 config layout changed"
);

static u32 pal3_config_crc32(const void *data, u32 size)
{
    const u8 *bytes = (const u8 *)data;
    u32 crc = 0xffffffffu;
    u32 index;
    for (index = 0u; index < size; ++index) {
        u32 bit;
        crc ^= bytes[index];
        for (bit = 0u; bit < 8u; ++bit)
            crc = (crc >> 1) ^
                (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

void pal3_config_init(pal3_config_t *config)
{
    if (!config)
        return;
    bda_memset(config, 0, sizeof(*config));
    config->rotation = PAL3_ROTATE_CW;
    config->touch_opacity = 160u;
    config->edge_aa = 1u;
    config->bilinear_filter = 0u;
    config->music_volume = config->sfx_volume = 10u;
    /* Missing, legacy and invalid configs must all start without retuning.
     * Keep the optional profiles available for an explicitly saved choice. */
    config->cpu_clock_level = PAL3_CPU_CLOCK_OFF;
}

u32 pal3_config_cpu_mhz(const pal3_config_t *config)
{
    if(config && config->cpu_clock_level==PAL3_CPU_CLOCK_408)return 408u;
    if(config && config->cpu_clock_level==PAL3_CPU_CLOCK_384)return 384u;
    return 336u;
}

static void pal3_config_data_path(char path[sizeof(PAL3_CONFIG_PATH)])
{
    u32 index;
    for (index = 0u; index < sizeof(PAL3_CONFIG_PATH); ++index)
        path[index] = PAL3_CONFIG_PATH[index];
    if (pal3_asset_resource_drive() == 'B')
        path[0] = 'B';
}

pal3_config_result_t pal3_config_load(pal3_config_t *config)
{
    pal3_config_disk_t disk;
    char path[sizeof(PAL3_CONFIG_PATH)];
    int file;
    int read;
    int legacy = 0;
    if (!config)
        return PAL3_CONFIG_DEFAULT;
    pal3_config_init(config);
    pal3_config_data_path(path);
    file = bda_fs_fopen_raw(path, "rb");
    if (!bda_fs_file_is_valid(file)) {
        legacy = 1;
        file = bda_fs_fopen_raw(PAL3_CONFIG_LEGACY_PATH, "rb");
    }
    if (!bda_fs_file_is_valid(file))
        return PAL3_CONFIG_DEFAULT;
    read = bda_fs_read_raw(file, &disk, sizeof(disk));
    (void)bda_fs_close_raw(file);
    if ((read != 28 && read != 36 && read != (int)sizeof(disk)) ||
        disk.magic != PAL3_CONFIG_MAGIC ||
        (disk.format_version < 1u || disk.format_version > PAL3_CONFIG_VERSION) ||
        disk.size != (disk.format_version==1u ? 28u : disk.format_version==2u ? 36u : sizeof(disk)) ||
        read != (int)disk.size ||
        disk.rotation > 1u ||
        disk.touch_opacity > 255u ||
        disk.edge_aa > 1u ||
        disk.bilinear_filter > 1u ||
        disk.payload_crc32 != pal3_config_crc32(
            &disk.rotation,
            disk.size - PAL3_CONFIG_PAYLOAD_OFFSET
        ))
        return PAL3_CONFIG_DEFAULT;
    config->rotation = (pal3_rotation_t)disk.rotation;
    config->touch_opacity = (u8)disk.touch_opacity;
    config->edge_aa = (u8)disk.edge_aa;
    config->bilinear_filter = (u8)disk.bilinear_filter;
    if (disk.format_version>=2u) {
        if (disk.music_volume>100u || disk.sfx_volume>100u) {
            pal3_config_init(config);return PAL3_CONFIG_DEFAULT;
        }
        config->music_volume=(u8)disk.music_volume;
        config->sfx_volume=(u8)disk.sfx_volume;
    }
    if(disk.format_version>=3u) {
        if(disk.cpu_clock_level>=PAL3_CPU_CLOCK_LEVELS) {
            pal3_config_init(config);return PAL3_CONFIG_DEFAULT;
        }
        /* A retained root config must not re-enable overclock after the user
         * removes the new data config to recover from a failed startup. */
        if (!legacy)
            config->cpu_clock_level=(u8)disk.cpu_clock_level;
    }
    return PAL3_CONFIG_OK;
}

pal3_config_result_t pal3_config_save(
    const pal3_config_t *config
)
{
    pal3_config_disk_t disk;
    char path[sizeof(PAL3_CONFIG_PATH)];
    int file;
    int written;
    if (!config ||
        (config->rotation != PAL3_ROTATE_CW &&
         config->rotation != PAL3_ROTATE_CCW) ||
        config->edge_aa > 1u ||
        config->bilinear_filter > 1u || config->music_volume>100u || config->sfx_volume>100u ||
        config->cpu_clock_level>=PAL3_CPU_CLOCK_LEVELS)
        return PAL3_CONFIG_ERR_WRITE;
    bda_memset(&disk, 0, sizeof(disk));
    disk.magic = PAL3_CONFIG_MAGIC;
    disk.format_version = PAL3_CONFIG_VERSION;
    disk.size = sizeof(disk);
    disk.rotation = (u32)config->rotation;
    disk.touch_opacity = config->touch_opacity;
    disk.edge_aa = config->edge_aa;
    disk.bilinear_filter = config->bilinear_filter;
    disk.music_volume=config->music_volume;
    disk.sfx_volume=config->sfx_volume;
    disk.cpu_clock_level=config->cpu_clock_level;
    disk.payload_crc32 = pal3_config_crc32(
        &disk.rotation,
        sizeof(disk) - PAL3_CONFIG_PAYLOAD_OFFSET
    );
    pal3_config_data_path(path);
    file = bda_fs_fopen_raw(path, "wb");
    if (!bda_fs_file_is_valid(file))
        return PAL3_CONFIG_ERR_OPEN;
    written = bda_fs_write_raw(file, &disk, sizeof(disk));
    (void)bda_fs_close_raw(file);
    return written == (int)sizeof(disk)
        ? PAL3_CONFIG_OK : PAL3_CONFIG_ERR_WRITE;
}
