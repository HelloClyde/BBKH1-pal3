#ifndef PAL3_ACTOR_POSE_H
#define PAL3_ACTOR_POSE_H
#include "bda_types.h"
/* Facing also carries movement/path magnitudes in legacy script paths. A
 * render rotation must never treat that magnitude as model X/Z scale. */
static __inline__ void pal3_actor_unit_facing(s16 x,s16 z,s32 *out_x,s32 *out_z)
{
    s32 fx=x,fz=z;
    u32 ax=(u32)(fx<0?-fx:fx),az=(u32)(fz<0?-fz:fz);
    u32 squared=ax*ax+az*az;
    if(!squared){*out_x=0;*out_z=32767;return;}
    /* Preserve already-unit Q15 data exactly, including quantization noise. */
    if(squared>=32640u*32640u && squared<=32896u*32896u) {
        *out_x=fx;*out_z=fz;return;
    }
    /* Bring tiny path vectors into Q15 range before the integer square root;
     * otherwise floor(sqrt(2)) would introduce a large scale error. */
    u32 maximum=ax>az?ax:az;
    while(maximum<16384u){fx*=2;fz*=2;maximum*=2u;}
    ax=(u32)(fx<0?-fx:fx);az=(u32)(fz<0?-fz:fz);squared=ax*ax+az*az;
    u32 value=squared,result=0u,bit=1u<<30;
    while(bit>value)bit>>=2;
    while(bit) {
        if(value>=result+bit){value-=result+bit;result=(result>>1)+bit;}
        else result>>=1;
        bit>>=2;
    }
    *out_x=fx*32767/(s32)result;*out_z=fz*32767/(s32)result;
}
#endif
