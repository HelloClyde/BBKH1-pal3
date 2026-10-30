/* Exact optional map ordering. Adjacent operations may swap only when their
 * covered pixel rectangles do not intersect, or their possible Z16 values
 * are strictly disjoint. No priority buffer or alternate pixel shader.
 * The queue is owned by one synchronous ordinary main-map pass. */
#ifndef PAL3_COMMUTE_CAPACITY
#define PAL3_COMMUTE_CAPACITY 128u
#endif
#if PAL3_COMMUTE_CAPACITY<1 || PAL3_COMMUTE_CAPACITY>65535
#error Invalid commute queue capacity
#endif
#if defined(PAL3_MXU_RASTER) && PAL3_MXU_RASTER
#error Commute ordering is not validated with the optional MXU raster branch
#endif
typedef __typeof__(pal3_plane_half) *pal3_commute_draw_t;
#include "pal3_partial_profile.inc"
typedef struct pal3_commute_half {
    s32 start,end,left,right,left_step,right_step,origin_y;
    s32 base[3],dx[3],dy[3];
    const u16 *texture;
    pal3_commute_draw_t draw;
    u32 size;
    u16 x0,x1,y0,y1,z0,z1;
} pal3_commute_half_t;
static pal3_commute_half_t pal3_commute_halves[PAL3_COMMUTE_CAPACITY];
static u16 pal3_commute_order[PAL3_COMMUTE_CAPACITY];
static u32 pal3_commute_used;
static pal3_renderer_t *pal3_commute_owner;
/* magic/version/passes/flushes/halves/tests/swaps/unsafe/empty */
volatile u32 pal3_commute_stats[9]={0x5033434fu,1u};
#if defined(PAL3_COMMUTE_PLANE_PROOF) && PAL3_COMMUTE_PLANE_PROOF
volatile u32 pal3_commute_plane_stats[2];
/* Both operands already have proven positive, non-wrapping affine Z over
 * their rectangles. A full Q16 unit between the two planes excludes any
 * equal integer depth, so the original strict-depth operators commute. */
static int pal3_commute_planes_separate(const pal3_commute_half_t *a,const pal3_commute_half_t *b)
{
    s32 x0=a->x0>b->x0?a->x0:b->x0,x1=a->x1<b->x1?a->x1:b->x1;
    s32 y0=a->y0>b->y0?a->y0:b->y0,y1=a->y1<b->y1?a->y1:b->y1;
    s32 az=(s32)((u32)a->base[0]+(u32)a->dx[0]*(u32)x0+(u32)a->dy[0]*((u32)y0-(u32)a->origin_y));
    s32 bz=(s32)((u32)b->base[0]+(u32)b->dx[0]*(u32)x0+(u32)b->dy[0]*((u32)y0-(u32)b->origin_y));
    long long difference=(long long)az-bz;
    long long x=((long long)a->dx[0]-b->dx[0])*(x1-x0);
    long long y=((long long)a->dy[0]-b->dy[0])*(y1-y0);
    long long low=difference+(x<0?x:0)+(y<0?y:0);
    long long high=difference+(x>0?x:0)+(y>0?y:0);
    return low>=65536 || high<=-65536;
}
#endif

