#include "bda_sdk.h"
#include "pal3_asset.h"
#include "pal3_audio.h"
#include "pal3_diagnostics.h"
#include "pal3_platform.h"

#define PAL3_AUDIO_SAMPLE_RATE 11025u
#define PAL3_AUDIO_STORAGE_BITS 4u
#define PAL3_AUDIO_CHANNELS 1u
#define PAL3_AUDIO_LATE_WRITE_MS 46u

static const signed char pal3_ima_index_table[8] = {
    -1, -1, -1, -1, 2, 4, 6, 8
};

static const s16 pal3_ima_step_table[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28,
    31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
    118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337,
    371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
    1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749,
    3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132,
    7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
    18500, 20350, 22385, 24623, 27086, 29794, 32767
};

static int pal3_audio_name_character(char value)
{
    return (value >= 'a' && value <= 'z') ||
        (value >= 'A' && value <= 'Z') ||
        (value >= '0' && value <= '9') ||
        value == '_';
}

static char pal3_audio_lower(char value)
{
    if (value >= 'A' && value <= 'Z')
        return (char)(value - 'A' + 'a');
    return value;
}

static int pal3_audio_copy_name(
    char destination[PAL3_AUDIO_NAME_CAPACITY],
    const char *source
)
{
    u32 index = 0u;
    if (!destination || !source || source[0] == '\0')
        return -1;
    while (source[index] != '\0') {
        if (index + 1u >= PAL3_AUDIO_NAME_CAPACITY ||
            !pal3_audio_name_character(source[index]))
            return -2;
        destination[index] = pal3_audio_lower(source[index]);
        ++index;
    }
    destination[index] = '\0';
    while (++index < PAL3_AUDIO_NAME_CAPACITY)
        destination[index] = '\0';
    return 0;
}

static int pal3_audio_name_equal(
    const char *first, const char *second
)
{
    u32 index = 0u;
    if (!first || !second)
        return 0;
    while (first[index] != '\0' && second[index] != '\0') {
        if (pal3_audio_lower(first[index]) !=
            pal3_audio_lower(second[index]))
            return 0;
        ++index;
    }
    return first[index] == second[index];
}

static int pal3_audio_sfx_family(const char *name)
{
    char normalized[PAL3_AUDIO_NAME_CAPACITY];
    if (pal3_audio_copy_name(normalized, name) != 0)
        return -1;
    if (!(normalized[0] == 'w' &&
        normalized[1] == 'e' &&
        normalized[2] == '0' &&
        normalized[3] == '2' &&
        normalized[4] >= '1' && normalized[4] <= '2'))
        return -1;
    if (normalized[5] == '\0' ||
        (normalized[5] >= 'a' && normalized[5] <= 'd' &&
         normalized[6] == '\0'))
        return normalized[4] - '1';
    return -1;
}

static int pal3_audio_is_family_variant(
    const char *active, const char *requested
)
{
    char normalized_active[PAL3_AUDIO_NAME_CAPACITY];
    char normalized_requested[PAL3_AUDIO_NAME_CAPACITY];
    u32 index;
    if (pal3_audio_sfx_family(active) < 0 ||
        pal3_audio_sfx_family(requested) < 0 ||
        pal3_audio_copy_name(normalized_active, active) != 0 ||
        pal3_audio_copy_name(normalized_requested, requested) != 0 ||
        normalized_requested[5] != '\0' ||
        normalized_active[5] < 'a' ||
        normalized_active[5] > 'd' ||
        normalized_active[6] != '\0')
        return 0;
    for (index = 0u; index < 5u; ++index) {
        if (normalized_active[index] != normalized_requested[index])
            return 0;
    }
    return 1;
}

static int pal3_audio_sfx_matches_request(
    const char *active, const char *requested
)
{
    if (pal3_audio_name_equal(active, requested))
        return 1;
    return pal3_audio_is_family_variant(active, requested);
}

