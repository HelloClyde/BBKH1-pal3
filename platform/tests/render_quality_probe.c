/* Real actors and M01, using the production rasterizer at native resolution. */
#include "../../src/renderer.c"
static pal3_asset_bundle_t assets;
static pal3_renderer_t renderer;
static pal3_platform_t platform;
static pal3_game_t camera,field;
static pal3_sce_vm_t vm;
static pal3_menu_t menu;
static pal3_audio_t audio;
static pal3_input_state_t input;
static pal3_render_metrics_t metrics;
static pal3_config_t config;
volatile u32 pal3_quality_phase,pal3_quality_done,pal3_quality_result,pal3_quality_flips[2];
void __attribute__((noinline)) pal3_quality_begin(u32 phase){pal3_quality_phase=phase;}
void __attribute__((noinline)) pal3_quality_finish(void){pal3_quality_done=pal3_quality_phase;}
#define CHECK(c,n) do{if(!(c)){pal3_quality_result=(n);return(n);}}while(0)
static void present(void)
{
    bda_gui_raw_event_t event;
    pal3_platform_present(&platform,pal3_renderer_pixels(&renderer),PAL3_ROTATE_CW);
    bda_gui_raw_event_fetch(&event);
}
int bda_main(void)
{
    pal3_actor_asset_t *a,*b;pal3_scene_info_t scene;
    pal3_memory_reset();CHECK(!pal3_platform_init(&platform),1);
    CHECK(pal3_asset_bundle_load(&assets)==PAL3_ASSET_OK,2);
    CHECK(!pal3_renderer_init(&renderer,pal3_asset_max_actor_vertices(&assets)),3);
    CHECK(!pal3_asset_bundle_load_actor_clip(&assets,101,"Z01"),4);
    CHECK(!pal3_asset_bundle_load_actor_clip(&assets,104,"Z01"),5);
    a=(pal3_actor_asset_t *)pal3_asset_find_actor_clip(&assets,101,"Z01");
    b=(pal3_actor_asset_t *)pal3_asset_find_actor_clip(&assets,104,"Z01");
    CHECK(a && b && a->flip_v && b->flip_v,6);pal3_quality_flips[0]=a->flip_v;pal3_quality_flips[1]=b->flip_v;
    CHECK(!pal3_asset_bundle_load_actor_clip(&assets,101,"Z04"),9);
    CHECK(!pal3_asset_bundle_load_actor_clip(&assets,104,"Z04"),10);
    CHECK(!pal3_asset_find_actor_clip(&assets,101,"Z04")->flip_v &&
          !pal3_asset_find_actor_clip(&assets,104,"Z04")->flip_v,11);
    scene=*assets.scene.info;scene.screen_center_y=136;
    camera.camera_mode=PAL3_CAMERA_SCRIPT;camera.camera_eye_y_q16=33*65536;camera.camera_eye_z_q16=-300*65536;
    camera.camera_right_x_q15=camera.camera_up_y_q15=camera.camera_forward_z_q15=32767;
    for(u32 phase=1;phase<=5;++phase){
        a->flip_v=b->flip_v=phase==1?0:1;
        renderer.bilinear_filter=phase==4?1:0;
        pal3_quality_begin(phase);pal3_clear(&renderer);
        pal3_draw_actor(&renderer,&scene,a,0,&camera,-45*65536,0,0,0,-32767,256,0,255);
        pal3_draw_actor(&renderer,&scene,b,0,&camera,45*65536,0,0,0,-32767,256,0,255);
        if(phase>=3)pal3_apply_edge_aa(&renderer,phase==5?1:0);
        pal3_quality_finish();present();
    }
    CHECK(!pal3_game_init(&field,&assets),7);pal3_sce_vm_init(&vm,assets.script);pal3_audio_init(&audio);pal3_menu_init(&menu);
#ifdef PAL3_INDEXED_MAP
    pal3_renderer_render(&renderer,&assets,&field,&vm,&menu,&audio,0,&input,PAL3_ROTATE_CW,0,0,&metrics);
#endif
    for(u32 phase=6;phase<=8;++phase){
        pal3_quality_begin(phase);
        pal3_renderer_render(&renderer,&assets,&field,&vm,&menu,&audio,0,&input,PAL3_ROTATE_CW,phase!=6,phase==8,&metrics);
        pal3_quality_finish();present();
    }
    pal3_config_init(&config);CHECK(config.edge_aa && !config.bilinear_filter &&
        config.music_volume==10 && config.sfx_volume==10,12);
    menu.open=1;menu.ui_active=1;menu.ui_tab=7;menu.ui_focus=1;menu.ui_system=4;
    (void)pal3_game_ui_update(&menu,&field,&assets,&input,&config,&audio);
    pal3_quality_begin(9);CHECK(pal3_game_ui_draw(&renderer,&assets,&field,&menu,config.edge_aa,0),13);
    pal3_quality_finish();present();
    input.pressed=PAL3_ACTION_CONFIRM;
    CHECK(pal3_game_ui_update(&menu,&field,&assets,&input,&config,&audio)==PAL3_MENU_COMMAND_EDGE_AA,14);
    config.edge_aa=0;CHECK(pal3_config_save(&config)==PAL3_CONFIG_OK,15);
    pal3_config_init(&config);CHECK(pal3_config_load(&config)==PAL3_CONFIG_OK && !config.edge_aa &&
        config.music_volume==10 && config.sfx_volume==10,16);
    pal3_quality_begin(10);CHECK(pal3_game_ui_draw(&renderer,&assets,&field,&menu,config.edge_aa,0),17);
    pal3_quality_finish();present();pal3_game_ui_release();
    pal3_renderer_shutdown(&renderer);pal3_audio_shutdown(&audio);pal3_asset_bundle_unload(&assets);pal3_platform_shutdown(&platform);
    CHECK(!pal3_memory_current() && !pal3_memory_invalid_frees() && !pal3_memory_failed_allocations(),8);
    pal3_quality_result=0x600d;return 0;
}
