/* Optional cold-path diagnostics. No logging, OS calls or per-frame writes.
 * [0]triangle count [1]unique used [2]failed allocation bits [3]status
 * [4]last failed payload bytes [5]stage [6]hash capacity [7]point bytes.
 * allocation bits: table=1 indices=2 keys=4 owner=8 points=16 mip=32
 * tile=64 fallback-owner=128. status: ready=1 alloc-fallback=2
 * sector-range=3 conflicting-object=4 invalid-count=5 missing-header=6
 * paged-ready=7 page-allocation-failure=8. Stage 9 allocates pages;
 * page failures retain points bit16 and their actual failed payload. */
#if defined(PAL3_MAP_INDEX_DIAG) && PAL3_MAP_INDEX_DIAG
volatile u32 pal3_map_index_diag[8];
#define PAL3_MIDX_SET(i,v) (pal3_map_index_diag[(i)]=(v))
static void *pal3_map_index_alloc(u32 bytes,u32 bit)
{
    void *p=pal3_memory_alloc(bytes);
    if(!p){pal3_map_index_diag[2]|=bit;pal3_map_index_diag[4]=bytes;}
    return p;
}
#else
#define PAL3_MIDX_SET(i,v) ((void)0)
#define pal3_map_index_alloc(bytes,bit) pal3_memory_alloc(bytes)
#endif

/* Runtime indexing preserves the original expanded P3S packs and triangle
 * order. Only identical positions in the same movable object share work. */
#if defined(PAL3_MAP_REPLAY) && PAL3_MAP_REPLAY
/* All fields are copied deterministically; the source scene is immutable
 * while loaded. Objects are snapshotted conservatively, including unused IDs. */
typedef struct pal3_map_replay_key {
    pal3_scene_asset_t scene;
    pal3_scene_info_t info;
    pal3_pack_header_t header;
    pal3_accel_camera_t camera;
    pal3_object_state_t objects[PAL3_MAX_SCENE_OBJECTS];
    const u16 *pixels,*depth;
    u32 capacity,width,height,bilinear,edge_aa,pre_aa;
    s32 focal,center_x,center_y;
    u32 camera_mode,sailing_active,sailing_segment,world_rotation;
    s16 rotation[9];
    s32 pivot[3];
} pal3_map_replay_key_t;
volatile u32 pal3_map_replay_hits,pal3_map_replay_misses;
#endif

typedef struct pal3_map_key {s16 x,y,z;u16 object;} pal3_map_key_t;
typedef struct pal3_map_point {
    pal3_map_key_t key;
    pal3_accel_point_t camera;
    u32 frame,projected,outcode;
    s32 screen_x,screen_y;
} pal3_map_point_t;

#define PAL3_MAP_POINT_PAGE_SHIFT 13u
#define PAL3_MAP_POINT_PAGE_SIZE (1u << PAL3_MAP_POINT_PAGE_SHIFT)
#define PAL3_MAP_POINT_PAGE_COUNT 37u
#if defined(PAL3_SECTOR_BVH) && PAL3_SECTOR_BVH
typedef struct pal3_sector_bvh pal3_sector_bvh_t;
#endif
typedef struct pal3_map_geometry {
    const pal3_map_triangle_disk_t *triangles;
    u32 triangle_count,point_count,frame,payload_crc;
    u8 digest[32];
    u32 *indices;
    pal3_map_point_t *points;
    u16 *mip_textures;
    u8 mip_valid[256];
#if defined(PAL3_MAP_TILED_TEXTURES) && PAL3_MAP_TILED_TEXTURES
    u16 *tiled_textures;
    /* Slot+1 for copied texels; opacity-only builds use 1 as a checked flag. */
    u16 tiled_slots[256];
#endif
    s32 clip_focal,clip_center_x,clip_center_y;
#if defined(PAL3_MAP_REPLAY) && PAL3_MAP_REPLAY
    pal3_map_replay_key_t replay_key;
    u32 replay_valid,replay_triangles,replay_sectors;
#endif
    /* Appended: retain all existing geometry/header field offsets. A failed
     * contiguous allocation can use at most ceil(300000/8192) point pages. */
    pal3_map_point_t *point_pages[PAL3_MAP_POINT_PAGE_COUNT];
    u32 point_page_count;
#if defined(PAL3_SECTOR_BVH) && PAL3_SECTOR_BVH
    pal3_sector_bvh_t *sector_bvh;
    u32 sector_bvh_attempted;
#endif
#if defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE
    u16 *transposed_pages[256];
    u32 transposed_count;
#endif
} pal3_map_geometry_t;
#if defined(PAL3_SECTOR_BVH) && PAL3_SECTOR_BVH
#include "pal3_sector_bvh.inc"
#endif