static int pal3_audio_resolve_sfx_name(
    pal3_audio_t *audio,
    const char *requested,
    char resolved[PAL3_AUDIO_NAME_CAPACITY]
)
{
    int family;
    if (!audio || pal3_audio_copy_name(resolved, requested) != 0)
        return -1;
    family = pal3_audio_sfx_family(resolved);
    if (family >= 0 && resolved[5] == '\0') {
        resolved[5] = (char)(
            'a' + (audio->sfx_family_indices[family] & 3u)
        );
        resolved[6] = '\0';
        audio->sfx_family_indices[family] = (u8)(
            (audio->sfx_family_indices[family] + 1u) & 3u
        );
    }
    return 0;
}

static int pal3_audio_make_path(
    char path[PAL3_AUDIO_PATH_CAPACITY],
    const char *category,
    const char *name
)
{
    static const char prefix[] = "A:\\PAL3\\audio\\";
    static const char suffix[] = ".p3w";
    u32 offset = 0u;
    u32 index;
    char normalized[PAL3_AUDIO_NAME_CAPACITY];
    if (pal3_audio_copy_name(normalized, name) != 0)
        return -1;
    for (index = 0u; prefix[index] != '\0'; ++index)
        path[offset++] = prefix[index];
    for (index = 0u; category[index] != '\0'; ++index)
        path[offset++] = category[index];
    path[offset++] = '\\';
    for (index = 0u; normalized[index] != '\0'; ++index)
        path[offset++] = normalized[index];
    for (index = 0u; suffix[index] != '\0'; ++index)
        path[offset++] = suffix[index];
    if (offset >= PAL3_AUDIO_PATH_CAPACITY)
        return -2;
    path[offset] = '\0';
    return 0;
}

static void pal3_audio_stream_close(pal3_audio_stream_t *stream)
{
    if (!stream)
        return;
    if (bda_fs_file_is_valid(stream->file))
        (void)bda_fs_close_raw(stream->file);
    bda_memset(stream, 0, sizeof(*stream));
}

static int pal3_audio_stream_rewind(
    pal3_audio_stream_t *stream
)
{
    if (!stream ||
        bda_fs_seek_raw(
            stream->file, (s32)stream->data_offset, BDA_SEEK_SET
        ) != (int)stream->data_offset)
        return -1;
    stream->sample_position = 0u;
    stream->predictor = 0;
    stream->step_index = 0;
    stream->input_count = 0u;
    stream->input_position = 0u;
    stream->high_nibble = 0u;
    return 0;
}

static int pal3_audio_stream_open(
    pal3_audio_stream_t *stream,
    const char *category,
    const char *name,
    s32 loops
)
{
    pal3_audio_header_t header;
    char path[PAL3_AUDIO_PATH_CAPACITY];
    int file;
    int read;
    int end;
    if (!stream ||
        pal3_audio_make_path(path, category, name) != 0)
        return -1;
    file = pal3_asset_open_file(path);
    if (!bda_fs_file_is_valid(file))
        return -2;
    read = bda_fs_read_raw(file, &header, sizeof(header));
    if (read != (int)sizeof(header) ||
        header.magic != PAL3_MAGIC_AUDIO ||
        header.format_version != PAL3_AUDIO_VERSION ||
        header.header_size != sizeof(header) ||
        header.sample_rate != PAL3_AUDIO_SAMPLE_RATE ||
        header.bits_per_sample != PAL3_AUDIO_STORAGE_BITS ||
        header.channels != PAL3_AUDIO_CHANNELS ||
        header.sample_count == 0u) {
        (void)bda_fs_close_raw(file);
        return -3;
    }
    end = bda_fs_seek_raw(file, 0, BDA_SEEK_END);
    if (end < 0 ||
        (u32)end != header.header_size +
            (header.sample_count + 1u) / 2u) {
        (void)bda_fs_close_raw(file);
        return -4;
    }
    pal3_audio_stream_close(stream);
    stream->file = file;
    stream->data_offset = header.header_size;
    stream->sample_count = header.sample_count;
    stream->loops_remaining = loops;
    stream->active = 1u;
    if (pal3_audio_stream_rewind(stream) != 0) {
        pal3_audio_stream_close(stream);
        return -4;
    }
    (void)pal3_audio_copy_name(stream->name, name);
    return 0;
}

