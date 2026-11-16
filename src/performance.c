#include "bda_sdk.h"
#include "pal3_performance.h"
#include "pal3_memory.h"
#include "pal3_combo_actor.h"

typedef struct __attribute__((packed)) performance_frame {
    u32 offset, size, count, crc;
} performance_frame_t;
typedef struct performance_state {
    u16 combo;
    u32 frame_count, max_quads, texture_count, sound_count, geometry_offset;
    u32 geometry_size, pixel_count, alpha_count, packed_capacity, loaded_age;
    char path[32];
    performance_frame_t *frames;
    pal3_performance_texture_t *textures;
    pal3_performance_sound_t *sounds;
    u16 *pixels;
    u8 *alpha, *packed;
    pal3_performance_quad_t *quads;
} performance_state_t;
static performance_state_t state;
_Static_assert(sizeof(pal3_performance_quad_t) == 64u, "performance quad format");

static u32 crc_update(u32 crc, const void *input, u32 size)
{
    static const u32 table[16] = {
        0x00000000u,0x1db71064u,0x3b6e20c8u,0x26d930acu,
        0x76dc4190u,0x6b6b51f4u,0x4db26158u,0x5005713cu,
        0xedb88320u,0xf00f9344u,0xd6d6a3e8u,0xcb61b38cu,
        0x9b64c2b0u,0x86d3d2d4u,0xa00ae278u,0xbdbdf21cu
    };
    const u8 *bytes = (const u8 *)input;
    u32 i;
    for (i = 0u; i < size; ++i) {
        crc ^= bytes[i];
        crc = (crc >> 4) ^ table[crc & 15u];
        crc = (crc >> 4) ^ table[crc & 15u];
    }
    return crc;
}

void pal3_performance_release(void)
{
    pal3_memory_free(state.frames); pal3_memory_free(state.textures);
    pal3_memory_free(state.sounds); pal3_memory_free(state.pixels);
    pal3_memory_free(state.alpha); pal3_memory_free(state.packed);
    pal3_memory_free(state.quads);
    bda_memset(&state, 0, sizeof(state));
}

u16 pal3_performance_current(void) { return state.combo; }

u32 pal3_performance_duration(const pal3_asset_bundle_t *assets, u16 combo)
{
    const pal3_pack_section_t *section;
    const u32 *rows;
    u32 i;
    if (!assets || combo < 501u || combo > 510u) return 0u;
    section = pal3_pack_find_section(&assets->combat.pack, PAL3_PERFORMANCE_INDEX_SECTION);
    if (!section || !assets->combat.pack.data || section->stride != 16u ||
        section->count > 10u || section->size != section->count * 16u ||
        section->offset > assets->combat.pack.size ||
        section->size > assets->combat.pack.size - section->offset) return 0u;
    rows = (const u32 *)(assets->combat.pack.data + section->offset);
    for (i = 0u; i < section->count; ++i)
        if (rows[i*4u] == combo && rows[i*4u+1u] <= 3600u)
            return rows[i*4u+1u];
    return 0u;
}

static void *load_section(const pal3_pack_section_t *section, u32 stride, u32 limit)
{
    void *data;
    u32 offset;
    if (section->stride != stride || section->size > limit ||
        section->count > limit / stride || section->size != section->count * stride)
        return 0;
    data = pal3_memory_alloc(section->size ? section->size : 4u);
    if (!data) return 0;
    for (offset = 0u; offset < section->size;) {
        u32 length = section->size - offset;
        if (length > 1024u*1024u) length = 1024u*1024u;
        if (!pal3_asset_read_slice(state.path, section->offset + offset,
                                  (u8 *)data + offset, length, 0)) {
            pal3_memory_free(data); return 0;
        }
        offset += length;
    }
    return data;
}

