/* Exact positive-denominator division using one shared Q32 reciprocal.
 * r=floor((2^32-1)/d) underestimates 2^32/d by at most one. For any u32 n,
 * mulhi(n,r) is at most one below floor(n/d), corrected by its remainder.
 * This includes d=1 without needing an unrepresentable 2^32 reciprocal. */
static __inline__ __attribute__((always_inline)) u32 effect_quotient_u32(
    u32 numerator,u32 denominator,u32 reciprocal)
{
    u32 quotient=(u32)(((unsigned long long)numerator*reciprocal)>>32);
    return quotient+((numerator-quotient*denominator)>=denominator);
}
static __inline__ __attribute__((always_inline)) s32 effect_quotient_s32(
    s32 numerator,u32 denominator,u32 reciprocal)
{
    u32 sign=(u32)(numerator>>31),magnitude=((u32)numerator^sign)-sign;
    u32 quotient=effect_quotient_u32(magnitude,denominator,reciprocal);
    return (s32)((quotient^sign)-sign);
}
static __inline__ __attribute__((always_inline)) u32 effect_depth_q(
    u32 denominator,u32 reciprocal)
{
    /* floor(floor(2^28/q)/16) == floor(2^24/q). */
    u32 quotient=reciprocal>>8;
    return quotient+((16777216u-quotient*denominator)>=denominator);
}
static s32 effect_wrap_shift(u32 dimension)
{
    if(!dimension || dimension>4096u || (dimension&(dimension-1u)))return -1;
    s32 shift=12;
    while(dimension>1u){dimension>>=1;--shift;}
    return shift;
}
/* magic/version/active triangles/power-of-two atlas triangles. No pixel-loop
 * counters or new allocation. The original divide is retained for wide UVs. */
volatile u32 pal3_effect_fast_stats[4]={0x50334546u,1u};