static int pal3_audio_stream_open_timed(
    pal3_audio_t *audio,
    pal3_audio_stream_t *stream,
    const char *category,
    const char *name,
    s32 loops
)
{
    u32 start;
    u32 elapsed;
    u8 had_active;
    int result;
    if (!audio)
        return -1;
    had_active = audio->music.active || audio->sfx.active ||
        audio->movie.active || audio->combo.active;
    start = pal3_platform_time_ms();
    result = pal3_audio_stream_open(
        stream, category, name, loops
    );
    elapsed = pal3_platform_time_ms() - start;
    ++audio->perf.open_calls;
    audio->perf.open_ms += elapsed;
    if (elapsed > audio->perf.open_max_ms)
        audio->perf.open_max_ms = elapsed;
    if (result == 0 && !had_active)
        audio->last_write_ms = 0u;
    return result;
}

static void pal3_audio_ensure_output(pal3_audio_t *audio)
{
    u32 start;
    u32 elapsed;
    if (!audio || audio->output_open)
        return;
    start = pal3_platform_time_ms();
    audio->original_attenuation = bda_audio_get_attenuation();
    bda_audio_open_pcm(
#ifdef H1PAL3_NATIVE
        PAL3_AUDIO_SAMPLE_RATE,
#else
        BDA_AUDIO_SAMPLE_RATE_22050,
#endif
        BDA_AUDIO_BITS_16,
        BDA_AUDIO_CHANNELS_MONO
    );
    bda_audio_set_attenuation(BDA_AUDIO_ATTENUATION_FULL_SCALE);
    elapsed = pal3_platform_time_ms() - start;
    ++audio->perf.output_open_calls;
    audio->perf.output_open_ms += elapsed;
    if (elapsed > audio->perf.output_open_max_ms)
        audio->perf.output_open_max_ms = elapsed;
    audio->output_open = 1u;
    pal3_log_text(PAL3_LOG_AUDIO "PCM=OPEN");
}

static u32 pal3_audio_stream_read(
    pal3_audio_t *audio,
    pal3_audio_stream_t *stream,
    s16 *samples,
    u32 count
)
{
    u32 written = 0u;
    while (stream && stream->active && written < count) {
        u8 code;
        s32 step;
        s32 difference;
        s32 predictor;
        if (stream->sample_position >= stream->sample_count) {
            if (stream->loops_remaining < 0 ||
                stream->loops_remaining > 1) {
                if (stream->loops_remaining > 1)
                    --stream->loops_remaining;
                if (pal3_audio_stream_rewind(stream) != 0) {
                    pal3_audio_stream_close(stream);
                    break;
                }
                continue;
            }
            pal3_audio_stream_close(stream);
            break;
        }
        if (stream->input_position >= stream->input_count) {
            u32 remaining = stream->sample_count -
                stream->sample_position;
            u32 requested = (remaining + 1u) / 2u;
            u32 read_start;
            u32 read_elapsed;
            int read;
            if (requested > PAL3_AUDIO_INPUT_BYTES)
                requested = PAL3_AUDIO_INPUT_BYTES;
            read_start = pal3_platform_time_ms();
            read = bda_fs_read_raw(
                stream->file, stream->input, requested
            );
            read_elapsed = pal3_platform_time_ms() - read_start;
            if (audio) {
                ++audio->perf.source_reads;
                if (read > 0)
                    audio->perf.source_read_bytes += (u32)read;
                audio->perf.source_read_ms += read_elapsed;
                if (read_elapsed > audio->perf.source_read_max_ms)
                    audio->perf.source_read_max_ms = read_elapsed;
            }
            if (read != (int)requested) {
                pal3_audio_stream_close(stream);
                break;
            }
            stream->input_count = (u16)requested;
            stream->input_position = 0u;
        }
        code = stream->input[stream->input_position];
        if (stream->high_nibble) {
            code = (u8)((code >> 4) & 0x0fu);
            ++stream->input_position;
            stream->high_nibble = 0u;
        } else {
            code &= 0x0fu;
            stream->high_nibble = 1u;
        }
        step = pal3_ima_step_table[stream->step_index];
        difference = step >> 3;
        if (code & 4u)
            difference += step;
        if (code & 2u)
            difference += step >> 1;
        if (code & 1u)
            difference += step >> 2;
        predictor = stream->predictor;
        if (code & 8u)
            predictor -= difference;
        else
            predictor += difference;
        if (predictor > 32767)
            predictor = 32767;
        else if (predictor < -32768)
            predictor = -32768;
        stream->predictor = predictor;
        stream->step_index += pal3_ima_index_table[code & 7u];
        if (stream->step_index < 0)
            stream->step_index = 0;
        else if (stream->step_index > 88)
            stream->step_index = 88;
        samples[written++] = (s16)predictor;
#ifndef H1PAL3_NATIVE
        /* The 9588 output runs at 22050 Hz. H1 accepts the native 11025 Hz
         * source and resamples in its platform backend. */
        if (written < count)
            samples[written++] = (s16)predictor;
#endif
        ++stream->sample_position;
    }
    return written;
}

