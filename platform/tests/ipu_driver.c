/* EXPERIMENT ONLY. This path has not passed physical-device validation and is
 * deliberately excluded from the production platform source directory.
 * JZ4740 IPU register layout and launch sequence observed in the device's
 * Fly Video BDA (SHA b964eb9c...). This is the early JZ4740 interface:
 * RUN=bit0, RESET=bit3 and output format starts at bit16, unlike later IPUs.
 * The original decoder's IPU setup is at 0x83c3f470 / 0x83c40468. */
#include "pal3_ipu.h"
#include "h1_platform.h"
volatile pal3_ipu_stats_t pal3_ipu_stats;
#if defined(__mips__) && defined(H1PAL3_NATIVE)
static void cache_writeback(const void *data,u32 bytes)
{
    u32 p=(u32)data&~15u,end=((u32)data+bytes+15u)&~15u;
    for(;p<end;p+=16)__asm__ volatile("cache 0x15,0(%0)"::"r"(p):"memory");
    __asm__ volatile("sync":::"memory");
}
static void cache_invalidate(const void *data,u32 bytes)
{
    u32 p=(u32)data&~15u,end=((u32)data+bytes+15u)&~15u;
    __asm__ volatile("sync":::"memory");
    for(;p<end;p+=16)__asm__ volatile("cache 0x11,0(%0)"::"r"(p):"memory");
    __asm__ volatile("sync":::"memory");
}
#endif
int pal3_ipu_convert420(const u8 *src,u16 *dst,u32 w,u32 h)
{
#if defined(__mips__) && defined(H1PAL3_NATIVE)
    volatile u32 *ipu=(volatile u32 *)0xb3080000u;
    u32 saved[18],i,start,result=0;
    ++pal3_ipu_stats.calls;
    if(!src||!dst||!w||!h||w>480||h>272||(w&15)||(h&15)||(((u32)src|(u32)dst)&3))return 0;
    /* Never seize a running firmware video operation. */
    if(ipu[0]&1u){++pal3_ipu_stats.busy;return 0;}
    for(i=0;i<18;++i)saved[i]=ipu[i];
    cache_writeback(src,w*h*3u/2u);cache_writeback(dst,w*h*2u);
    ipu[0]=8u;ipu[0]=0u;ipu[1]=0u;
    ipu[2]=0x00010004u;
    ipu[3]=(u32)src&0x1fffffffu;
    ipu[4]=((u32)src+w*h)&0x1fffffffu;
    ipu[5]=((u32)src+w*h+w*h/4u)&0x1fffffffu;
    ipu[6]=(w<<16)|h;ipu[7]=w;ipu[8]=((w/2)<<16)|(w/2);
    ipu[9]=(u32)dst&0x1fffffffu;ipu[10]=((w*2)<<16)|h;ipu[11]=w*2;
    /* BT.601 limited range in the IPU's Q10 coefficient representation. */
    ipu[13]=1192;ipu[14]=1636;ipu[15]=400;ipu[16]=832;ipu[17]=2064;
    __asm__ volatile("sync":::"memory");
    start=h1pal3_milliseconds();ipu[0]=0x11u;
    for(u32 polls=0;!(ipu[1]&1u) && polls<1000000u;++polls)
        if(h1pal3_milliseconds()-start>=50u)break;
    if(ipu[1]&1u){result=1;++pal3_ipu_stats.frames;}
    else {++pal3_ipu_stats.timeouts;ipu[0]=8;}
    ipu[0]=0;__asm__ volatile("sync":::"memory");
    cache_invalidate(dst,w*h*2u);
    for(i=2;i<18;++i)ipu[i]=saved[i];
    ipu[1]=saved[1];ipu[0]=saved[0];
    return (int)result;
#else
    (void)src;(void)dst;(void)w;(void)h;return 0;
#endif
}
