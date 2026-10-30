/* Optional full-game diagnostic. Read the existing V1.41 millisecond clock
 * only after matching its real firmware reader; no OS/peripheral writes. */
enum {P3_MP_RENDER,P3_MP_CLEAR,P3_MP_MAP,P3_MP_SKY,P3_MP_TRI,P3_MP_TILED,
      P3_MP_LINEAR,P3_MP_SCAN,P3_MP_BATCH,P3_MP_TRANSFORM,P3_MP_PROJECT,
      P3_MP_MXU_BATCHES,P3_MP_SCALAR_BATCHES,P3_MP_TRIANGLES,P3_MP_ROTATED,
      P3_MP_MAP_FRAMES,P3_MP_MXU_VERTICES,P3_MP_SCALAR_VERTICES,P3_MP_BIN_COUNT};
#if defined(PAL3_MAP_STAGE_PROFILE) && PAL3_MAP_STAGE_PROFILE
#if defined(__mips__) && defined(H1PAL3_NATIVE)
#include "h1_sdk.h"
#endif
volatile u32 pal3_map_profile_stats[7+P3_MP_BIN_COUNT]={0x50335052u,1u};
static u32 pal3_mp_ready,pal3_mp_map_active,pal3_mp_begin;
static u32 pal3_mp_bins[P3_MP_BIN_COUNT];
static void pal3_mp_check(void)
{
    if(pal3_mp_ready)return;
    pal3_mp_ready=2u;
#if defined(__mips__) && defined(H1PAL3_NATIVE)
    static const u32 reference[13]={0x27bdffe8u,0xafbf0014u,0x0c001257u,
        0xafb00010u,0x3c108058u,0x8e10ae50u,0x0c00125cu,0x00402021u,
        0x02001021u,0x8fbf0014u,0x8fb00010u,0x03e00008u,0x27bd0018u};
    const u32 *code=h1_runtime_entry(h1_runtime_table(H1_RUNTIME_GUI_TABLE_SLOT),0x71cu);
    if((u32)code==0x8001f3b4u){
        u32 i;for(i=0;i<13u;++i)if(code[i]!=reference[i])break;
        if(i==13u)pal3_mp_ready=1u;
    }
#endif
    pal3_map_profile_stats[3]=pal3_mp_ready;
}
static __inline__ __attribute__((always_inline)) u32 pal3_mp_now(void)
{
#if defined(__mips__) && defined(H1PAL3_NATIVE)
    if(pal3_mp_ready==1u)return *(volatile const u32 *)0x8057ae50u;
#endif
    return 0u;
}
static __inline__ __attribute__((always_inline)) u32 pal3_mp_scope_now(void)
{return pal3_mp_map_active ? pal3_mp_now():0u;}
static void pal3_mp_start(const pal3_game_t *game)
{
    pal3_mp_check();pal3_mp_map_active=0u;
    for(u32 i=0;i<P3_MP_BIN_COUNT;++i)pal3_mp_bins[i]=0u;
    pal3_mp_bins[P3_MP_ROTATED]=game->world_rotation_active!=0u;
    pal3_mp_begin=pal3_mp_now();
}
static void pal3_mp_finish(void)
{
    if(pal3_mp_ready!=1u)return;
    const u32 last=6u+P3_MP_BIN_COUNT;
    u32 end=pal3_mp_now(),sequence=pal3_map_profile_stats[2]+2u;
    pal3_mp_bins[P3_MP_RENDER]=end-pal3_mp_begin;
    pal3_map_profile_stats[2]=sequence|1u;
    pal3_map_profile_stats[last]=sequence|1u;
    pal3_map_profile_stats[4]=end;++pal3_map_profile_stats[5];
    for(u32 i=0;i<P3_MP_BIN_COUNT;++i)
        pal3_map_profile_stats[6u+i]+=pal3_mp_bins[i];
    pal3_map_profile_stats[last]=sequence;
    pal3_map_profile_stats[2]=sequence;
}
#define P3_MP_NOW() pal3_mp_now()
#define P3_MP_SCOPE_NOW() pal3_mp_scope_now()
#define P3_MP_ADD(bin,start) do{if(pal3_mp_map_active)pal3_mp_bins[bin]+=pal3_mp_now()-(start);}while(0)
#define P3_MP_OUTER_ADD(bin,start) do{pal3_mp_bins[bin]+=pal3_mp_now()-(start);}while(0)
#define P3_MP_EVENT(bin) do{if(pal3_mp_map_active)++pal3_mp_bins[bin];}while(0)
#define P3_MP_COUNT(bin,value) do{if(pal3_mp_map_active)pal3_mp_bins[bin]+=(value);}while(0)
#define P3_MP_ACCEL_BEGIN() u32 profile_mxu_before=pal3_accel_stats.transform_vertices,profile_scalar_before=pal3_accel_stats.scalar_vertices
#define P3_MP_ACCEL_END() do{P3_MP_COUNT(P3_MP_MXU_VERTICES,pal3_accel_stats.transform_vertices-profile_mxu_before);P3_MP_COUNT(P3_MP_SCALAR_VERTICES,pal3_accel_stats.scalar_vertices-profile_scalar_before);}while(0)
#define P3_MP_START(game) pal3_mp_start(game)
#define P3_MP_FINISH() pal3_mp_finish()
#define P3_MP_MAP_BEGIN() do{pal3_mp_map_active=1u;++pal3_mp_bins[P3_MP_MAP_FRAMES];}while(0)
#define P3_MP_MAP_END() do{pal3_mp_map_active=0u;}while(0)
#else
#define P3_MP_NOW() 0u
#define P3_MP_SCOPE_NOW() 0u
#define P3_MP_ADD(bin,start) do{(void)(start);}while(0)
#define P3_MP_OUTER_ADD(bin,start) do{(void)(start);}while(0)
#define P3_MP_EVENT(bin) do{}while(0)
#define P3_MP_COUNT(bin,value) do{}while(0)
#define P3_MP_ACCEL_BEGIN() do{}while(0)
#define P3_MP_ACCEL_END() do{}while(0)
#define P3_MP_START(game) do{}while(0)
#define P3_MP_FINISH() do{}while(0)
#define P3_MP_MAP_BEGIN() do{}while(0)
#define P3_MP_MAP_END() do{}while(0)
#endif
