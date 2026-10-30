/* Optional full-game phase timing using the existing guarded firmware
 * millisecond reader. All bins cumulative; several scopes are nested. */
enum {P3_PP_PREP=6,P3_PP_BOUNDS,P3_PP_RANK,P3_PP_SELECT,P3_PP_CUT,
      P3_PP_CUT_SHADER,P3_PP_ORIGINAL,P3_PP_ORIGINAL_SHADER,P3_PP_FLUSH};
#if defined(PAL3_PARTIAL_STAGE_PROFILE) && PAL3_PARTIAL_STAGE_PROFILE
#if !defined(PAL3_MAP_STAGE_PROFILE) || !PAL3_MAP_STAGE_PROFILE
#error Partial stage profiling requires the guarded map-stage clock
#endif
volatile u32 pal3_partial_profile_stats[15]={0x50335050u,1u};
static u32 pal3_partial_profile_cut;
#define P3_PP_TIME() P3_MP_NOW()
#define P3_PP_ADD(bin,start) do{pal3_partial_profile_stats[bin]+=P3_MP_NOW()-(start);}while(0)
#define P3_PP_BEGIN() do{++pal3_partial_profile_stats[2];pal3_partial_profile_stats[3]=pal3_mp_ready;++pal3_partial_profile_stats[4];}while(0)
#define P3_PP_END() do{++pal3_partial_profile_stats[2];}while(0)
#define P3_PP_SUBMIT() do{++pal3_partial_profile_stats[5];}while(0)
#define P3_PP_SET_CUT(value) do{pal3_partial_profile_cut=(value);}while(0)
#define P3_PP_SHADER(start) P3_PP_ADD(pal3_partial_profile_cut?P3_PP_CUT_SHADER:P3_PP_ORIGINAL_SHADER,start)
#else
#define P3_PP_TIME() 0u
#define P3_PP_ADD(bin,start) do{}while(0)
#define P3_PP_BEGIN() do{}while(0)
#define P3_PP_END() do{}while(0)
#define P3_PP_SUBMIT() do{}while(0)
#define P3_PP_SET_CUT(value) do{}while(0)
#define P3_PP_SHADER(start) do{}while(0)
#endif
