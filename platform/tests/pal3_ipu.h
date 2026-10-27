#ifndef PAL3_IPU_H
#define PAL3_IPU_H
#include "bda_sdk.h"
typedef struct pal3_ipu_stats { u32 calls,frames,timeouts,busy; } pal3_ipu_stats_t;
extern volatile pal3_ipu_stats_t pal3_ipu_stats;
int pal3_ipu_convert420(const u8 *yuv,u16 *pixels,u32 width,u32 height);
#endif
