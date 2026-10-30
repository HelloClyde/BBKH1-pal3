#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_MAP_TILED_TEXTURES 1
#define PAL3_TILE_UV_ACCUM 1
#include "../src/renderer.c"
static u16 tile[16384],out[PAL3_FRAME_PIXELS],depth[PAL3_FRAME_PIXELS];
static u16 expected[PAL3_FRAME_PIXELS],expected_z[PAL3_FRAME_PIXELS];
static u32 checks,seed=0x75a632b9u;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"UV line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
static u32 next(void){seed=seed*1664525u+1013904223u;return seed;}
static u32 original_u(u32 x,u32 mask){return ((x>>21)&7u)|((x>>18)&((mask&~7u)<<3));}
static u32 original_v(u32 x,u32 size){return ((x>>18)&56u)|((x>>(size==64u?15u:14u))&((size-1u&~7u)*size));}
int main(void)
{
    /* Enumerate every low-part value on both sides of a carry boundary. */
    for(u32 gap=3;gap<=4;++gap){
        u32 gm=((1u<<gap)-1u)<<24;
        for(u32 low=0;low<0x01000000u;++low){
            u32 a=0xf3000000u|low,b=0x01000000u-low;
            u32 p=((pal3_tile_uv_pack(a,gap)|gm)+pal3_tile_uv_pack(b,gap))|gm;
            CHECK(p==(pal3_tile_uv_pack(a+b,gap)|gm));
        }
    }
    const u32 steps[]={0,1,0xffffffffu,0x7fffffffu,0x80000000u,0x00ffffffu,0x01000000u,0xff000001u};
    for(u32 size=64;size<=128;size*=2){
        u32 gap=size==64?3u:4u,gm=((1u<<gap)-1u)<<24;
        u32 um=7u|((size-1u&~7u)<<3),vm=56u|((size-1u&~7u)*size);
        for(u32 trial=0;trial<10000u;++trial){
            u32 u=next(),v=next(),du=trial<8?steps[trial]:next(),dv=trial<8?steps[7-trial]:next();
            u32 pu=pal3_tile_uv_pack(u,3u)|0x07000000u,pv=pal3_tile_uv_pack(v,gap)|gm;
            u32 su=pal3_tile_uv_pack(du,3u),sv=pal3_tile_uv_pack(dv,gap);
            for(u32 i=0;i<480u;++i){
                CHECK(((pu>>21)&um)==original_u(u,size-1u));
                CHECK(((pv>>18)&vm)==original_v(v,size));
                u+=du;v+=dv;pu=(pu+su)|0x07000000u;pv=(pv+sv)|gm;
            }
        }
    }
    pal3_renderer_t a={0},b={0};a.pixels=out;a.depth=depth;b.pixels=expected;b.depth=expected_z;
    for(u32 i=0;i<16384u;++i)tile[i]=(u16)next();
    for(u32 size=64;size<=128;size*=2)for(u32 trial=0;trial<150u;++trial){
        for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){out[i]=expected[i]=(u16)next();depth[i]=expected_z[i]=(u16)next();}
        s32 base[3]={(s32)next(),(s32)next(),(s32)next()},dx[3],dy[3];
        for(u32 i=0;i<3;++i){dx[i]=(s32)next();dy[i]=(s32)next();}
        s32 start=(s32)(next()%80u)-30,end=start+1+(s32)(next()%280u);
        s32 left=((s32)(next()%200u)-40)*65536,right=left+(s32)(next()%500u+1u)*65536;
        s32 ls=(s32)(next()%262144u)-131072,rs=(s32)(next()%262144u)-131072;
        pal3_plane_half_tiled(&b,start,end,left,right,ls,rs,base,dx,dy,start,tile,size);
        pal3_plane_half_tiled_uv(&a,start,end,left,right,ls,rs,base,dx,dy,start,tile,size);
        CHECK(!memcmp(out,expected,sizeof(out)) && !memcmp(depth,expected_z,sizeof(depth)));
    }
    printf("tile UV: %u checks; 300 full-buffer color/depth comparisons passed\n",checks);return 0;
}
