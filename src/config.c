#include "bda_sdk.h"
#include "pal3_config.h"

#define PAL3_CONFIG_MAGIC PAL3_FOURCC('P', '3', 'G', '\0')
#define PAL3_CONFIG_VERSION 2u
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
} pal3_config_disk_t;

_Static_assert(
    sizeof(pal3_config_disk_t) == 36u,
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
}

pal3_config_result_t pal3_config_load(pal3_config_t *config)
{
    pal3_config_disk_t disk;
    int file;
    int read;
    if (!config)
        return PAL3_CONFIG_DEFAULT;
    pal3_config_init(config);
    file = bda_fs_fopen_raw(PAL3_CONFIG_PATH, "rb");
    if (!bda_fs_file_is_valid(file))
        return PAL3_CONFIG_DEFAULT;
    read = bda_fs_read_raw(file, &disk, sizeof(disk));
    (void)bda_fs_close_raw(file);
    if ((read != 28 && read != (int)sizeof(disk)) ||
        disk.magic != PAL3_CONFIG_MAGIC ||
        (disk.format_version != PAL3_CONFIG_VERSION && disk.format_version != 1u) ||
        disk.size != (disk.format_version==1u ? 28u : sizeof(disk)) ||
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
    return PAL3_CONFIG_OK;
}

pal3_config_result_t pal3_config_save(
    const pal3_config_t *config
)
{
    pal3_config_disk_t disk;
    int file;
    int written;
    if (!config ||
        (config->rotation != PAL3_ROTATE_CW &&
         config->rotation != PAL3_ROTATE_CCW) ||
        config->edge_aa > 1u ||
        config->bilinear_filter > 1u || config->music_volume>100u || config->sfx_volume>100u)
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
    disk.payload_crc32 = pal3_config_crc32(
        &disk.rotation,
        sizeof(disk) - PAL3_CONFIG_PAYLOAD_OFFSET
    );
    file = bda_fs_fopen_raw(PAL3_CONFIG_PATH, "wb");
    if (!bda_fs_file_is_valid(file))
        return PAL3_CONFIG_ERR_OPEN;
    written = bda_fs_write_raw(file, &disk, sizeof(disk));
    (void)bda_fs_close_raw(file);
    return written == (int)sizeof(disk)
        ? PAL3_CONFIG_OK : PAL3_CONFIG_ERR_WRITE;
}
