#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/renderer.c"
static u16 pixels[PAL3_FRAME_PIXELS],depths[PAL3_FRAME_PIXELS],reference[PAL3_FRAME_PIXELS];
static u16 texture[16];
static unsigned checks;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"quality line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
static s32 uv(int quarter){return quarter*(1<<(14+PAL3_UV_FRACTION_BITS));}
static void edge_input(void)
{
    for(u32 y=0;y<PAL3_LOGICAL_HEIGHT;++y)for(u32 x=0;x<PAL3_LOGICAL_WIDTH;++x){
        u32 at=y*PAL3_LOGICAL_WIDTH+x;int inside=x<80u+y/3u;
        pixels[at]=inside?0xffffu:0x001fu;depths[at]=inside?100u:65535u;
    }
}
int main(void)
{
    pal3_renderer_t r={0};r.pixels=pixels;r.depth=depths;
    for(u32 i=0;i<16;++i)texture[i]=(i&1)?0xffffu:0u;
    for(int y=-4;y<8;++y)for(int x=-4;x<8;++x){
        u16 want=texture[(y&3)*4+(x&3)];
        CHECK(pal3_texture_sample_bilinear(texture,4,uv(x*4+2),uv(y*4+2))==want);
    }
    CHECK(pal3_texture_sample_bilinear(texture,4,uv(4),uv(2))==pal3_rgb565_average(0,65535));
    CHECK(pal3_texture_sample_bilinear(texture,4,uv(0),uv(2))==pal3_rgb565_average(0,65535));
    texture[0]=PAL3_ALPHA_KEY_RGB565;
    CHECK(pal3_texture_sample_bilinear(texture,4,uv(2),uv(2))==PAL3_ALPHA_KEY_RGB565);
    CHECK(pal3_texture_sample_bilinear(texture,4,uv(6),uv(2))==texture[1]);
    texture[0]=0x39e7;
    CHECK(pal3_texture_sample_bilinear(texture,1,uv(-200),uv(37))==texture[0]);
    edge_input();pal3_apply_edge_aa(&r,0);memcpy(reference,pixels,sizeof(pixels));
    edge_input();pal3_apply_edge_aa(&r,1);CHECK(!memcmp(reference,pixels,sizeof(pixels)));
    u32 blended=0;
    for(u32 y=0;y<PAL3_LOGICAL_HEIGHT;++y)for(u32 x=0;x<PAL3_LOGICAL_WIDTH;++x){
        u32 at=y*PAL3_LOGICAL_WIDTH+x;int inside=x<80u+y/3u;
        CHECK(depths[at]==(inside?100u:65535u));
        if(pixels[at]!=0xffffu && pixels[at]!=0x001fu)++blended;
        if(x<70u)CHECK(pixels[at]==65535u);
        if(x>200u)CHECK(pixels[at]==0x001fu);
    }
    CHECK(blended>100u && blended<2000u);
    for(u32 y=0;y<PAL3_LOGICAL_HEIGHT;++y)for(u32 x=0;x<PAL3_LOGICAL_WIDTH;++x){
        u32 at=y*PAL3_LOGICAL_WIDTH+x;pixels[at]=(x+y)&1u?0u:65535u;depths[at]=100u;
    }
    pal3_apply_edge_aa(&r,0);blended=0;
    for(u32 i=0;i<PAL3_FRAME_PIXELS;++i)if(pixels[i]!=0u && pixels[i]!=65535u)++blended;
    CHECK(blended>PAL3_FRAME_PIXELS/2u);
    printf("render quality checks=%u; texel centres, wrap, alpha and stable bounded edges passed\n",checks);return 0;
}
