#include "../src/renderer.c"
int fixture_lod_texel_checks(void)
{
    u16 pixels[480],depth[480],expected[480],expected_depth[480],texture[4096];
    u32 state=17u;pal3_renderer_t renderer={0};renderer.pixels=pixels;renderer.depth=depth;
    pal3_view_width=480;pal3_view_height=1;
    for(u32 tex=32u;tex<=64u;tex*=2u) {
        for(u32 i=0u;i<tex*tex;++i)texture[i]=i%17u? (u16)(i*29u):PAL3_ALPHA_KEY_RGB565;
        for(u32 test=0u;test<1200u;++test) {
            state=state*1664525u+1013904223u;
            s32 start=(s32)(state%496u)-8,width=1+(s32)(state%31u),end=start+width;
            pal3_raster_edge_t left={0},right={0};left.x=start*65536;right.x=end*65536;
            left.z=500*65536;right.z=left.z+width*((s32)(state%2049u)-1024);
            left.u=(s32)(state%268435456u)-134217728;left.v=-left.u;
            right.u=left.u+width*17333;right.v=left.v-width*21931;
            for(u32 i=0u;i<480u;++i) {
                expected[i]=pixels[i]=(u16)(i*101u);
                expected_depth[i]=depth[i]=i%3u==0u?499u:i%3u==1u?500u:65535u;
            }
            s32 z=left.z,u=left.u,v=left.v;
            s32 dz=(right.z-left.z)/width,du=(right.u-left.u)/width,dv=(right.v-left.v)/width;
            for(s32 x=start;x<end;++x,z+=dz,u+=du,v+=dv) {
                if(x<0 || x>=480)continue;
                u32 d=(u32)(z>>16);
                u32 at=(((u32)(v>>21))&(tex-1u))*tex+(((u32)(u>>21))&(tex-1u));
                if(d<expected_depth[x] && texture[at]!=PAL3_ALPHA_KEY_RGB565) {
                    expected[x]=texture[at];expected_depth[x]=(u16)d;
                }
            }
            pal3_draw_span_nearest(&renderer,0,&left,&right,texture,tex,255u);
            for(u32 i=0u;i<480u;++i)if(pixels[i]!=expected[i] || depth[i]!=expected_depth[i])return 1;
        }
    }
    pal3_view_height=272;return 0;
}
