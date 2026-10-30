#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_MAP_TILED_TEXTURES 1
#define PAL3_MAP_MIP64 1
#include "../src/renderer.c"
static u16 textures[16384],mip[4096],pixels[PAL3_FRAME_PIXELS],reference[PAL3_FRAME_PIXELS];
static u16 depths[PAL3_FRAME_PIXELS],reference_depth[PAL3_FRAME_PIXELS];
static u32 checks,seed=73u;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"tile line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
void *bda_alloc(bda_size_t n){return malloc(n);}
void bda_free(void *p){free(p);}
void *bda_memset(void *p,int v,bda_size_t n){return memset(p,v,n);}
void *bda_memcpy(void *p,const void *q,bda_size_t n){return memcpy(p,q,n);}
static u32 next(void){seed=seed*1664525u+1013904223u;return seed;}
int main(void)
{
    pal3_scene_info_t info={0};pal3_scene_asset_t scene={0};pal3_map_geometry_t g={0};
    pal3_renderer_t a={0},b={0};a.pixels=pixels;a.depth=depths;b.pixels=reference;b.depth=reference_depth;
    info.texture_width=info.texture_height=128u;info.texture_count=1;scene.info=&info;scene.textures=textures;
    g.mip_textures=mip;g.mip_valid[0]=1u;
    for(u32 i=0;i<16384u;++i){textures[i]=(u16)next();if(textures[i]==PAL3_ALPHA_KEY_RGB565)textures[i]^=32u;}
    for(u32 i=0;i<4096u;++i){mip[i]=(u16)next();if(mip[i]==PAL3_ALPHA_KEY_RGB565)mip[i]^=32u;}
    pal3_build_map_tiles(&g,&scene);CHECK(g.tiled_textures && g.tiled_slots[0]==1u);
    for(u32 level=0;level<2u;++level){
        u32 size=level?64u:128u;const u16 *source=level?mip:textures,*tile=g.tiled_textures+(level?16384u:0u);
        for(u32 y=0;y<size;++y)for(u32 x=0;x<size;++x)
            CHECK(tile[(x&7u)|((x&~7u)<<3)|((y&7u)<<3)|((y&~7u)*size)]==source[y*size+x]);
        for(u32 trial=0;trial<150u;++trial){
            for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){pixels[i]=reference[i]=(u16)next();depths[i]=reference_depth[i]=(u16)next();}
            s32 base[3]={(s32)(next()&0x7fffffffu),(s32)next(),(s32)next()};
            s32 dx[3]={(s32)(next()%131072u)-65536,(s32)(next()%1048576u)-524288,(s32)(next()%1048576u)-524288};
            s32 dy[3]={(s32)(next()%131072u)-65536,(s32)(next()%1048576u)-524288,(s32)(next()%1048576u)-524288};
            s32 start=(s32)(next()%100u)-20,end=start+1+(s32)(next()%210u);
            s32 left=((s32)(next()%200u)-30)*65536,right=left+(s32)(next()%300u+1u)*65536;
            s32 ls=(s32)(next()%262144u)-131072,rs=(s32)(next()%262144u)-131072;
            pal3_plane_half_tiled(&a,start,end,left,right,ls,rs,base,dx,dy,start,tile,size);
            pal3_plane_half(&b,start,end,left,right,ls,rs,base,dx,dy,start,source,size);
            CHECK(!memcmp(pixels,reference,sizeof(pixels)) && !memcmp(depths,reference_depth,sizeof(depths)));
        }
    }
    pal3_memory_free(g.tiled_textures);g.tiled_textures=0;
    /* Even a sentinel appearing only in a mip must keep the checked path. */
    mip[1700]=PAL3_ALPHA_KEY_RGB565;pal3_build_map_tiles(&g,&scene);CHECK(!g.tiled_slots[0]);
    pal3_memory_free(g.tiled_textures);g.tiled_textures=0;mip[1700]=0;
    textures[10]=PAL3_ALPHA_KEY_RGB565;pal3_build_map_tiles(&g,&scene);CHECK(!g.tiled_slots[0]);
    pal3_memory_free(g.tiled_textures);CHECK(!pal3_memory_current() && !pal3_memory_invalid_frees());
    printf("opaque tiles: %u checks; 300 color/depth renders and both alpha fallbacks passed\n",checks);return 0;
}