static __inline__ __attribute__((always_inline)) pal3_map_point_t *
pal3_map_point_at(pal3_map_geometry_t *g,u32 id)
{
    if(g->points)return &g->points[id];
    return &g->point_pages[id>>PAL3_MAP_POINT_PAGE_SHIFT]
        [id&(PAL3_MAP_POINT_PAGE_SIZE-1u)];
}

#if defined(PAL3_INDEXED_MAP) && PAL3_INDEXED_MAP
static int pal3_map_points_ready(const pal3_map_geometry_t *g)
{
    return g->points || (g->point_count && g->point_page_count &&
        g->point_page_count<=PAL3_MAP_POINT_PAGE_COUNT &&
        g->point_page_count==((g->point_count+PAL3_MAP_POINT_PAGE_SIZE-1u)>>
            PAL3_MAP_POINT_PAGE_SHIFT));
}
#endif

static void pal3_free_map_points(pal3_map_geometry_t *g)
{
    pal3_memory_free(g->points);g->points=0;
    for(u32 page=0;page<g->point_page_count;++page){
        pal3_memory_free(g->point_pages[page]);g->point_pages[page]=0;
    }
    g->point_page_count=0u;
}

#if defined(PAL3_INDEXED_MAP) && PAL3_INDEXED_MAP
static int pal3_alloc_map_points(pal3_map_geometry_t *g,
    const pal3_map_key_t *keys,u32 count)
{
    g->points=pal3_map_index_alloc(count*sizeof(*g->points),16u);
    if(g->points){
        bda_memset(g->points,0,count*sizeof(*g->points));
        for(u32 id=0;id<count;++id)g->points[id].key=keys[id];
        return 1;
    }
    if(!count || count>PAL3_MAP_POINT_PAGE_COUNT*PAL3_MAP_POINT_PAGE_SIZE){
        PAL3_MIDX_SET(3,5u);return 0;
    }
    PAL3_MIDX_SET(5,9u);
    for(u32 first=0;first<count;first+=PAL3_MAP_POINT_PAGE_SIZE){
        u32 page_count=count-first;
        if(page_count>PAL3_MAP_POINT_PAGE_SIZE)page_count=PAL3_MAP_POINT_PAGE_SIZE;
        pal3_map_point_t *page=pal3_map_index_alloc(page_count*sizeof(*page),16u);
        if(!page){
            PAL3_MIDX_SET(3,8u);pal3_free_map_points(g);return 0;
        }
        g->point_pages[g->point_page_count++]=page;
        bda_memset(page,0,page_count*sizeof(*page));
        for(u32 id=0;id<page_count;++id)page[id].key=keys[first+id];
    }
    return 1;
}
#endif

