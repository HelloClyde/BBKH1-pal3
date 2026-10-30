#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_MAP_TILED_TEXTURES 1
#define PAL3_TILE_UV_ACCUM 1
#define PAL3_TILE_UV_SPECIALIZE 1
#define PAL3_MAP_RAW_OPAQUE 1
#include "../src/renderer.c"
static u16 texture[16384],tile[16384],out[PAL3_FRAME_PIXELS],depth[PAL3_FRAME_PIXELS];
static u16 expected[PAL3_FRAME_PIXELS],expected_z[PAL3_FRAME_PIXELS];
static u32 checks,seed=0x52415730u;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"raw line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
static u32 next(void){seed=seed*1664525u+1013904223u;return seed;}
static void init_buffers(void){
    for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){out[i]=expected[i]=(u16)next();depth[i]=expected_z[i]=(u16)next();}
}
int main(void){
    pal3_renderer_t a={0},b={0};a.pixels=out;a.depth=depth;b.pixels=expected;b.depth=expected_z;
    for(u32 i=0;i<16384u;++i){texture[i]=(u16)next();if(texture[i]==PAL3_ALPHA_KEY_RGB565)texture[i]^=32u;}
    for(u32 size=64;size<=128;size*=2){
        for(u32 trial=0;trial<300u;++trial){
            init_buffers();s32 base[3]={(s32)next(),(s32)next(),(s32)next()},dx[3],dy[3];
            for(u32 i=0;i<3u;++i){dx[i]=(s32)next();dy[i]=(s32)next();}
            s32 start=(s32)(next()%80u)-30,end=start+1+(s32)(next()%280u);
            s32 left=((s32)(next()%200u)-40)*65536,right=left+(s32)(next()%500u+1u)*65536;
            s32 ls=(s32)(next()%262144u)-131072,rs=(s32)(next()%262144u)-131072;
            pal3_plane_half(&b,start,end,left,right,ls,rs,base,dx,dy,start,texture,size);
            if(size==64u)pal3_plane_half_raw64(&a,start,end,left,right,ls,rs,base,dx,dy,start,texture,size);
            else pal3_plane_half_raw128(&a,start,end,left,right,ls,rs,base,dx,dy,start,texture,size);
            CHECK(!memcmp(out,expected,sizeof(out)) && !memcmp(depth,expected_z,sizeof(depth)));
        }
        for(u32 y=0;y<size;++y)for(u32 x=0;x<size;++x)
            tile[(x&7u)|((x&~7u)<<3)|((y&7u)<<3)|((y&~7u)*size)]=texture[y*size+x];
        for(u32 trial=0;trial<120u;++trial){
            init_buffers();
            pal3_raster_vertex_t va={20,20,100+(s32)(next()%30),-2000+(s32)(next()%4000),-2000+(s32)(next()%4000)};
            pal3_raster_vertex_t vb={210,70,100+(s32)(next()%30),va.u+(s32)(next()%5000),va.v+(s32)(next()%5000)};
            pal3_raster_vertex_t vc={50,200,100+(s32)(next()%30),va.u+(s32)(next()%5000),va.v+(s32)(next()%5000)};
            s32 area=(vb.x-va.x)*(vc.y-va.y)-(vc.x-va.x)*(vb.y-va.y);
            pal3_map_tiled_texture=0;
            CHECK(pal3_plane_triangle(&b,&va,&vb,&vc,texture,size,area));
            pal3_map_tiled_texture=tile;
            CHECK(pal3_plane_triangle(&a,&va,&vb,&vc,texture,size,area));
            CHECK(!memcmp(out,expected,sizeof(out)) && !memcmp(depth,expected_z,sizeof(depth)));
        }
    }
    CHECK(pal3_raw_opaque_stats[2]>0);
#if PAL3_MAP_RAW_RATIO!=0
    CHECK(pal3_raw_opaque_stats[3]>0);
#endif
    printf("raw opaque: %u checks; 600 half and 240 triangle full-buffer comparisons passed\n",checks);
    return 0;
}
