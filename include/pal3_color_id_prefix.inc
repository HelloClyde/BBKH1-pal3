/* Defer only the initial opaque prefix of a freshly cleared map. The color
 * target temporarily stores a surface ID; ordinary u16 depth remains exact.
 * Resolve before any alpha/filtered/edge draw and disable until the next map.
 * No extra image, depth, ID image, bitmap, allocation or primitive reordering. */
#if !defined(PAL3_MAP_RAW_OPAQUE) || !PAL3_MAP_RAW_OPAQUE || !defined(PAL3_MAP_RAW_RATIO) || PAL3_MAP_RAW_RATIO!=0
#error Color-ID prefixes require the static canonical opaque sampler
#endif
#if (defined(PAL3_COMMUTE_ORDER) && PAL3_COMMUTE_ORDER) || (defined(PAL3_ROW_DEPTH_BOUNDS) && PAL3_ROW_DEPTH_BOUNDS) || (defined(PAL3_MXU_RASTER) && PAL3_MXU_RASTER)
#error Color-ID prefixes cannot combine with unvalidated raster experiments
#endif
#if (defined(PAL3_RAW_RUNTIME_TEST) && PAL3_RAW_RUNTIME_TEST) || (defined(PAL3_MAP_TILE_TRANSPOSE) && PAL3_MAP_TILE_TRANSPOSE) || (defined(PAL3_MAP_OPAQUE_FLAGS) && PAL3_MAP_OPAQUE_FLAGS)
#error Color-ID prefixes require the original static texture ownership contract
#endif
#ifndef PAL3_COLOR_ID_CAPACITY
#define PAL3_COLOR_ID_CAPACITY 8192u
#endif
#if PAL3_COLOR_ID_CAPACITY<1 || PAL3_COLOR_ID_CAPACITY>65535
#error Invalid color-ID record capacity
#endif
typedef struct pal3_color_id_record {
    s32 base_u,base_v,dx_u,dx_v,dy_u,dy_v,origin;
    const u16 *texture;
    u32 size;
} pal3_color_id_record_t;
static pal3_color_id_record_t pal3_color_id_records[PAL3_COLOR_ID_CAPACITY];
static pal3_renderer_t *pal3_color_id_owner;
static u16 *pal3_color_id_pixels,*pal3_color_id_depth;
static u32 pal3_color_id_used,pal3_color_id_width,pal3_color_id_height;
#if defined(PAL3_COLOR_ID_ADAPTIVE) && PAL3_COLOR_ID_ADAPTIVE
#ifndef PAL3_COLOR_ID_PROBE_PERIOD
#define PAL3_COLOR_ID_PROBE_PERIOD 16u
#endif
#if PAL3_COLOR_ID_PROBE_PERIOD<1
#error Invalid color-ID probe period
#endif
static const void *pal3_color_id_history_key,*pal3_color_id_current_key;
static u32 pal3_color_id_history_known,pal3_color_id_history_useful,pal3_color_id_wait;
static u32 pal3_color_id_attempted;
#endif
/* magic/version/maps/resolves/halves/records/capacity stops/barriers/texels/
 * invalid IDs/attempted opaque fragments/adaptive skips/useful prefixes.
 * No counters in the pixel loop. */
volatile u32 pal3_color_id_stats[13]={0x50334349u,2u};

