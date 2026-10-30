/* Offline instruction test only. Physical tests use the complete game. */
#include "pal3_accel.h"
volatile u32 pal3_accel_probe_result,pal3_accel_probe_checks;
static u16 actual[484],reference[484],actual_z[484],reference_z[484],texture[16384];
static u32 seed=73u;
static u32 next(void){seed=seed*1664525u+1013904223u;return seed;}
#define CHECK(c) do{++pal3_accel_probe_checks;if(!(c)){pal3_accel_probe_result=__LINE__;return __LINE__;}}while(0)
int bda_main(void)
{
    for(u32 i=0;i<16384u;++i)texture[i]=(u16)next();
    for(u32 size=64u;size<=128u;size*=2u)for(u32 mask=0;mask<16u;++mask)
      for(u32 count=4u;count<=480u;count+=4u){
        u32 z=(next()&0x1fffffffu)+0x10000000u,u=next(),v=next();
        s32 delta[3]={(s32)(next()&131071u)-65536,(s32)next(),(s32)next()};
        if(count%20u==0u)z=0xffff0000u;
        if(count%28u==0u){z=0x7fff1000u;delta[0]=(s32)0x70f00000u;}
        u32 zz=z,uu=u,vv=v,umask=(size-8u)<<3,vmask=(size-8u)*size,shift=size==64u?15u:14u;
        for(u32 i=0;i<484u;++i){actual[i]=reference[i]=(u16)next();
            u32 depth=(u32)((s32)zz>>16);
            u16 old=mask&(1u<<(i&3u))?65535u:(u16)depth;
            actual_z[i]=reference_z[i]=old;
            if(i<count && depth<old){reference[i]=texture[((uu>>21)&7u)|((uu>>18)&umask)|((vv>>18)&56u)|((vv>>shift)&vmask)];reference_z[i]=(u16)depth;}
            zz+=(u32)delta[0];uu+=(u32)delta[1];vv+=(u32)delta[2];
        }
        if(size==64u)pal3_mxu_tile_span64(actual,actual_z,texture,count,z,u,v,delta);
        else pal3_mxu_tile_span128(actual,actual_z,texture,count,z,u,v,delta);
        for(u32 i=0;i<484u;++i){CHECK(actual[i]==reference[i]);CHECK(actual_z[i]==reference_z[i]);}
      }
    /* Exhaust both lanes' unsigned old depth around positive/negative new Z. */
    const u32 planes[8]={0u,65536u,1234u*65536u,0x7ffe0000u,0x7fff0000u,0x80000000u,0xffff0000u,0x12340000u};
    const s32 step[3]={0,237891,-537511};
    for(u32 plane=0;plane<8u;++plane)for(u32 first=0;first<65536u;first+=480u){
        u32 count=65536u-first;if(count>480u)count=480u;
        u32 u=next(),v=next(),uu=u,vv=v,z=planes[plane],d=(u32)((s32)z>>16);
        for(u32 i=0;i<484u;++i){actual[i]=reference[i]=(u16)next();actual_z[i]=reference_z[i]=(u16)(first+i);
            if(i<count && d<reference_z[i]){reference_z[i]=(u16)d;reference[i]=texture[((uu>>21)&7u)|((uu>>18)&960u)|((vv>>18)&56u)|((vv>>14)&15360u)];}
            uu+=(u32)step[1];vv+=(u32)step[2];}
        pal3_mxu_tile_span128(actual,actual_z,texture,count,z,u,v,step);
        for(u32 i=0;i<484u;++i){CHECK(actual[i]==reference[i]);CHECK(actual_z[i]==reference_z[i]);}
    }
    pal3_accel_probe_result=0x600d;return 0;
}