#if (defined(PAL3_COMMUTE_CULL_ONLY) && PAL3_COMMUTE_CULL_ONLY) || (defined(PAL3_COMMUTE_PARTIAL) && PAL3_COMMUTE_PARTIAL)
static u8 pal3_commute_hidden[PAL3_COMMUTE_CAPACITY];
volatile u32 pal3_commute_cull_stats[4]; /* pair tests / edge tests / hidden / bbox pixels */
static int pal3_commute_opaque(const pal3_commute_half_t *p)
{
#if defined(PAL3_MAP_TILED_TEXTURES) && PAL3_MAP_TILED_TEXTURES
    if(p->draw==pal3_plane_half_tiled)return 1;
#if defined(PAL3_TILE_UV_ACCUM) && PAL3_TILE_UV_ACCUM
#if defined(PAL3_TILE_UV_SPECIALIZE) && PAL3_TILE_UV_SPECIALIZE
    if(p->draw==pal3_plane_half_tiled_uv64 || p->draw==pal3_plane_half_tiled_uv128)return 1;
#else
    if(p->draw==pal3_plane_half_tiled_uv)return 1;
#endif
#endif
#endif
    return 0;
}
static int pal3_commute_covers(const pal3_commute_half_t *front,const pal3_commute_half_t *back)
{
    /* Q16 edge inequalities at the two extreme rows imply inclusion at
     * every intermediate row. Monotone floor and viewport clipping retain
     * inclusion, including the original exclusive right edge. */
    for(u32 k=0;k<2u;++k){
        s32 y=k?back->y1:back->y0;
        long long fdy=(long long)y-front->start,bdy=(long long)y-back->start;
        long long fl=front->left+(long long)front->left_step*fdy;
        long long fr=front->right+(long long)front->right_step*fdy;
        long long bl=back->left+(long long)back->left_step*bdy;
        long long br=back->right+(long long)back->right_step*bdy;
        if(fl>bl || fr<br)return 0;
    }
    if(front->z1<back->z0)return 1;
    s32 x0=back->x0,y0=back->y0;
    s32 fz=(s32)((u32)front->base[0]+(u32)front->dx[0]*(u32)x0+(u32)front->dy[0]*((u32)y0-(u32)front->origin_y));
    s32 bz=(s32)((u32)back->base[0]+(u32)back->dx[0]*(u32)x0+(u32)back->dy[0]*((u32)y0-(u32)back->origin_y));
    long long difference=(long long)bz-fz;
    long long x=((long long)back->dx[0]-front->dx[0])*(back->x1-back->x0);
    long long y=((long long)back->dy[0]-front->dy[0])*(back->y1-back->y0);
    return difference+(x<0?x:0)+(y<0?y:0)>=65536;
}
static void pal3_commute_cull(void)
{
    u16 candidates[8];u32 scores[8],count=0u;
    u32 tests=0u,edges=0u,hidden=0u,pixels=0u;
    for(u32 i=0;i<pal3_commute_used;++i){
        pal3_commute_hidden[i]=0u;
        const pal3_commute_half_t *p=&pal3_commute_halves[i];
        u32 area=(u32)(p->x1-p->x0+1u)*(p->y1-p->y0+1u);
        if(area<256u || !pal3_commute_opaque(p))continue;
        u32 at=count;if(at==8u){if(area<=scores[7])continue;at=7u;}else ++count;
        while(at && scores[at-1u]<area){scores[at]=scores[at-1u];candidates[at]=candidates[at-1u];--at;}
        scores[at]=area;candidates[at]=(u16)i;
    }
    for(u32 i=0;i<pal3_commute_used;++i){
        const pal3_commute_half_t *b=&pal3_commute_halves[i];
        for(u32 j=0;j<count;++j){
            if(candidates[j]==i)continue;
            const pal3_commute_half_t *a=&pal3_commute_halves[candidates[j]];
            ++tests;
            if(a->x0>b->x0 || a->x1<b->x1 || a->y0>b->y0 || a->y1<b->y1 || a->z0>=b->z1)continue;
            ++edges;if(!pal3_commute_covers(a,b))continue;
            pal3_commute_hidden[i]=1u;++hidden;pixels+=(u32)(b->x1-b->x0+1u)*(b->y1-b->y0+1u);break;
        }
    }
    pal3_commute_cull_stats[0]+=tests;pal3_commute_cull_stats[1]+=edges;
    pal3_commute_cull_stats[2]+=hidden;pal3_commute_cull_stats[3]+=pixels;
}
#endif

#if defined(PAL3_COMMUTE_PARTIAL) && PAL3_COMMUTE_PARTIAL
#include "pal3_partial_occlusion.inc"
#endif

