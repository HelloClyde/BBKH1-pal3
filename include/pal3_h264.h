#ifndef PAL3_H264_H
#define PAL3_H264_H
#include "bda_types.h"
void *pal3_h264_open(void);
void pal3_h264_close(void *decoder);
int pal3_h264_decode(void *decoder,u8 *data,u32 size,u16 *pixels,u32 width,u32 height);
#endif
