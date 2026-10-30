/* Insert g carry bits between the 24-bit fractional/within-tile coordinate
 * and the tile number. Filling the gap with ones makes a low-part carry
 * propagate directly into the tile number. Refill after every addition.
 * The discarded high bits never contribute to a 64/128 texture address.
 * This retains all 21 fractional bits, including negative/wrapping steps. */
static __attribute__((always_inline)) inline u32 pal3_tile_uv_pack(u32 value,u32 gap)
{
    return (value&0x00ffffffu)|((value&0xff000000u)<<gap);
}

#if defined(__mips__) && defined(H1PAL3_NATIVE) && defined(PAL3_SCALAR_SPAN) && PAL3_SCALAR_SPAN
#ifndef PAL3_SCALAR_SPAN_MIN
#define PAL3_SCALAR_SPAN_MIN 32u
#endif
extern void pal3_scalar_tiled_span(const u32 *descriptor);
volatile u32 pal3_scalar_span_stats[4]={0x50335350u,1u};
#define P3_SCALAR_SPAN_ACTIVE 1
#endif

#if defined(PAL3_TILE_UV_SPECIALIZE) && PAL3_TILE_UV_SPECIALIZE
#define P3_UV_BODY static __attribute__((always_inline)) inline void pal3_plane_half_tiled_uv_impl
#define P3_UV_RESTRICT __restrict
#else
#define P3_UV_BODY static void PAL3_RENDER_HOT pal3_plane_half_tiled_uv
#define P3_UV_RESTRICT
#endif
P3_UV_BODY(pal3_renderer_t *renderer,
    s32 start,s32 end,s32 left,s32 right,s32 left_step,s32 right_step,
    const s32 base[3],const s32 dx[3],const s32 dy[3],s32 origin_y,
    const u16 *P3_UV_RESTRICT texture,u32 texture_size)
{
    u32 map_profile_start=P3_MP_SCOPE_NOW();
    const u32 sx0=(u32)dx[0],sx1=(u32)dx[1],sx2=(u32)dx[2];
    const u32 sy0=(u32)dy[0],sy1=(u32)dy[1],sy2=(u32)dy[2];
    const u32 vg=texture_size==64u?3u:4u;
    const u32 ugap=0x07000000u,vgap=((1u<<vg)-1u)<<24;
    const u32 su=pal3_tile_uv_pack(sx1,3u),sv=pal3_tile_uv_pack(sx2,vg);
    const u32 mask=texture_size-1u;
    const u32 umask=7u|((mask&~7u)<<3),vmask=56u|((mask&~7u)*texture_size);
    if(start<0){left=(s32)((u32)left-(u32)left_step*(u32)start);
        right=(s32)((u32)right-(u32)right_step*(u32)start);start=0;}
    if(end>pal3_view_height)end=pal3_view_height;
    u32 row_z=(u32)base[0]+sy0*(u32)(start-origin_y);
    u32 row_u=(u32)base[1]+sy1*(u32)(start-origin_y);
    u32 row_v=(u32)base[2]+sy2*(u32)(start-origin_y);
    for(s32 y=start;y<end;++y){
        s32 x0=left>>16,x1=right>>16;
        if(x0<0)x0=0;
        if(x1>pal3_view_width)x1=pal3_view_width;
        if(x0<x1){
            u32 z=row_z+sx0*(u32)x0;
            u32 u=pal3_tile_uv_pack(row_u+sx1*(u32)x0,3u)|ugap;
            u32 v=pal3_tile_uv_pack(row_v+sx2*(u32)x0,vg)|vgap;
            u32 count=(u32)(x1-x0);
            /* The renderer owns disjoint color/depth allocations; immutable
             * tile storage is another allocation. Expose that invariant to
             * the scheduler in the specialized variant. */
            u16 *P3_UV_RESTRICT pixels=renderer->pixels+(u32)y*PAL3_LOGICAL_WIDTH+(u32)x0;
            u16 *P3_UV_RESTRICT depth=renderer->depth+(u32)y*PAL3_LOGICAL_WIDTH+(u32)x0;
#ifdef P3_SCALAR_SPAN_ACTIVE
            if(count>=PAL3_SCALAR_SPAN_MIN){
                /* Byte-offset masks move the final x2 into the bit extraction;
                 * every address remains even, including wrapped coordinates. */
                const u32 descriptor[14]={(u32)pixels,(u32)depth,(u32)texture,count,
                    z,u,v,sx0,su,sv,ugap,vgap,umask<<1,vmask<<1};
                pal3_scalar_tiled_span(descriptor);
                ++pal3_scalar_span_stats[2];pal3_scalar_span_stats[3]+=count;
            }else
#endif
            {
#if defined(PAL3_TILE_UV_UNROLL) && PAL3_TILE_UV_UNROLL==1
            #pragma GCC unroll 1
#elif defined(PAL3_TILE_UV_UNROLL) && PAL3_TILE_UV_UNROLL==2
            #pragma GCC unroll 2
#else
            #pragma GCC unroll 4
#endif
            for(u32 i=0;i<count;++i){
                u32 d=(u32)((s32)z>>16);
                if(d<depth[i]){
                    pixels[i]=texture[((u>>21)&umask)|((v>>18)&vmask)];
                    depth[i]=(u16)d;
                }
                z+=sx0;u=(u+su)|ugap;v=(v+sv)|vgap;
            }
            }
        }
        left=(s32)((u32)left+(u32)left_step);right=(s32)((u32)right+(u32)right_step);
        row_z+=sy0;row_u+=sy1;row_v+=sy2;
    }
    P3_MP_ADD(P3_MP_TILED,map_profile_start);
}

#if defined(PAL3_TILE_UV_SPECIALIZE) && PAL3_TILE_UV_SPECIALIZE
static void PAL3_RENDER_HOT pal3_plane_half_tiled_uv64(pal3_renderer_t *renderer,
    s32 start,s32 end,s32 left,s32 right,s32 left_step,s32 right_step,
    const s32 base[3],const s32 dx[3],const s32 dy[3],s32 origin_y,
    const u16 *texture,u32 unused_size)
{
    (void)unused_size;
    pal3_plane_half_tiled_uv_impl(renderer,start,end,left,right,left_step,right_step,
        base,dx,dy,origin_y,texture,64u);
}
static void PAL3_RENDER_HOT pal3_plane_half_tiled_uv128(pal3_renderer_t *renderer,
    s32 start,s32 end,s32 left,s32 right,s32 left_step,s32 right_step,
    const s32 base[3],const s32 dx[3],const s32 dy[3],s32 origin_y,
    const u16 *texture,u32 unused_size)
{
    (void)unused_size;
    pal3_plane_half_tiled_uv_impl(renderer,start,end,left,right,left_step,right_step,
        base,dx,dy,origin_y,texture,128u);
}
static __attribute__((always_inline)) inline void pal3_plane_half_tiled_uv(pal3_renderer_t *renderer,
    s32 start,s32 end,s32 left,s32 right,s32 left_step,s32 right_step,
    const s32 base[3],const s32 dx[3],const s32 dy[3],s32 origin_y,
    const u16 *texture,u32 texture_size)
{
    if(texture_size==64u)pal3_plane_half_tiled_uv64(renderer,start,end,left,right,left_step,right_step,base,dx,dy,origin_y,texture,texture_size);
    else pal3_plane_half_tiled_uv128(renderer,start,end,left,right,left_step,right_step,base,dx,dy,origin_y,texture,texture_size);
}
#endif
#undef P3_UV_BODY
#undef P3_UV_RESTRICT
#undef P3_SCALAR_SPAN_ACTIVE
