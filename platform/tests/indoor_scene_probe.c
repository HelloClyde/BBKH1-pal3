/* Model-only fixture: retail room, production camera/rasterizer and PAK.
 * Never install or EXEC this isolated test on the physical H1. */
#include "../../src/renderer.c"
static pal3_asset_bundle_t assets;
static pal3_game_t game;
static pal3_renderer_t renderer;
static pal3_platform_t platform;
static pal3_render_metrics_t metrics;
static pal3_input_state_t input;
static u16 expected[PAL3_FRAME_PIXELS];
volatile u32 pal3_indoor_phase,pal3_indoor_result,pal3_indoor_coverage[9][3];
#define CHECK(c,n) do{if(!(c)){pal3_indoor_result=(n);return(n);}}while(0)
static void present(u32 phase)
{
    bda_gui_raw_event_t e;
    pal3_indoor_phase=phase;
    pal3_platform_present(&platform,renderer.pixels,PAL3_ROTATE_CW);
    bda_gui_raw_event_fetch(&e);
}
static void decal_only(void)
{
    const u32 first[2]={46u,66u};
    pal3_clear_scene(&renderer,&assets.scene);
    for(u32 p=0;p<2u;++p)for(u32 t=0;t<2u;++t){
        const pal3_map_triangle_disk_t *tri=&assets.scene.triangles[first[p]+t];
        pal3_raster_vertex_t v[3];
        for(u32 c=0;c<3u;++c){
            s32 x,y,z;
            pal3_world_to_camera(&game,tri->vertex[c].x,tri->vertex[c].y,tri->vertex[c].z,&x,&y,&z);
            (void)pal3_project(assets.scene.info,&game,x,y,z,tri->vertex[c].u,tri->vertex[c].v,&v[c]);
        }
        pal3_draw_triangle(&renderer,v[0],v[1],v[2],assets.scene.textures+
            (u32)tri->texture*128u*128u,128u,255u);
    }
    bda_memcpy(expected,renderer.pixels,sizeof(expected));
}
int bda_main(void)
{
    pal3_memory_reset();CHECK(!pal3_platform_init(&platform),1);
    CHECK(!pal3_asset_bundle_load(&assets),2);
    CHECK(!pal3_game_init(&game,&assets),3);
    CHECK(!pal3_asset_bundle_switch_scene(&assets,"Q01","yn08"),4);
    pal3_game_scene_changed(&game,&assets);
    CHECK(assets.scene.scn_info->global_scene_index==PAL3_SCN_TYPE_INDOOR && !assets.scene.scn_info->skybox_id,5);
    CHECK(game.camera_default_option==1u && game.camera_mode==PAL3_CAMERA_SCRIPT,6);
    CHECK(!pal3_renderer_init(&renderer,pal3_asset_max_actor_vertices(&assets)),7);
    game.npc_count=0u;game.triggers_enabled=0u;game.combat_pending=0u;
    pal3_world_planar=1;
    for(u32 row=0;row<9u;++row){
        game.player.world_x_q16=((s32)(row%3)-1)*70*65536;
        game.player.world_z_q16=((s32)(row/3)-1)*60*65536;
        pal3_game_camera_default(&game);
        s32 eye=game.camera_eye_x_q16;
        input.held=PAL3_ACTION_CAMERA_LEFT|PAL3_ACTION_CAMERA_UP;
        for(u32 tick=0;tick<4u;++tick)pal3_game_update(&game,&assets,&input);
        CHECK(game.camera_eye_x_q16==eye && game.camera_right_z_q15==17961,10+row);
        input.held=0u;
        decal_only();
        pal3_clear_scene(&renderer,&assets.scene);
        pal3_draw_map(&renderer,&assets.scene,&game,&metrics);
        u32 total=0u,visible=0u;
        for(u32 i=0;i<PAL3_FRAME_PIXELS;++i){
            u16 c=expected[i];
            if((c>>11)>((c>>5)&63u)/2u+4u && (c>>11)>(c&31u)+4u){
                ++total;if(renderer.pixels[i]==c)++visible;
            }
        }
        pal3_indoor_coverage[row][0]=total;pal3_indoor_coverage[row][1]=visible;
        pal3_indoor_coverage[row][2]=renderer.pixels[0];present(row+1u);
    }
    /* Indoor keyboard lock does not block authored camera commands. */
    pal3_game_camera_yaw(&game,15*65536);
    CHECK(game.camera_right_z_q15!=17961,30);
    CHECK(!pal3_game_camera_push(&game),31);
    pal3_game_camera_preset(&game,0);
    CHECK(!pal3_game_camera_pop(&game) && game.camera_default_option==1u,32);
    pal3_game_camera_preset(&game,2);
    CHECK(game.camera_right_z_q15==-17961 && game.camera_distance_q16==688*65536,37);
    pal3_game_camera_preset(&game,3);
    CHECK(!game.camera_right_z_q15 && game.camera_forward_z_q15==-30891,38);
    s32 eye=game.camera_eye_x_q16;
    game.player.world_x_q16+=9*65536;
    pal3_game_update(&game,&assets,&input);
    CHECK(game.camera_eye_x_q16==eye+9*65536,39);
    CHECK(!pal3_asset_bundle_switch_scene(&assets,"Q01","b"),33);
    pal3_game_scene_changed(&game,&assets);
    CHECK(!game.camera_default_option,34);
    input.held=PAL3_ACTION_CAMERA_RIGHT;
    pal3_game_update(&game,&assets,&input);
    CHECK(game.camera_mode==PAL3_CAMERA_SCRIPT,35);
    pal3_renderer_shutdown(&renderer);pal3_asset_bundle_unload(&assets);pal3_platform_shutdown(&platform);
    CHECK(!pal3_memory_current() && !pal3_memory_failed_allocations() && !pal3_memory_invalid_frees(),36);
    pal3_indoor_result=0x600d;return 0;
}
