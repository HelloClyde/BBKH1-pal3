#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_MAP_TILED_TEXTURES 1
#define PAL3_TILE_UV_ACCUM 1
#define PAL3_TILE_UV_SPECIALIZE 1
#define PAL3_MAP_RAW_OPAQUE 1
#define PAL3_ROW_DEPTH_BOUNDS 1
#include "../src/renderer.c"
static u16 texture[16384];
static u16 actual[PAL3_FRAME_PIXELS+16],actual_z[PAL3_FRAME_PIXELS+16];
static u16 reference[PAL3_FRAME_PIXELS+16],reference_z[PAL3_FRAME_PIXELS+16];
static u32 seed=0x524f5738u,checks,draws;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"row bound line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
void *bda_memset(void *p,int c,bda_size_t n){return memset(p,c,n);}
static u32 next(void){seed=seed*1664525u+1013904223u;return seed;}
static void reset(void)
{
    for(u32 i=0;i<PAL3_FRAME_PIXELS+16u;++i){
        actual[i]=reference[i]=(u16)next();
        actual_z[i]=reference_z[i]=(u16)next();
    }
}
static void compare(void)
{
    CHECK(!memcmp(actual,reference,sizeof(actual)));
    CHECK(!memcmp(actual_z,reference_z,sizeof(actual_z)));
}
static void draw(pal3_renderer_t *a,pal3_renderer_t *b,u32 size,
    s32 start,s32 end,s32 left,s32 right,s32 ls,s32 rs,
    const s32 base[3],const s32 dx[3],const s32 dy[3],s32 origin)
{
    pal3_plane_half(b,start,end,left,right,ls,rs,base,dx,dy,origin,texture,size);
    if(size==64u)pal3_plane_half_raw64(a,start,end,left,right,ls,rs,base,dx,dy,origin,texture,size);
    else pal3_plane_half_raw128(a,start,end,left,right,ls,rs,base,dx,dy,origin,texture,size);
    ++draws;compare();
    if(pal3_row_depth_owner==a->depth){
        for(u32 y=0;y<(u32)pal3_view_height;++y)
            for(u32 x=0;x+8u<=(u32)pal3_view_width;x+=8u){
                u32 maximum=0;
                for(u32 j=0;j<8u;++j){u32 d=a->depth[y*PAL3_LOGICAL_WIDTH+x+j];if(d>maximum)maximum=d;}
                CHECK(pal3_row_depth_bounds[y*P3_ROW_BOUND_STRIDE+x/8u]>=maximum);
            }
    }
}
int main(void)
{
    pal3_renderer_t a={0},b={0};
    a.pixels=actual+8;a.depth=actual_z+8;b.pixels=reference+8;b.depth=reference_z+8;
    for(u32 i=0;i<16384u;++i){texture[i]=(u16)next();if(texture[i]==PAL3_ALPHA_KEY_RGB565)texture[i]^=32u;}
    for(u32 size=64u;size<=128u;size*=2u)
    for(u32 pass=0;pass<24u;++pass){
        pal3_view_width=pass&1u?480:320;pal3_view_height=pass&1u?272:240;
        reset();pal3_row_depth_begin(&a);
        for(u32 i=0;i<sizeof(pal3_row_depth_bounds)/sizeof(u16);++i)CHECK(pal3_row_depth_bounds[i]==65535u);
        /* Establish bounds, including equal depth, both slopes and prefixes. */
        for(u32 layer=0;layer<4u;++layer){
            s32 base[3]={(s32)(50u+layer*30u)*65536,(s32)next(),(s32)next()};
            s32 dx[3]={pass%3u==0u?0:pass%3u==1u?127:-127,(s32)next(),(s32)next()};
            s32 dy[3]={pass&2u?64:-64,(s32)next(),(s32)next()};
            draw(&a,&b,size,-4,pal3_view_height+4,-3*65536,(pal3_view_width+5)*65536,0,0,base,dx,dy,0);
        }
        for(u32 trial=0;trial<16u;++trial){
            s32 base[3],dx[3],dy[3];
            for(u32 i=0;i<3u;++i){base[i]=(s32)next();dx[i]=(s32)next();dy[i]=(s32)next();}
            if(trial&1u){base[0]=(s32)(next()%200u)*65536;dx[0]=(s32)(next()%2049u)-1024;dy[0]=(s32)(next()%2049u)-1024;}
            s32 start=(s32)(next()%80u)-30,end=start+1+(s32)(next()%280u);
            s32 left=((s32)(next()%200u)-40)*65536,right=left+(s32)(next()%500u+1u)*65536;
            s32 ls=(s32)(next()%262144u)-131072,rs=(s32)(next()%262144u)-131072;
            draw(&a,&b,size,start,end,left,right,ls,rs,base,dx,dy,start);
        }
        pal3_row_depth_end();CHECK(!pal3_row_depth_owner);
        s32 base[3]={100*65536,0,0},dx[3]={0,1000,-1000},dy[3]={0,0,0};
        /* Both inactive ownership and another renderer must use exact fallback. */
        draw(&a,&b,size,0,10,65536,20*65536,0,0,base,dx,dy,0);
        pal3_row_depth_begin(&b);
        draw(&a,&b,size,0,10,65536,20*65536,0,0,base,dx,dy,0);
        pal3_row_depth_end();
    }
    CHECK(pal3_row_depth_stats[4]>1000u && pal3_row_depth_stats[5]>0u);
    printf("row bounds: %u checks; %u full color/depth draws; wrap, clipping, guards, ownership, reset and conservative bounds passed; %u rejected blocks\n",checks,draws,pal3_row_depth_stats[4]);
    return 0;
}