static int pal3_color_id_owns(const pal3_renderer_t *renderer)
{
    return pal3_color_id_owner==renderer && renderer->pixels==pal3_color_id_pixels &&
        renderer->depth==pal3_color_id_depth && (u32)pal3_view_width==pal3_color_id_width &&
        (u32)pal3_view_height==pal3_color_id_height;
}
#define P3_COLOR_ID_RUN(SIZE) \
static __inline__ __attribute__((always_inline)) void pal3_color_id_run##SIZE( \
    u16 *__restrict out,u32 count,u32 u,u32 v,u32 du,u32 dv,const u16 *__restrict texture) \
{ \
    const u32 mask=SIZE##u-1u,shift=SIZE##u==64u?15u:14u,row_mask=mask*SIZE##u; \
    _Pragma("GCC unroll 4") \
    for(u32 i=0;i<count;++i){out[i]=texture[((u>>21)&mask)|((v>>shift)&row_mask)];u+=du;v+=dv;} \
}
P3_COLOR_ID_RUN(64)
P3_COLOR_ID_RUN(128)
#undef P3_COLOR_ID_RUN
static void PAL3_RENDER_HOT pal3_color_id_finish(pal3_renderer_t *renderer)
{
    if(pal3_color_id_owner!=renderer)return;
    u32 texels=0u;
    if(pal3_color_id_used){
        for(u32 y=0;y<pal3_color_id_height;++y){
            u16 *pixels=pal3_color_id_pixels+y*PAL3_LOGICAL_WIDTH;
            const u16 *depth=pal3_color_id_depth+y*PAL3_LOGICAL_WIDTH;
            u32 x=0u;
            while(x<pal3_color_id_width){
                if(depth[x]==65535u){++x;continue;}
                u32 id=pixels[x],end=x+1u;
                while(end<pal3_color_id_width && depth[end]!=65535u && pixels[end]==id)++end;
                if(id>=pal3_color_id_used){++pal3_color_id_stats[9];x=end;continue;}
                const pal3_color_id_record_t *p=&pal3_color_id_records[id];
                u32 yy=y-(u32)p->origin;
                u32 u=(u32)p->base_u+(u32)p->dy_u*yy+(u32)p->dx_u*x;
                u32 v=(u32)p->base_v+(u32)p->dy_v*yy+(u32)p->dx_v*x;
                if(p->size==64u)pal3_color_id_run64(pixels+x,end-x,u,v,(u32)p->dx_u,(u32)p->dx_v,p->texture);
                else pal3_color_id_run128(pixels+x,end-x,u,v,(u32)p->dx_u,(u32)p->dx_v,p->texture);
                texels+=end-x;x=end;
            }
        }
        ++pal3_color_id_stats[3];pal3_color_id_stats[8]+=texels;
    }
#if defined(PAL3_COLOR_ID_ADAPTIVE) && PAL3_COLOR_ID_ADAPTIVE
    if(pal3_color_id_current_key){
        pal3_color_id_history_known=1u;
        pal3_color_id_history_useful=texels && pal3_color_id_attempted>texels*2u;
        if(pal3_color_id_history_useful)++pal3_color_id_stats[12];
    }
#endif
    pal3_color_id_used=0u;pal3_color_id_owner=0;
    pal3_color_id_pixels=pal3_color_id_depth=0;
}
static void pal3_color_id_barrier(pal3_renderer_t *renderer)
{
    if(pal3_color_id_owner==renderer){++pal3_color_id_stats[7];pal3_color_id_finish(renderer);}
}
/* Called only immediately after pal3_clear_scene, before any map draws.
 * Standalone map/subset callers retain their original preseeded buffers. */