#if defined(PAL3_MAP_REPLAY) && PAL3_MAP_REPLAY
static void pal3_map_replay_invalidate(pal3_renderer_t *r)
{
    pal3_map_geometry_t *g=r->map_geometry;
    if(g)g->replay_valid=0u;
}
static int pal3_map_replay_build_key(pal3_map_replay_key_t *key,
    pal3_renderer_t *r,const pal3_scene_asset_t *scene,const pal3_game_t *game,
    u32 edge_aa,u32 bilinear,u32 pre_aa,u32 sample_active)
{
    if(!sample_active || game->combat.active || bilinear || pal3_view_width<=0 || pal3_view_height<=0 ||
        pal3_view_width>(s32)PAL3_LOGICAL_WIDTH || pal3_view_height>(s32)PAL3_LOGICAL_HEIGHT ||
        !r->map_pixels || !r->map_depth || (u32)r->map_pixels==0xffffffffu || (u32)r->map_depth==0xffffffffu ||
        r->map_pixels==r->map_depth || r->map_pixels==r->pixels || r->map_pixels==r->depth ||
        r->map_depth==r->pixels || r->map_depth==r->depth ||
        r->map_capacity<PAL3_MAP_SAMPLE_PIXELS((u32)pal3_view_width,(u32)pal3_view_height) || !scene->pack.header){
        pal3_map_replay_invalidate(r);return 0;
    }
    bda_memset(key,0,sizeof(*key));
    key->scene=*scene;key->info=*scene->info;key->header=*scene->pack.header;
    pal3_camera_build(game,&key->camera);
    bda_memcpy(key->objects,game->objects,sizeof(key->objects));
    key->pixels=r->map_pixels;key->depth=r->map_depth;key->capacity=r->map_capacity;
    key->width=(u32)pal3_view_width;key->height=(u32)pal3_view_height;
    key->edge_aa=edge_aa!=0u;key->bilinear=bilinear!=0u;key->pre_aa=pre_aa;
    key->focal=pal3_camera_focal_length(scene->info,game);
    key->center_x=pal3_camera_center_x(game);key->center_y=pal3_camera_center_y(scene->info,game);
    key->camera_mode=game->camera_mode;key->sailing_active=game->sailing_active;
    key->sailing_segment=game->sailing_segment;key->world_rotation=game->world_rotation_active!=0u;
    if(key->world_rotation){
        bda_memcpy(key->rotation,game->world_rotation_q15,sizeof(key->rotation));
        key->pivot[0]=game->player.world_x_q16>>16;key->pivot[1]=game->player.world_y;
        key->pivot[2]=game->player.world_z_q16>>16;
    }
    return 1;
}
static int pal3_map_replay_same_key(pal3_renderer_t *r,const pal3_map_replay_key_t *key)
{
    pal3_map_geometry_t *g=r->map_geometry;
    if(g && g->replay_valid){
        const u32 *first=(const u32 *)key,*second=(const u32 *)&g->replay_key;
        for(u32 i=0;i<sizeof(*key)/4u;++i)if(first[i]!=second[i])return 0;
        return 1;
    }
    return 0;
}
static int pal3_map_replay_matches(pal3_renderer_t *r,const pal3_map_replay_key_t *key,
    pal3_render_metrics_t *metrics)
{
    pal3_map_geometry_t *g=r->map_geometry;
    if(g && g->replay_valid==1u && pal3_map_replay_same_key(r,key)){
        metrics->visible_triangles=g->replay_triangles;metrics->visible_sectors=g->replay_sectors;
        ++pal3_map_replay_hits;return 1;
    }
    pal3_map_replay_invalidate(r);++pal3_map_replay_misses;return 0;
}
static void pal3_map_replay_commit(pal3_renderer_t *r,const pal3_map_replay_key_t *key,
    const pal3_render_metrics_t *metrics)
{
    pal3_map_geometry_t *g=r->map_geometry;
    if(!g)return;
    bda_memcpy(&g->replay_key,key,sizeof(*key));g->replay_triangles=metrics->visible_triangles;
    g->replay_sectors=metrics->visible_sectors;g->replay_valid=1u;
}
#endif

static void pal3_free_map_geometry(pal3_renderer_t *r)
{
#if defined(PAL3_MAP_OPAQUE_FLAGS) && PAL3_MAP_OPAQUE_FLAGS
    pal3_map_opaque_texture=0;
#endif
#if defined(PAL3_MAP_TILED_TEXTURES) && PAL3_MAP_TILED_TEXTURES
    pal3_map_tiled_texture=0;
#if defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE
    pal3_map_tiled_transposed=0;
#endif
#endif
    pal3_map_geometry_t *g=r->map_geometry;
    if(g){
#if defined(PAL3_MAP_TILED_TEXTURES) && PAL3_MAP_TILED_TEXTURES
        pal3_memory_free(g->tiled_textures);
#if defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE
        for(u32 slot=0;slot<256u;++slot)if(g->transposed_pages[slot]){
            pal3_tile_transpose_stats[2]-=40960u;
            pal3_memory_free(g->transposed_pages[slot]);
        }
#endif
#endif
#if defined(PAL3_SECTOR_BVH) && PAL3_SECTOR_BVH
        pal3_memory_free(g->sector_bvh);
#endif
        pal3_memory_free(g->indices);pal3_free_map_points(g);
        pal3_memory_free(g->mip_textures);pal3_memory_free(g);}
    r->map_geometry=0;
}