static s16 pal3_audio_clamp(s32 value)
{
    if (value > 32767)
        return 32767;
    if (value < -32768)
        return -32768;
    return (s16)value;
}

void pal3_audio_init(pal3_audio_t *audio)
{
    if (!audio)
        return;
    bda_memset(audio, 0, sizeof(*audio));
    audio->music_volume=audio->sfx_volume=100u;
}

void pal3_audio_set_volumes(pal3_audio_t *audio,u8 music,u8 sfx)
{
    if (!audio) return;
    audio->music_volume=music>100u ? 100u : music;
    audio->sfx_volume=sfx>100u ? 100u : sfx;
}

void pal3_audio_prepare(pal3_audio_t *audio)
{
    pal3_audio_ensure_output(audio);
}

int pal3_audio_play_sfx(
    pal3_audio_t *audio, const char *name, s32 loop_count
)
{
    char resolved_name[PAL3_AUDIO_NAME_CAPACITY];
    if (!audio || !name)
        return -1;
    if (loop_count == -1) {
        if (audio->pending_sfx &&
            pal3_audio_sfx_matches_request(
                audio->pending_sfx_name, name
            )) {
            audio->pending_sfx = 0u;
            audio->pending_sfx_name[0] = '\0';
        }
        if (audio->sfx.active &&
            pal3_audio_sfx_matches_request(audio->sfx.name, name))
            pal3_audio_stream_close(&audio->sfx);
        pal3_log_text(PAL3_LOG_AUDIO "SFX=STOP");
        return 0;
    }
    if (pal3_audio_resolve_sfx_name(
            audio, name, resolved_name
        ) != 0)
        return -1;
    (void)pal3_audio_copy_name(
        audio->pending_sfx_name, resolved_name
    );
    audio->pending_sfx_loops =
        loop_count == 0 ? -1 : loop_count;
    audio->pending_sfx = 1u;
    pal3_log_text(PAL3_LOG_AUDIO "SFX_REQUEST=");
    pal3_log_text(name);
    pal3_log_text(PAL3_LOG_AUDIO "SFX_SELECTED=");
    pal3_log_text(resolved_name);
    return 0;
}

int pal3_audio_play_music(
    pal3_audio_t *audio, const char *name, s32 loop_count
)
{
    int result;
    if (!audio || !name)
        return -1;
    if (pal3_audio_name_equal(name, "NONE")) {
        pal3_audio_stop_music(audio);
        return 0;
    }
    result = pal3_audio_stream_open_timed(
        audio,
        &audio->music,
        "music",
        name,
        loop_count == 0 ? -1 : loop_count
    );
    if (result == 0) {
        pal3_audio_ensure_output(audio);
        pal3_log_text(PAL3_LOG_AUDIO "MUSIC=PLAY");
        pal3_log_text(name);
    } else {
        pal3_log_u32(PAL3_LOG_AUDIO "MUSIC_ERROR=", (u32)(-result));
    }
    return result;
}

