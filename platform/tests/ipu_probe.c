#include "pal3_ipu.h"
static u8 source[16*16*3/2] __attribute__((aligned(32)));
static u16 target[16*16] __attribute__((aligned(32)));
volatile u32 pal3_ipu_probe[12];
static u32 clamp(s32 v){return v<0?0:v>255?255:(u32)v;}
int bda_main(void)
{
    u32 i,x,y;
    for(i=0;i<256;++i)source[i]=(u8)i;
    for(i=0;i<64;++i){source[256+i]=(u8)(i*4);source[320+i]=(u8)(255-i*4);}
    pal3_ipu_probe[0]=(u32)pal3_ipu_convert420(source,target,16,16);
    for(y=0;y<16;++y)for(x=0;x<16;++x){
        u32 c=(y/2)*8+x/2; s32 d=source[256+c]-128,e=source[320+c]-128,l=298*(source[y*16+x]-16)+128;
        u32 r=clamp((l+409*e)>>8),g=clamp((l-100*d-208*e)>>8),b=clamp((l+516*d)>>8);
        u16 want=(u16)(((r>>3)<<11)|((g>>2)<<5)|(b>>3));
        if(target[y*16+x]!=want){if(!pal3_ipu_probe[1]){pal3_ipu_probe[2]=y*16+x;pal3_ipu_probe[3]=target[y*16+x];pal3_ipu_probe[4]=want;}
            ++pal3_ipu_probe[1];}
    }
    pal3_ipu_probe[5]=pal3_ipu_stats.frames;pal3_ipu_probe[6]=pal3_ipu_stats.timeouts;pal3_ipu_probe[7]=pal3_ipu_stats.busy;
    pal3_ipu_probe[11]=0x600d;return 0;
}
