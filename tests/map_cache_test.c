/* Exercise the production cache and allocator, with failure injection only at
 * the firmware allocation boundary. The fixture is small but contains shared
 * positions with different UVs and two independently movable objects. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define PAL3_INDEXED_MAP 1
#define PAL3_MAP_MIP64 1
#include "../src/renderer.c"
#include "../src/skill_visual.c"

typedef struct tracked_block {void *pointer;size_t size;int live;unsigned owners_before;} tracked_block_t;
static tracked_block_t blocks[128];
static unsigned block_count,attempts,fail_at,checks;
static size_t live_bytes,peak_bytes;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"map cache line %d: %s\n",__LINE__,#c);exit(1);}}while(0)

void *bda_alloc(bda_size_t size)
{
    ++attempts;
    if(attempts==fail_at)return 0;
    unsigned owners=0;
    for(unsigned j=0;j<block_count;++j)owners+=blocks[j].live!=0;
    CHECK(block_count<128);
    void *p=malloc(size);CHECK(p);
    blocks[block_count++]=(tracked_block_t){p,size,1,owners};
    live_bytes+=size;if(live_bytes>peak_bytes)peak_bytes=live_bytes;
    return p;
}
void bda_free(void *pointer)
{
    for(unsigned j=block_count;j>0;--j){
        tracked_block_t *b=&blocks[j-1];
        if(b->pointer==pointer && b->live){
            live_bytes-=b->size;b->live=0;free(pointer);return;
        }
    }
    CHECK(!"unknown or already freed firmware allocation");
}
void *bda_memset(void *p,int value,bda_size_t size){return memset(p,value,size);}
void *bda_memcpy(void *p,const void *q,bda_size_t size){return memcpy(p,q,size);}
/* This fixture owns map buffers only; any future retail image ownership must
 * be exercised by its dedicated real-pack tests instead of silently leaked. */
void pal3_asset_unload_image(pal3_image_asset_t *image)
{
    CHECK(!image->pack.data && !image->info);
    memset(image,0,sizeof(*image));
}
static unsigned owners_before_allocation(const void *pointer)
{
    uintptr_t value=(uintptr_t)pointer;
    for(unsigned j=0;j<block_count;++j){
        uintptr_t start=(uintptr_t)blocks[j].pointer;
        if(blocks[j].live && value>=start && value-start<blocks[j].size)
            return blocks[j].owners_before;
    }
    CHECK(!"pointer must belong to a live allocation");return 0;
}

static pal3_pack_header_t header;
static pal3_scene_info_t info;
static pal3_map_triangle_disk_t triangles[3],replacement[3];
static pal3_scene_sector_disk_t sectors[2];
static u16 atlas[128*128];
static pal3_scene_asset_t scene;
static pal3_renderer_t renderer;