void pal3_audio_stop_music(pal3_audio_t *audio)
{
    if (!audio)
        return;
    pal3_audio_stream_close(&audio->music);
    pal3_log_text(PAL3_LOG_AUDIO "MUSIC=STOP");
}

int pal3_audio_play_scene_music(pal3_audio_t *audio,const char *scene,const char *subscene)
{
    const char *name=pal3_audio_music_lookup(scene,subscene,0);
    if(!audio || !name)return -1;
    if(audio->music.active && pal3_audio_name_equal(audio->music.name,name))return 0;
    return pal3_audio_play_music(audio,name,0);
}

int pal3_audio_begin_combat_music(pal3_audio_t *audio,const char *scene,const char *subscene)
{
    const char *name=pal3_audio_music_lookup(scene,subscene,1);
    int result;
    if(!audio || !name || audio->combat_music_active)return -1;
    /* Keep the field stream, decoder and cursor intact while battle owns
     * the output. A failed music open must not discard the field stream. */
    audio->field_music=audio->music;
    bda_memset(&audio->music,0,sizeof(audio->music));
    result=pal3_audio_play_music(audio,name,0);
    if(result!=0) {
        audio->music=audio->field_music;
        bda_memset(&audio->field_music,0,sizeof(audio->field_music));
        return result;
    }
    audio->combat_music_active=1u;
    return 0;
}

void pal3_audio_end_combat_music(pal3_audio_t *audio)
{
    if(!audio || !audio->combat_music_active)return;
    pal3_audio_stream_close(&audio->music);
    audio->music=audio->field_music;
    bda_memset(&audio->field_music,0,sizeof(audio->field_music));
    audio->combat_music_active=0u;
}

int pal3_audio_play_movie(
    pal3_audio_t *audio, const char *name
)
{
    int result;
    if (!audio || !name)
        return -1;
    pal3_audio_stop_combo(audio);
    result = pal3_audio_stream_open_timed(
        audio,
        &audio->movie, "movie", name, 1
    );
    if (result == 0) {
        pal3_audio_ensure_output(audio);
        pal3_log_text(PAL3_LOG_AUDIO "MOVIE=PLAY");
        pal3_log_text(name);
    } else {
        pal3_log_u32(PAL3_LOG_AUDIO PAL3_LOG_MOVIE "ERROR=", (u32)(-result));
    }
    return result;
}

void pal3_audio_stop_movie(pal3_audio_t *audio)
{
    if (!audio)
        return;
    pal3_audio_stream_close(&audio->movie);
    pal3_log_text(PAL3_LOG_AUDIO "MOVIE=STOP");
}

int pal3_audio_play_combo(pal3_audio_t *audio, const char *name)
{
    int result;
    if (!audio || !name)
        return -1;
    /* One baked performance owns this stream, including its natural tail.
     * A replacement must not leave the previous performance playing when
     * the new resource is unavailable or malformed. */
    pal3_audio_stream_close(&audio->combo);
    result = pal3_audio_stream_open_timed(
        audio, &audio->combo, "sfx", name, 1
    );
    if (result == 0) {
        pal3_audio_ensure_output(audio);
        pal3_log_text(PAL3_LOG_AUDIO "COMBO=PLAY");
        pal3_log_text(name);
    } else {
        pal3_log_u32(PAL3_LOG_AUDIO "COMBO_ERROR=", (u32)(-result));
    }
    return result;
}

void pal3_audio_stop_combo(pal3_audio_t *audio)
{
    if (!audio)
        return;
    pal3_audio_stream_close(&audio->combo);
    pal3_log_text(PAL3_LOG_AUDIO "COMBO=STOP");
}

