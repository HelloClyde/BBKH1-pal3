#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_EFFECT_EXACT_DIV 1
#include "../src/performance_render.c"
void pal3_renderer_effect_quad_reference(pal3_renderer_t *,const pal3_effect_camera_t *,
    const pal3_performance_quad_t *,const pal3_performance_texture_t *,const u16 *,const u8 *);
static u16 actual[PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT+16];
static u16 reference[PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT+16];
static u16 depth[PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT+16],expected_depth[PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT+16];
static u16 texels[128*128+32];static u8 alpha[128*128+32];
static u32 seed=0x45465831u,checks;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"effect line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
static u32 next(void){seed=seed*1664525u+1013904223u;return seed;}
static void arithmetic(u32 denominator)
{
    u32 reciprocal=0xffffffffu/denominator;
    u32 values[9]={0,1,denominator-1u,denominator,denominator+1u,0x7fffffffu,0x80000000u,0xffffffffu,next()};
    for(u32 i=0;i<9u;++i){
        u32 n=values[i];s32 signed_n=(s32)n;
        CHECK(effect_quotient_u32(n,denominator,reciprocal)==n/denominator);
        CHECK(effect_quotient_s32(signed_n,denominator,reciprocal)==(s32)((long long)signed_n/denominator));
    }
    CHECK(effect_depth_q(denominator,reciprocal)==(268435456u/denominator)/16u);
}
int main(void)
{
    for(u32 q=1;q<65536u;++q)arithmetic(q);
    for(u32 i=0;i<100000u;++i)arithmetic(1u+(next()&0x7fffffffu));
    for(u32 size=1;size<=4096u;size*=2u){
        s32 shift=effect_wrap_shift(size);CHECK(shift>=0);
        for(u32 i=0;i<1000u;++i){
            s32 u=(s32)next(),product=(s32)((u32)u*size);
            s32 expected=(product>>12)%(s32)size;if(expected<0)expected+=(s32)size;
            CHECK((((u32)u>>(u32)shift)&(size-1u))==(u32)expected);
        }
    }
    CHECK(effect_wrap_shift(0)==-1 && effect_wrap_shift(48)==-1 && effect_wrap_shift(8192)==-1);
    pal3_renderer_t a={0},b={0};a.pixels=actual+8;a.depth=depth+8;b.pixels=reference+8;b.depth=expected_depth+8;
    const u32 widths[6]={16,32,64,128,48,80},heights[6]={16,64,32,128,80,48};
    for(u32 trial=0;trial<192u;++trial){
        pal3_effect_camera_t camera={0};camera.focal=250+(s32)(next()%600u);camera.center_y=80+(s32)(next()%100u);
        camera.basis_q15[0]=camera.basis_q15[4]=camera.basis_q15[8]=32768;
        pal3_performance_texture_t texture={0};texture.width=widths[trial%6];texture.height=heights[trial%6];
        texture.first_pixel=7;texture.first_alpha=11;
        for(u32 i=0;i<128*128+32u;++i){texels[i]=(u16)next();alpha[i]=(u8)next();if(i%7u==0u)alpha[i]=0;if(i%11u==0u)alpha[i]=255;}
        for(u32 i=0;i<PAL3_LOGICAL_WIDTH*PAL3_LOGICAL_HEIGHT+16u;++i){
            actual[i]=reference[i]=(u16)next();depth[i]=expected_depth[i]=trial%3u?(u16)(next()%6000u):65535u;
        }
        pal3_performance_quad_t quad={0};
        u32 flags[5]={0,PAL3_PERFORMANCE_ADDITIVE,PAL3_PERFORMANCE_ONE_ONE,PAL3_PERFORMANCE_IGNORE_Z,PAL3_PERFORMANCE_BILLBOARD};
        quad.flags=flags[trial%5u];quad.color_argb=next();
        s32 z=trial%11u==0u?160:8000+(s32)(next()%24000u);
        s32 cx=(s32)(next()%8000u)-4000,cy=(s32)(next()%6000u)-3000;
        s32 halfx=1000+(s32)(next()%7000u),halfy=1000+(s32)(next()%6000u);
        for(u32 k=0;k<4u;++k){
            quad.xyz_q4[k*3]=cx+((k==1u||k==2u)?halfx:-halfx);
            quad.xyz_q4[k*3+1]=cy+(k>=2u?halfy:-halfy);
            quad.xyz_q4[k*3+2]=z+(k>=2u?(s32)(trial%9u)*137:0);
        }
        quad.uv_q12[0]=(s32)(next()%8192u)-4096;quad.uv_q12[1]=(s32)(next()%8192u)-4096;
        quad.uv_q12[2]=quad.uv_q12[0]+4096+(s32)(next()%8192u);
        quad.uv_q12[3]=quad.uv_q12[1]+4096+(s32)(next()%8192u);
        if(trial==0u){
            /* Close, visible, large UVs exercise the retained wide-numerator
             * division path, rather than relying on random clipping. */
            camera.focal=320;camera.center_y=136;
            for(u32 k=0;k<4u;++k){
                quad.xyz_q4[k*3]=(k==1u||k==2u)?160:-160;
                quad.xyz_q4[k*3+1]=k>=2u?120:-120;
                quad.xyz_q4[k*3+2]=640;
            }
            quad.uv_q12[0]=quad.uv_q12[1]=-30000;
            quad.uv_q12[2]=quad.uv_q12[3]=30000;
        }
        pal3_renderer_effect_quad_reference(&b,&camera,&quad,&texture,texels,alpha);
        pal3_renderer_effect_quad(&a,&camera,&quad,&texture,texels,alpha);
        CHECK(!memcmp(actual,reference,sizeof(actual)));
        CHECK(!memcmp(depth,expected_depth,sizeof(depth)));
    }
    CHECK(pal3_effect_fast_stats[2]>0 && pal3_effect_fast_stats[3]>0);
    printf("effect exact division: %u checks; 192 full quad/color/depth comparisons; signed boundaries, wrap, clipping, alpha and blend modes passed\n",checks);
    return 0;
}
