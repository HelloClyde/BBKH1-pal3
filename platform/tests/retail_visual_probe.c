/* Offline fixture only. Never deploy this isolated program to physical H1. */
#include "../../src/renderer.c"
#include "../../src/sce_vm.c"
static pal3_asset_bundle_t assets;
static pal3_game_t game;
static pal3_renderer_t renderer;
static pal3_platform_t platform;
static pal3_sce_vm_t vm;
static pal3_input_state_t input;
static u16 reference[PAL3_FRAME_PIXELS];
static int unchanged(void)
{for(u32 i=0;i<PAL3_FRAME_PIXELS;++i)if(reference[i]!=renderer.pixels[i])return 0;return 1;}
volatile u32 pal3_retail_phase,pal3_retail_result,pal3_retail_checks[12];
#define CHECK(c,n) do{if(!(c)){pal3_retail_result=n;return n;}}while(0)
static void capture(u32 phase)
{
    bda_gui_raw_event_t e;pal3_retail_phase=phase;
    pal3_platform_present(&platform,renderer.pixels,PAL3_ROTATE_CW);
    bda_gui_raw_event_fetch(&e);
}
static void mini_key(u32 key)
{
    bda_memset(&input,0,sizeof(input));pal3_sce_vm_appraise_step(&vm,&assets,&game,&input);
    input.held=input.pressed=key;pal3_sce_vm_appraise_step(&vm,&assets,&game,&input);
}
static void mini_draw(u32 phase)
{
    pal3_renderer_front_subgame(&renderer,&assets,&game,&vm);capture(phase);
}
static int field_case(const char *scene,const char *sub,u32 object,u32 phase)
{
    pal3_renderer_release_map_cache(&renderer);
    pal3_asset_bundle_collect_scripts(&assets,&vm);
    u32 result=pal3_asset_bundle_switch_scene(&assets,scene,sub);
    if(result){pal3_log_u32("RETAIL_CASE_LOAD_FAIL=",result);pal3_log_text(pal3_asset_last_path());return 0;}
    pal3_game_scene_changed(&game,&assets);
    pal3_asset_bundle_collect_scripts(&assets,&vm);
    const pal3_scn_node_disk_t *node=0;
    for(u32 n=0;n<assets.scene.node_count;++n)if(assets.scene.nodes[n].index==object){node=&assets.scene.nodes[n];break;}
    if(!node)return 0;
    game.player.world_x_q16=node->position_x_q16;game.player.world_z_q16=node->position_z_q16;
    game.player.world_y=node->position_y_q16>>16;game.objects[object].disabled=0u;
    pal3_game_camera_default(&game);
    if(phase>=70u && phase<80u)pal3_game_camera_set(&game,0,-10*65536,3000*65536,
        node->position_x_q16,node->position_y_q16+500*65536,node->position_z_q16+3000*65536);
    pal3_clear_scene(&renderer,&assets.scene);
    pal3_draw_retail_field(&renderer,&assets,&game);
    pal3_retail_render_data_t *loaded=pal3_retail_scene(&renderer,&assets);
    u32 age=60u;
    for(u32 i=0;i<loaded->field_count;++i)if(loaded->field_keys[i]>>16==4u){
        const pal3_pack_t *fx=&loaded->field[i].pack;
        const pal3_pack_section_t *f=pal3_retail_section(fx,0x20016u,8u);
        if(f){const u32 *fr=(const void *)(fx->data+f->offset);u32 maximum=0u;
            for(u32 n=0;n<f->count;++n)if(fr[n*2u+1u]>=maximum && n<=f->count/2u){maximum=fr[n*2u+1u];age=n;}}
    }
    game.logic_ticks+=age;pal3_clear_scene(&renderer,&assets.scene);
    pal3_draw_retail_field(&renderer,&assets,&game);capture(phase);
    u32 pixels=0u;for(u32 p=0;p<PAL3_FRAME_PIXELS;++p)pixels+=renderer.pixels[p]!=0u;
    if(phase>=21u && phase<=24u)pal3_retail_checks[phase-13u]=pixels;
    if(pixels<3u)return 0;
    for(u32 p=0;p<PAL3_FRAME_PIXELS;++p)if(renderer.depth[p]!=0xffffu)return 0;
    pal3_retail_render_data_t *data=pal3_retail_scene(&renderer,&assets);
    if(!data || !data->field_count)return 0;
    if(data->overlay.info){
        pal3_render_metrics_t metrics;bda_memset(&metrics,0,sizeof(metrics));pal3_clear_scene(&renderer,&assets.scene);
        pal3_draw_retail_overlay(&renderer,&assets,&game,&metrics);capture(phase+10u);
        if(!data->overlay_geometry)return 0;
    }
    return 1;
}
int bda_main(void)
{
    pal3_memory_reset();CHECK(!pal3_platform_init(&platform),1);
    CHECK(!pal3_asset_bundle_load(&assets),2);
    CHECK(!pal3_game_init(&game,&assets),3);
    CHECK(!pal3_renderer_init(&renderer,pal3_asset_max_actor_vertices(&assets)),4);
    pal3_sce_vm_appraise_begin(&vm);mini_draw(1u);
    CHECK(pal3_retail_data(&renderer)->mini_ready==1u,5);
    mini_key(PAL3_ACTION_CONFIRM);CHECK(vm.appraise.phase==1u,6);mini_draw(2u);
    mini_key(PAL3_ACTION_DOWN);mini_key(PAL3_ACTION_CONFIRM);
    CHECK(vm.appraise.zoom && vm.appraise.glasses==2u,7);mini_draw(3u);
    bda_memcpy(reference,renderer.pixels,sizeof(reference));
    for(u32 i=0;i<10u;++i)mini_key(PAL3_ACTION_RIGHT|PAL3_ACTION_UP);
    mini_draw(4u);u32 changed=0u;
    for(u32 i=0;i<PAL3_FRAME_PIXELS;++i)changed+=reference[i]!=renderer.pixels[i];
    pal3_retail_checks[0]=changed;CHECK(changed>200u,8);
    mini_key(PAL3_ACTION_CONFIRM);
    for(u32 i=0;i<5u;++i){
        u32 side=(vm.appraise.genuine_sides>>vm.subgame_question)&1u;
        vm.appraise.selected_side=(u8)side;mini_key(PAL3_ACTION_CONFIRM);
        CHECK(vm.appraise.feedback==1u,10u+i);mini_key(PAL3_ACTION_CONFIRM);
    }
    CHECK(vm.appraise.phase==3u && vm.appraise.correct_mask==31u && vm.appraise_result==1u,16);
    mini_draw(5u);pal3_retail_checks[1]=pal3_sce_vm_appraise_score(&vm);
    mini_key(PAL3_ACTION_CONFIRM);CHECK(vm.subgame==0u,17);
    pal3_sce_vm_appraise_begin(&vm);mini_key(PAL3_ACTION_CONFIRM);
    vm.appraise.ticks_left=1u;mini_key(0u);CHECK(vm.appraise.phase==3u && !vm.appraise_result,18);
    mini_key(PAL3_ACTION_CONFIRM);
    pal3_party_member_state_t *role=pal3_game_party_member(&game,101u);
    CHECK(role,60);role->current_hp=200;
    pal3_kill_fly_begin(&vm,&game);CHECK(vm.kill_fly_hp_cost==1u,61);
    CHECK(vm.kill_fly_count==1u || vm.kill_fly_count==3u,62);
    vm.kill_fly_count=1u;vm.kill_fly_targets[0].kind=1u;
    vm.kill_fly_targets[0].world_x_q8=400*256;vm.kill_fly_targets[0].world_y_q8=300*256;
    vm.kill_fly_targets[0].x=160;vm.kill_fly_targets[0].y=120;
    vm.kill_fly_targets[0].reward=17u;vm.kill_fly_targets[0].retarget=1u;
    pal3_clear_scene(&renderer,&assets.scene);pal3_draw_retail_kill_fly(&renderer,&assets,&vm);capture(51u);
    u32 money=game.money;vm.kill_fly_cursor_x=0;vm.kill_fly_cursor_y=0;
    pal3_kill_fly_swat(&vm,&game,0);CHECK(role->current_hp==200 && game.money==money,63);
    vm.kill_fly_cursor_x=160;vm.kill_fly_cursor_y=120;pal3_kill_fly_swat(&vm,&game,1);
    CHECK(vm.kill_fly_hits==1u && vm.kill_fly_reward==0u && game.money==money,64);
    vm.kill_fly_targets[0].world_y_q8=544*256;pal3_kill_fly_move_targets(&vm);
    CHECK(vm.kill_fly_reserved && vm.kill_fly_reward==17u,65);
    pal3_clear_scene(&renderer,&assets.scene);pal3_draw_retail_kill_fly(&renderer,&assets,&vm);capture(52u);
    pal3_kill_fly_complete(&vm,&game,0);CHECK(game.money==money+17u && role->current_hp==199,66);
    s32 maximum=pal3_game_party_attribute_effective(&game,&assets,(u8)(role-game.party_members),0u);
    static const u32 percentages[5]={0,30,50,75,100};
    for(u32 n=0;n<5u;++n){
        role->current_hp=0;
        u32 amount=(u32)(((unsigned long long)(u32)maximum*percentages[n]*10737418u)>>30);
        CHECK(pal3_game_encamp_apply(&game,&assets,percentages[n],-1)>=1,78);
        CHECK(role->current_hp==(s32)amount,79);
    }
    CHECK(!pal3_game_team_set_mask(&game,3u),80);
    pal3_party_member_state_t *girl=pal3_game_party_member(&game,104u);CHECK(girl,81);
    s32 girl_max=pal3_game_party_attribute_effective(&game,&assets,(u8)(girl-game.party_members),0u);
    s32 favor=pal3_game_favor_get(&game,1u);girl->current_hp=0;
    u32 extra=2u*(u32)(((unsigned long long)(u32)girl_max*30u*10737418u)>>30);
    CHECK(pal3_game_encamp_apply(&game,&assets,30u,1)>=2,82);
    CHECK(girl->current_hp==(s32)extra && pal3_game_favor_get(&game,1u)==favor+10,83);
    CHECK(!pal3_game_team_set_mask(&game,1u),84);
    CHECK(pal3_encamp_recovery_percent(32768u)==0u && pal3_encamp_recovery_percent(16384u)==30u &&
        pal3_encamp_recovery_percent(9000u)==50u && pal3_encamp_recovery_percent(3000u)==75u &&
        pal3_encamp_recovery_percent(500u)==100u,67);
    vm.encamp_angle=6000u;vm.encamp_phase=1u;
    for(u32 i=0;i<4u;++i)vm.encamp_heads[i]=(u8)i;
    pal3_draw_retail_encamp(&renderer,&assets,&game,&vm);capture(53u);
    bda_memcpy(reference,renderer.pixels,sizeof(reference));
    bda_memset(renderer.pixels,0,sizeof(reference));
    bda_memset(renderer.depth,0,sizeof(reference));
    pal3_draw_retail_encamp(&renderer,&assets,&game,&vm);
    CHECK(unchanged(),75);
    vm.encamp_direction=1u;
    pal3_draw_retail_encamp(&renderer,&assets,&game,&vm);CHECK(!unchanged(),76);
    vm.encamp_direction=0u;
    pal3_draw_retail_encamp(&renderer,&assets,&game,&vm);CHECK(unchanged(),77);
    vm.encamp_phase=2u;vm.encamp_match_role=1u;vm.encamp_recovery_percent=75u;
    pal3_draw_retail_encamp(&renderer,&assets,&game,&vm);capture(54u);
    vm.encamp_phase=0u;pal3_draw_retail_encamp(&renderer,&assets,&game,&vm);capture(55u);
    vm.state=PAL3_SCE_VM_WAIT_ENCAMP;vm.encamp_speed=5*65536;vm.encamp_stopping=0u;
    vm.encamp_phase=1u;bda_memset(&input,0,sizeof(input));input.pressed=PAL3_ACTION_CONFIRM;
    pal3_sce_vm_update(&vm,&assets,&game,0,&input);
    CHECK(vm.encamp_phase==1u && vm.encamp_stopping,68);
    input.pressed=0u;
    for(u32 n=0;n<30u;++n)pal3_sce_vm_update(&vm,&assets,&game,0,&input);
    CHECK(vm.encamp_phase==1u && vm.encamp_speed>0,69);
    for(u32 n=0;n<30u;++n)pal3_sce_vm_update(&vm,&assets,&game,0,&input);
    CHECK(vm.encamp_phase==2u && vm.encamp_speed==0,70);
    pal3_image_asset_t book;bda_memset(&book,0,sizeof(book));
    CHECK(!pal3_asset_load_image(&assets,&book,"ui/models/book_close.p3i"),71);
    pal3_clear_scene(&renderer,&assets.scene);
    CHECK(pal3_renderer_front_model(&renderer,&book,240,136,240u,0u,0u,1),72);
    capture(56u);bda_memcpy(reference,renderer.pixels,sizeof(reference));
    pal3_clear_scene(&renderer,&assets.scene);
    CHECK(pal3_renderer_front_model(&renderer,&book,240,136,240u,0u,25u*256u,1),73);
    capture(57u);CHECK(!unchanged(),74);pal3_asset_unload_image(&book);
    pal3_scn_info_disk_t sky_info=*assets.scene.scn_info;
    const pal3_scn_info_disk_t *old=assets.scene.scn_info;assets.scene.scn_info=&sky_info;
    for(u32 id=1;id<=5u;++id){
        sky_info.skybox_id=id;
        pal3_clear_scene(&renderer,&assets.scene);pal3_draw_retail_sky(&renderer,&assets,&game,0);
        CHECK(pal3_retail_data(&renderer)->sky_ready,20u+id);capture(10u+id);
        u32 colors=0u;for(u32 p=1u;p<PAL3_FRAME_PIXELS;++p)colors+=renderer.pixels[p]!=renderer.pixels[0];
        pal3_retail_checks[id+1u]=colors;CHECK(colors>10000u,30u+id);
    }
    bda_memcpy(reference,renderer.pixels,sizeof(reference));
    game.camera_eye_x_q16+=100*65536;game.camera_eye_z_q16+=100*65536;
    pal3_clear_scene(&renderer,&assets.scene);pal3_draw_retail_sky(&renderer,&assets,&game,0);
    CHECK(unchanged(),40);
    pal3_game_camera_yaw(&game,35*65536);
    pal3_clear_scene(&renderer,&assets.scene);pal3_draw_retail_sky(&renderer,&assets,&game,0);capture(16u);
    CHECK(!unchanged(),41);
    renderer.pixels[0]=0x1234u;renderer.depth[0]=5u;pal3_draw_retail_sky(&renderer,&assets,&game,0);
    CHECK(renderer.pixels[0]==0x1234u && renderer.depth[0]==5u,42);
    sky_info.skybox_id=0u;pal3_clear_scene(&renderer,&assets.scene);pal3_draw_retail_sky(&renderer,&assets,&game,0);
    for(u32 i=0;i<PAL3_FRAME_PIXELS;++i)CHECK(renderer.pixels[i]==0u,43);
    assets.scene.scn_info=old;
    CHECK(field_case("M01","1",23u,21u),51);
    CHECK(field_case("M06","2",8u,22u),52);
    CHECK(field_case("M09","2",29u,23u),53);
    CHECK(field_case("Q01","xn01a",12u,24u),54);
    CHECK(field_case("Q08","q08",32u,70u),80);
    CHECK(field_case("Q13","q13a",2u,71u),81);
    CHECK(field_case("Q13","q13a",6u,72u),82);
    CHECK(field_case("M25","1",6u,73u),83);
    CHECK(field_case("Q08","qn01a",2u,74u),84);
    CHECK(field_case("M15","1",5u,75u),85);
    CHECK(field_case("M15","1",4u,76u),86);
    CHECK(field_case("Q08","q08f",21u,77u),87);
    CHECK(field_case("M02","2",9u,91u),91);
    CHECK(field_case("M06","4",9u,92u),92);
    CHECK(field_case("M24","6",55u,93u),93);
    CHECK(field_case("Q01","yn09a",16u,94u),94);
    pal3_renderer_shutdown(&renderer);pal3_asset_bundle_unload(&assets);
    pal3_platform_shutdown(&platform);pal3_retail_result=0x600du;return 0;
}