void pal3_audio_pump(pal3_audio_t *audio)
{
    u32 pump_start;
    u32 pump_elapsed;
    u32 batch_count = 0u;
    if (!audio)
        return;
    if (audio->pending_sfx) {
        int open_result = pal3_audio_stream_open_timed(
            audio,
            &audio->sfx,
            "sfx",
            audio->pending_sfx_name,
            audio->pending_sfx_loops
        );
        audio->pending_sfx = 0u;
        audio->pending_sfx_name[0] = '\0';
        if (open_result == 0)
            pal3_audio_ensure_output(audio);
        else
            pal3_log_u32(
                PAL3_LOG_AUDIO "SFX_ERROR=", (u32)(-open_result)
            );
    }
    if (!audio->output_open ||
        (!audio->music.active && !audio->sfx.active &&
         !audio->movie.active && !audio->combo.active) || !bda_audio_ready())
        return;
    pump_start = pal3_platform_time_ms();
    while (batch_count < PAL3_AUDIO_PUMP_BLOCK_LIMIT &&
           bda_audio_ready()) {
        u32 music_count;
        u32 sfx_count;
        u32 combo_count;
        u32 mix_count;
        u32 index;
        u32 write_start;
        u32 write_end;
        u32 write_elapsed;
        int written;
        bda_memset(audio->output, 0, sizeof(audio->output));
        if (audio->movie.active) {
            music_count = pal3_audio_stream_read(
                audio,
                &audio->movie,
                audio->output,
                PAL3_AUDIO_BLOCK_SAMPLES
            );
            sfx_count = 0u;
            combo_count = 0u;
        } else {
            music_count = pal3_audio_stream_read(
                audio,
                &audio->music,
                audio->output,
                PAL3_AUDIO_BLOCK_SAMPLES
            );
            sfx_count = pal3_audio_stream_read(
                audio,
                &audio->sfx,
                audio->scratch,
                PAL3_AUDIO_BLOCK_SAMPLES
            );
            combo_count = pal3_audio_stream_read(
                audio,
                &audio->combo,
                audio->combo_scratch,
                PAL3_AUDIO_BLOCK_SAMPLES
            );
        }
        /* Exclusive movie audio follows the same music slider and default. */
        if (audio->music_volume!=100u)
            for (index=0u;index<music_count;++index)
                audio->output[index]=(s16)((s32)audio->output[index]*audio->music_volume/100);
        if (audio->sfx_volume!=100u) {
            for (index=0u;index<sfx_count;++index)
                audio->scratch[index]=(s16)((s32)audio->scratch[index]*audio->sfx_volume/100);
            for (index=0u;index<combo_count;++index)
                audio->combo_scratch[index]=(s16)((s32)audio->combo_scratch[index]*audio->sfx_volume/100);
        }
        mix_count = sfx_count > combo_count ? sfx_count : combo_count;
        for (index = 0u; index < mix_count; ++index) {
            s32 mixed = (s32)audio->output[index];
            if (index < sfx_count)
                mixed += (s32)audio->scratch[index];
            if (index < combo_count)
                mixed += (s32)audio->combo_scratch[index];
            audio->output[index] = pal3_audio_clamp(mixed);
        }
        if (music_count == 0u && sfx_count == 0u && combo_count == 0u)
            break;
        write_start = pal3_platform_time_ms();
        written = bda_audio_write(
            audio->output, sizeof(audio->output)
        );
        write_end = pal3_platform_time_ms();
        write_elapsed = write_end - write_start;
        audio->perf.write_ms += write_elapsed;
        if (write_elapsed > audio->perf.write_max_ms)
            audio->perf.write_max_ms = write_elapsed;
        if (written != (int)sizeof(audio->output)) {
            ++audio->write_errors;
            pal3_log_u32(
                PAL3_LOG_AUDIO "WRITE_ERROR=", audio->write_errors
            );
            break;
        }
        if (audio->last_write_ms != 0u) {
            u32 gap = write_end - audio->last_write_ms;
            if (gap > audio->perf.write_gap_max_ms)
                audio->perf.write_gap_max_ms = gap;
            if (gap > PAL3_AUDIO_LATE_WRITE_MS)
                ++audio->perf.write_gaps_over_46_ms;
        }
        audio->last_write_ms = write_end;
        ++audio->blocks_written;
        ++batch_count;
    }
    pump_elapsed = pal3_platform_time_ms() - pump_start;
    ++audio->perf.pump_work_calls;
    audio->perf.pump_ms += pump_elapsed;
    if (pump_elapsed > audio->perf.pump_max_ms)
        audio->perf.pump_max_ms = pump_elapsed;
    if (batch_count > audio->perf.pump_batch_max)
        audio->perf.pump_batch_max = batch_count;
}

