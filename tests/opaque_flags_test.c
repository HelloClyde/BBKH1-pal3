/* Independent checked-texel reference, including the real triangle dispatcher. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_MAP_TILED_TEXTURES 1
#define PAL3_MAP_MIP64 1
#define PAL3_MAP_RAW_OPAQUE 1
#define PAL3_MAP_RAW_RATIO 0
#define PAL3_MAP_OPAQUE_FLAGS 1
#include "../src/renderer.c"
static u16 textures[4*16384],mips[4*4096];
static u16 pixels[PAL3_FRAME_PIXELS],depth[PAL3_FRAME_PIXELS];
static u16 reference[PAL3_FRAME_PIXELS],reference_z[PAL3_FRAME_PIXELS];
static u32 attempts,deny_alloc,seed=0x4f504151u,checks;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"flags line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
void *bda_alloc(bda_size_t n){++attempts;return deny_alloc?0:malloc(n);}
void bda_free(void *p){free(p);}
void *bda_memset(void *p,int v,bda_size_t n){return memset(p,v,n);}
void *bda_memcpy(void *p,const void *q,bda_size_t n){return memcpy(p,q,n);}
static u32 next(void){seed=seed*1664525u+1013904223u;return seed;}
int main(void){
    pal3_scene_info_t info={0};pal3_scene_asset_t scene={0};pal3_renderer_t a={0},b={0};
    info.texture_width=info.texture_height=128;info.texture_count=4;
    scene.info=&info;scene.textures=textures;
    for(u32 i=0;i<4*16384u;++i){textures[i]=(u16)next();if(textures[i]==PAL3_ALPHA_KEY_RGB565)textures[i]^=32u;}
    for(u32 i=0;i<4*4096u;++i){mips[i]=(u16)next();if(mips[i]==PAL3_ALPHA_KEY_RGB565)mips[i]^=32u;}
    textures[16384+10]=PAL3_ALPHA_KEY_RGB565;mips[2*4096+4095]=PAL3_ALPHA_KEY_RGB565;
    pal3_map_geometry_t *g=pal3_memory_alloc(sizeof(*g));CHECK(g);memset(g,0,sizeof(*g));
    g->mip_textures=pal3_memory_alloc(sizeof(mips));CHECK(g->mip_textures);memcpy(g->mip_textures,mips,sizeof(mips));
    g->mip_valid[0]=g->mip_valid[1]=g->mip_valid[2]=1;
    u32 old_attempts=attempts,old_bytes=pal3_memory_current();deny_alloc=1;
    pal3_build_map_tiles(g,&scene);
    CHECK(attempts==old_attempts && pal3_memory_current()==old_bytes && !g->tiled_textures);
    CHECK(g->tiled_slots[0]==1 && !g->tiled_slots[1] && !g->tiled_slots[2] && !g->tiled_slots[3]);
    CHECK(pal3_map_opacity_stats[2]==1 && pal3_map_opacity_stats[3]==3 && pal3_map_opacity_stats[4]==3*40960u);
    a.pixels=pixels;a.depth=depth;b.pixels=reference;b.depth=reference_z;pal3_world_planar=1;
    for(u32 trial=0;trial<240u;++trial){
        u32 material=trial%4u,size=(trial&4u)?64u:128u;
        const u16 *source=size==64u?g->mip_textures+material*4096u:textures+material*16384u;
        for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){pixels[i]=reference[i]=(u16)next();depth[i]=reference_z[i]=(u16)next();}
        pal3_raster_vertex_t va={-20,10,100+(s32)(next()%30),-2000+(s32)(next()%4000),-2000+(s32)(next()%4000)};
        pal3_raster_vertex_t vb={350,60,100+(s32)(next()%30),va.u+(s32)(next()%5000),va.v+(s32)(next()%5000)};
        pal3_raster_vertex_t vc={50,290,100+(s32)(next()%30),va.u+(s32)(next()%5000),va.v+(s32)(next()%5000)};
        a.bilinear_filter=b.bilinear_filter=(trial%11u)==0u;
        u32 opacity=trial%13u?255u:127u;
        u32 before=pal3_raw_opaque_stats[2];pal3_map_opaque_texture=0;
        pal3_draw_triangle(&b,va,vb,vc,source,size,opacity);
        CHECK(pal3_raw_opaque_stats[2]==before);
        pal3_map_opaque_texture=(u8)g->tiled_slots[material];
        pal3_draw_triangle(&a,va,vb,vc,source,size,opacity);
        CHECK(!memcmp(pixels,reference,sizeof(pixels)) && !memcmp(depth,reference_z,sizeof(depth)));
        u32 raw=g->tiled_slots[material] && !a.bilinear_filter && opacity==255u;
        CHECK((pal3_raw_opaque_stats[2]>before)==raw);
    }
    CHECK(pal3_raw_opaque_stats[2]>0);
    CHECK(!g->tiled_textures && attempts==old_attempts);
    /* Rechecking an unsupported source clears stale flags before returning. */
    info.texture_width=64;pal3_build_map_tiles(g,&scene);
    for(u32 i=0;i<256u;++i)CHECK(!g->tiled_slots[i]);
    info.texture_width=128;info.texture_count=257;pal3_build_map_tiles(g,&scene);
    for(u32 i=0;i<256u;++i)CHECK(!g->tiled_slots[i]);
    info.texture_count=4;u16 *saved_mips=g->mip_textures;g->mip_textures=0;
    pal3_build_map_tiles(g,&scene);CHECK(!g->tiled_slots[0]);g->mip_textures=saved_mips;
    pal3_map_opaque_texture=1;a.map_geometry=g;pal3_free_map_geometry(&a);
    CHECK(!a.map_geometry && !pal3_map_opaque_texture && !pal3_map_tiled_texture);
    CHECK(!pal3_memory_current() && !pal3_memory_failed_allocations() && !pal3_memory_invalid_frees());
    printf("opacity flags: %u checks; 240 full color/depth dispatch comparisons; no cache allocation, alpha/mip/filter/opacity fallback and cleanup passed\n",checks);
    return 0;
}