#if defined(PAL3_MAP_TILED_TEXTURES) && PAL3_MAP_TILED_TEXTURES
#if defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE
#ifndef PAL3_TILE_TRANSPOSE_BUDGET
#define PAL3_TILE_TRANSPOSE_BUDGET (1024u*1024u)
#endif
#ifndef PAL3_TILE_TRANSPOSE_RESERVE
#define PAL3_TILE_TRANSPOSE_RESERVE (8u*1024u*1024u)
#endif
static void pal3_build_transposed_tiles(pal3_map_geometry_t *g,const pal3_scene_asset_t *scene,u32 count)
{
    u32 used=pal3_memory_current(),current=pal3_tile_transpose_stats[2];
    u32 budget=current<PAL3_TILE_TRANSPOSE_BUDGET?PAL3_TILE_TRANSPOSE_BUDGET-current:0u;
    if(used>=PAL3_MEMORY_HARD_LIMIT || PAL3_MEMORY_HARD_LIMIT-used<=PAL3_TILE_TRANSPOSE_RESERVE)budget=0u;
    else if(budget>PAL3_MEMORY_HARD_LIMIT-used-PAL3_TILE_TRANSPOSE_RESERVE)
        budget=PAL3_MEMORY_HARD_LIMIT-used-PAL3_TILE_TRANSPOSE_RESERVE;
    u32 slots=budget/40960u;if(slots>count)slots=count;
    if(!slots){++pal3_tile_transpose_stats[7];return;}
    u32 frequency[256]={0};
    for(u32 t=0;t<scene->info->texture_count;++t)
        if(g->tiled_slots[t])frequency[g->tiled_slots[t]-1u]=1u;
    for(u32 i=0;i<scene->info->triangle_count;++i){
        u32 texture=scene->triangles[i].texture;
        if(texture<256u && g->tiled_slots[texture])++frequency[g->tiled_slots[texture]-1u];
    }
    for(u32 page=0;page<slots;++page){
        u32 best=256u;
        for(u32 slot=0;slot<count;++slot)
            if(frequency[slot] && (best==256u || frequency[slot]>frequency[best]))best=slot;
        if(best==256u)break;
        frequency[best]=0u;
        /* A small independently owned page avoids a second map-sized
         * contiguous allocation. Missing pages keep the original sampler. */
        u16 *copy=pal3_memory_alloc(40960u);
        if(!copy){++pal3_tile_transpose_stats[7];break;}
        for(u32 mip=0;mip<2u;++mip){
            u32 size=mip?64u:128u,offset=mip?16384u:0u;
            const u16 *original=g->tiled_textures+best*20480u+offset;
            for(u32 y=0;y<size;++y)for(u32 x=0;x<size;++x){
                u32 source=(x&7u)|((x&~7u)<<3)|((y&7u)<<3)|((y&~7u)*size);
                u32 target=(y&7u)|((y&~7u)<<3)|((x&7u)<<3)|((x&~7u)*size);
                copy[offset+target]=original[source];
            }
        }
        g->transposed_pages[best]=copy;++g->transposed_count;
        pal3_tile_transpose_stats[2]+=40960u;
        if(pal3_tile_transpose_stats[2]>pal3_tile_transpose_stats[3])
            pal3_tile_transpose_stats[3]=pal3_tile_transpose_stats[2];
    }
    if(g->transposed_count)++pal3_tile_transpose_stats[6];
}
#endif
/* Keep canonical row-major sources for fallback and actors. Only fully
 * opaque 128 textures and their unchanged 64 mips get immutable tile copies. */
