/* Static-sector hierarchy only. Original sector/triangle draw order remains.
 * Leaves contain the original conservative sector boxes (including their
 * integer-centre/extent padding), not merely the authored geometry. */
typedef struct pal3_sector_bvh_node {
    s32 low[3],high[3];
    u16 first,count,left,right;
} pal3_sector_bvh_node_t;
struct pal3_sector_bvh {
    const pal3_scene_sector_disk_t *sectors;
    u32 sector_count,static_count,node_count,used,bytes;
    pal3_sector_bvh_node_t *nodes;
    u16 *ids;
    u8 *mask;
#if defined(PAL3_PRECOMPUTED_VISIBILITY) && PAL3_PRECOMPUTED_VISIBILITY
    pal3_pack_t visibility;
    const u32 *visibility_meta;
    const s32 *visibility_views;
    const u8 *visibility_slots,*visibility_masks;
#endif
};
#if defined(PAL3_PRECOMPUTED_VISIBILITY) && PAL3_PRECOMPUTED_VISIBILITY
#include "visibility_cells_runtime.inc"
#endif
static void pal3_sector_bvh_destroy(pal3_sector_bvh_t *b)
{
    if(!b)return;
#if defined(PAL3_PRECOMPUTED_VISIBILITY) && PAL3_PRECOMPUTED_VISIBILITY
    pal3_pack_unload(&b->visibility);
#endif
    pal3_memory_free(b);
}
static u32 pal3_sector_bvh_nodes(u32 count)
{return count<=8u ? 1u:1u+pal3_sector_bvh_nodes(count/2u)+pal3_sector_bvh_nodes(count-count/2u);}
static void pal3_sector_original_box(const pal3_scene_sector_disk_t *s,s32 low[3],s32 high[3])
{
    s32 a[3]={s->minimum_x,s->minimum_y,s->minimum_z};
    s32 b[3]={s->maximum_x,s->maximum_y,s->maximum_z};
    for(u32 j=0;j<3u;++j){s32 c=(a[j]+b[j])/2,e=(b[j]-a[j]+1)/2;low[j]=c-e;high[j]=c+e;}
}
static s32 pal3_sector_bvh_center(const pal3_sector_bvh_t *b,u16 id,u32 axis)
{
    const pal3_scene_sector_disk_t *s=&b->sectors[id];
    if(axis==0u)return ((s32)s->minimum_x+s->maximum_x)/2;
    if(axis==1u)return ((s32)s->minimum_y+s->maximum_y)/2;
    return ((s32)s->minimum_z+s->maximum_z)/2;
}
static int pal3_sector_bvh_less(const pal3_sector_bvh_t *b,u16 a,u16 c,u32 axis)
{s32 x=pal3_sector_bvh_center(b,a,axis),y=pal3_sector_bvh_center(b,c,axis);return x<y || (x==y && a<c);}
static void pal3_sector_bvh_select(pal3_sector_bvh_t *b,u32 first,u32 count,u32 nth,u32 axis)
{
    s32 lo=(s32)first,hi=(s32)(first+count-1u);
    while(lo<hi){s32 i=lo,j=hi;u16 pivot=b->ids[(u32)(lo+(hi-lo)/2)];
        while(i<=j){while(i<=hi && pal3_sector_bvh_less(b,b->ids[i],pivot,axis))++i;
            while(j>=lo && pal3_sector_bvh_less(b,pivot,b->ids[j],axis))--j;
            if(i<=j){u16 t=b->ids[i];b->ids[i]=b->ids[j];b->ids[j]=t;++i;--j;}}
        if((s32)nth<=j)hi=j;else if((s32)nth>=i)lo=i;else break;
    }
}
static u16 pal3_sector_bvh_build_node(pal3_sector_bvh_t *b,u32 first,u32 count)
{
    u16 index=(u16)b->used++;pal3_sector_bvh_node_t *n=&b->nodes[index];
    pal3_sector_original_box(&b->sectors[b->ids[first]],n->low,n->high);
    for(u32 i=1u;i<count;++i){s32 low[3],high[3];pal3_sector_original_box(&b->sectors[b->ids[first+i]],low,high);
        for(u32 j=0;j<3u;++j){if(low[j]<n->low[j])n->low[j]=low[j];if(high[j]>n->high[j])n->high[j]=high[j];}}
    n->first=(u16)first;n->count=(u16)count;n->left=n->right=0u;
    if(count>8u){u32 axis=0u;if(n->high[1]-n->low[1]>n->high[axis]-n->low[axis])axis=1u;
        if(n->high[2]-n->low[2]>n->high[axis]-n->low[axis])axis=2u;
        u32 left=count/2u;pal3_sector_bvh_select(b,first,count,first+left,axis);
        n->left=pal3_sector_bvh_build_node(b,first,left);n->right=pal3_sector_bvh_build_node(b,first+left,count-left);}
    return index;
}
static pal3_sector_bvh_t *pal3_sector_bvh_build(pal3_map_geometry_t *g,const pal3_scene_asset_t *scene)
{
    if(g->sector_bvh_attempted)return g->sector_bvh;
    g->sector_bvh_attempted=1u;
    u32 count=scene->sector_count,statics=0u;
    if(!count || count>65535u || !scene->sectors)return 0;
    for(u32 i=0;i<count;++i){const pal3_scene_sector_disk_t *s=&scene->sectors[i];
        if(s->object_id!=PAL3_NO_OBJECT_ID)continue;
        if(s->minimum_x>s->maximum_x || s->minimum_y>s->maximum_y || s->minimum_z>s->maximum_z)return 0;
        ++statics;}
    if(!statics)return 0;
    u32 nodes=pal3_sector_bvh_nodes(statics),bytes=sizeof(pal3_sector_bvh_t)+nodes*sizeof(pal3_sector_bvh_node_t)+count*3u;
    /* Optional cache has a bounded budget; large scenes keep the old path. */
    if(nodes>65535u || bytes>131072u)return 0;
    pal3_sector_bvh_t *b=pal3_memory_alloc(bytes);
    if(!b || (u32)b==0xffffffffu)return 0;
    bda_memset(b,0,sizeof(*b));b->sectors=scene->sectors;b->sector_count=count;b->static_count=statics;b->node_count=nodes;b->bytes=bytes;
    b->nodes=(pal3_sector_bvh_node_t *)(b+1);b->ids=(u16 *)(b->nodes+nodes);b->mask=(u8 *)(b->ids+count);
    u32 a=0u,d=statics;
    for(u32 i=0;i<count;++i)if(scene->sectors[i].object_id==PAL3_NO_OBJECT_ID)b->ids[a++]=(u16)i;else b->ids[d++]=(u16)i;
    (void)pal3_sector_bvh_build_node(b,0u,statics);
#if defined(PAL3_PRECOMPUTED_VISIBILITY) && PAL3_PRECOMPUTED_VISIBILITY
    pal3_visibility_load(b,scene);
#endif
    g->sector_bvh=b;return b;
}
static int pal3_sector_bvh_safe(const pal3_sector_bvh_t *b,const pal3_scene_asset_t *scene,
    const pal3_game_t *game,const pal3_accel_camera_t *camera)
{
    if(game->world_rotation_active || game->sailing_active || game->combat.active ||
        (game->camera_mode!=PAL3_CAMERA_FOLLOW && game->camera_mode!=PAL3_CAMERA_SCRIPT))return 0;
    s32 focal=pal3_camera_focal_length(scene->info,game),cx=pal3_camera_center_x(game),cy=pal3_camera_center_y(scene->info,game);
    if(focal<=0 || cx<0 || cx>(s32)PAL3_LOGICAL_WIDTH || cy<0 || cy>(s32)PAL3_LOGICAL_HEIGHT)return 0;
    const pal3_sector_bvh_node_t *root=&b->nodes[0];u32 distance[3];
    for(u32 j=0;j<3u;++j){long long lo=(long long)root->low[j]-camera->eye[j],hi=(long long)root->high[j]-camera->eye[j];
        if(lo<0)lo=-lo;if(hi<0)hi=-hi;long long maximum=lo>hi?lo:hi;
        /* Parent centre rounding can pad a raw union endpoint by one.
         * Two world units cover that before the signed-dot safety proof. */
        if(maximum>2147483645LL)return 0;distance[j]=(u32)maximum+2u;}
    for(u32 row=0;row<3u;++row){unsigned long long sum=0u;
        for(u32 j=0;j<3u;++j){s32 q=camera->basis[row*3u+j];if(q<-32768 || q>32767)return 0;
            sum+=(unsigned long long)distance[j]*(u32)(q<0?-q:q);}
        /* Guarantees every original/parent centre dot and radius is in the
         * original signed32 arithmetic range. Uncertain overflow falls back. */
        if(sum>2147483647u)return 0;
    }
    return 1;
}
static void pal3_sector_bvh_visit(pal3_sector_bvh_t *b,u16 index,
    const pal3_scene_asset_t *scene,const pal3_game_t *game,const pal3_accel_camera_t *camera,const u8 *visibility)
{
    const pal3_sector_bvh_node_t *n=&b->nodes[index];s32 center[3],extent[3],position[3],radius[3],delta[3];
    u32 classification=1u;
#if defined(PAL3_PRECOMPUTED_VISIBILITY) && PAL3_PRECOMPUTED_VISIBILITY
    if(visibility && b->visibility_slots[index]!=255u){
        u32 slot=b->visibility_slots[index];classification=(visibility[slot/4u]>>((slot&3u)*2u))&3u;
        if(!classification){++pal3_visibility_stats[4];return;}
        if(classification==2u)++pal3_visibility_stats[5];
    }
#else
    (void)visibility;
#endif
    if(classification!=2u){
    for(u32 j=0;j<3u;++j){center[j]=(n->low[j]+n->high[j])/2;extent[j]=(n->high[j]-n->low[j]+1)/2;delta[j]=center[j]-camera->eye[j];}
    for(u32 row=0;row<3u;++row){s32 x=camera->basis[row*3u],y=camera->basis[row*3u+1u],z=camera->basis[row*3u+2u];
        position[row]=(delta[0]*x+delta[1]*y+delta[2]*z)/32768;
        radius[row]=(extent[0]*(x<0?-x:x)+extent[1]*(y<0?-y:y)+extent[2]*(z<0?-z:z))/32768+2;
    }
    if(!pal3_camera_bounds_visible(scene->info,game,position[0],position[1],position[2],radius[0],radius[1],radius[2],1900))return;
    }
    if(n->count<=8u){for(u32 j=0;j<n->count;++j)b->mask[b->ids[n->first+j]]=1u;return;}
    pal3_sector_bvh_visit(b,n->left,scene,game,camera,visibility);pal3_sector_bvh_visit(b,n->right,scene,game,camera,visibility);
}
static const u8 *pal3_sector_bvh_prepare(pal3_map_geometry_t *g,const pal3_scene_asset_t *scene,
    const pal3_game_t *game,const pal3_accel_camera_t *camera)
{
    /* Unsupported view modes do not consume optional cold-cache memory. */
    if(!g || game->world_rotation_active || game->sailing_active || game->combat.active ||
        (game->camera_mode!=PAL3_CAMERA_FOLLOW && game->camera_mode!=PAL3_CAMERA_SCRIPT))return 0;
    if(g->sector_bvh && (g->sector_bvh->sectors!=scene->sectors || g->sector_bvh->sector_count!=scene->sector_count)){
        pal3_sector_bvh_destroy(g->sector_bvh);g->sector_bvh=0;g->sector_bvh_attempted=0u;}
    pal3_sector_bvh_t *b=pal3_sector_bvh_build(g,scene);
    if(!b || !pal3_sector_bvh_safe(b,scene,game,camera))return 0;
    bda_memset(b->mask,0,b->sector_count);
    for(u32 j=b->static_count;j<b->sector_count;++j)b->mask[b->ids[j]]=1u;
    const u8 *visibility=0;
#if defined(PAL3_PRECOMPUTED_VISIBILITY) && PAL3_PRECOMPUTED_VISIBILITY
    visibility=pal3_visibility_row(b,scene,game,camera);
#endif
    pal3_sector_bvh_visit(b,0u,scene,game,camera,visibility);return b->mask;
}
