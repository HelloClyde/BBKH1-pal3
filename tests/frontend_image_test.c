#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/renderer.c"
static u16 storage[PAL3_FRAME_PIXELS+2u];
#define CHECK(c) do {if (!(c)) {fprintf(stderr,"frontend image line %d: %s\n",__LINE__,#c);return 1;}} while (0)
static u16 expected(u16 source,u16 dest,u32 alpha) {
    u32 inv=255u-alpha;
    u32 r=(((source>>11)&31u)*alpha+((dest>>11)&31u)*inv+127u)/255u;
    u32 g=(((source>>5)&63u)*alpha+((dest>>5)&63u)*inv+127u)/255u;
    u32 b=((source&31u)*alpha+(dest&31u)*inv+127u)/255u;
    return (u16)((r<<11)|(g<<5)|b);
}
int main(void) {
    pal3_renderer_t renderer={0};
    pal3_image_info_disk_t info={6,2,12,6,1,3};
    u16 colors[12]={0xf800,0x07e0,0x001f,0xffff,0xf81f,0x07ff,
        0x1234,0xabcd,0x0000,0xffff,0xf800,0x07e0};
    u8 alpha[12]={0,1,127,128,254,255,255,128,1,0,127,254};
    pal3_image_asset_t image={0};
    u32 i,opacity;
    renderer.pixels=storage+1;image.info=&info;image.pixels=colors;image.alpha=alpha;
    storage[0]=0xcafe;storage[PAL3_FRAME_PIXELS+1]=0xbeef;
    for(opacity=0;opacity<=255u;opacity+=85u) {
        for(i=0;i<PAL3_FRAME_PIXELS;++i)renderer.pixels[i]=0x5aeb;
        pal3_renderer_front_image(&renderer,&image,0,0,6,2,10,20,(u8)opacity,0);
        for(i=0;i<12u;++i)CHECK(renderer.pixels[(20+i/6)*480+10+i%6]==expected(colors[i],0x5aeb,alpha[i]*opacity/255u));
        CHECK(renderer.pixels[19*480+10]==0x5aeb);
    }
    pal3_renderer_front_image(&renderer,&image,0,0,6,2,479,271,255u,0);
    pal3_renderer_front_image(&renderer,&image,0,0,6,2,-5,-1,255u,0);
    CHECK(storage[0]==0xcafe && storage[PAL3_FRAME_PIXELS+1]==0xbeef);
    CHECK(renderer.pixels[0]==expected(colors[11],0x5aeb,alpha[11]));
    renderer.pixels[0]=0x4321;
    pal3_renderer_front_image(&renderer,&image,1,1,1,1,0,0,255u,1);
    CHECK(renderer.pixels[0]==0x4321);
    renderer.pixels[136*480+240]=0x4321;
    pal3_renderer_front_image(&renderer,&image,0,1,1,1,240,136,255u,1);
    CHECK(renderer.pixels[136*480+240]==colors[6]);
    /* Legacy 1-bit portraits still use MSB-first coverage, including regions. */
    info.flags=1u;info.alpha_row_bytes=1u;alpha[0]=0x80u;alpha[1]=0x40u;
    renderer.pixels[0]=renderer.pixels[1]=0x4321;
    pal3_renderer_front_image(&renderer,&image,0,0,2,1,0,0,255u,0);
    CHECK(renderer.pixels[0]==colors[0] && renderer.pixels[1]==0x4321);
    pal3_renderer_front_image(&renderer,&image,1,1,1,1,1,0,255u,0);
    CHECK(renderer.pixels[1]==colors[7]);
    puts("original UI coverage, RGB565 blending, atlas regions and native clipping passed");
    return 0;
}
