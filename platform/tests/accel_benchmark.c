/* Normal BDA: bounded scalar/MXU comparison, no DMA or peripheral writes. */
#include "pal3_accel.h"
#include "h1_platform.h"
#ifndef PAL3_BENCH_N
#define PAL3_BENCH_N 131072u
#endif
volatile u32 pal3_accel_bench[12];
static volatile s32 source[16]={157,13,-15,7,1,-9,4,3,1,4,-7,3,4,1,-1,7};
static int __attribute__((noinline)) scalar(s32 *data)
{
    for(u32 i=0;i<4;++i){s32 *p=data+i*4,a=p[0]+p[2],b=p[0]-p[2],c=(p[1]>>1)-p[3],d=p[1]+(p[3]>>1);
        p[0]=a+d;p[1]=b+c;p[2]=b-c;p[3]=a-d;}
    for(u32 i=0;i<4;++i){s32 *p=data+i,a=p[0]+p[8],b=p[0]-p[8],c=(p[4]>>1)-p[12],d=p[4]+(p[12]>>1);
        p[0]=(a+d+32)>>6;p[4]=(b+c+32)>>6;p[8]=(b-c+32)>>6;p[12]=(a-d+32)>>6;}
    for(u32 i=0;i<16;++i)if((u32)(data[i]+512)>1023u)return 0;
    return 1;
}
static void __attribute__((noinline)) run(u32 which)
{
    s32 data[16];u32 sum=0;
    for(u32 n=0;n<PAL3_BENCH_N;++n){
        for(u32 i=0;i<16;++i)data[i]=source[i];
        sum+=which?pal3_accel_idct4(data):scalar(data);
        for(u32 i=0;i<16;++i)sum+=(u32)data[i];
    }
    pal3_accel_bench[which+2]=sum;
}
int bda_main(void)
{
    u32 t=h1pal3_milliseconds();pal3_accel_bench[8]=1;run(0);
    pal3_accel_bench[0]=h1pal3_milliseconds()-t;
    t=h1pal3_milliseconds();pal3_accel_bench[8]=2;run(1);
    pal3_accel_bench[1]=h1pal3_milliseconds()-t;
    pal3_accel_bench[4]=PAL3_BENCH_N;pal3_accel_bench[8]=0;
    pal3_accel_bench[11]=0x600d;return 0;
}