static void pal3_build_map_tiles(pal3_map_geometry_t *g,const pal3_scene_asset_t *scene)
{
#if defined(PAL3_MAP_OPAQUE_FLAGS) && PAL3_MAP_OPAQUE_FLAGS
    /* No texel copy or allocation. Missing/invalid mips keep checked sampling. */
    bda_memset(g->tiled_slots,0,sizeof(g->tiled_slots));
    if(!g->mip_textures || !scene->textures || scene->info->texture_width!=128u ||
       scene->info->texture_height!=128u || scene->info->texture_count>256u)return;
    u32 count=0u;
    for(u32 t=0;t<scene->info->texture_count;++t)if(g->mip_valid[t]){
        u32 opaque=1u;++count;
        const u16 *source=scene->textures+t*16384u;
        for(u32 i=0;i<16384u;++i)if(source[i]==PAL3_ALPHA_KEY_RGB565){opaque=0u;break;}
        if(opaque){
            source=g->mip_textures+t*4096u;
            for(u32 i=0;i<4096u;++i)if(source[i]==PAL3_ALPHA_KEY_RGB565){opaque=0u;break;}
        }
        g->tiled_slots[t]=(u16)opaque;
    }
    ++pal3_map_opacity_stats[2];pal3_map_opacity_stats[3]+=count;
    u32 avoided=count*40960u;
    if(avoided>pal3_map_opacity_stats[4])pal3_map_opacity_stats[4]=avoided;
#else
    if(!g->mip_textures || scene->info->texture_width!=128u ||
       scene->info->texture_height!=128u || scene->info->texture_count>256u)return;
    u32 count=0u;
    for(u32 t=0;t<scene->info->texture_count;++t)count+=g->mip_valid[t]!=0u;
    if(!count)return;
    u16 *tiles=pal3_map_index_alloc(count*20480u*2u,64u);
    if(!tiles)return;
    u32 slot=0u;
    for(u32 t=0;t<scene->info->texture_count;++t)if(g->mip_valid[t]){
        u32 opaque=1u;
        for(u32 mip=0;mip<2u;++mip){
            u32 size=mip ? 64u:128u;
            const u16 *source=mip ? g->mip_textures+t*4096u:scene->textures+t*16384u;
            u16 *out=tiles+slot*20480u+(mip ? 16384u:0u);
            for(u32 y=0;y<size;++y)for(u32 x=0;x<size;++x){
                u32 at=(x&7u)|((x&~7u)<<3)|((y&7u)<<3)|((y&~7u)*size);
                u16 color=source[y*size+x];
                if(color==PAL3_ALPHA_KEY_RGB565)opaque=0u;
                out[at]=color;
            }
        }
        /* The hot tiled raster may omit alpha tests only after checking
         * both levels. A sentinel at either level keeps the old path. */
        g->tiled_slots[t]=opaque ? (u16)(slot+1u):0u;
        ++slot;
    }
    g->tiled_textures=tiles;
#if defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE
    pal3_build_transposed_tiles(g,scene,count);
#endif
#endif
}
#endif

