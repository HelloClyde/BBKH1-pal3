#ifndef PAL3_AUDIO_H
#define PAL3_AUDIO_H

#include "pal3_asset_format.h"

#define PAL3_AUDIO_NAME_CAPACITY 16u
#define PAL3_AUDIO_PATH_CAPACITY 64u
#define PAL3_AUDIO_BLOCK_SAMPLES 512u
#define PAL3_AUDIO_INPUT_BYTES 4096u
#define PAL3_AUDIO_PUMP_BLOCK_LIMIT 4u

typedef struct pal3_audio_perf {
    u32 output_open_calls;
    u32 output_open_ms;
    u32 output_open_max_ms;
    u32 open_calls;
    u32 open_ms;
    u32 open_max_ms;
    u32 pump_work_calls;
    u32 pump_ms;
    u32 pump_max_ms;
    u32 pump_batch_max;
    u32 source_reads;
    u32 source_read_bytes;
    u32 source_read_ms;
    u32 source_read_max_ms;
    u32 write_ms;
    u32 write_max_ms;
    u32 write_gap_max_ms;
    u32 write_gaps_over_46_ms;
} pal3_audio_perf_t;

typedef struct pal3_audio_stream {
    int file;
    u32 data_offset;
    u32 sample_count;
    u32 sample_position;
    s32 loops_remaining;
    s32 predictor;
    s32 step_index;
    u16 input_count;
    u16 input_position;
    u8 active;
    u8 high_nibble;
    u8 reserved[2];
    u8 input[PAL3_AUDIO_INPUT_BYTES];
    char name[PAL3_AUDIO_NAME_CAPACITY];
} pal3_audio_stream_t;

typedef struct pal3_audio {
    pal3_audio_stream_t music;
    pal3_audio_stream_t sfx;
    pal3_audio_stream_t movie;
    pal3_audio_stream_t combo;
    pal3_audio_stream_t field_music;
    s16 output[PAL3_AUDIO_BLOCK_SAMPLES];
    s16 scratch[PAL3_AUDIO_BLOCK_SAMPLES];
    s16 combo_scratch[PAL3_AUDIO_BLOCK_SAMPLES];
    int original_attenuation;
    u32 blocks_written;
    u32 write_errors;
    u32 last_write_ms;
    pal3_audio_perf_t perf;
    s32 pending_sfx_loops;
    char pending_sfx_name[PAL3_AUDIO_NAME_CAPACITY];
    u8 output_open;
    u8 pending_sfx;
    u8 sfx_family_indices[2];
    u8 music_volume,sfx_volume,reserved_volume[2];
    u8 combat_music_active;
} pal3_audio_t;

void pal3_audio_init(pal3_audio_t *audio);
void pal3_audio_set_volumes(pal3_audio_t *audio,u8 music,u8 sfx);
void pal3_audio_prepare(pal3_audio_t *audio);
int pal3_audio_play_sfx(
    pal3_audio_t *audio, const char *name, s32 loop_count
);
int pal3_audio_play_music(
    pal3_audio_t *audio, const char *name, s32 loop_count
);
int pal3_audio_play_movie(
    pal3_audio_t *audio, const char *name
);
void pal3_audio_stop_movie(pal3_audio_t *audio);
int pal3_audio_play_combo(pal3_audio_t *audio, const char *name);
void pal3_audio_stop_combo(pal3_audio_t *audio);
void pal3_audio_stop_music(pal3_audio_t *audio);
const char *pal3_audio_music_lookup(const char *scene,const char *subscene,int combat);
int pal3_audio_play_scene_music(pal3_audio_t *audio,const char *scene,const char *subscene);
int pal3_audio_begin_combat_music(pal3_audio_t *audio,const char *scene,const char *subscene);
void pal3_audio_end_combat_music(pal3_audio_t *audio);
void pal3_audio_pump(pal3_audio_t *audio);
void pal3_audio_log_perf(pal3_audio_t *audio);
void pal3_audio_shutdown(pal3_audio_t *audio);

#endif
