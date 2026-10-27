#include "pal3_accel.h"
#include "h1_platform.h"
#include "h1_sdk.h"
volatile u32 pal3_accel_probe_result,pal3_accel_probe_checks;
volatile u32 pal3_accel_benchmark[4];
static u16 source[484],pixels[484],depth[484];
static u32 rgb[484];
static pal3_accel_point_t input[97],output[97];
static u8 block_prediction[32][32],block_output[32][64],block_reference[32][64];
static s32 block_residual[32][16];
static pal3_accel_block_t jobs[32];
#define CHECK(c) do{++pal3_accel_probe_checks;if(!(c)){pal3_accel_probe_result=__LINE__;return __LINE__;}}while(0)
static u32 next(u32 *s){*s=*s*1664525u+1013904223u;return *s;}
int bda_main(void)
{
    u32 i,n,seed=0x50334d58;
    for(u32 first=0;first<65536;first+=480){
        n=65536-first;if(n>480)n=480;
        for(i=0;i<n;++i)source[i]=(u16)(first+i);
        rgb[n]=0x12345678;pal3_accel_rgb565(rgb,source,n);
        for(i=0;i<n;++i){u32 v=source[i],r=(v>>11)*255/31,g=((v>>5)&63)*255/63,b=(v&31)*255/31;
            /* Expand by bit replication, as used by the production LCD path. */
            r=((v>>11)<<3)|((v>>11)>>2);g=(((v>>5)&63)<<2)|(((v>>5)&63)>>4);b=((v&31)<<3)|((v&31)>>2);
            CHECK(rgb[i]==((r<<16)|(g<<8)|b));}
        CHECK(rgb[n]==0x12345678);
    }
    for(n=1;n<=480;++n){
        u16 color=(u16)next(&seed);pixels[n]=0x1234;depth[n]=0x5678;
        pal3_accel_clear(pixels,depth,color,n);
        for(i=0;i<n;++i)CHECK(pixels[i]==color && depth[i]==65535);
        CHECK(pixels[n]==0x1234 && depth[n]==0x5678);
    }
    for(u32 trial=0;trial<30;++trial){
        pal3_accel_camera_t c={{3,-7,11},{26554,0,-19200,-7679,30033,-10620,-17598,-13105,-24338}};
        if(trial==0)c.basis[0]=32768;
        if(trial==1)c.basis[0]=c.basis[1]=c.basis[2]=32767;
        for(i=0;i<97;++i){input[i].x=(s32)(next(&seed)%60000)-30000;
            input[i].y=(s32)(next(&seed)%60000)-30000;input[i].z=(s32)(next(&seed)%60000)-30000;}
        if(trial==2)input[51].x=45000;
        for(n=1;n<=97;n+=trial%5+1){
            pal3_accel_transform(&c,input,output,n);
            for(i=0;i<n;++i)for(u32 row=0;row<3;++row){
                s32 *v=&input[i].x;u32 sum=0;
                for(u32 k=0;k<3;++k)sum+=(u32)c.basis[row*3+k]*(u32)(v[k]-c.eye[k]);
                CHECK((&output[i].x)[row]==(s32)sum/32768);
            }
        }
    }
    for(u32 trial=0;trial<4096;++trial){
        s32 a[16],b[16];
        for(i=0;i<16;++i)a[i]=b[i]=(s32)(next(&seed)%4096)-2048;
        for(i=0;i<4;++i){s32 *p=b+i*4,t0=p[0]+p[2],t1=p[0]-p[2],t2=(p[1]>>1)-p[3],t3=p[1]+(p[3]>>1);
            p[0]=t0+t3;p[1]=t1+t2;p[2]=t1-t2;p[3]=t0-t3;}
        for(i=0;i<4;++i){s32 *p=b+i,t0=p[0]+p[8],t1=p[0]-p[8],t2=(p[4]>>1)-p[12],t3=p[4]+(p[12]>>1);
            p[0]=(t0+t3+32)>>6;p[4]=(t1+t2+32)>>6;p[8]=(t1-t2+32)>>6;p[12]=(t0-t3+32)>>6;}
        int valid=1;for(i=0;i<16;++i)if((u32)(b[i]+512)>1023)valid=0;
        CHECK(pal3_accel_idct4(a)==valid);
        for(i=0;i<16;++i)CHECK(a[i]==b[i]);
    }
    for(u32 trial=0;trial<256;++trial){
        u32 count=trial%32u+1u;
        for(u32 b=0;b<32;++b){
            for(i=0;i<32;++i)block_prediction[b][i]=(u8)next(&seed);
            for(i=0;i<64;++i)block_output[b][i]=block_reference[b][i]=0xa5;
            for(i=0;i<16;++i)block_residual[b][i]=(s32)(next(&seed)%1024)-512;
            jobs[b].target=block_output[b];jobs[b].prediction=block_prediction[b];
            jobs[b].residual=(b+trial)%4?block_residual[b]:0;
            jobs[b].target_stride=16;jobs[b].prediction_stride=8;
            if(b<count)for(u32 y=0;y<4;++y)for(u32 x=0;x<4;++x){
                s32 v=block_prediction[b][y*8+x]+(jobs[b].residual?block_residual[b][y*4+x]:0);
                block_reference[b][y*16+x]=(u8)(v<0?0:v>255?255:v);
            }
        }
        pal3_accel_reconstruct(jobs,count);
        for(u32 b=0;b<32;++b)for(i=0;i<64;++i)CHECK(block_reference[b][i]==block_output[b][i]);
    }
    pal3_accel_reconstruct(jobs,0);
    pal3_accel_probe_result=0x600d;return 0;
}