static void pal3_commute_flush(void)
{
    if(!pal3_commute_used)return;
#if defined(PAL3_COMMUTE_PARTIAL) && PAL3_COMMUTE_PARTIAL
    pal3_partial_flush();
    ++pal3_commute_stats[3];pal3_commute_stats[4]+=pal3_commute_used;
    pal3_commute_used=0u;return;
#endif
#if defined(PAL3_COMMUTE_CULL_ONLY) && PAL3_COMMUTE_CULL_ONLY
    pal3_commute_cull();
    for(u32 i=0;i<pal3_commute_used;++i)pal3_commute_order[i]=(u16)i;
#else
    u32 tests=0u,swaps=0u;
#if defined(PAL3_COMMUTE_PLANE_PROOF) && PAL3_COMMUTE_PLANE_PROOF
    u32 plane_tests=0u,plane_swaps=0u;
#endif
    for(u32 i=0;i<pal3_commute_used;++i){
        const pal3_commute_half_t *a=&pal3_commute_halves[i];
        u32 j=i;
        while(j){
            u32 id=pal3_commute_order[j-1u];
            const pal3_commute_half_t *b=&pal3_commute_halves[id];
            if(a->z0>=b->z0)break;
            ++tests;
            if(!(a->x1<b->x0 || b->x1<a->x0 || a->y1<b->y0 || b->y1<a->y0 ||
                 a->z1<b->z0 || b->z1<a->z0)){
#if defined(PAL3_COMMUTE_PLANE_PROOF) && PAL3_COMMUTE_PLANE_PROOF
                ++plane_tests;
                if(!pal3_commute_planes_separate(a,b))break;
                ++plane_swaps;
#else
                break;
#endif
            }
            pal3_commute_order[j]=id;--j;++swaps;
        }
        pal3_commute_order[j]=(u16)i;
    }
#endif
    for(u32 i=0;i<pal3_commute_used;++i){
#if defined(PAL3_COMMUTE_CULL_ONLY) && PAL3_COMMUTE_CULL_ONLY
        if(pal3_commute_hidden[i])continue;
#endif
        const pal3_commute_half_t *p=&pal3_commute_halves[pal3_commute_order[i]];
        p->draw(pal3_commute_owner,p->start,p->end,p->left,p->right,p->left_step,p->right_step,
            p->base,p->dx,p->dy,p->origin_y,p->texture,p->size);
    }
    ++pal3_commute_stats[3];pal3_commute_stats[4]+=pal3_commute_used;
#if !defined(PAL3_COMMUTE_CULL_ONLY) || !PAL3_COMMUTE_CULL_ONLY
    pal3_commute_stats[5]+=tests;pal3_commute_stats[6]+=swaps;
#if defined(PAL3_COMMUTE_PLANE_PROOF) && PAL3_COMMUTE_PLANE_PROOF
    pal3_commute_plane_stats[0]+=plane_tests;pal3_commute_plane_stats[1]+=plane_swaps;
#endif
#endif
    pal3_commute_used=0u;
}

/* Returns 0 for an empty half, -1 if any proof is unavailable. Edges use
 * original Q16 arithmetic. Check the entire clipped range before assuming
 * an affine edge or Z, so a modulo-32 wrap can never hide a drawn pixel. */
