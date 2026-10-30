/* Offline instruction counts, not a physical FPS benchmark. */
#define PAL3_MAP_TILED_TEXTURES 1
#include "../../src/renderer.c"
volatile u32 pal3_accel_probe_result,pal3_accel_probe_checks,pal3_count_case[4];
static u16 tile[16384],out[480],depth[480],expected[480],expected_z[480];
static pal3_renderer_t renderer;
static const s32 origin[3]={100*65536+12345,13579,76543},delta[3]={100,237891,-537511},vertical[3]={0,0,0};
__attribute__((noinline)) void pal3_count_cpu(void)
{
    pal3_plane_half_tiled(&renderer,0,1,0,(s32)pal3_count_case[2]*65536,0,0,origin,delta,vertical,0,tile,pal3_count_case[1]);
}
__attribute__((noinline)) void pal3_count_mxu(void)
{
#if defined(PAL3_COUNT_TILE_UV) && PAL3_COUNT_TILE_UV
    pal3_plane_half_tiled_uv(&renderer,0,1,0,(s32)pal3_count_case[2]*65536,0,0,origin,delta,vertical,0,tile,pal3_count_case[1]);
#elif defined(PAL3_COUNT_ADAPTIVE) && PAL3_COUNT_ADAPTIVE
    pal3_plane_half_tiled_mxu(&renderer,0,1,0,(s32)pal3_count_case[2]*65536,0,0,origin,delta,vertical,0,tile,pal3_count_case[1]);
#else
    if(pal3_count_case[1]==64u)pal3_mxu_tile_span64(out,depth,tile,pal3_count_case[2],origin[0],origin[1],origin[2],delta);
    else pal3_mxu_tile_span128(out,depth,tile,pal3_count_case[2],origin[0],origin[1],origin[2],delta);
#endif
}
int bda_main(void)
{
    const u32 counts[6]={16,32,64,128,256,480};renderer.pixels=out;renderer.depth=depth;
    for(u32 i=0;i<16384u;++i)tile[i]=(u16)(i*65521u);
    for(u32 size=64;size<=128;size*=2)for(u32 c=0;c<6;++c)for(u32 mask=0;mask<16;++mask){
        pal3_count_case[0]=0;pal3_count_case[1]=size;pal3_count_case[2]=counts[c];pal3_count_case[3]=mask;
        for(u32 pass=0;pass<2;++pass){
            for(u32 i=0;i<480u;++i){out[i]=(u16)(i*17u);depth[i]=(mask&(1u<<(i&3u)))?65535u:100u;}
            if(!pass){pal3_count_cpu();for(u32 i=0;i<480u;++i){expected[i]=out[i];expected_z[i]=depth[i];}}
            else{pal3_count_case[0]=1;pal3_count_mxu();for(u32 i=0;i<480u;++i){
                ++pal3_accel_probe_checks;if(out[i]!=expected[i] || depth[i]!=expected_z[i]){pal3_accel_probe_result=__LINE__;return __LINE__;}}}
        }
    }
    pal3_accel_probe_result=0x600d;return 0;
}
