#include <stdio.h>
#include <stdlib.h>
#include "../src/h264_runtime.c"
static int clamp(int c){return c<0?0:c>255?255:c;}
int main(void)
{
    unsigned y,u,v;make_tables();
    for(y=0;y<256;++y)for(u=0;u<256;++u)for(v=0;v<256;++v){
        int c=298*((int)y-16)+128,d=(int)u-128,e=(int)v-128;
        unsigned r=(unsigned)clamp((c+409*e)>>8),g=(unsigned)clamp((c-100*d-208*e)>>8),b=(unsigned)clamp((c+516*d)>>8);
        u16 expected=(u16)(((r>>3)<<11)|((g>>2)<<5)|(b>>3));
        if(pack_pixel((u8)y,409*e,-100*d-208*e,516*d)!=expected){fprintf(stderr,"color mismatch %u %u %u\n",y,u,v);return 1;}
    }
    puts("H.264 RGB565 lookup: all 16777216 YUV triples match scalar BT.601");return 0;
}
