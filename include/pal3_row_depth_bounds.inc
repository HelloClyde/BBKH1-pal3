/* Conservative 1x8 depth bounds learned from fully covered opaque spans.
 * An untouched cell stays at 65535. Updating with a fragment's maximum Z
 * remains valid even when that fragment fails the original strict Z test.
 * Non-opaque draws do not update bounds and can only decrease stored depth. */
#if defined(PAL3_COMMUTE_ORDER) && PAL3_COMMUTE_ORDER
#error Row depth bounds require immediate original-order map drawing
#endif
#if defined(PAL3_MXU_RASTER) && PAL3_MXU_RASTER
#error Row depth bounds are not combined with the optional raster experiment
#endif
#define P3_ROW_BOUND_STRIDE ((PAL3_LOGICAL_WIDTH+7u)/8u)
static u16 pal3_row_depth_bounds[P3_ROW_BOUND_STRIDE*PAL3_LOGICAL_HEIGHT];
static const u16 *pal3_row_depth_owner;
/* magic/version/passes/halves/rejected blocks/unsafe rows */
volatile u32 pal3_row_depth_stats[6]={0x50335242u,1u};
static void pal3_row_depth_begin(pal3_renderer_t *renderer)
{
    bda_memset(pal3_row_depth_bounds,255,sizeof(pal3_row_depth_bounds));
    pal3_row_depth_owner=renderer->depth;
    ++pal3_row_depth_stats[2];
}
static void pal3_row_depth_end(void)
{pal3_row_depth_owner=0;}
