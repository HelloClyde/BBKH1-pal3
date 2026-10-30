#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_MAP_TILED_TEXTURES 1
#define PAL3_TILE_UV_ACCUM 1
#define PAL3_TILE_UV_SPECIALIZE 1
#define PAL3_MAP_RAW_OPAQUE 1
#define PAL3_MAP_RAW_RATIO 0
#define PAL3_COLOR_ID_PREFIX 1
#include "../src/renderer.c"
static u16 actual[PAL3_FRAME_PIXELS+16],actual_z[PAL3_FRAME_PIXELS+16];
static u16 expected[PAL3_FRAME_PIXELS+16],expected_z[PAL3_FRAME_PIXELS+16];
static u16 texture[2][16384],alpha_texture[16384];
static u32 seed=0x43494431u,checks,draws;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"color-ID line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
static u32 next(void){seed=seed*1664525u+1013904223u;return seed;}
static void reset(void)
{
    for(u32 i=0;i<PAL3_FRAME_PIXELS+16u;++i){actual[i]=expected[i]=(u16)next();actual_z[i]=expected_z[i]=65535u;}
}
static void compare(void)
{CHECK(!memcmp(actual,expected,sizeof(actual)));CHECK(!memcmp(actual_z,expected_z,sizeof(actual_z)));}
static void half(pal3_renderer_t *a,pal3_renderer_t *b,u32 size,u32 which,
    s32 start,s32 end,s32 left,s32 right,s32 ls,s32 rs,const s32 base[3],const s32 dx[3],const s32 dy[3],s32 origin)
{
    pal3_plane_half(b,start,end,left,right,ls,rs,base,dx,dy,origin,texture[which],size);
    pal3_color_id_half(a,start,end,left,right,ls,rs,base,dx,dy,origin,texture[which],size);
    ++draws;CHECK(!memcmp(actual_z,expected_z,sizeof(actual_z)));
    if(!pal3_color_id_owner)compare();
}
int main(void)
{
    pal3_renderer_t a={0},b={0};a.pixels=actual+8;a.depth=actual_z+8;b.pixels=expected+8;b.depth=expected_z+8;
    for(u32 t=0;t<2u;++t)for(u32 i=0;i<16384u;++i){texture[t][i]=(u16)next();if(texture[t][i]==PAL3_ALPHA_KEY_RGB565)texture[t][i]^=32u;}
    for(u32 i=0;i<16384u;++i)alpha_texture[i]=i%5u?texture[1][i]:PAL3_ALPHA_KEY_RGB565;
    pal3_world_planar=1u;
    for(u32 size=64u;size<=128u;size*=2u)
    for(u32 pass=0;pass<24u;++pass){
        pal3_view_width=pass&1u?480:320;pal3_view_height=pass&1u?272:240;
        reset();pal3_color_id_begin(&a,0);CHECK(pal3_color_id_owns(&a));
        for(u32 layer=0;layer<4u;++layer){
            s32 base[3]={(s32)(200u-layer*30u)*65536,(s32)next(),(s32)next()};
            s32 dx[3]={layer&1u?113:-113,(s32)next(),(s32)next()},dy[3]={31,(s32)next(),(s32)next()};
            half(&a,&b,size,layer&1u,-2,pal3_view_height+2,-3*65536,(pal3_view_width+3)*65536,0,0,base,dx,dy,0);
        }
        for(u32 trial=0;trial<12u;++trial){
            s32 base[3],dx[3],dy[3];for(u32 k=0;k<3u;++k){base[k]=(s32)next();dx[k]=(s32)next();dy[k]=(s32)next();}
            if(trial&1u){base[0]=(s32)(next()%240u)*65536;dx[0]=(s32)(next()%2049u)-1024;dy[0]=(s32)(next()%2049u)-1024;}
            s32 start=(s32)(next()%80u)-30,end=start+1+(s32)(next()%280u);
            s32 left=((s32)(next()%200u)-40)*65536,right=left+(s32)(next()%500u+1u)*65536;
            s32 ls=(s32)(next()%262144u)-131072,rs=(s32)(next()%262144u)-131072;
            half(&a,&b,size,trial&1u,start,end,left,right,ls,rs,base,dx,dy,start);
        }
        /* A different renderer cannot resolve or stop the owner's prefix. */
        pal3_renderer_t *owner=pal3_color_id_owner;
        pal3_color_id_finish(&b);CHECK(pal3_color_id_owner==owner);
        pal3_color_id_finish(&a);CHECK(!pal3_color_id_owner && !pal3_color_id_used);compare();
    }
    /* Real triangle dispatch must resolve before alpha, dither, filtered and
     * non-planar fallback draws, while preserving both winding directions. */
    for(u32 mode=0;mode<4u;++mode){
        reset();pal3_view_width=480;pal3_view_height=272;a.bilinear_filter=b.bilinear_filter=0;
        pal3_color_id_begin(&a,0);
        for(u32 i=0;i<20u;++i){
            u32 alpha=i==7u,opacity=i==7u && mode==1u?127u:255u;
            const u16 *source=alpha?alpha_texture:texture[i&1u];
            pal3_raster_vertex_t va={-20,7,100+(s32)(next()%100u),-1000+(s32)(next()%4000u),-1000+(s32)(next()%4000u)};
            pal3_raster_vertex_t vb={450,70,100+(s32)(next()%100u),va.u+3000,va.v+1000};
            pal3_raster_vertex_t vc={60,300,100+(s32)(next()%100u),va.u+1000,va.v+3000};
            if(alpha && mode==2u)a.bilinear_filter=b.bilinear_filter=1;
            if(alpha && mode==3u)pal3_world_planar=0u;
            pal3_map_tiled_texture=alpha?0:texture[0];
            pal3_draw_triangle(&b,va,vb,vc,source,128u,(u8)opacity);
            pal3_draw_triangle(&a,va,vb,vc,source,128u,(u8)opacity);++draws;
            CHECK(!memcmp(actual_z,expected_z,sizeof(actual_z)));
            if(alpha)CHECK(!pal3_color_id_owner);
            if(!pal3_color_id_owner)compare();
        }
        pal3_color_id_finish(&a);compare();pal3_world_planar=1u;
    }
    reset();a.bilinear_filter=1;pal3_color_id_begin(&a,0);CHECK(!pal3_color_id_owner);a.bilinear_filter=0;
    pal3_world_planar=0;pal3_color_id_begin(&a,0);CHECK(!pal3_color_id_owner);pal3_world_planar=1;
    /* Empty/zero-height and invalid-Z draws leave the initial background. */
    reset();pal3_color_id_begin(&a,0);
    s32 base[3]={-65536,INT32_MIN,INT32_MAX},dx[3]={0,INT32_MAX,INT32_MIN},dy[3]={0,0,0};
    half(&a,&b,128,0,0,0,0,480*65536,0,0,base,dx,dy,0);
    half(&a,&b,128,0,0,272,0,480*65536,0,0,base,dx,dy,0);
    pal3_color_id_finish(&a);compare();
#if defined(PAL3_COLOR_ID_ADAPTIVE) && PAL3_COLOR_ID_ADAPTIVE
    /* Low-overdraw passes are sampled periodically. A fresh scene probes
     * immediately, and a measured dense prefix stays active on the next pass. */
    base[0]=100*65536;dx[0]=0;pal3_map_tiled_texture=texture[0];
    reset();pal3_color_id_begin(&a,texture[0]);CHECK(pal3_color_id_owns(&a));
    half(&a,&b,128,0,0,272,0,480*65536,0,0,base,dx,dy,0);
    pal3_color_id_finish(&a);compare();CHECK(pal3_color_id_history_known && !pal3_color_id_history_useful);
    for(u32 i=1;i<PAL3_COLOR_ID_PROBE_PERIOD;++i){pal3_color_id_begin(&a,texture[0]);CHECK(!pal3_color_id_owner);}
    reset();pal3_color_id_begin(&a,texture[0]);CHECK(pal3_color_id_owns(&a));
    for(u32 layer=0;layer<4u;++layer){
        base[0]=(s32)(200u-layer*20u)*65536;
        half(&a,&b,128,0,0,272,0,480*65536,0,0,base,dx,dy,0);
    }
    pal3_color_id_finish(&a);compare();CHECK(pal3_color_id_history_useful);
    reset();pal3_color_id_begin(&a,texture[0]);CHECK(pal3_color_id_owns(&a));pal3_color_id_finish(&a);
    reset();pal3_color_id_begin(&a,texture[1]);CHECK(pal3_color_id_owns(&a));pal3_color_id_finish(&a);
#endif
    CHECK(!pal3_color_id_stats[9] && pal3_color_id_stats[3]>0 && pal3_color_id_stats[8]>0);
#if PAL3_COLOR_ID_CAPACITY==4
    CHECK(pal3_color_id_stats[6]>0);
#else
    CHECK(!pal3_color_id_stats[6]);
#endif
    printf("color-ID prefix: %u checks; %u full-buffer draws; capacity=%u; exact depth, resolution barriers, alpha, wrap and cleanup passed\n",checks,draws,(u32)PAL3_COLOR_ID_CAPACITY);
    return 0;
}