int pal3_performance_prepare(pal3_asset_bundle_t *assets, u16 combo)
{
    pal3_pack_header_t header;
    pal3_pack_section_t sections[7];
    u32 info[8], total, i, j, crc = 0xffffffffu;
    u32 duration = pal3_performance_duration(assets, combo);
    if (!duration) { pal3_performance_release(); return 0; }
    if (state.combo == combo) return 1;
    pal3_performance_release();
    bda_memcpy(state.path, "A:\\PAL3\\combat\\perf000.p3b", 27u);
    state.path[19] = (char)('0' + combo / 100u);
    state.path[20] = (char)('0' + combo / 10u % 10u);
    state.path[21] = (char)('0' + combo % 10u);
    if (!pal3_asset_read_slice(state.path, 0u, &header, sizeof(header), &total) ||
        header.magic != PAL3_MAGIC_COMBAT || header.format_version != 1u ||
        header.header_size != 64u || header.section_table_offset != 64u ||
        header.section_count != 7u || header.file_size != total || header.reserved ||
        !pal3_asset_read_slice(state.path, 64u, sections, sizeof(sections), 0)) goto fail;
    for (i = 0u; i < 7u; ++i) {
        if (sections[i].type != 0x70012u+i || sections[i].flags ||
            (sections[i].offset & 3u) || sections[i].offset < 64u+sizeof(sections) ||
            sections[i].offset > total || sections[i].size > total-sections[i].offset)
            goto fail;
        for (j = 0u; j < i; ++j)
            if (sections[i].offset < sections[j].offset+sections[j].size &&
                sections[j].offset < sections[i].offset+sections[i].size) goto fail;
    }
    if (sections[0].size != sizeof(info) || sections[0].count != 1u ||
        sections[0].stride != sizeof(info) ||
        !pal3_asset_read_slice(state.path, sections[0].offset, info, sizeof(info), 0) ||
        info[0] != combo || info[1] != 30u || info[2] != duration ||
        !info[3] || info[3] > 8192u || !info[4] || info[4] > 256u ||
        info[5] != sizeof(pal3_performance_quad_t) || info[6] != 1u) goto fail;
    state.frame_count = info[2]; state.max_quads = info[3]; state.texture_count = info[4];
    state.geometry_offset = sections[2].offset; state.geometry_size = sections[2].size;
    if (sections[2].stride != 1u || sections[2].count != sections[2].size) goto fail;
    state.frames = load_section(&sections[1], 16u, 3600u*16u);
    state.textures = load_section(&sections[3], 24u, 256u*24u);
    state.pixels = load_section(&sections[4], 2u, 8u*1024u*1024u);
    state.alpha = load_section(&sections[5], 1u, 4u*1024u*1024u);
    state.sounds = load_section(&sections[6], 16u, 4096u*16u);
    if (!state.frames || !state.textures || !state.pixels || !state.alpha || !state.sounds ||
        sections[1].count != state.frame_count || sections[3].count != state.texture_count)
        goto fail;
    state.pixel_count = sections[4].count; state.alpha_count = sections[5].count;
    state.sound_count = sections[6].count;
    crc = crc_update(crc, state.frames, sections[1].size);
    crc = crc_update(crc, state.textures, sections[3].size);
    crc = crc_update(crc, state.pixels, sections[4].size);
    crc = crc_update(crc, state.alpha, sections[5].size);
    crc = crc_update(crc, state.sounds, sections[6].size);
    if (~crc != info[7]) goto fail;
    for (i = 0u; i < state.texture_count; ++i) {
        const pal3_performance_texture_t *t = state.textures+i;
        u32 n;
        if (!t->width || !t->height || t->width > 2048u || t->height > 2048u ||
            t->flags || t->reserved) goto fail;
        n = t->width * t->height;
        if (t->first_pixel > state.pixel_count || n > state.pixel_count-t->first_pixel ||
            t->first_alpha > state.alpha_count || n > state.alpha_count-t->first_alpha)
            goto fail;
    }
    for (i = 0u; i < state.frame_count; ++i) {
        const performance_frame_t *f = state.frames+i;
        if (f->count > state.max_quads || f->offset > state.geometry_size ||
            f->size > state.geometry_size-f->offset || f->size > 1024u*1024u ||
            (!f->count && (f->size || f->crc))) goto fail;
        if (f->size > state.packed_capacity) state.packed_capacity=f->size;
    }
    for (i = 0u; i < state.sound_count; ++i) {
        const pal3_performance_sound_t *s = state.sounds+i;
        if (s->tick >= state.frame_count || !s->name[0] || s->name[11] ||
            (i && s->tick < state.sounds[i-1u].tick)) goto fail;
        for (j = 0u; j < 11u && s->name[j]; ++j)
            if (!((s->name[j]>='a' && s->name[j]<='z') ||
                  (s->name[j]>='0' && s->name[j]<='9'))) goto fail;
    }
    state.packed = pal3_memory_alloc(state.packed_capacity ? state.packed_capacity : 4u);
    state.quads = pal3_memory_alloc(state.max_quads*sizeof(*state.quads));
    if (!state.packed || !state.quads || pal3_combo_actor_prepare(assets,combo) < 0) goto fail;
    state.combo = combo; state.loaded_age = 0xffffffffu;
    return 1;
fail:
    pal3_performance_release(); return -1;
}

