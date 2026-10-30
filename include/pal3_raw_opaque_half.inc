/* Canonical row-major opaque sampler. Used only after both original mip
 * levels were checked opaque by the existing tiled-cache contract. */
#if defined(PAL3_ROW_DEPTH_BOUNDS) && PAL3_ROW_DEPTH_BOUNDS
#include "pal3_row_depth_bounds.inc"
/* Reuse the exact canonical pixel operator for prefix, full blocks and tail.
 * The bound path is entered only after proving positive non-wrapping Z over
 * the entire row. Otherwise the original arbitrary-wrap loop remains. */
#define P3_RAW_ROW_RUN(n) do{ \
    u32 p3_run_count=(n); \
    _Pragma("GCC unroll 4") \
    for(u32 p3_run_i=0;p3_run_i<p3_run_count;++p3_run_i){ \
        u32 p3_d=(u32)((s32)z>>16); \
        if(p3_d<depth[p3_run_i]){ \
            pixels[p3_run_i]=texture[((u>>21)&mask)|((v>>shift)&row_mask)]; \
            depth[p3_run_i]=(u16)p3_d; \
        } \
        z+=sx0;u+=sx1;v+=sx2; \
    } \
    pixels+=p3_run_count;depth+=p3_run_count; \
}while(0)
#endif
static __attribute__((always_inline)) inline void pal3_plane_half_raw_impl(
    pal3_renderer_t *renderer,s32 start,s32 end,s32 left,s32 right,
    s32 left_step,s32 right_step,const s32 base[3],const s32 dx[3],
    const s32 dy[3],s32 origin_y,const u16 *__restrict texture,u32 size)
{
    u32 profile_start=P3_MP_SCOPE_NOW();
    const u32 sx0=(u32)dx[0],sx1=(u32)dx[1],sx2=(u32)dx[2];
    const u32 sy0=(u32)dy[0],sy1=(u32)dy[1],sy2=(u32)dy[2];
    const u32 mask=size-1u,shift=size==64u?15u:14u,row_mask=mask*size;
#if defined(PAL3_ROW_DEPTH_BOUNDS) && PAL3_ROW_DEPTH_BOUNDS
    u32 rejected=0u,unsafe=0u;
    const u32 near_offset=(s32)sx0<0 ? sx0*7u:0u;
    const u32 far_offset=(s32)sx0<0 ? 0u:sx0*7u;
#endif
    if(start<0){left=(s32)((u32)left-(u32)left_step*(u32)start);
        right=(s32)((u32)right-(u32)right_step*(u32)start);start=0;}
    if(end>pal3_view_height)end=pal3_view_height;
    u32 row_z=(u32)base[0]+sy0*(u32)(start-origin_y);
    u32 row_u=(u32)base[1]+sy1*(u32)(start-origin_y);
    u32 row_v=(u32)base[2]+sy2*(u32)(start-origin_y);
    for(s32 y=start;y<end;++y){
        s32 x0=left>>16,x1=right>>16;if(x0<0)x0=0;
        if(x1>pal3_view_width)x1=pal3_view_width;
        if(x0<x1){
            u32 z=row_z+sx0*(u32)x0,u=row_u+sx1*(u32)x0,v=row_v+sx2*(u32)x0;
            u32 count=(u32)(x1-x0);
            u16 *__restrict pixels=renderer->pixels+(u32)y*PAL3_LOGICAL_WIDTH+(u32)x0;
            u16 *__restrict depth=renderer->depth+(u32)y*PAL3_LOGICAL_WIDTH+(u32)x0;
#if defined(PAL3_ROW_DEPTH_BOUNDS) && PAL3_ROW_DEPTH_BOUNDS
            long long last=(long long)(s32)z+(long long)(s32)sx0*(count-1u);
            if(pal3_row_depth_owner==renderer->depth && count>=8u &&
                (s32)z>=0 && last>=0 && last<=2147483647LL){
                u32 prefix=(0u-(u32)x0)&7u;
                P3_RAW_ROW_RUN(prefix);count-=prefix;
                u16 *__restrict bound=pal3_row_depth_bounds+(u32)y*P3_ROW_BOUND_STRIDE+((u32)x0+prefix)/8u;
                while(count>=8u){
                    u32 near=(z+near_offset)>>16,upper=*bound;
                    if(near>=upper){
                        z+=sx0*8u;u+=sx1*8u;v+=sx2*8u;
                        pixels+=8;depth+=8;++rejected;
                    }else{
                        u32 far=(z+far_offset)>>16;
                        if(far<upper)*bound=(u16)far;
                        P3_RAW_ROW_RUN(8u);
                    }
                    ++bound;count-=8u;
                }
                P3_RAW_ROW_RUN(count);
            }else{
                if(pal3_row_depth_owner==renderer->depth && count>=8u)++unsafe;
#endif
            #pragma GCC unroll 4
            for(u32 i=0;i<count;++i){
                u32 d=(u32)((s32)z>>16);
                if(d<depth[i]){
                    pixels[i]=texture[((u>>21)&mask)|((v>>shift)&row_mask)];
                    depth[i]=(u16)d;
                }
                z+=sx0;u+=sx1;v+=sx2;
            }
#if defined(PAL3_ROW_DEPTH_BOUNDS) && PAL3_ROW_DEPTH_BOUNDS
            }
#endif
        }
        left=(s32)((u32)left+(u32)left_step);right=(s32)((u32)right+(u32)right_step);
        row_z+=sy0;row_u+=sy1;row_v+=sy2;
    }
#if defined(PAL3_ROW_DEPTH_BOUNDS) && PAL3_ROW_DEPTH_BOUNDS
    ++pal3_row_depth_stats[3];pal3_row_depth_stats[4]+=rejected;
    pal3_row_depth_stats[5]+=unsafe;
#endif
    P3_MP_ADD(P3_MP_LINEAR,profile_start);
}
#define P3_RAW_HALF(size) \
static void PAL3_RENDER_HOT pal3_plane_half_raw##size(pal3_renderer_t *renderer, \
    s32 start,s32 end,s32 left,s32 right,s32 left_step,s32 right_step, \
    const s32 base[3],const s32 dx[3],const s32 dy[3],s32 origin_y, \
    const u16 *texture,u32 unused_size) \
{ (void)unused_size;pal3_plane_half_raw_impl(renderer,start,end,left,right,left_step, \
    right_step,base,dx,dy,origin_y,texture,size##u); }
P3_RAW_HALF(64)
P3_RAW_HALF(128)
#undef P3_RAW_HALF
#if defined(PAL3_ROW_DEPTH_BOUNDS) && PAL3_ROW_DEPTH_BOUNDS
#undef P3_RAW_ROW_RUN
#endif
