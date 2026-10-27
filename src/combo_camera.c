#include "pal3_combo_camera.h"

/* P3CM is an LE byte section, including when the outer pack happens to be
 * unaligned. Decode bytes rather than assuming aligned host/MIPS structs. */
static u16 pal3_camera_u16(const u8 *p)
{
    return (u16)((u16)p[0] | (u16)((u16)p[1] << 8));
}

static u32 pal3_camera_u32(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static s16 pal3_camera_s16(const u8 *p)
{
    u16 v = pal3_camera_u16(p);
    return v <= 32767u ? (s16)v : (s16)((s32)v - 65536);
}

static s32 pal3_camera_s32(const u8 *p)
{
    u32 v = pal3_camera_u32(p);
    return v <= 0x7fffffffu ? (s32)v : -1 - (s32)(0xffffffffu - v);
}

static int pal3_camera_basis_valid(const s16 basis[9])
{
    /* Q15 rounding is much smaller than this 2% squared-norm/dot tolerance.
     * The signed Q16 eyes are finite by representation; no float decoding or
     * unsupported narrowing occurs here, including the two signed endpoints. */
    const long long unit = 1073741824LL;
    const long long tolerance = 21474836LL;
    u32 i, j, k;
    for (i = 0; i < 3u; ++i) {
        long long norm = 0;
        for (k = 0; k < 3u; ++k) {
            long long v = basis[i * 3u + k];
            norm += v * v;
        }
        if (norm < unit - tolerance || norm > unit + tolerance) return 0;
        for (j = 0; j < i; ++j) {
            long long dot = 0;
            for (k = 0; k < 3u; ++k)
                dot += (long long)basis[i * 3u + k] * basis[j * 3u + k];
            if (dot < -tolerance || dot > tolerance) return 0;
        }
    }
    return 1;
}

int pal3_combo_camera_sample(const pal3_asset_bundle_t *assets, u16 combo_id,
    u8 target_variant, u32 age_ticks, pal3_combo_camera_pose_t *pose)
{
    const pal3_pack_t *pack;
    const pal3_pack_section_t *section;
    const u8 *data, *selected = 0, *frame;
    u32 index_count, total_frames, frame_offset, i, next_frame = 0;
    u32 previous_combo = 0, previous_variant = 0, count, first;
    u16 flags;
    s16 basis[9];
    pal3_combo_camera_pose_t value;
    if (!assets || !pose || target_variant > 5u || !combo_id) return -1;
    pack = &assets->combat.pack;
    section = pal3_pack_find_section(pack, PAL3_COMBO_CAMERA_SECTION);
    if (!section) return 0;
    if (!pack->data || section->stride != 1u || section->count != section->size ||
        section->offset > pack->size || section->size > pack->size - section->offset ||
        section->size < 20u) return -1;
    data = pack->data + section->offset;
    if (data[0] != 'P' || data[1] != '3' || data[2] != 'C' || data[3] != 'M' ||
        pal3_camera_u32(data + 4) != 1u || pal3_camera_u32(data + 16) != 30u)
        return -1;
    index_count = pal3_camera_u32(data + 8);
    total_frames = pal3_camera_u32(data + 12);
    if (!index_count || !total_frames || index_count > (section->size - 20u) / 16u)
        return -1;
    frame_offset = 20u + index_count * 16u;
    if (total_frames != (section->size - frame_offset) / 32u ||
        (section->size - frame_offset) % 32u) return -1;
    for (i = 0; i < index_count; ++i) {
        const u8 *entry = data + 20u + i * 16u;
        u32 id = pal3_camera_u32(entry), variant = pal3_camera_u32(entry + 4);
        first = pal3_camera_u32(entry + 8);
        count = pal3_camera_u32(entry + 12);
        if (!id || id > 65535u || variant > 5u || !count || first != next_frame ||
            first > total_frames || count > total_frames - first ||
            (i && (id < previous_combo || (id == previous_combo && variant <= previous_variant))))
            return -1;
        previous_combo = id; previous_variant = variant; next_frame = first + count;
        if (id == combo_id && variant == target_variant) selected = entry;
    }
    if (next_frame != total_frames) return -1;
    if (!selected) return 0;
    first = pal3_camera_u32(selected + 8); count = pal3_camera_u32(selected + 12);
    if (age_ticks >= count) age_ticks = count - 1u;
    frame = data + frame_offset + (first + age_ticks) * 32u;
    flags = pal3_camera_u16(frame + 30);
    if (flags & ~1u) return -1;
    if (!(flags & 1u)) return 0;
    for (i = 0; i < 9u; ++i) basis[i] = pal3_camera_s16(frame + 12u + i * 2u);
    if (!pal3_camera_basis_valid(basis)) return -1;
    value.eye_x_q16 = pal3_camera_s32(frame);
    value.eye_y_q16 = pal3_camera_s32(frame + 4);
    value.eye_z_q16 = pal3_camera_s32(frame + 8);
    value.right_x_q15 = basis[0]; value.right_y_q15 = basis[1]; value.right_z_q15 = basis[2];
    value.up_x_q15 = basis[3]; value.up_y_q15 = basis[4]; value.up_z_q15 = basis[5];
    value.forward_x_q15 = basis[6]; value.forward_y_q15 = basis[7]; value.forward_z_q15 = basis[8];
    *pose = value;
    return 1;
}
