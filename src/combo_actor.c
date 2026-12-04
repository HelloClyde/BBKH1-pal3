#include "pal3_combo_actor.h"

/* All samples come from the installed original Action update at 0x4c0c10.
 * Actors are keyed by original IDs, independent of lineup element/party order. */
typedef struct __attribute__((packed)) pal3_combo_actor_sample_disk {
    u16 combo_id, tick, actor_id, action;
    s32 x_q16, y_q16, z_q16;
    s16 facing_x_q15, facing_z_q15;
    u8 alpha, formation;
    signed char left_weapon, right_weapon;
    u32 clip_seconds_q16;
} pal3_combo_actor_sample_disk_t;

_Static_assert(sizeof(pal3_combo_actor_sample_disk_t) == 32u,
               "original combo actor sample disk size");

static const u16 pal3_combo_actor_ids[5] = {101u, 104u, 106u, 107u, 102u};

static void pal3_combo_actor_name(u16 action, char name[8])
{
    char reverse[5];
    u32 count = 0u, at = 1u;
    name[0] = 'Z';
    do {
        reverse[count++] = (char)('0' + action % 10u);
        action = (u16)(action / 10u);
    } while (action);
    if (count == 1u) name[at++] = '0';
    while (count) name[at++] = reverse[--count];
    name[at] = '\0';
}

static u32 pal3_combo_actor_lower(const pal3_combo_actor_sample_disk_t *rows,
                                 u32 count, u32 combo_id)
{
    u32 first = 0u;
    while (first < count) {
        u32 middle = first + (count - first) / 2u;
        if (rows[middle].combo_id < combo_id) first = middle + 1u;
        else count = middle;
    }
    return first;
}

static int pal3_combo_actor_rows(const pal3_asset_bundle_t *assets, u16 id,
                                const pal3_combo_actor_sample_disk_t **rows,
                                u32 *count)
{
    const pal3_pack_t *pack;
    const pal3_pack_section_t *section;
    const pal3_combo_actor_sample_disk_t *all;
    u32 start, end;
    if (!assets || !rows || !count) return -1;
    pack = &assets->combat.pack;
    section = pal3_pack_find_section(pack, PAL3_COMBO_ACTOR_SECTION);
    if (!section) return 0;
    if (!pack->data || section->stride != sizeof(*all) ||
        section->offset > pack->size || section->size > pack->size - section->offset ||
        section->size % sizeof(*all) || section->count != section->size / sizeof(*all))
        return -1;
    all = (const pal3_combo_actor_sample_disk_t *)(pack->data + section->offset);
    start = pal3_combo_actor_lower(all, section->count, id);
    end = pal3_combo_actor_lower(all, section->count, (u32)id + 1u);
    if (start == end) return 0;
    if ((end - start) % 30u || all[start].tick != 0u ||
        (u32)all[end - 1u].tick + 1u != (end - start) / 30u)
        return -1;
    *rows = all + start;
    *count = end - start;
    return 1;
}

int pal3_combo_actor_prepare(pal3_asset_bundle_t *assets, u16 combo_id)
{
    const pal3_combo_actor_sample_disk_t *rows;
    u32 count, index, used = 0u, seen;
    u32 clips[64];
    int result = pal3_combo_actor_rows(assets, combo_id, &rows, &count);
    if (result <= 0) return result;
    for (index = 0u; index < count; ++index) {
        char name[8];
        u32 key;
        if (rows[index].actor_id != pal3_combo_actor_ids[(index % 30u) / 6u] ||
            rows[index].tick != index / 30u || rows[index].combo_id != combo_id ||
            !rows[index].action || rows[index].formation != index % 6u + 1u) return -1;
        key = ((u32)rows[index].actor_id << 16) | rows[index].action;
        for (seen = 0u; seen < used && clips[seen] != key; ++seen) { }
        if (seen < used) continue;
        if (used == 64u) return -1;
        pal3_combo_actor_name(rows[index].action, name);
        if (pal3_asset_bundle_load_actor_clip(assets, rows[index].actor_id, name) != PAL3_ASSET_OK)
            return -1;
        clips[used++] = key;
    }
    return 1;
}

typedef struct __attribute__((packed)) pal3_combo_frame_time_disk {
    u16 actor,action,frame,tick;
} pal3_combo_frame_time_disk_t;