static int lz4_decode(const u8 *source, u32 size, u8 *output, u32 expected)
{
    u32 at=0u, out=0u;
    while (at < size) {
        u32 token=source[at++], literal=token>>4, match=token&15u, offset, i;
        if (literal == 15u) { u32 extra; do {
            if (at>=size) return 0;
            extra=source[at++]; literal+=extra;
            if (literal>expected) return 0;
        } while (extra==255u); }
        if (literal>size-at || literal>expected-out) return 0;
        bda_memcpy(output+out,source+at,literal); at+=literal; out+=literal;
        if (at==size) return out==expected;
        if (size-at<2u) return 0;
        offset=(u32)source[at] | ((u32)source[at+1u]<<8); at+=2u;
        if (!offset || offset>out) return 0;
        if (match==15u) { u32 extra; do {
            if (at>=size) return 0;
            extra=source[at++]; match+=extra;
            if (match>expected) return 0;
        } while (extra==255u); }
        match+=4u;
        if (match>expected-out) return 0;
        for (i=0u;i<match;++i) output[out+i]=output[out+i-offset];
        out+=match;
    }
    return out==expected;
}

int pal3_performance_unpack_frame(const u8 *source,u32 size,void *output,u32 expected,u32 crc)
{
    return source && output && lz4_decode(source,size,output,expected) &&
        ~crc_update(0xffffffffu,output,expected)==crc;
}

int pal3_performance_unpack_frame32(const u8 *source,u32 size,void *output,
    u32 expected,u32 crc,void *scratch,u32 scratch_size)
{
    u32 padded,base;
    if(!source || !output || !scratch || !expected || (expected&63u) ||
       expected>8192u*64u)return 0;
    padded=(expected+2047u)&~2047u;
    if(padded>scratch_size || !lz4_decode(source,size,scratch,padded))return 0;
    for(base=0u;base<expected;base+=2048u) {
        const u8 *planes=(const u8 *)scratch+base;
        u32 quads=(expected-base)/64u;
        if(quads>32u)quads=32u;
        for(u32 q=0u;q<quads;++q) {
            u32 *dst=(u32 *)((u8 *)output+base+q*64u);
            for(u32 word=0u;word<16u;++word) {
                const u8 *p=planes+word*128u+q;
                dst[word]=(u32)p[0]|((u32)p[32]<<8)|
                    ((u32)p[64]<<16)|((u32)p[96]<<24);
            }
        }
    }
    return ~crc_update(0xffffffffu,output,expected)==crc;
}

int pal3_performance_frame(u32 age, const pal3_performance_quad_t **quads, u32 *count)
{
    const performance_frame_t *frame;
    u32 i;
    if (!quads || !count) return -1;
    *quads=0; *count=0;
    if (!state.combo || age>=state.frame_count) return 0;
    frame=state.frames+age;
    if (state.loaded_age!=age && frame->count) {
        if (!pal3_asset_read_slice(state.path,state.geometry_offset+frame->offset,
                                  state.packed,frame->size,0) ||
            !lz4_decode(state.packed,frame->size,(u8 *)state.quads,frame->count*sizeof(*state.quads)) ||
            ~crc_update(0xffffffffu,state.quads,frame->count*sizeof(*state.quads))!=frame->crc)
            return -1;
        for (i=0u;i<frame->count;++i)
            if (state.quads[i].texture>=state.texture_count || (state.quads[i].flags&~15u))
                return -1;
    }
    state.loaded_age=age; *quads=state.quads; *count=frame->count;
    return 1;
}

const pal3_performance_texture_t *pal3_performance_texture(u32 index)
{ return state.combo && index<state.texture_count ? state.textures+index : 0; }
const u16 *pal3_performance_pixels(void) { return state.pixels; }
const u8 *pal3_performance_alpha(void) { return state.alpha; }
const pal3_performance_sound_t *pal3_performance_sounds(u32 age, u32 *count)
{
    u32 i,first;
    if (!count) return 0;
    *count=0u;
    for (i=0u;i<state.sound_count && state.sounds[i].tick<age;++i) { }
    first=i;
    while(i<state.sound_count && state.sounds[i].tick==age) ++i;
    *count=i-first;
    return *count ? state.sounds+first : 0;
}
