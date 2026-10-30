#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAL3_AA_PACKED 1
#include "../src/renderer.c"
static u16 output[PAL3_FRAME_PIXELS+2],expected[PAL3_FRAME_PIXELS+2],zbuffer[PAL3_FRAME_PIXELS+2];
static u32 seed=73u,checks;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"AA line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
static u32 next(void){seed=seed*1664525u+1013904223u;return seed;}
static u16 average(u16 a,u16 b)
{
    return (u16)((((a>>11)+(b>>11))/2u)<<11 |
        ((((a>>5)&63u)+((b>>5)&63u))/2u)<<5 | ((a&31u)+(b&31u))/2u);
}
static void pair(u16 *p,const u16 *d,u32 first,u32 second,u16 a,u16 b)
{
    u32 da=d[first],db=d[second];if(da==65535u && db==65535u)return;
    s32 delta=(s32)((a>>11)+((a>>5)&63u)+(a&31u))-(s32)((b>>11)+((b>>5)&63u)+(b&31u));
    if(delta>-12 && delta<12)return;
    u32 near=da<db?da:db,far=da<db?db:da;u16 m=average(a,b);
    if(far==65535u || far-near>(near>>3)+8u){
        if(da<db)p[first]=average(a,m);else p[second]=average(b,m);
    }else{p[first]=average(a,m);p[second]=average(b,m);}
}
static void reference(u16 *p,const u16 *d,u32 w,u32 h)
{
    for(u32 y=0;y<h;++y){u32 l=pal3_aa_regions?pal3_aa_left[y]:0,r=pal3_aa_regions?pal3_aa_right[y]:w;
        for(u32 x=l+((l^y)&1u);x+1u<r;x+=2u){u32 a=y*PAL3_LOGICAL_WIDTH+x,b=a+1u;
            if(!((p[a]^p[b])&0xc618u)){
                if(y+1u==h)continue;b=a+PAL3_LOGICAL_WIDTH;
                if(!((p[a]^p[b])&0xc618u))continue;
            }
            pair(p,d,a,b,p[a],p[b]);
        }
    }
}
int main(void)
{
    /* Exhaust the per-channel arithmetic, then mixed channels and odd bases. */
    for(u32 channel=0;channel<3u;++channel){u32 count=channel==1u?64u:32u,shift=channel==0u?11u:channel==1u?5u:0u;
        for(u32 a=0;a<count;++a)for(u32 b=0;b<count;++b)
            CHECK(pal3_rgb565_average((u16)(a<<shift),(u16)(b<<shift))==average((u16)(a<<shift),(u16)(b<<shift)));
    }
    for(u32 i=0;i<1000000u;++i){u16 a=(u16)(next()>>8),b=(u16)(next()>>8);CHECK(pal3_rgb565_average(a,b)==average(a,b));}
    pal3_renderer_t renderer={0};
    for(u32 trial=0;trial<60u;++trial){u32 offset=trial&1u;
        u16 *p=output+offset,*q=expected+offset,*d=zbuffer+offset;
        u32 w=trial%3u==0u?480u:trial%3u==1u?240u:47u,h=trial%5u==0u?1u:trial%3u==1u?136u:272u;
        for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){u32 n=next();p[i]=q[i]=trial%4u==0u?(u16)((i/480u)*37u):(u16)(n>>8);
            d[i]=trial%4u==1u?65535u:trial%4u==2u?(u16)(100u+i%13u):(u16)(next()>>8);}
        pal3_aa_regions=(u8)(trial&1u);
        for(u32 y=0;y<h;++y){u32 a=next()%(w+1u),b=next()%(w+1u);pal3_aa_left[y]=(u16)(a<b?a:b);pal3_aa_right[y]=(u16)(a>b?a:b);}
        pal3_view_width=(s32)w;pal3_view_height=(s32)h;renderer.pixels=p;renderer.depth=d;
        reference(q,d,w,h);pal3_apply_edge_aa(&renderer,trial);
        for(u32 i=0;i<PAL3_FRAME_PIXELS;++i)CHECK(p[i]==q[i]);
    }
    printf("edge AA exact: %u checks; 60 full-buffer comparisons including regions, sky, near/equal/far depth and odd alignment\n",checks);
    return 0;
}
