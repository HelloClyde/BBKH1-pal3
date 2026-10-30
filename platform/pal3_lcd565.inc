/* Experimental PAL3 adaptation of the same-board PS1 backend.
 * Default-off integration; physical PAL3 validation is tracked separately. */
/* Temporary RGB565 P3_LCD565_LCD ownership for H1/Y100 V1.41; GPL-2.0-or-later.
 * No allocation, clock, timing, voltage or firmware code changes. The existing
 * self-linked native P3_LCD565_LCD buffer is large enough for either representation.
 * Kept separate from the frontend until modeled and native lifecycle checks. */
#include "pal3_lcd565.h"
#include <stddef.h>
#define P3_LCD565_R(a) (*(volatile uint32_t*)(uintptr_t)(a))
#define P3_LCD565_LCD 0xb3050000u
#define P3_LCD565_DEPTH 0x803f240cu
#define P3_LCD565_PIXELS (480u*272u)
#define P3_LCD565_ENA 8u
#define P3_LCD565_DIS 16u
#define P3_LCD565_RGB555 (1u<<27)
#ifndef H1_LCD565_POLL_LIMIT
#define H1_LCD565_POLL_LIMIT 8000000u
#endif
volatile uint32_t h1_lcd565_stats[16]={0x3144434cu};
volatile uint32_t h1_lcd565_enabled=1;
static uint32_t p3_lcd565_original_ctrl,p3_lcd565_original_bits,p3_lcd565_original_da0,p3_lcd565_original_da1,p3_lcd565_original_command;
static uintptr_t p3_lcd565_descriptor,p3_lcd565_surface;
static unsigned p3_lcd565_owned,p3_lcd565_surface_is565;
int h1_lcd565_owns(const void *buffer){
    uintptr_t address=(uintptr_t)buffer;
    unsigned ram=(address>=0x80000000u&&address<0x84000000u)||
                 (address>=0xa0000000u&&address<0xa4000000u);
    return ram&&(p3_lcd565_owned==1u||p3_lcd565_owned==2u)&&
           (address&0x1fffffffu)==(p3_lcd565_surface&0x1fffffffu);
}
static unsigned p3_lcd565_lock(void){
    unsigned old,next;__asm__ volatile("mfc0 %0,$12\n nop":"=r"(old));next=old&~1u;
    __asm__ volatile("mtc0 %0,$12\n nop\n nop\n nop"::"r"(next):"memory");return old;
}
static void p3_lcd565_unlock(unsigned old){__asm__ volatile("mtc0 %0,$12\n nop\n nop\n nop"::"r"(old):"memory");}
static void p3_lcd565_sync_memory(void){__asm__ volatile("sync":::"memory");}
static int p3_lcd565_stop_normal(uint32_t control){
    P3_LCD565_R(P3_LCD565_LCD+0x34)=P3_LCD565_R(P3_LCD565_LCD+0x34)&~1u;P3_LCD565_R(P3_LCD565_LCD+0x30)=control|P3_LCD565_DIS;
    for(unsigned n=0;n<H1_LCD565_POLL_LIMIT;++n)if(P3_LCD565_R(P3_LCD565_LCD+0x34)&1u)return 1;
    ++h1_lcd565_stats[6];return 0;
}
static int p3_lcd565_stop_for_restore(uint32_t control){
    if(p3_lcd565_stop_normal(control))return 1;
    P3_LCD565_R(P3_LCD565_LCD+0x34)=P3_LCD565_R(P3_LCD565_LCD+0x34)&~128u;P3_LCD565_R(P3_LCD565_LCD+0x30)=control&~(P3_LCD565_ENA|P3_LCD565_DIS);
    for(unsigned n=0;n<H1_LCD565_POLL_LIMIT;++n)if(P3_LCD565_R(P3_LCD565_LCD+0x34)&128u)return 1;
    ++h1_lcd565_stats[7];h1_lcd565_stats[2]|=4u;return 0;
}
static void p3_lcd565_expand_surface(void){
    volatile uint16_t *src=(volatile uint16_t*)p3_lcd565_surface;
    volatile uint32_t *dst=(volatile uint32_t*)p3_lcd565_surface;
    // PAL3 adaptation: expand all RGB565 channels with the same low-bit
    // replication as its existing RGB888 converter. Copy backwards in place.
    for(unsigned n=P3_LCD565_PIXELS;n;){
        unsigned p=src[--n];unsigned r=p>>11,g=(p>>5)&63u,b=p&31u;dst[n]=(((r<<3)|(r>>2))<<16)|(((g<<2)|(g>>4))<<8)|(b<<3)|(b>>2);
    }
    p3_lcd565_sync_memory();p3_lcd565_surface_is565=0;
}
int h1_lcd565_stage(uint32_t *native_surface){
    uintptr_t physical=(uintptr_t)native_surface&0x1fffffffu;
    if(p3_lcd565_owned)return p3_lcd565_owned!=3u&&physical==(p3_lcd565_surface&0x1fffffffu);
    unsigned bits=P3_LCD565_R(P3_LCD565_DEPTH),control=P3_LCD565_R(P3_LCD565_LCD+0x30),da0=P3_LCD565_R(P3_LCD565_LCD+0x40),da1=P3_LCD565_R(P3_LCD565_LCD+0x50);
    uintptr_t desc=da0&0x1fffffffu;
    if(!native_surface||physical>0x4000000u-P3_LCD565_PIXELS*4u||(physical&3u)||
       P3_LCD565_R(0x803f2404u)!=480u||P3_LCD565_R(0x803f2408u)!=272u||P3_LCD565_R(P3_LCD565_LCD)!=0x980u||
       (bits!=18u&&bits!=32u)||(control&31u)!=(P3_LCD565_ENA|5u)||
       desc>=0x4000000u-16u||(desc&15u)||da1){h1_lcd565_stats[2]|=16u;return 0;}
    desc|=0xa0000000u;
    unsigned command=P3_LCD565_R(desc+12u);
    if((P3_LCD565_R(desc)&0x1fffffffu)!=(da0&0x1fffffffu)||P3_LCD565_R(desc+4u)!=physical||
       (command&0x10000000u)||(command&0x00ffffffu)!=P3_LCD565_PIXELS){h1_lcd565_stats[2]|=16u;return 0;}
    unsigned irq=p3_lcd565_lock();
    if(!p3_lcd565_stop_normal(control)){P3_LCD565_R(P3_LCD565_LCD+0x30)=control;p3_lcd565_unlock(irq);h1_lcd565_stats[2]|=2u;return 0;}
    p3_lcd565_original_ctrl=control;p3_lcd565_original_bits=bits;p3_lcd565_original_da0=da0;p3_lcd565_original_da1=da1;p3_lcd565_original_command=command;
    p3_lcd565_descriptor=desc;p3_lcd565_surface=0xa0000000u|physical;p3_lcd565_owned=1;p3_lcd565_surface_is565=0;
    h1_lcd565_stats[1]=1;++h1_lcd565_stats[3];h1_lcd565_stats[9]=control;
    h1_lcd565_stats[10]=command;h1_lcd565_stats[11]=bits;
    h1_lcd565_stats[12]=physical;h1_lcd565_stats[13]=da0;p3_lcd565_unlock(irq);return 1;
}
int h1_lcd565_commit(void){
    if(p3_lcd565_owned==2u)return 1;
    if(p3_lcd565_owned!=1u)return 0;
    unsigned irq=p3_lcd565_lock();p3_lcd565_surface_is565=1;p3_lcd565_owned=2;
    P3_LCD565_R(P3_LCD565_DEPTH)=16u;P3_LCD565_R(p3_lcd565_descriptor+12u)=(p3_lcd565_original_command&0xff000000u)|(P3_LCD565_PIXELS/2u);
    p3_lcd565_sync_memory();P3_LCD565_R(P3_LCD565_LCD+0x34)=0;P3_LCD565_R(P3_LCD565_LCD+0x40)=p3_lcd565_original_da0;P3_LCD565_R(P3_LCD565_LCD+0x50)=p3_lcd565_original_da1;
    P3_LCD565_R(P3_LCD565_LCD+0x30)=(p3_lcd565_original_ctrl&~(P3_LCD565_RGB555|P3_LCD565_DIS|7u))|4u;p3_lcd565_sync_memory();
    unsigned good=P3_LCD565_R(P3_LCD565_DEPTH)==16u&&(P3_LCD565_R(P3_LCD565_LCD+0x30)&(P3_LCD565_RGB555|31u))==(P3_LCD565_ENA|4u)&&
        P3_LCD565_R(p3_lcd565_descriptor+12u)==((p3_lcd565_original_command&0xff000000u)|(P3_LCD565_PIXELS/2u));
    h1_lcd565_stats[1]=2;++h1_lcd565_stats[4];p3_lcd565_unlock(irq);
    if(!good){h1_lcd565_stats[2]|=1u;h1_lcd565_close();return 0;}
    return 1;
}
int h1_lcd565_close(void){
    if(!p3_lcd565_owned)return 1;
    unsigned irq=p3_lcd565_lock(),stopped=1;
    if(p3_lcd565_owned!=1u)stopped=p3_lcd565_stop_for_restore(P3_LCD565_R(P3_LCD565_LCD+0x30));
    p3_lcd565_unlock(irq);
    if(p3_lcd565_surface_is565)p3_lcd565_expand_surface();
    irq=p3_lcd565_lock();P3_LCD565_R(P3_LCD565_DEPTH)=p3_lcd565_original_bits;P3_LCD565_R(p3_lcd565_descriptor+12u)=p3_lcd565_original_command;p3_lcd565_sync_memory();
    P3_LCD565_R(P3_LCD565_LCD+0x34)=0;P3_LCD565_R(P3_LCD565_LCD+0x40)=p3_lcd565_original_da0;P3_LCD565_R(P3_LCD565_LCD+0x50)=p3_lcd565_original_da1;P3_LCD565_R(P3_LCD565_LCD+0x30)=p3_lcd565_original_ctrl;p3_lcd565_sync_memory();
    unsigned restored=P3_LCD565_R(P3_LCD565_DEPTH)==p3_lcd565_original_bits&&P3_LCD565_R(p3_lcd565_descriptor+12u)==p3_lcd565_original_command&&
        P3_LCD565_R(P3_LCD565_LCD+0x40)==p3_lcd565_original_da0&&P3_LCD565_R(P3_LCD565_LCD+0x50)==p3_lcd565_original_da1&&P3_LCD565_R(P3_LCD565_LCD+0x30)==p3_lcd565_original_ctrl;
    p3_lcd565_owned=restored?0u:3u;h1_lcd565_stats[1]=p3_lcd565_owned;h1_lcd565_stats[8]=P3_LCD565_R(P3_LCD565_DEPTH);
    h1_lcd565_stats[15]=restored;++h1_lcd565_stats[5];
    if(!restored)h1_lcd565_stats[2]|=8u;
    p3_lcd565_unlock(irq);return restored&&stopped;
}