static int pal3_commute_bounds(pal3_commute_half_t *p)
{
    s32 y0=p->start<0?0:p->start;
    s32 end=p->end>pal3_view_height?pal3_view_height:p->end;
    if(y0>=end)return 0;
    long long skip=(long long)y0-p->start,rows=(long long)end-1-y0;
    long long l0=(long long)p->left+(long long)p->left_step*skip;
    long long r0=(long long)p->right+(long long)p->right_step*skip;
    long long l1=l0+(long long)p->left_step*rows;
    long long r1=r0+(long long)p->right_step*rows;
    if(l0<(-2147483647LL-1) || l0>2147483647LL || l1<(-2147483647LL-1) || l1>2147483647LL ||
       r0<(-2147483647LL-1) || r0>2147483647LL || r1<(-2147483647LL-1) || r1>2147483647LL)return -1;
    s32 x0=(s32)((l0<l1?l0:l1)>>16),x1=(s32)((r0>r1?r0:r1)>>16)-1;
    if(x0<0)x0=0;if(x1>=pal3_view_width)x1=pal3_view_width-1;
    if(x0>x1)return 0;
    /* Canonicalize the first corner modulo 32 just as the original shader.
     * Subsequent signed deltas must remain in the same positive S32 range. */
    s32 first=(s32)((u32)p->base[0]+(u32)p->dy[0]*(u32)(y0-p->origin_y)+(u32)p->dx[0]*(u32)x0);
    long long zx=(long long)p->dx[0]*(x1-x0),zy=(long long)p->dy[0]*rows;
    long long low=(long long)first+(zx<0?zx:0)+(zy<0?zy:0);
    long long high=(long long)first+(zx>0?zx:0)+(zy>0?zy:0);
    if(low<0 || high>2147483647LL)return -1;
    p->x0=(u16)x0;p->x1=(u16)x1;p->y0=(u16)y0;p->y1=(u16)(end-1);
    p->z0=(u16)(low>>16);p->z1=(u16)(high>>16);return 1;
}

#if defined(PAL3_COMMUTE_FAST_BOUNDS) && PAL3_COMMUTE_FAST_BOUNDS
#include "pal3_commute_fast_bounds.inc"
#endif

static void pal3_commute_submit(pal3_renderer_t *renderer,pal3_commute_draw_t draw,
    s32 start,s32 end,s32 left,s32 right,s32 left_step,s32 right_step,
    const s32 base[3],const s32 dx[3],const s32 dy[3],s32 origin_y,
    const u16 *texture,u32 texture_size)
{
    if(!pal3_commute_owner){draw(renderer,start,end,left,right,left_step,right_step,base,dx,dy,origin_y,texture,texture_size);return;}
    if(pal3_commute_used==PAL3_COMMUTE_CAPACITY)pal3_commute_flush();
    u32 partial_prepare_start=P3_PP_TIME();P3_PP_SUBMIT();
    pal3_commute_half_t *p=&pal3_commute_halves[pal3_commute_used];
    p->start=start;p->end=end;p->left=left;p->right=right;p->left_step=left_step;p->right_step=right_step;
    p->origin_y=origin_y;p->texture=texture;p->size=texture_size;p->draw=draw;
    for(u32 i=0;i<3u;++i){p->base[i]=base[i];p->dx[i]=dx[i];p->dy[i]=dy[i];}
    u32 partial_bounds_start=P3_PP_TIME();
    int valid;
#if defined(PAL3_COMMUTE_FAST_BOUNDS) && PAL3_COMMUTE_FAST_BOUNDS
    valid=pal3_commute_fast_bounds(p);
#else
    valid=pal3_commute_bounds(p);
#endif
    P3_PP_ADD(P3_PP_BOUNDS,partial_bounds_start);P3_PP_ADD(P3_PP_PREP,partial_prepare_start);
    if(valid>0){++pal3_commute_used;return;}
    if(!valid){++pal3_commute_stats[8];return;}
    ++pal3_commute_stats[7];pal3_commute_flush();
    draw(renderer,start,end,left,right,left_step,right_step,base,dx,dy,origin_y,texture,texture_size);
}

static void pal3_commute_begin(pal3_renderer_t *renderer)
{
    pal3_commute_used=0u;
    pal3_commute_owner=pal3_world_planar && !renderer->bilinear_filter?renderer:0;
    if(pal3_commute_owner){++pal3_commute_stats[2];P3_PP_BEGIN();}
}
static void pal3_commute_end(void){pal3_commute_flush();if(pal3_commute_owner)P3_PP_END();pal3_commute_owner=0;}