void pal3_audio_log_perf(pal3_audio_t *audio)
{
    u32 active_mask;
    if (!audio)
        return;
    active_mask = (audio->music.active ? 1u : 0u) |
        (audio->sfx.active ? 2u : 0u) |
        (audio->movie.active ? 4u : 0u) |
        (audio->combo.active ? 8u : 0u);
    pal3_log_u32("PERF_AUDIO_ACTIVE_MASK=", active_mask);
    if (audio->perf.output_open_calls == 0u &&
        audio->perf.open_calls == 0u &&
        audio->perf.pump_work_calls == 0u)
        return;
    pal3_log_u32("PERF_AUDIO_BLOCKS_TOTAL=", audio->blocks_written);
    pal3_log_u32(
        "PERF_AUDIO_OUTPUT_OPEN_CALLS=",
        audio->perf.output_open_calls
    );
    pal3_log_u32(
        "PERF_AUDIO_OUTPUT_OPEN_MS=", audio->perf.output_open_ms
    );
    pal3_log_u32(
        "PERF_AUDIO_OUTPUT_OPEN_MAX_MS=",
        audio->perf.output_open_max_ms
    );
    pal3_log_u32("PERF_AUDIO_OPEN_CALLS=", audio->perf.open_calls);
    pal3_log_u32("PERF_AUDIO_OPEN_MS=", audio->perf.open_ms);
    pal3_log_u32("PERF_AUDIO_OPEN_MAX_MS=", audio->perf.open_max_ms);
    pal3_log_u32(
        "PERF_AUDIO_PUMP_WORK_CALLS=", audio->perf.pump_work_calls
    );
    pal3_log_u32("PERF_AUDIO_PUMP_MS=", audio->perf.pump_ms);
    pal3_log_u32("PERF_AUDIO_PUMP_MAX_MS=", audio->perf.pump_max_ms);
    pal3_log_u32("PERF_AUDIO_BATCH_MAX=", audio->perf.pump_batch_max);
    pal3_log_u32("PERF_AUDIO_READS=", audio->perf.source_reads);
    pal3_log_u32(
        "PERF_AUDIO_READ_BYTES=", audio->perf.source_read_bytes
    );
    pal3_log_u32("PERF_AUDIO_READ_MS=", audio->perf.source_read_ms);
    pal3_log_u32(
        "PERF_AUDIO_READ_MAX_MS=", audio->perf.source_read_max_ms
    );
    pal3_log_u32("PERF_AUDIO_WRITE_MS=", audio->perf.write_ms);
    pal3_log_u32(
        "PERF_AUDIO_WRITE_MAX_MS=", audio->perf.write_max_ms
    );
    pal3_log_u32(
        "PERF_AUDIO_WRITE_GAP_MAX_MS=",
        audio->perf.write_gap_max_ms
    );
    pal3_log_u32(
        "PERF_AUDIO_WRITE_GAPS_GT46MS=",
        audio->perf.write_gaps_over_46_ms
    );
    bda_memset(&audio->perf, 0, sizeof(audio->perf));
}

void pal3_audio_shutdown(pal3_audio_t *audio)
{
    if (!audio)
        return;
    pal3_audio_stream_close(&audio->music);
    pal3_audio_stream_close(&audio->sfx);
    pal3_audio_stream_close(&audio->movie);
    pal3_audio_stream_close(&audio->combo);
    pal3_audio_stream_close(&audio->field_music);
    audio->combat_music_active=0u;
    if (audio->output_open) {
        bda_audio_set_attenuation((u32)audio->original_attenuation);
        bda_audio_stop();
    }
    pal3_log_u32(PAL3_LOG_AUDIO "BLOCKS=", audio->blocks_written);
    pal3_log_u32(PAL3_LOG_AUDIO "WRITE_ERRORS=", audio->write_errors);
    audio->output_open = 0u;
}