static int pal3_combo_actor_native_frame(const pal3_asset_bundle_t *assets,
    u16 actor,u16 action,u32 seconds_q16,u32 frames,pal3_combo_actor_pose_t *pose)
{
    const pal3_pack_t *pack=&assets->combat.pack;
    const pal3_pack_section_t *section=pal3_pack_find_section(pack,PAL3_COMBO_FRAME_TIME_SECTION);
    const pal3_combo_frame_time_disk_t *rows;
    u32 first=0u,end,index,tick;
    if (!section) return 0;
    if (section->stride!=sizeof(*rows) || section->offset>pack->size ||
        section->size>pack->size-section->offset || section->size%sizeof(*rows) ||
        section->count!=section->size/sizeof(*rows)) return -1;
    rows=(const void*)(pack->data+section->offset);end=section->count;
    while(first<end) {
        u32 middle=first+(end-first)/2u;
        if(rows[middle].actor<actor || (rows[middle].actor==actor && rows[middle].action<action))first=middle+1u;
        else end=middle;
    }
    if(frames>section->count-first) return -1;
    rows+=first;
    for(index=0u;index<frames;++index)
        if(rows[index].actor!=actor || rows[index].action!=action || rows[index].frame!=index ||
            (!index && rows[index].tick) || (index && rows[index].tick<=rows[index-1u].tick)) return -1;
    tick=(u32)(((unsigned long long)seconds_q16*4800u+32768u)/65536u);
    first=0u;end=frames;
    while(first+1u<end) {
        u32 middle=first+(end-first)/2u;
        if(rows[middle].tick<=tick)first=middle;else end=middle;
    }
    pose->frame=first;pose->next_frame=first;pose->frame_fraction_q16=0u;
    if(first+1u<frames) {
        pose->next_frame=first+1u;
        pose->frame_fraction_q16=(tick-rows[first].tick)*65536u/(rows[first+1u].tick-rows[first].tick);
    }
    return 1;
}

int pal3_combo_actor_mesh(const pal3_combo_actor_pose_t *pose,
    pal3_actor_asset_t *mesh,pal3_actor_info_t *info,pal3_vec3_disk_t *vertices,u32 capacity)
{
    const pal3_actor_asset_t *source;
    const pal3_vec3_disk_t *a,*b;u32 index;
    if(!pose || !mesh || !info || !vertices || !(source=pose->actor) || !source->info ||
        !source->frames || source->info->vertex_count>capacity ||
        pose->frame>=source->info->frame_count || pose->next_frame>=source->info->frame_count ||
        pose->frame_fraction_q16>65536u) return -1;
    a=source->frames+pose->frame*source->info->vertex_count;
    b=source->frames+pose->next_frame*source->info->vertex_count;
    for(index=0u;index<source->info->vertex_count;++index) {
        vertices[index].x=(s16)(a[index].x+((long long)b[index].x-a[index].x)*pose->frame_fraction_q16/65536);
        vertices[index].y=(s16)(a[index].y+((long long)b[index].y-a[index].y)*pose->frame_fraction_q16/65536);
        vertices[index].z=(s16)(a[index].z+((long long)b[index].z-a[index].z)*pose->frame_fraction_q16/65536);
    }
    *mesh=*source;*info=*source->info;info->frame_count=1u;
    mesh->info=info;mesh->frames=vertices;return 1;
}

int pal3_combo_actor_sample(const pal3_asset_bundle_t *assets, u16 combo_id,
                           u32 age_ticks, u16 actor_id, u8 formation, pal3_combo_actor_pose_t *pose)
{
    const pal3_combo_actor_sample_disk_t *rows, *row;
    const pal3_actor_asset_t *actor;
    u32 count, slot, frame, duration;
    char name[8];
    int result;
    if (!pose || formation < 1u || formation > 6u) return -1;
    for (slot = 0u; slot < 5u && pal3_combo_actor_ids[slot] != actor_id; ++slot) { }
    if (slot == 5u) return 0;
    result = pal3_combo_actor_rows(assets, combo_id, &rows, &count);
    if (result <= 0) return result;
    if (age_ticks >= count / 30u) age_ticks = count / 30u - 1u;
    row = rows + age_ticks * 30u + slot * 6u + formation - 1u;
    if (row->actor_id != actor_id || row->combo_id != combo_id ||
        row->tick != age_ticks || !row->action || row->formation != formation) return -1;
    pal3_combo_actor_name(row->action, name);
    actor = pal3_asset_find_actor_clip(assets, actor_id, name);
    if (!actor || !actor->info || !actor->info->frame_count) return -1;
    duration = actor->duration_ticks;
    if (!duration) duration = actor->info->frame_count * 2u;
    /* MV3 duration remains native; never stretch a clip to a task's length. */
    frame = (u32)(((unsigned long long)row->clip_seconds_q16 * 30u * actor->info->frame_count) /
                  ((unsigned long long)duration * 65536u));
    /* Original GotoAction(name,NULL,NULL) selects its full finite range;
     * gbActor::Update 0x100033f2..0x10003406 clamps at range end, it does
     * not loop while an Action task owns the actor. */
    if (frame >= actor->info->frame_count) frame = actor->info->frame_count - 1u;
    pose->actor = actor;
    pose->weapon_matrices=0;
    pose->x_q16 = row->x_q16; pose->y_q16 = row->y_q16; pose->z_q16 = row->z_q16;
    pose->facing_x_q15 = row->facing_x_q15; pose->facing_z_q15 = row->facing_z_q15;
    pose->clip_seconds_q16 = row->clip_seconds_q16;
    pose->frame = frame; pose->next_frame=frame;pose->frame_fraction_q16=0u;
    if(pal3_combo_actor_native_frame(assets,actor_id,row->action,row->clip_seconds_q16,
            actor->info->frame_count,pose)<0) return -1;
    pose->action = row->action; pose->alpha = row->alpha;
    pose->left_weapon = row->left_weapon; pose->right_weapon = row->right_weapon;
    return 1;
}
