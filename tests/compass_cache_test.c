/* Pixel equivalence with the previous compass, including a changing backdrop. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_FIELD_COMPASS 1
#include "../src/renderer.c"
static u16 pixels[PAL3_FRAME_PIXELS],expected[PAL3_FRAME_PIXELS];
static void previous_compass(pal3_renderer_t *r,const pal3_game_t *game)
{
    pal3_accel_camera_t c;s32 sine,cosine;pal3_camera_build(game,&c);
    pal3_actor_unit_facing((s16)-c.basis[2],(s16)-c.basis[8],&sine,&cosine);
    for(s32 y=-PAL3_COMPASS_EXTENT;y<PAL3_COMPASS_EXTENT;++y)
    for(s32 x=-PAL3_COMPASS_EXTENT;x<PAL3_COMPASS_EXTENT;++x){
        s32 sx=(cosine*x+sine*y)/32768+PAL3_COMPASS_SIZE/2;
        s32 sy=(-sine*x+cosine*y)/32768+PAL3_COMPASS_SIZE/2;
        if(sx<0 || sy<0 || sx>=PAL3_COMPASS_SIZE || sy>=PAL3_COMPASS_SIZE)continue;
        u32 a=field_compass_alpha[sy*PAL3_COMPASS_SIZE+sx];if(!a)continue;
        u32 source=field_compass_pixels[sy*PAL3_COMPASS_SIZE+sx],inv=255u-a;
        u16 *p=&r->pixels[(PAL3_COMPASS_CENTER_Y+y)*PAL3_LOGICAL_WIDTH+PAL3_COMPASS_CENTER_X+x];
        u32 d=*p;
        *p=(u16)(((((source>>11)&31u)*a+((d>>11)&31u)*inv+127u)/255u<<11)|
            ((((source>>5)&63u)*a+((d>>5)&63u)*inv+127u)/255u<<5)|
            ((source&31u)*a+(d&31u)*inv+127u)/255u);
    }
}
int main(void)
{
    static pal3_game_t game;pal3_renderer_t old={0},next={0};u32 seed=17u,frames=0u;
    old.pixels=expected;next.pixels=pixels;game.camera_mode=PAL3_CAMERA_SCRIPT;
    for(u32 direction=0u;direction<260u;++direction){
        seed=seed*1664525u+1013904223u;game.camera_right_z_q15=(s16)(seed>>16);
        seed=seed*1664525u+1013904223u;game.camera_forward_z_q15=(s16)(seed>>16);
        if(direction<4u){game.camera_right_z_q15=(direction&1u)?0:32767;
            game.camera_forward_z_q15=(direction&1u)?32767:0;
            if(direction>1u){game.camera_right_z_q15=-game.camera_right_z_q15;game.camera_forward_z_q15=-game.camera_forward_z_q15;}}
        /* Two hits per bearing, each over unrelated fresh RGB565 pixels. */
        for(u32 repeat=0u;repeat<3u;++repeat){
            for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){seed=seed*1664525u+1013904223u;pixels[i]=expected[i]=(u16)(seed>>16);}
            previous_compass(&old,&game);pal3_draw_compass(&next,&game);
            if(memcmp(pixels,expected,sizeof(pixels))){fprintf(stderr,"compass mismatch %u/%u\n",direction,repeat);return 1;}
            ++frames;
        }
    }
    printf("compass: %u complete RGB565 frames match previous renderer\n",frames);return 0;
}
