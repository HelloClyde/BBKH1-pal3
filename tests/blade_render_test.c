#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/renderer.c"
static u16 pixels[PAL3_FRAME_PIXELS], depths[PAL3_FRAME_PIXELS], reference[PAL3_FRAME_PIXELS];
static pal3_game_t game;
static pal3_renderer_t renderer;
static pal3_scene_info_t scene;
static unsigned checks;
#define CHECK(c) do {++checks;if(!(c)){fprintf(stderr,"blade check %d: %s\n",__LINE__,#c);exit(1);}}while(0)
s32 pal3_div_s64_s32(long long numerator,s32 denominator) {return (s32)(numerator/denominator);}
static void reset(u16 pixel,u16 depth) {
    unsigned i;for(i=0;i<PAL3_FRAME_PIXELS;++i){pixels[i]=pixel;depths[i]=depth;}
    renderer.pixels=pixels;renderer.depth=depths;scene.focal_length=751;scene.screen_center_y=120;
}
static void raster(u32 argb) {
    pal3_blade_camera_vertex_t v[3]={
        {-40,40,751,{0,0,0,0}}, {40,40,751,{0,0,0,0}}, {-40,-40,751,{0,0,0,0}}};
    unsigned i,c;for(i=0;i<3;++i)for(c=0;c<4;++c)v[i].color[c]=(s32)((argb>>(24-c*8))&255u)*65536;
    pal3_blade_raster(&renderer,&scene,0,v);
}
int main(void) {
    unsigned i,changed;pal3_blade_vertex_t v[3];
    reset(0x001f,65535);raster(0x80ff0000);
    CHECK(pixels[90*PAL3_LOGICAL_WIDTH+PAL3_LOGICAL_WIDTH/2-30]==pal3_rgb565(128,0,255));
    CHECK(pixels[10]==0x001f);for(i=0;i<PAL3_FRAME_PIXELS;++i)CHECK(depths[i]==65535);
    reset(0x001f,700);raster(0xffffffff);for(i=0;i<PAL3_FRAME_PIXELS;++i)CHECK(pixels[i]==0x001f);
    reset(0x1234,65535);raster(0x00ffffff);for(i=0;i<PAL3_FRAME_PIXELS;++i)CHECK(pixels[i]==0x1234);
    reset(0xffff,65535);raster(0xffffffff);CHECK(pixels[90*PAL3_LOGICAL_WIDTH+PAL3_LOGICAL_WIDTH/2-30]==0xffff);
    {
        pal3_blade_camera_vertex_t a[3]={
            {-40,40,751,{16711680,16711680,0,0}},
            {40,40,751,{16711680,0,16711680,0}},
            {-40,-40,751,{16711680,0,0,16711680}}};
        pal3_blade_camera_vertex_t b[3]={a[0],a[2],a[1]};
        reset(0,65535);pal3_blade_raster(&renderer,&scene,0,a);memcpy(reference,pixels,sizeof(pixels));
        CHECK((pixels[90*PAL3_LOGICAL_WIDTH+PAL3_LOGICAL_WIDTH/2-30]>>11)>((pixels[90*PAL3_LOGICAL_WIDTH+PAL3_LOGICAL_WIDTH/2-30]>>5)&63)/2);
        CHECK(((pixels[90*PAL3_LOGICAL_WIDTH+PAL3_LOGICAL_WIDTH/2+20]>>5)&63)>(pixels[90*PAL3_LOGICAL_WIDTH+PAL3_LOGICAL_WIDTH/2+20]>>11)*2);
        reset(0,65535);pal3_blade_raster(&renderer,&scene,0,b);CHECK(!memcmp(reference,pixels,sizeof(pixels)));
    }
    /* A triangle strip's shared diagonal is covered once, avoiding a bright seam. */
    {
        pal3_blade_camera_vertex_t a[3]={
            {-40,40,751,{8388608,16711680,0,0}},
            {40,40,751,{8388608,16711680,0,0}},
            {-40,-40,751,{8388608,16711680,0,0}}};
        pal3_blade_camera_vertex_t b[3]={a[1],{40,-40,751,{8388608,16711680,0,0}},a[2]};
        reset(0,65535);pal3_blade_raster(&renderer,&scene,0,a);pal3_blade_raster(&renderer,&scene,0,b);
        for(i=0;i<80;++i)CHECK(pixels[(80+i)*PAL3_LOGICAL_WIDTH+PAL3_LOGICAL_WIDTH/2-40+79-i]==pal3_rgb565(128,0,0));
    }
    memset(&game,0,sizeof(game));game.camera_mode=PAL3_CAMERA_SCRIPT;
    game.camera_right_x_q15=game.camera_up_y_q15=game.camera_forward_z_q15=32767;
    v[0]=(pal3_blade_vertex_t){-40*65536,40*65536,751*65536,0xffffffff};
    v[1]=(pal3_blade_vertex_t){40*65536,40*65536,751*65536,0xffffffff};
    v[2]=(pal3_blade_vertex_t){-40*65536,-40*65536,751*65536,0xffffffff};
    reset(0,65535);pal3_renderer_draw_blade_triangle(&renderer,&scene,&game,v);
    CHECK(pixels[90*PAL3_LOGICAL_WIDTH+PAL3_LOGICAL_WIDTH/2-30]==0xffff);
    /* One point behind the near plane still leaves the visible strip section. */
    v[2].z_q16=-100*65536;reset(0,65535);pal3_renderer_draw_blade_triangle(&renderer,&scene,&game,v);
    changed=0;for(i=0;i<PAL3_FRAME_PIXELS;++i)changed+=pixels[i]!=0;CHECK(changed>0);
    v[0].z_q16=v[1].z_q16=-100*65536;reset(0,65535);pal3_renderer_draw_blade_triangle(&renderer,&scene,&game,v);
    for(i=0;i<PAL3_FRAME_PIXELS;++i)CHECK(!pixels[i]);
    v[0]=v[1]=v[2]=(pal3_blade_vertex_t){0,0,751*65536,0xffffffff};
    pal3_renderer_draw_blade_triangle(&renderer,&scene,&game,v);for(i=0;i<PAL3_FRAME_PIXELS;++i)CHECK(!pixels[i]);
    pal3_renderer_draw_blade_triangle(NULL,&scene,&game,v);
    printf("blade renderer checks=%u\n",checks);return 0;
}