static void fixture(unsigned failure)
{
    CHECK(!live_bytes && !pal3_memory_current());
    block_count=attempts=0;fail_at=failure;peak_bytes=0;
    pal3_memory_reset();memset(&renderer,0,sizeof(renderer));
    memset(&header,0,sizeof(header));header.payload_crc32=1234;
    for(unsigned j=0;j<32;++j)header.source_sha256[j]=(u8)(j+1);
    memset(&info,0,sizeof(info));info.triangle_count=3;info.texture_count=1;
    info.texture_width=info.texture_height=128;
    memset(triangles,0,sizeof(triangles));
    for(unsigned t=0;t<3;++t){
        triangles[t].vertex[1].x=10;triangles[t].vertex[2].z=10;
        for(unsigned c=0;c<3;++c){triangles[t].vertex[c].u=(s32)(t*32+c);
            triangles[t].vertex[c].v=(s32)(t*64+c);}
    }
    memset(sectors,0,sizeof(sectors));
    sectors[0].first_triangle=0;sectors[0].triangle_count=2;sectors[0].object_id=1;
    sectors[1].first_triangle=2;sectors[1].triangle_count=1;sectors[1].object_id=2;
    for(unsigned j=0;j<128*128;++j)atlas[j]=0x07e0;
    memset(&scene,0,sizeof(scene));scene.pack.header=&header;scene.info=&info;
    scene.triangles=triangles;scene.sectors=sectors;scene.sector_count=2;scene.textures=atlas;
}
static void released(void)
{
    pal3_renderer_release_map_cache(&renderer);
    CHECK(!renderer.map_geometry && !renderer.map_pixels && !renderer.map_depth && !renderer.map_capacity);
    CHECK(!pal3_memory_current() && !live_bytes && !pal3_memory_invalid_frees());
    for(unsigned j=0;j<block_count;++j)CHECK(!blocks[j].live);
    /* Releasing a second time must not free a borrowed or stale pointer. */
    pal3_renderer_release_map_cache(&renderer);
    CHECK(!pal3_memory_current() && !live_bytes && !pal3_memory_invalid_frees());
}
int main(void)
{
    fixture(0);
    pal3_map_geometry_t *g=pal3_index_map(&renderer,&scene);
    CHECK(g && g==renderer.map_geometry && g->point_count==6);
    for(unsigned c=0;c<3;++c){CHECK(g->indices[c]==g->indices[3+c]);
        CHECK(g->indices[c]!=g->indices[6+c]);}
    CHECK(g->mip_textures && g->mip_valid[0] && g->mip_textures[63*64+63]==0x07e0);
    unsigned allocations=attempts;
    CHECK(pal3_index_map(&renderer,&scene)==g && attempts==allocations);
    /* At the mip allocation only the index, owner and transformed-point
     * storage should still exist. Hash/key temporaries may not overlap it. */
    CHECK(owners_before_allocation(g->mip_textures)==3 && peak_bytes==live_bytes);
#if defined(PAL3_MAP_REPLAY) && PAL3_MAP_REPLAY
    pal3_map_replay_key_t key={0};pal3_render_metrics_t metrics={0};
    pal3_map_replay_commit(&renderer,&key,&metrics);
    CHECK(g->replay_valid==1u && pal3_map_replay_matches(&renderer,&key,&metrics));
    g->replay_valid=2u; /* Direct draw recorded the key, not an immutable image. */
    CHECK(pal3_map_replay_same_key(&renderer,&key));
    CHECK(!pal3_map_replay_matches(&renderer,&key,&metrics) && !g->replay_valid);
    pal3_map_replay_commit(&renderer,&key,&metrics);key.camera.eye[0]=1;
    CHECK(!pal3_map_replay_same_key(&renderer,&key));
#endif
    released();

    fixture(0);g=pal3_index_map(&renderer,&scene);CHECK(g);
    unsigned before=attempts;header.payload_crc32++;triangles[0].vertex[0].x=7;
    g=pal3_index_map(&renderer,&scene);CHECK(g && attempts>before && g->points[g->indices[0]].key.x==7);
    memcpy(replacement,triangles,sizeof(replacement));replacement[0].vertex[0].x=13;
    before=attempts;scene.triangles=replacement;
    g=pal3_index_map(&renderer,&scene);CHECK(g && attempts>before && g->points[g->indices[0]].key.x==13);
    before=attempts;header.source_sha256[7]^=1;replacement[0].vertex[0].x=17;
    g=pal3_index_map(&renderer,&scene);CHECK(g && attempts>before && g->points[g->indices[0]].key.x==17);
    before=attempts;info.triangle_count=2;scene.sector_count=1;
    g=pal3_index_map(&renderer,&scene);CHECK(g && attempts>before && g->triangle_count==2 && g->point_count==4);
    released();

    /* Every real allocation stage is failed once. Cache construction falls
     * back, while failure of the optional atlas preserves original textures. */
    for(unsigned fail=1;fail<=allocations;++fail){
        fixture(fail);g=pal3_index_map(&renderer,&scene);
        CHECK(pal3_memory_failed_allocations()==1 && !pal3_memory_invalid_frees());
        if(g){
            CHECK(g->point_count==6 && pal3_map_points_ready(g));
            if(g->points)CHECK(!g->mip_textures); /* Optional mip allocation failed. */
            else CHECK(g->point_page_count==1u && g->mip_textures); /* Paged recovery succeeded. */
        }
        else {CHECK(renderer.map_geometry && !((pal3_map_geometry_t *)renderer.map_geometry)->points);}
        before=attempts;
        CHECK(pal3_index_map(&renderer,&scene)==g && attempts==before);
        /* A different scene identity may retry after a transient failure. */
        header.payload_crc32++;fail_at=0;
        g=pal3_index_map(&renderer,&scene);CHECK(g && g->mip_textures);
        released();
    }

    fixture(0);sectors[1].first_triangle=1; /* conflicting ownership */
    g=pal3_index_map(&renderer,&scene);CHECK(!g && renderer.map_geometry);
    before=attempts;CHECK(!pal3_index_map(&renderer,&scene) && attempts==before);
    released();
    printf("map cache ownership, invalidation, failures and peak lifetime passed: %u checks\n",checks);
    return 0;
}
