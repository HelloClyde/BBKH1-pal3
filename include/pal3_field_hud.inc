/* Field HUD: world-space click target and the retail compass. */
#include "pal3_field_hud.h"
#if defined(H1PAL3_NATIVE) && PAL3_FIELD_COMPASS
#include "pal3_field_art.inc"

/* Cache only the rotated artwork, never the underlying scene. The exact
 * normalized bearing is the key; alpha is still composed over this frame. */
typedef struct pal3_compass_sample {u16 offset,color;u8 alpha,reserved;} pal3_compass_sample_t;
static struct {
    s32 sine,cosine;
    u32 count,valid;
    pal3_compass_sample_t samples[4u*PAL3_COMPASS_EXTENT*PAL3_COMPASS_EXTENT];
} pal3_compass_cache;

static void PAL3_RENDER_HOT pal3_draw_compass(pal3_renderer_t *renderer,const pal3_game_t *game)
{
    pal3_accel_camera_t camera;
    s32 sine,cosine;
    pal3_camera_build(game,&camera);
    /* North is -Z; project its horizontal bearing in the active camera. */
    pal3_actor_unit_facing((s16)-camera.basis[2],(s16)-camera.basis[8],&sine,&cosine);
    if(!pal3_compass_cache.valid || pal3_compass_cache.sine!=sine || pal3_compass_cache.cosine!=cosine){
    pal3_compass_cache.count=0u;
    for (s32 y=-PAL3_COMPASS_EXTENT;y<PAL3_COMPASS_EXTENT;++y)
      for (s32 x=-PAL3_COMPASS_EXTENT;x<PAL3_COMPASS_EXTENT;++x) {
        s32 sx=(cosine*x+sine*y)/32768+PAL3_COMPASS_SIZE/2;
        s32 sy=(-sine*x+cosine*y)/32768+PAL3_COMPASS_SIZE/2;
        if (sx<0 || sy<0 || sx>=PAL3_COMPASS_SIZE || sy>=PAL3_COMPASS_SIZE)continue;
        u32 a=field_compass_alpha[sy*PAL3_COMPASS_SIZE+sx];
        if (!a)continue;
        u16 source=field_compass_pixels[sy*PAL3_COMPASS_SIZE+sx];
        pal3_compass_sample_t *p=&pal3_compass_cache.samples[pal3_compass_cache.count++];
        p->offset=(u16)((y+PAL3_COMPASS_EXTENT)*PAL3_LOGICAL_WIDTH+x+PAL3_COMPASS_EXTENT);
        p->color=source;p->alpha=(u8)a;
    }
    pal3_compass_cache.sine=sine;pal3_compass_cache.cosine=cosine;pal3_compass_cache.valid=1u;
    }
    u16 *origin=renderer->pixels+(PAL3_COMPASS_CENTER_Y-PAL3_COMPASS_EXTENT)*PAL3_LOGICAL_WIDTH+
        PAL3_COMPASS_CENTER_X-PAL3_COMPASS_EXTENT;
    for(u32 i=0;i<pal3_compass_cache.count;++i){
        const pal3_compass_sample_t *p=&pal3_compass_cache.samples[i];
        u16 *target=origin+p->offset,source=p->color;u32 a=p->alpha;
        if(a==255u){*target=source;continue;}
        u32 inv=255u-a,dest=*target;
        u32 r=(((source>>11)&31u)*a+((dest>>11)&31u)*inv+127u)/255u;
        u32 g=(((source>>5)&63u)*a+((dest>>5)&63u)*inv+127u)/255u;
        u32 b=((source&31u)*a+(dest&31u)*inv+127u)/255u;
        *target=(u16)((r<<11)|(g<<5)|b);
    }
}
#endif

static void pal3_destination_segment(pal3_renderer_t *renderer,
    const pal3_raster_vertex_t *a,const pal3_raster_vertex_t *b,u16 color)
{
    s32 dx=b->x-a->x,dy=b->y-a->y;
    s32 steps=pal3_abs_s32(dx)>pal3_abs_s32(dy) ? pal3_abs_s32(dx):pal3_abs_s32(dy);
    if (steps>64)return;
    if (!steps)steps=1;
    for (s32 i=0;i<=steps;++i) {
        s32 x=a->x+dx*i/steps,y=a->y+dy*i/steps;
        s32 z=a->z+(b->z-a->z)*i/steps;
        if (x<0 || y<0 || x>=(s32)PAL3_LOGICAL_WIDTH || y>=(s32)PAL3_LOGICAL_HEIGHT)continue;
        u32 index=(u32)y*PAL3_LOGICAL_WIDTH+(u32)x;
        /* Keep the marker on the ground and behind foreground scenery. */
        if (z>0 && z<=(s32)renderer->depth[index]+8)renderer->pixels[index]=color;
    }
}

static void pal3_draw_destination(pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,const pal3_game_t *game)
{
    const pal3_nav_layer_disk_t *layer;
    s32 x,z;
    s16 y;
    u16 distance;
    pal3_raster_vertex_t point[16];
    u16 color=(game->logic_ticks/5u)&1u ? 0xffe0u:0xff89u;
    if (!game->touch_destination_active || !game->script_path_async_active ||
        !game->script_path_active || game->combat.active || game->sailing_active ||
        game->player.nav_layer>=assets->scene.nav_layer_count)return;
    layer=&assets->scene.nav_layers[game->player.nav_layer];
    x=layer->origin_x_q16+game->script_path_target_x*layer->step_x_q16;
    z=layer->origin_z_q16+game->script_path_target_z*layer->step_z_q16;
    if (pal3_nav_sample(&assets->scene,game->player.nav_layer,x,z,&y,&distance)!=PAL3_NAV_OK)return;
    for (u32 i=0;i<16u;++i) {
        if (!pal3_project_world_point(assets->scene.info,game,
                (x>>16)+(s32)g_pal3_sine_q15[i]*16/32768,y+3,
                (z>>16)+(s32)g_pal3_cosine_q15[i]*16/32768,&point[i]))return;
    }
    for (u32 i=0;i<16u;++i)
        pal3_destination_segment(renderer,&point[i],&point[(i+1u)&15u],color);
}
