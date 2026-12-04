#include "pal3_combo_weapon.h"

typedef struct __attribute__((packed)) pal3_combo_bone_disk {
    u16 actor_id, action, tick;
    u8 hand, reserved;
    s32 matrix[12];
} pal3_combo_bone_disk_t;
typedef struct __attribute__((packed)) pal3_combo_weapon_disk {
    u32 item_id;
    u16 model_id;
    u8 weapon_type, reserved;
} pal3_combo_weapon_disk_t;
_Static_assert(sizeof(pal3_combo_bone_disk_t)==56u,"bone record");
_Static_assert(sizeof(pal3_combo_weapon_disk_t)==8u,"equipment appearance record");

static const void *pal3_combo_weapon_rows(const pal3_asset_bundle_t *assets,
                                         u32 type, u32 stride, u32 *count)
{
    const pal3_pack_t *pack;
    const pal3_pack_section_t *section;
    if (!assets) return 0;
    pack=&assets->combat.pack;
    section=pal3_pack_find_section(pack,type);
    if (!section || !pack->data || section->stride!=stride ||
        section->offset>pack->size || section->size>pack->size-section->offset ||
        section->size%stride || section->count!=section->size/stride) return 0;
    *count=section->count;
    return pack->data+section->offset;
}
static u16 pal3_combo_weapon_model(const pal3_asset_bundle_t *assets,u32 item_id)
{
    u32 count=0u,first=0u;
    const pal3_combo_weapon_disk_t *rows=pal3_combo_weapon_rows(assets,
        PAL3_COMBO_WEAPON_SECTION,sizeof(*rows),&count);
    if (!rows || !item_id) return 0u;
    while (first<count) {
        u32 middle=first+(count-first)/2u;
        if (rows[middle].item_id<item_id) first=middle+1u;
        else if (rows[middle].item_id>item_id) count=middle;
        else return rows[middle].model_id;
    }
    return 0u;
}
int pal3_combo_weapon_prepare(pal3_asset_bundle_t *assets,u32 item_id)
{
    u16 model=pal3_combo_weapon_model(assets,item_id);
    if (!model) return 0;
    return pal3_asset_bundle_load_actor_clip(assets,model,"W")==PAL3_ASSET_OK ? 1 : -1;
}
static int pal3_combo_bone_compare(const pal3_combo_bone_disk_t *row,
                                  u16 actor,u16 action,u8 hand)
{
    if (row->actor_id!=actor) return row->actor_id<actor ? -1:1;
    if (row->action!=action) return row->action<action ? -1:1;
    if (row->hand!=hand) return row->hand<hand ? -1:1;
    return 0;
}
static int pal3_combo_weapon_bone(const pal3_asset_bundle_t *assets,
    const pal3_combo_actor_pose_t *pose,u16 actor_id,u8 hand,
    const pal3_combo_bone_disk_t **output)
{
    const pal3_combo_bone_disk_t *rows;
    u32 count=0u,first=0u,end,tick,limit;
    rows=pal3_combo_weapon_rows(assets,PAL3_COMBO_BONE_SECTION,sizeof(*rows),&count);
    if (!rows) return -1;
    end=count;
    while (first<end) {
        u32 middle=first+(end-first)/2u;
        if (pal3_combo_bone_compare(rows+middle,actor_id,pose->action,hand)<0) first=middle+1u;
        else end=middle;
    }
    if (first==count || pal3_combo_bone_compare(rows+first,actor_id,pose->action,hand)) return 0;
    limit=first;end=count;
    while(limit<end) {
        u32 middle=limit+(end-limit)/2u;
        if(pal3_combo_bone_compare(rows+middle,actor_id,pose->action,hand)<=0)limit=middle+1u;
        else end=middle;
    }
    tick=(u32)(((unsigned long long)pose->clip_seconds_q16*4800u+32768u)/65536u);
    end=limit;
    while (first<end) {
        u32 middle=first+(end-first)/2u;
        if (rows[middle].tick<tick) first=middle+1u;
        else end=middle;
    }
    if (first==limit || rows[first].tick!=tick || rows[first].reserved) return -1;
    *output=rows+first;
    return 1;
}
int pal3_combo_weapon_mesh(const pal3_asset_bundle_t *assets,
    const pal3_combo_actor_pose_t *pose,u16 actor_id,u32 item_id,u8 hand,
    pal3_actor_asset_t *mesh,pal3_actor_info_t *info,
    pal3_vec3_disk_t *vertices,u32 capacity)
{
    const pal3_combo_bone_disk_t *row;
    const s32 *matrix;
    const pal3_actor_asset_t *source;
    u32 index,axis;
    u16 model;
    int result;
    if (!pose || !mesh || !info || !vertices || hand>1u) return -1;
    if (!(hand ? pose->left_weapon : pose->right_weapon)) return 0;
    model=pal3_combo_weapon_model(assets,item_id);
    if (!model) return 0;
    if(pose->weapon_matrices)matrix=pose->weapon_matrices+hand*12u;
    else {
        result=pal3_combo_weapon_bone(assets,pose,actor_id,hand,&row);
        if (result<=0) return result;
        matrix=row->matrix;
    }
    source=pal3_asset_find_actor_clip(assets,model,"W");
    if (!source || !source->info || !source->frames || !source->info->vertex_count ||
        source->info->vertex_count>capacity) return -1;
    for (index=0u;index<source->info->vertex_count;++index) {
        const pal3_vec3_disk_t *v=source->frames+index;
        s16 result[3];
        for (axis=0u;axis<3u;++axis) {
            long long value=(long long)v->x*matrix[axis]+
                (long long)v->y*matrix[3u+axis]+
                (long long)v->z*matrix[6u+axis]+matrix[9u+axis];
            value/=65536;
            /* Match read_mv3's basis; the actor renderer reverses X/Z. */
            if (axis!=1u) value=-value;
            if (value<-32768 || value>32767) return -1;
            result[axis]=(s16)value;
        }
        vertices[index].x=result[0]; vertices[index].y=result[1]; vertices[index].z=result[2];
    }
    *mesh=*source; *info=*source->info; info->frame_count=1u;
    mesh->info=info; mesh->frames=vertices;
    return 1;
}

