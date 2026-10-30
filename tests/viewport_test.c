#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/renderer.c"
static u16 screen[PAL3_FRAME_PIXELS+2], depth[PAL3_FRAME_PIXELS+2];
#define CHECK(c) do { if (!(c)) { fprintf(stderr,"viewport line %d: %s\n",__LINE__,#c); return 1; } } while(0)
s32 pal3_div_s64_s32(long long n,s32 d) { return (s32)(n/d); }

int main(void)
{
    pal3_renderer_t r={0};pal3_scene_info_t scene={0};pal3_raster_vertex_t p;
    unsigned x,y;u16 texture[128*128];
    r.pixels=screen+1;r.depth=depth+1;
    screen[0]=screen[PAL3_FRAME_PIXELS+1]=0x9876;
    depth[0]=depth[PAL3_FRAME_PIXELS+1]=0x1234;
    CHECK(PAL3_LOGICAL_WIDTH==480 && PAL3_LOGICAL_HEIGHT==272);
    scene.logical_width=480;scene.logical_height=272;scene.focal_length=292;
    CHECK(pal3_scene_focal_length(&scene)==292); /* Native 50-degree camp camera. */
    scene.logical_width=320;scene.logical_height=240;
    CHECK(pal3_scene_focal_length(&scene)==PAL3_RETAIL_FOCAL_LENGTH);
    scene.focal_length=851;scene.screen_center_y=147;
    CHECK(pal3_project(&scene,0,100,100,851,0,0,&p));
    CHECK(p.x==340 && p.y==47); /* Same scale in both axes; a wider frustum. */
    CHECK(pal3_project(&scene,0,-230,0,851,0,0,&p) && p.x==10);
    CHECK(pal3_project(&scene,0,230,0,851,0,0,&p) && p.x==470);
    {
        pal3_game_t game={0};s32 cx[3]={-850,-849,-848},cy[3]={0,1,-1},cz[3]={851,851,851};
        game.combat.active=1;game.combat.overview_focal_length=210;
        game.combat.overview_center_x=280;game.combat.overview_center_y=130;
        CHECK(pal3_project(&scene,&game,100,100,851,0,0,&p) && p.x==304 && p.y==106);
        CHECK(pal3_camera_bounds_visible(&scene,&game,-850,0,851,0,0,0,1900));
        CHECK(pal3_triangle_camera_visible(&scene,&game,cx,cy,cz));
        CHECK(!pal3_camera_bounds_visible(&scene,&game,900,0,851,0,0,0,1900));
        game.combat.combo_pending=1;
        CHECK(pal3_project(&scene,&game,100,100,851,0,0,&p) && p.x==340 && p.y==47);
        CHECK(!pal3_triangle_camera_visible(&scene,&game,cx,cy,cz));
        game.combat.combo_pending=0;game.combat.active=0;
        CHECK(pal3_project(&scene,&game,100,100,851,0,0,&p) && p.x==340 && p.y==47);
    }
    pal3_fill_rect(&r,0,0,480,272,0x2222);
    CHECK(r.pixels[0]==0x2222 && r.pixels[480*272-1]==0x2222);
    r.ui_reference=1;
    for (x=0;x<320;++x)
        for(y=pal3_ui_x(x);y<(unsigned)pal3_ui_x(x+1);++y)
            CHECK(pal3_ui_reference_x(y)==(s32)x);
    for (y=0;y<240;++y)
        for(x=pal3_ui_y(y);x<(unsigned)pal3_ui_y(y+1);++x)
            CHECK(pal3_ui_reference_y(x)==(s32)y);
    pal3_fill_rect(&r,76,72,168,22,0xffff);
    CHECK(r.pixels[pal3_ui_y(72)*480+pal3_ui_x(76)]==0xffff);
    CHECK(r.pixels[(pal3_ui_y(94)-1)*480+pal3_ui_x(244)-1]==0xffff);
    CHECK(r.pixels[pal3_ui_y(72)*480+pal3_ui_x(76)-1]==0x2222);
    /* Actual map rasterizer reaches the newly exposed right/bottom edge.
     * Encoded UV 4096 remains one repeat at 128 texels with five fraction bits. */
    r.ui_reference=0;memset(r.depth,255,PAL3_FRAME_BYTES);
    for(x=0;x<128*128;++x)texture[x]=0x07e0;
    p=(pal3_raster_vertex_t){410,210,100,0,0};
    pal3_draw_triangle(&r,p,(pal3_raster_vertex_t){480,210,100,4096,0},
        (pal3_raster_vertex_t){480,272,100,4096,4096},texture,128,255);
    CHECK(r.pixels[260*480+478]==0x07e0);
    {
        static pal3_asset_bundle_t assets;
        static pal3_game_t game;
        static pal3_nav_cell_disk_t cells[129];
        pal3_nav_layer_disk_t layer={0};s32 nx=-1,nz=-1;
        assets.scene.info=&scene;assets.scene.nav_layers=&layer;
        assets.scene.nav_cells=cells;assets.scene.nav_layer_count=1;
        assets.scene.nav_cell_count=129;
        layer.origin_x_q16=-64*65536;layer.origin_z_q16=851*65536;
        layer.step_x_q16=layer.step_z_q16=65536;layer.width=129;layer.height=1;
        game.player.world_x_q16=-63*65536;game.player.world_z_q16=851*65536;
        game.camera_mode=PAL3_CAMERA_SCRIPT;
        game.camera_right_x_q15=game.camera_up_y_q15=game.camera_forward_z_q15=32767;
        for(x=0;x<129;++x)cells[x].distance_to_border=1;
        CHECK(pal3_project_world_point(&scene,&game,36,0,851,&p));
        CHECK(pal3_renderer_pick_ground(&assets,&game,p.x,p.y,&nx,&nz));
        CHECK(nx==100 && nz==0); /* More than 32 cells from the player. */
    }
    CHECK(screen[0]==0x9876 && screen[PAL3_FRAME_PIXELS+1]==0x9876);
    CHECK(depth[0]==0x1234 && depth[PAL3_FRAME_PIXELS+1]==0x1234);
    puts("native viewport 480x272: projection, raster bounds, UI touch alignment passed");
    return 0;
}