#ifdef PAL3_INDEXED_MAP
static pal3_map_geometry_t *pal3_index_map(pal3_renderer_t *r,const pal3_scene_asset_t *scene)
{
    pal3_map_geometry_t *g=r->map_geometry;
    u32 count=scene->info->triangle_count,same=1u,capacity=1u,used=0u;
    if(!scene->pack.header){PAL3_MIDX_SET(0,count);PAL3_MIDX_SET(3,6u);return 0;}
    if(g){for(u32 j=0;j<32u;++j)if(g->digest[j]!=scene->pack.header->source_sha256[j])same=0u;
        if(g->triangles==scene->triangles && g->triangle_count==count && same &&
            g->payload_crc==scene->pack.header->payload_crc32)return pal3_map_points_ready(g)?g:0;}
    pal3_free_map_geometry(r);
#if defined(PAL3_MAP_INDEX_DIAG) && PAL3_MAP_INDEX_DIAG
    for(u32 j=0;j<8u;++j)pal3_map_index_diag[j]=0u;
#endif
    PAL3_MIDX_SET(0,count);
    if(!count || count>100000u){PAL3_MIDX_SET(3,5u);return 0;}
    while(capacity<count*6u)capacity*=2u;
    PAL3_MIDX_SET(6,capacity);PAL3_MIDX_SET(5,1u);
    u32 *table=pal3_map_index_alloc(capacity*4u,1u),*indices=pal3_map_index_alloc(count*12u,2u);
    u32 max_keys=count*3u,key_capacity=max_keys<4096u ? max_keys:4096u;
    pal3_map_key_t *keys=pal3_map_index_alloc(key_capacity*sizeof(*keys),4u);
    if(!table || !indices || !keys)goto failed;
    bda_memset(table,0,capacity*4u);bda_memset(indices,255,count*12u);
    for(u32 s=0;s<scene->sector_count;++s){
        const pal3_scene_sector_disk_t *sector=&scene->sectors[s];
        u32 end=sector->first_triangle+sector->triangle_count;
        if(end>count){PAL3_MIDX_SET(3,3u);goto failed;}
        for(u32 t=sector->first_triangle;t<end;++t)for(u32 c=0;c<3u;++c){
            const pal3_map_vertex_disk_t *v=&scene->triangles[t].vertex[c];
            pal3_map_key_t key={v->x,v->y,v->z,sector->object_id};
            u32 old=indices[t*3u+c];
            if(old!=0xffffffffu){if(keys[old].object!=key.object){PAL3_MIDX_SET(3,4u);goto failed;}continue;}
            u32 hash=((u32)(s32)key.x*73856093u)^((u32)(s32)key.y*19349663u)^
                ((u32)(s32)key.z*83492791u)^((u32)key.object*2654435761u);
            hash&=capacity-1u;
            for(;;){u32 id=table[hash];
                if(!id){
                    if(used==key_capacity){
                        u32 next_capacity=key_capacity*2u;
                        if(next_capacity>max_keys)next_capacity=max_keys;
                        if(next_capacity<=key_capacity){PAL3_MIDX_SET(3,5u);goto failed;}
                        pal3_map_key_t *grown=pal3_map_index_alloc(next_capacity*sizeof(*keys),4u);
                        if(!grown)goto failed;
                        bda_memcpy(grown,keys,used*sizeof(*keys));
                        pal3_memory_free(keys);keys=grown;key_capacity=next_capacity;
                    }
                    keys[used]=key;table[hash]=++used;indices[t*3u+c]=used-1u;break;
                }
                const pal3_map_key_t *p=&keys[id-1u];
                if(p->x==key.x && p->y==key.y && p->z==key.z && p->object==key.object){
                    indices[t*3u+c]=id-1u;break;}
                hash=(hash+1u)&(capacity-1u);
            }
        }
    }
    /* Hash lookup ends here. Release its contiguous scratch block before
     * allocating the final points; failure cleanup accepts a null table. */
    pal3_memory_free(table);table=0;
    PAL3_MIDX_SET(1,used);PAL3_MIDX_SET(7,used*sizeof(*g->points));
    PAL3_MIDX_SET(5,3u);
    g=pal3_map_index_alloc(sizeof(*g),8u);
    if(!g)goto failed;
    PAL3_MIDX_SET(5,4u);
    bda_memset(g,0,sizeof(*g));
    if(!pal3_alloc_map_points(g,keys,used)){pal3_memory_free(g);goto failed;}
    /* The index and unique points own everything needed after this copy.
     * Release build scratch before allocating optional texture mipmaps. */
    pal3_memory_free(keys);keys=0;
    pal3_memory_free(table);table=0;
    g->triangles=scene->triangles;g->triangle_count=count;g->point_count=used;g->indices=indices;
    g->payload_crc=scene->pack.header->payload_crc32;
    bda_memcpy(g->digest,scene->pack.header->source_sha256,32u);
#ifdef PAL3_MAP_MIP64
    if(scene->info->texture_width==128u && scene->info->texture_height==128u &&
        scene->info->texture_count<=256u){
        PAL3_MIDX_SET(5,5u);
        g->mip_textures=pal3_map_index_alloc(scene->info->texture_count*64u*64u*2u,32u);
        if(g->mip_textures)for(u32 t=0;t<scene->info->texture_count;++t){
            const u16 *source=scene->textures+t*128u*128u;
            u16 *out=g->mip_textures+t*64u*64u;u32 valid=1u;
            for(u32 y=0;y<64u && valid;++y)for(u32 x=0;x<64u;++x){
                u32 at=y*256u+x*2u;u16 a=source[at],b=source[at+1u],c=source[at+128u],d=source[at+129u];
                if(a==PAL3_ALPHA_KEY_RGB565 || b==PAL3_ALPHA_KEY_RGB565 ||
                    c==PAL3_ALPHA_KEY_RGB565 || d==PAL3_ALPHA_KEY_RGB565){valid=0u;break;}
                out[y*64u+x]=pal3_rgb565_average(pal3_rgb565_average(a,b),pal3_rgb565_average(c,d));
            }
            g->mip_valid[t]=(u8)valid;
        }
    }
#endif
#if defined(PAL3_MAP_TILED_TEXTURES) && PAL3_MAP_TILED_TEXTURES
    PAL3_MIDX_SET(5,6u);pal3_build_map_tiles(g,scene);
#endif
    PAL3_MIDX_SET(3,g->points ? 1u:7u);PAL3_MIDX_SET(5,7u);
    r->map_geometry=g;return g;
failed:
    PAL3_MIDX_SET(1,used);PAL3_MIDX_SET(7,used*sizeof(*g->points));
#if defined(PAL3_MAP_INDEX_DIAG) && PAL3_MAP_INDEX_DIAG
    if(!pal3_map_index_diag[3])pal3_map_index_diag[3]=2u;
#endif
    PAL3_MIDX_SET(5,8u);
    pal3_memory_free(keys);pal3_memory_free(indices);pal3_memory_free(table);
    /* Unsupported/shared ranges or an allocation failure must not trigger
     * another full indexing pass on every subsequent frame. */
    g=pal3_map_index_alloc(sizeof(*g),128u);
    if(g){bda_memset(g,0,sizeof(*g));g->triangles=scene->triangles;g->triangle_count=count;
        g->payload_crc=scene->pack.header->payload_crc32;
        bda_memcpy(g->digest,scene->pack.header->source_sha256,32u);r->map_geometry=g;}
    return 0;
}
#endif