static void pal3_color_id_begin(pal3_renderer_t *renderer,const void *scene_key)
{
    if(pal3_color_id_owner)pal3_color_id_finish(pal3_color_id_owner);
    if(!pal3_world_planar || renderer->bilinear_filter || pal3_view_width<=0 ||
        pal3_view_width>(s32)PAL3_LOGICAL_WIDTH || pal3_view_height<=0 ||
        pal3_view_height>(s32)PAL3_LOGICAL_HEIGHT)return;
#if defined(PAL3_COLOR_ID_ADAPTIVE) && PAL3_COLOR_ID_ADAPTIVE
    if(scene_key!=pal3_color_id_history_key){
        pal3_color_id_history_key=scene_key;pal3_color_id_history_known=0u;
        pal3_color_id_history_useful=0u;pal3_color_id_wait=0u;
    }
    /* Null keys are explicit private test/standalone fresh-pass calls. */
    if(scene_key && pal3_color_id_history_known && !pal3_color_id_history_useful &&
        ++pal3_color_id_wait<PAL3_COLOR_ID_PROBE_PERIOD){++pal3_color_id_stats[11];return;}
    pal3_color_id_wait=0u;pal3_color_id_current_key=scene_key;pal3_color_id_attempted=0u;
#else
    (void)scene_key;
#endif
    pal3_color_id_owner=renderer;pal3_color_id_pixels=renderer->pixels;pal3_color_id_depth=renderer->depth;
    pal3_color_id_width=(u32)pal3_view_width;pal3_color_id_height=(u32)pal3_view_height;
    pal3_color_id_used=0u;++pal3_color_id_stats[2];
}
static void pal3_color_id_original(pal3_renderer_t *renderer,s32 start,s32 end,
    s32 left,s32 right,s32 ls,s32 rs,const s32 base[3],const s32 dx[3],
    const s32 dy[3],s32 origin,const u16 *texture,u32 size)
{
    if(size==64u)pal3_plane_half_raw64(renderer,start,end,left,right,ls,rs,base,dx,dy,origin,texture,size);
    else if(size==128u)pal3_plane_half_raw128(renderer,start,end,left,right,ls,rs,base,dx,dy,origin,texture,size);
    else pal3_plane_half(renderer,start,end,left,right,ls,rs,base,dx,dy,origin,texture,size);
}
static void PAL3_RENDER_HOT pal3_color_id_half(pal3_renderer_t *renderer,
    s32 start,s32 end,s32 left,s32 right,s32 ls,s32 rs,const s32 base[3],
    const s32 dx[3],const s32 dy[3],s32 origin,const u16 *texture,u32 size)
{
    if(!pal3_color_id_owns(renderer) || (size!=64u && size!=128u)){
        if(pal3_color_id_owner==renderer)pal3_color_id_barrier(renderer);
        pal3_color_id_original(renderer,start,end,left,right,ls,rs,base,dx,dy,origin,texture,size);return;
    }
    if(pal3_color_id_used==PAL3_COLOR_ID_CAPACITY){
        ++pal3_color_id_stats[6];pal3_color_id_finish(renderer);
        pal3_color_id_original(renderer,start,end,left,right,ls,rs,base,dx,dy,origin,texture,size);return;
    }
    if(start<0){left=(s32)((u32)left-(u32)ls*(u32)start);right=(s32)((u32)right-(u32)rs*(u32)start);start=0;}
    if(end>pal3_view_height)end=pal3_view_height;
    if(start>=end)return;
    u32 id=pal3_color_id_used++,attempted=0u;
    pal3_color_id_record_t *record=&pal3_color_id_records[id];
    record->base_u=base[1];record->base_v=base[2];record->dx_u=dx[1];record->dx_v=dx[2];
    record->dy_u=dy[1];record->dy_v=dy[2];record->origin=origin;record->texture=texture;record->size=size;
    u32 sx=(u32)dx[0],sy=(u32)dy[0],row=(u32)base[0]+sy*(u32)(start-origin);
    ++pal3_color_id_stats[4];++pal3_color_id_stats[5];
    for(s32 y=start;y<end;++y){
        s32 x0=left>>16,x1=right>>16;if(x0<0)x0=0;if(x1>pal3_view_width)x1=pal3_view_width;
        if(x0<x1){
            u32 z=row+sx*(u32)x0,count=(u32)(x1-x0),at=(u32)y*PAL3_LOGICAL_WIDTH+(u32)x0;
            u16 *__restrict pixels=renderer->pixels+at,*__restrict depth=renderer->depth+at;
            attempted+=count;
            #pragma GCC unroll 4
            for(u32 i=0;i<count;++i){
                u32 d=(u32)((s32)z>>16);
                if(d<depth[i]){depth[i]=(u16)d;pixels[i]=(u16)id;}
                z+=sx;
            }
        }
        left=(s32)((u32)left+(u32)ls);right=(s32)((u32)right+(u32)rs);row+=sy;
    }
    pal3_color_id_stats[10]+=attempted;
#if defined(PAL3_COLOR_ID_ADAPTIVE) && PAL3_COLOR_ID_ADAPTIVE
    pal3_color_id_attempted+=attempted;
#endif
}
