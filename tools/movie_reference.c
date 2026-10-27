/* Independent scalar BT.601 conversion for decoder verification, host only. */
#include <stdint.h>
static int clip(int v){return v<0?0:v>255?255:v;}
void pal3_movie_reference_rgb565(const uint8_t *in,uint16_t *out,unsigned width,unsigned height)
{
    unsigned x,y;const uint8_t *u=in+width*height,*v=u+width*height/4u;
    for(y=0;y<height;++y)for(x=0;x<width;++x){
        int a=298*((int)in[y*width+x]-16)+128;
        int b=(int)u[(y/2u)*(width/2u)+x/2u]-128,c=(int)v[(y/2u)*(width/2u)+x/2u]-128;
        int r=clip((a+409*c)>>8),g=clip((a-100*b-208*c)>>8),bl=clip((a+516*b)>>8);
        out[y*width+x]=(uint16_t)(((r>>3)<<11)|((g>>2)<<5)|(bl>>3));
    }
}