#ifdef PAL3_MAP_MIP64
static int pal3_map_mip_is_minified(const pal3_raster_vertex_t vertex[3],u32 threshold)
{
    long long ux=(long long)vertex[1].u-vertex[0].u,uy=(long long)vertex[2].u-vertex[0].u;
    long long vx=(long long)vertex[1].v-vertex[0].v,vy=(long long)vertex[2].v-vertex[0].v;
    if(ux<-(1<<20) || ux>(1<<20) || uy<-(1<<20) || uy>(1<<20) ||
        vx<-(1<<20) || vx>(1<<20) || vy<-(1<<20) || vy>(1<<20))return 0;
    long long texels=ux*vy-uy*vx;
    long long pixels=((long long)vertex[1].x-vertex[0].x)*(vertex[2].y-vertex[0].y)-
        ((long long)vertex[2].x-vertex[0].x)*(vertex[1].y-vertex[0].y);
    if(texels<0)texels=-texels;
    if(pixels<0)pixels=-pixels;
    /* Use the half-size atlas only beyond two source texels per output
     * pixel. Nearby walls/roofs retain their original texture resolution. */
    return pixels>0 && texels>pixels*threshold;
}
#endif

static u32 pal3_map_vertex_outcode(const pal3_map_geometry_t *g,const pal3_accel_point_t *p)
{
    if(p->z<=30 || p->z>=65535)return 16u;
    s32 fx=p->x*g->clip_focal,fy=p->y*g->clip_focal;
    u32 code=0u;
    if(fx < -g->clip_center_x*p->z)code|=1u;
    if(fx >= ((s32)PAL3_LOGICAL_WIDTH-g->clip_center_x)*p->z)code|=2u;
    if(fy > g->clip_center_y*p->z)code|=4u;
    if(-fy >= ((s32)PAL3_LOGICAL_HEIGHT-g->clip_center_y)*p->z)code|=8u;
    return code;
}

static void PAL3_RENDER_HOT pal3_cached_map_batch(pal3_map_geometry_t *g,
    const pal3_game_t *game,const pal3_accel_camera_t *camera,u32 first,u32 count,
    s32 ox,s32 oy,s32 oz,pal3_accel_point_t output[48])
{
    pal3_accel_point_t source[48],transformed[48];u32 ids[48],needed=0u;
    const u32 *indices=g->indices+first*3u;
    pal3_map_point_t *points=g->points;
    for(u32 j=0;j<count*3u;++j){u32 id=indices[j];
        pal3_map_point_t *p=points ? &points[id]:pal3_map_point_at(g,id);
        if(p->frame==g->frame)continue;
        p->frame=g->frame;ids[needed]=id;
        source[needed++]=(pal3_accel_point_t){p->key.x+ox,p->key.y+oy,p->key.z+oz};
    }
    if(needed){pal3_transform_batch(game,camera,source,transformed,needed);
        for(u32 j=0;j<needed;++j){
            pal3_map_point_t *p=points ? &points[ids[j]]:pal3_map_point_at(g,ids[j]);
            p->camera=transformed[j];p->outcode=pal3_map_vertex_outcode(g,&p->camera);
        }
    }
    (void)output; /* Static indexed triangles read the shared points directly. */
}
