#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#define PAL3_COMMUTE_ORDER 1
#define PAL3_COMMUTE_FAST_BOUNDS 1
#include "../src/renderer.c"
static u32 seed=0x729eba17u,checks;
static u32 next(void){seed=seed*1664525u+1013904223u;return seed;}
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"bounds line%d seed%u\n",__LINE__,seed);exit(1);}}while(0)
static void compare(pal3_commute_half_t p)
{
    pal3_commute_half_t a=p,b=p;
    int slow=pal3_commute_bounds(&a),fast=pal3_commute_fast_bounds(&b);
    CHECK(slow==fast);
    if(slow>0)CHECK(!memcmp(&a.x0,&b.x0,6*sizeof(u16)));
}
int main(void)
{
    static const s32 extreme[]={INT_MIN,INT_MIN+1,-65537,-65536,-32768,-1,0,1,271,272,65535,65536,INT_MAX-1,INT_MAX};
    for(u32 i=0;i<1000000u;++i){pal3_commute_half_t p={0};
        p.start=(s32)next();p.end=(s32)next();p.left=(s32)next();p.right=(s32)next();
        p.left_step=(s32)next();p.right_step=(s32)next();p.origin_y=(s32)next();
        p.base[0]=(s32)next();p.dx[0]=(s32)next();p.dy[0]=(s32)next();
        if(i%3u){p.start=(s32)(next()%600)-300;p.end=p.start+(s32)(next()%600);
            p.left=(s32)(next()%60000000)-12000000;p.right=p.left+(s32)(next()%20000000);
            p.left_step=(s32)(next()%700000)-350000;p.right_step=(s32)(next()%700000)-350000;
            p.base[0]=(s32)(next()%12000)*65536;p.dx[0]=(s32)(next()%40001)-20000;p.dy[0]=(s32)(next()%40001)-20000;}
        compare(p);
    }
    for(u32 i=0;i<sizeof(extreme)/sizeof(*extreme);++i)for(u32 j=0;j<sizeof(extreme)/sizeof(*extreme);++j){
        pal3_commute_half_t p={0};p.start=extreme[i];p.end=extreme[j];p.left=INT_MIN;p.right=INT_MAX;p.left_step=INT_MAX;p.right_step=INT_MIN;p.base[0]=INT_MAX;p.dx[0]=extreme[i];p.dy[0]=extreme[j];compare(p);
        p.start=-2;p.end=272;p.left=INT_MIN;p.left_step=INT_MAX;p.right=INT_MAX;p.right_step=INT_MIN;compare(p);
    }
    /* The product overflows S32, yet adding the edge base leaves a valid
     * one-pixel half. This must keep the original proof, not reject it. */
    pal3_commute_half_t cancellation={0};cancellation.start=-2;cancellation.end=1;
    cancellation.left=cancellation.right=INT_MIN;
    cancellation.left_step=1073741825;cancellation.right_step=1073774592;
    cancellation.base[0]=1200*65536;
    CHECK(pal3_commute_bounds(&cancellation)==1);
    u32 fallbacks=pal3_commute_fast_bounds_stats[1];compare(cancellation);
    CHECK(pal3_commute_fast_bounds_stats[1]==fallbacks+1u);
    CHECK(pal3_commute_fast_bounds_stats[0] && pal3_commute_fast_bounds_stats[1] && pal3_commute_fast_bounds_stats[2]);
    printf("%u comparisons passed; fast%u original%u empty%u\n",checks,pal3_commute_fast_bounds_stats[0],pal3_commute_fast_bounds_stats[1],pal3_commute_fast_bounds_stats[2]);return 0;
}
