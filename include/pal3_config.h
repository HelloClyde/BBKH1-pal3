#ifndef PAL3_CONFIG_H
#define PAL3_CONFIG_H

#include "pal3_platform.h"

/* Logical data path, mapped by the platform to the selected A/B resource tree. */
#define PAL3_CONFIG_PATH "A:\\PAL3\\PAL3CFG.DAT"
#define PAL3_CONFIG_LEGACY_PATH "A:\\PAL3CFG.DAT"

enum {
    PAL3_CPU_CLOCK_OFF = 0,
    PAL3_CPU_CLOCK_384 = 1,
    PAL3_CPU_CLOCK_408 = 2,
    PAL3_CPU_CLOCK_LEVELS = 3
};

typedef enum pal3_config_result {
    PAL3_CONFIG_OK = 0,
    PAL3_CONFIG_DEFAULT = 1,
    PAL3_CONFIG_ERR_OPEN = 2,
    PAL3_CONFIG_ERR_WRITE = 3
} pal3_config_result_t;

typedef struct pal3_config {
    pal3_rotation_t rotation;
    u8 touch_opacity;
    u8 edge_aa;
    u8 bilinear_filter;
    u8 reserved;
    u8 music_volume;
    u8 sfx_volume;
    u8 cpu_clock_level;
    u8 reserved_v2[1];
} pal3_config_t;

void pal3_config_init(pal3_config_t *config);
u32 pal3_config_cpu_mhz(const pal3_config_t *config);
pal3_config_result_t pal3_config_load(pal3_config_t *config);
pal3_config_result_t pal3_config_save(
    const pal3_config_t *config
);

#endif
