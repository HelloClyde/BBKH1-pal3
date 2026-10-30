/* Same bounds proof using checked S32 operations for ordinary screen-sized
 * values. Any intermediate that cannot be represented uses the original
 * S64 proof, including cancellation cases whose final result may fit S32. */
volatile u32 pal3_commute_fast_bounds_stats[3]; /* fast / original fallback / empty */
static __inline__ __attribute__((always_inline)) int
pal3_commute_checked_edge(s32 base,s32 step,s32 count,s32 *value)
{
    s32 product;
    return !__builtin_mul_overflow(step,count,&product) &&
        !__builtin_add_overflow(base,product,value);
}

static int pal3_commute_fast_bounds(pal3_commute_half_t *p)
{
    s32 y0=p->start<0?0:p->start,end=p->end>pal3_view_height?pal3_view_height:p->end;
    if(y0>=end){++pal3_commute_fast_bounds_stats[2];return 0;}
    if(p->start< -32767)goto original;
    s32 skip=y0-p->start,rows=end-1-y0,l0,r0,l1,r1;
    if(!pal3_commute_checked_edge(p->left,p->left_step,skip,&l0) ||
       !pal3_commute_checked_edge(p->right,p->right_step,skip,&r0) ||
       !pal3_commute_checked_edge(l0,p->left_step,rows,&l1) ||
       !pal3_commute_checked_edge(r0,p->right_step,rows,&r1))goto original;
    s32 x0=(l0<l1?l0:l1)>>16,x1=((r0>r1?r0:r1)>>16)-1;
    if(x0<0)x0=0;if(x1>=pal3_view_width)x1=pal3_view_width-1;
    if(x0>x1){++pal3_commute_fast_bounds_stats[2];return 0;}
    s32 first=(s32)((u32)p->base[0]+(u32)p->dy[0]*((u32)y0-(u32)p->origin_y)+(u32)p->dx[0]*(u32)x0);
    s32 zx,zy,low,high;
    if(__builtin_mul_overflow(p->dx[0],x1-x0,&zx) ||
       __builtin_mul_overflow(p->dy[0],rows,&zy) ||
       __builtin_add_overflow(first,zx<0?zx:0,&low) ||
       __builtin_add_overflow(low,zy<0?zy:0,&low) ||
       __builtin_add_overflow(first,zx>0?zx:0,&high) ||
       __builtin_add_overflow(high,zy>0?zy:0,&high))goto original;
    ++pal3_commute_fast_bounds_stats[0];
    if(low<0)return -1;
    p->x0=(u16)x0;p->x1=(u16)x1;p->y0=(u16)y0;p->y1=(u16)(end-1);
    p->z0=(u16)(low>>16);p->z1=(u16)(high>>16);return 1;
original:
    ++pal3_commute_fast_bounds_stats[1];return pal3_commute_bounds(p);
}
