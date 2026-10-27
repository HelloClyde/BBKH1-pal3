/* H1 streaming adapter for the Apache-2.0 h264bsd decoder; see reference/tinyh264. */
#include "bda_sdk.h"
#include "pal3_memory.h"
#include "pal3_h264.h"
#include "h264bsd/h264bsd_decoder.h"
static u16 red_table[1024],green_table[1024],blue_table[1024];
static u8 tables_ready;

static void make_tables(void)
{
    u32 i;
    if(tables_ready)return;
    /* BT.601 limited-range intermediate values lie in [-277,536]. */
    for(i=0;i<1024u;++i){
        int c=(int)i-320;c=c<0?0:c>255?255:c;
        red_table[i]=(u16)((c>>3)<<11);green_table[i]=(u16)((c>>2)<<5);blue_table[i]=(u16)(c>>3);
    }
    tables_ready=1u;
}
static __inline__ u16 pack_pixel(u8 y,int r,int g,int b)
{
    int c=298*((int)y-16)+128;
    return red_table[((c+r)>>8)+320]|green_table[((c+g)>>8)+320]|blue_table[((c+b)>>8)+320];
}
static void __attribute__((optimize("O3"))) convert_frame(u16 *out,const u8 *yuv)
{
    u32 y,x;const u8 *u=yuv+480*272,*v=u+240*136;
    for(y=0;y<272u;y+=2u)for(x=0;x<480u;x+=2u){
        u32 a=y*480u+x,c=(y/2u)*240u+x/2u;
        int d=(int)u[c]-128,e=(int)v[c]-128,r=409*e,g=-100*d-208*e,b=516*d;
        out[a]=pack_pixel(yuv[a],r,g,b);out[a+1]=pack_pixel(yuv[a+1],r,g,b);
        out[a+480]=pack_pixel(yuv[a+480],r,g,b);out[a+481]=pack_pixel(yuv[a+481],r,g,b);
    }
}
void *pal3_h264_open(void)
{
    storage_t *decoder=pal3_memory_alloc(sizeof(storage_t));
    if(!decoder)return 0;
    bda_memset(decoder,0,sizeof(*decoder));make_tables();
    if(h264bsdInit(decoder,1u)!=H264BSD_RDY){pal3_h264_close(decoder);return 0;}
    return decoder;
}
void pal3_h264_close(void *decoder)
{
    if(!decoder)return;
    h264bsdShutdown(decoder);pal3_memory_free(decoder);
}
int pal3_h264_decode(void *decoder,u8 *data,u32 size,u16 *pixels,u32 width,u32 height)
{
    u8 *picture=0;u32 w=0,h=0,status;
    if(!decoder || !data || !size || !pixels || width!=480u || height!=272u)return -1;
    status=h264bsdDecode(decoder,data,size,&picture,&w,&h);
    if(status!=H264BSD_PIC_RDY || !picture || w!=width || h!=height)return -2;
    convert_frame(pixels,picture);return 0;
}
