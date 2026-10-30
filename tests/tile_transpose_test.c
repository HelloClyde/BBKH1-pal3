#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_MAP_TILED_TEXTURES 1
#define PAL3_MAP_MIP64 1
#define PAL3_TILE_UV_ACCUM 1
#define PAL3_TILE_UV_SPECIALIZE 1
#define PAL3_MAP_TILE_TRANSPOSE 1
#include "../src/renderer.c"
static u16 textures[2*16384],source_mip[2*4096];
static u16 pixels[PAL3_FRAME_PIXELS],depths[PAL3_FRAME_PIXELS];
static u16 reference[PAL3_FRAME_PIXELS],reference_depth[PAL3_FRAME_PIXELS];
static u32 checks,seed=0x5452414eu;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"failed line %d: %s\n",__LINE__,#x);return 1;}}while(0)
void *bda_alloc(u32 n){return malloc(n);}
void bda_free(void *p){free(p);}
void *bda_memset(void *p,int v,bda_size_t n){return memset(p,v,n);}
void *bda_memcpy(void *p,const void *q,bda_size_t n){return memcpy(p,q,n);}
static u32 next(void){seed=seed*1664525u+1013904223u;return seed;}
static pal3_map_geometry_t *build(pal3_renderer_t *r,pal3_scene_asset_t *scene){
    pal3_map_geometry_t *g=pal3_memory_alloc(sizeof(*g));
    if(!g)return 0;
    memset(g,0,sizeof(*g));r->map_geometry=g;
    g->mip_textures=pal3_memory_alloc(sizeof(source_mip));
    if(!g->mip_textures)return g;
    memcpy(g->mip_textures,source_mip,sizeof(source_mip));
    g->mip_valid[0]=g->mip_valid[1]=1;
    pal3_build_map_tiles(g,scene);return g;
}
int main(void){
    pal3_renderer_t a={0},b={0};pal3_scene_info_t info={0};pal3_scene_asset_t scene={0};
    a.pixels=pixels;a.depth=depths;b.pixels=reference;b.depth=reference_depth;
    info.texture_width=info.texture_height=128;info.texture_count=2;
    scene.info=&info;scene.textures=textures;
    pal3_map_triangle_disk_t triangles[4]={0};
    for(u32 i=0;i<4u;++i)triangles[i].texture=1u;
    scene.triangles=triangles;info.triangle_count=4u;
    for(u32 i=0;i<2*16384;++i){textures[i]=(u16)next();if(textures[i]==PAL3_ALPHA_KEY_RGB565)textures[i]^=32;}
    for(u32 i=0;i<2*4096;++i){source_mip[i]=(u16)next();if(source_mip[i]==PAL3_ALPHA_KEY_RGB565)source_mip[i]^=32;}
    pal3_map_geometry_t *g=build(&a,&scene);
    CHECK(g && g->tiled_textures && g->transposed_pages[1]);
    CHECK(g->transposed_count==(PAL3_TILE_TRANSPOSE_BUDGET/40960u<2u?PAL3_TILE_TRANSPOSE_BUDGET/40960u:2u));
    CHECK(pal3_tile_transpose_stats[2]<=PAL3_TILE_TRANSPOSE_BUDGET);
    for(u32 slot=0;slot<2u;++slot)if(g->transposed_pages[slot])for(u32 level=0;level<2;++level){
        u32 size=level?64u:128u,offset=level?16384u:0u;
        const u16 *source=level?source_mip+slot*4096u:textures+slot*16384u;
        for(u32 y=0;y<size;++y)for(u32 x=0;x<size;++x){
            u32 at=(y&7u)|((y&~7u)<<3)|((x&7u)<<3)|((x&~7u)*size);
            CHECK(g->transposed_pages[slot][offset+at]==source[y*size+x]);
        }
    }
    u32 rendered=0;
    for(u32 trial=0;trial<320;++trial){
        u32 slot=trial&1u,level=(trial>>1)&1u,size=level?64u:128u;
        u32 offset=slot*20480u+(level?16384u:0u);
        const u16 *source=level?source_mip+slot*4096u:textures+slot*16384u;
        for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){pixels[i]=reference[i]=(u16)next();depths[i]=reference_depth[i]=(u16)next();}
        pal3_raster_vertex_t va={20,20,100+(s32)(next()%30),-2000+(s32)(next()%4000),-2000+(s32)(next()%4000)};
        pal3_raster_vertex_t vb={210,70,100+(s32)(next()%30),va.u+(s32)(next()%5000),va.v+(s32)(next()%5000)};
        pal3_raster_vertex_t vc={50,200,100+(s32)(next()%30),va.u+(s32)(next()%5000),va.v+(s32)(next()%5000)};
        if(trial&4u){s32 temp=vb.u;vb.u=vb.v;vb.v=temp;temp=vc.u;vc.u=vc.v;vc.v=temp;}
        s32 area=(vb.x-va.x)*(vc.y-va.y)-(vc.x-va.x)*(vb.y-va.y);
        pal3_map_tiled_texture=0;pal3_map_tiled_transposed=0;
        int normal=pal3_plane_triangle(&b,&va,&vb,&vc,source,size,area);
        pal3_map_tiled_texture=g->tiled_textures+offset;
        pal3_map_tiled_transposed=g->transposed_pages[slot]?g->transposed_pages[slot]+(level?16384u:0u):0;
        int candidate=pal3_plane_triangle(&a,&va,&vb,&vc,source,size,area);
        CHECK(normal==candidate);rendered+=candidate!=0;
        CHECK(!memcmp(pixels,reference,sizeof(pixels)) && !memcmp(depths,reference_depth,sizeof(depths)));
    }
    CHECK(rendered==320 && pal3_tile_transpose_stats[4]>0 && pal3_tile_transpose_stats[5]>0);
    pal3_free_map_geometry(&a);CHECK(!pal3_tile_transpose_stats[2] && !pal3_map_tiled_transposed);
    /* Preserve 8 MiB headroom: optional copies must not attempt an allocation. */
    void *pressure=pal3_memory_alloc(PAL3_MEMORY_HARD_LIMIT-PAL3_TILE_TRANSPOSE_RESERVE);
    CHECK(pressure);g=build(&a,&scene);CHECK(g && g->tiled_textures && !g->transposed_count);
    pal3_free_map_geometry(&a);pal3_memory_free(pressure);
    CHECK(!pal3_memory_current() && !pal3_memory_failed_allocations() && !pal3_memory_invalid_frees());
    printf("transpose tiles: %u checks; 320 exact color/depth renders; budget, reserve and cleanup passed\n",checks);
    return 0;
}