typedef struct __attribute__((packed)) pal3_combo_blade_point_disk {
    u16 model_id;
    u8 index,count;
    u32 color;
    s32 xyz_q16[3];
} pal3_combo_blade_point_disk_t;
typedef struct __attribute__((packed)) pal3_combo_blade_history_disk {
    u16 combo,tick,actor;
    u8 hand,reserved;
    u16 newer,older;
    u8 newer_alpha,older_alpha;
    u16 reserved2;
} pal3_combo_blade_history_disk_t;
_Static_assert(sizeof(pal3_combo_blade_point_disk_t)==20u,"blade point record");
_Static_assert(sizeof(pal3_combo_blade_history_disk_t)==16u,"blade history record");

static int pal3_combo_blade_compare(const pal3_combo_blade_history_disk_t *row,
                                    u16 combo,u32 age,u16 actor,u8 hand)
{
    if (row->combo!=combo) return row->combo<combo ? -1:1;
    if (row->tick!=age) return row->tick<age ? -1:1;
    if (row->actor!=actor) return row->actor<actor ? -1:1;
    if (row->hand!=hand) return row->hand<hand ? -1:1;
    return 0;
}
static int pal3_combo_blade_vertex(const pal3_combo_blade_point_disk_t *point,
    const pal3_combo_bone_disk_t *bone,const pal3_combo_actor_pose_t *pose,
    u8 alpha,pal3_blade_vertex_t *out)
{
    s32 local[3];long long world[3];u32 axis;
    for (axis=0u;axis<3u;++axis) {
        long long v=((long long)point->xyz_q16[0]*bone->matrix[axis]+
            (long long)point->xyz_q16[1]*bone->matrix[3u+axis]+
            (long long)point->xyz_q16[2]*bone->matrix[6u+axis])/65536+
            bone->matrix[9u+axis];
        if (v<-2147483647LL || v>2147483647LL) return -1;
        local[axis]=(s32)v;
    }
    world[0]=(long long)pose->x_q16+(((long long)local[0]*pose->facing_z_q15+
        (long long)local[2]*pose->facing_x_q15)/32768);
    world[1]=(long long)pose->y_q16+local[1];
    world[2]=(long long)pose->z_q16+((-(long long)local[0]*pose->facing_x_q15+
        (long long)local[2]*pose->facing_z_q15)/32768);
    for(axis=0u;axis<3u;++axis)if(world[axis]<-2147483647LL || world[axis]>2147483647LL)return -1;
    out->x_q16=(s32)world[0];out->y_q16=(s32)world[1];out->z_q16=(s32)world[2];
    out->argb=(point->color&0xffffffu)|((u32)alpha<<24);
    return 1;
}
int pal3_combo_weapon_trail(const pal3_asset_bundle_t *assets,u16 combo,u32 age,
    u16 actor,u8 formation,u32 item,u8 hand,u32 triangle,pal3_blade_vertex_t out[3])
{
    const pal3_combo_blade_point_disk_t *points;
    const pal3_combo_blade_history_disk_t *rows,*history;
    const pal3_combo_bone_disk_t *new_bone,*old_bone;
    pal3_combo_actor_pose_t newer,older;
    u32 count=0u,first=0u,end,point_count,node,per_segment,segment,index;
    u16 model;
    static const u8 sources[2][3]={ {0,1,1},{0,0,1} };
    static const u8 corners[2][3]={ {0,1,0},{0,1,1} };
    if (!assets || !out || hand>1u) return -1;
    model=pal3_combo_weapon_model(assets,item);
    if (!model) return 0;
    points=pal3_combo_weapon_rows(assets,PAL3_COMBO_BLADE_POINT_SECTION,sizeof(*points),&count);
    if (!points) return 0;
    end=count;
    while (first<end) {
        u32 middle=first+(end-first)/2u;
        if (points[middle].model_id<model) first=middle+1u; else end=middle;
    }
    if (first==count || points[first].model_id!=model) return 0;
    point_count=points[first].count;
    if (point_count<2u || point_count>16u || point_count>count-first) return -1;
    points+=first;
    for (index=0u;index<point_count;++index)
        if (points[index].model_id!=model || points[index].index!=index ||
            points[index].count!=point_count) return -1;
    per_segment=2u*(point_count-1u);segment=triangle/per_segment;
    node=(triangle%per_segment)/2u;
    rows=pal3_combo_weapon_rows(assets,PAL3_COMBO_BLADE_HISTORY_SECTION,sizeof(*rows),&count);
    if (!rows) return 0;
    first=0u;end=count;
    while (first<end) {
        u32 middle=first+(end-first)/2u;
        if (pal3_combo_blade_compare(rows+middle,combo,age,actor,hand)<0) first=middle+1u;
        else end=middle;
    }
    if (first==count || segment>=count-first) return 0;
    history=rows+first+segment;
    if (pal3_combo_blade_compare(history,combo,age,actor,hand)) return 0;
    if (history->reserved || history->reserved2 || history->newer>age ||
        history->older>history->newer) return -1;
    if (pal3_combo_actor_sample(assets,combo,history->newer,actor,formation,&newer)!=1 ||
        pal3_combo_actor_sample(assets,combo,history->older,actor,formation,&older)!=1 ||
        pal3_combo_weapon_bone(assets,&newer,actor,hand,&new_bone)!=1 ||
        pal3_combo_weapon_bone(assets,&older,actor,hand,&old_bone)!=1) return -1;
    for (index=0u;index<3u;++index) {
        int use_old=sources[triangle&1u][index];
        if (pal3_combo_blade_vertex(points+node+corners[triangle&1u][index],
            use_old?old_bone:new_bone,use_old?&older:&newer,
            use_old?history->older_alpha:history->newer_alpha,out+index)<0) return -1;
    }
    return 1;
}
