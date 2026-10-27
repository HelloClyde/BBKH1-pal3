/* Isolated fixture using production assets, menu, renderer and native H1 ABI.
 * It does not grant items in a production game or write a user save. */
#include "bda_sdk.h"
#include "h1_platform.h"
#include "pal3_asset.h"
#include "pal3_audio.h"
#include "pal3_memory.h"
#include "pal3_platform.h"
#include "pal3_renderer.h"
#include "pal3_sword_menu.h"
#include "pal3_chest_menu.h"
static pal3_asset_bundle_t assets;
static pal3_game_t game;
static pal3_platform_t platform;
static pal3_renderer_t renderer;
static pal3_sce_vm_t vm;
static pal3_audio_t audio;
static pal3_menu_t menu;
static pal3_input_state_t input;
static pal3_render_metrics_t metrics;
volatile u32 pal3_ui_probe_step, pal3_ui_probe_result;
/* Actual production update results, exported for the Python report. */
volatile s32 pal3_keyboard_probe[3][9];
volatile u32 pal3_keyboard_probe_passed;
static pal3_game_t keyboard_baseline;
#define CHECK(c,n) do { if (!(c)) { pal3_ui_probe_result=(n);return(n); } } while(0)
static void key(u32 pressed)
{
    input.pressed=pressed;pal3_menu_update(&menu,&game,&assets,&input);input.pressed=0;
}
static void capture(u32 step)
{
    bda_gui_raw_event_t event;
    pal3_renderer_render(&renderer,&assets,&game,&vm,&menu,&audio,0,&input,
        PAL3_ROTATE_CW,0,0,&metrics);
    pal3_platform_present(&platform,pal3_renderer_pixels(&renderer),PAL3_ROTATE_CW);
    pal3_ui_probe_step=step;
    bda_gui_raw_event_fetch(&event); /* The test runner captures the completed frame. */
}
static u32 seed_for_roll(u32 roll)
{
    u32 seed;
    for(seed=1u;seed<100000u;++seed)
        if((seed*1664525u+1013904223u)%100u==roll)return seed;
    return 1u;
}
static void keyboard_update(u32 row, u32 actions)
{
    u32 tick;
    game=keyboard_baseline;
    bda_memset(&input,0,sizeof(input));input.held=actions;
    pal3_keyboard_probe[row][0]=(s32)actions;
    pal3_keyboard_probe[row][3]=game.camera_right_x_q15;
    pal3_keyboard_probe[row][4]=game.camera_right_z_q15;
    for(tick=0;tick<4u;++tick)pal3_game_update(&game,&assets,&input);
    pal3_keyboard_probe[row][1]=game.player.world_x_q16-keyboard_baseline.player.world_x_q16;
    pal3_keyboard_probe[row][2]=game.player.world_z_q16-keyboard_baseline.player.world_z_q16;
    pal3_keyboard_probe[row][5]=game.camera_right_x_q15;
    pal3_keyboard_probe[row][6]=game.camera_right_z_q15;
    pal3_keyboard_probe[row][7]=game.player.moving;
    pal3_keyboard_probe[row][8]=(s32)(game.logic_ticks-keyboard_baseline.logic_ticks);
}
static int keyboard_regression(void)
{
    /* Use the same axis as CAMERA_RIGHT: the legacy game suppressed
     * horizontal walking during yaw, but still allowed vertical movement. */
    static const u32 directions[2]={PAL3_ACTION_RIGHT,PAL3_ACTION_LEFT};
    u32 layer_index,cell_index,best_layer=0u,best_x=0u,best_z=0u;
    u32 direction=0u,best_distance=0u;
    /* Use the real M01 navigation cell farthest from a boundary. Retain
     * collision/nav code and scene objects; remove only unrelated NPC/script
     * activity from this purpose-built movement fixture. */
    game.npc_count=0;game.triggers_enabled=0;game.combat_pending=0;
    game.combat.active=0;game.script_path_active=0;game.script_path_async_active=0;
    game.carrier_active=0;game.sailing_active=0;game.cave_game_active=0;
    game.hide_fight_active=0;game.camera_move_duration_ticks=0;
    game.camera_rotate_duration_ticks=0;game.camera_shake_ticks=0;
    for(layer_index=0;layer_index<assets.scene.nav_layer_count;++layer_index) {
        const pal3_nav_layer_disk_t *layer=&assets.scene.nav_layers[layer_index];
        for(cell_index=0;cell_index<(u32)layer->width*layer->height;++cell_index) {
            u32 distance=assets.scene.nav_cells[layer->first_cell+cell_index].distance_to_border;
            if(distance>best_distance) {
                best_distance=distance;best_layer=layer_index;
                best_x=cell_index%layer->width;best_z=cell_index/layer->width;
            }
        }
    }
    CHECK(best_distance>0u,50);
    CHECK(!pal3_game_role_set_nav_layer(&game,&assets,-1,(s32)best_layer),51);
    CHECK(!pal3_game_role_set_nav_position(&game,&assets,-1,(s32)best_x,(s32)best_z),52);
    pal3_game_camera_default(&game);pal3_game_camera_follow(&game,0);
    keyboard_baseline=game;
    for(direction=0;direction<2u;++direction) {
        keyboard_update(0,directions[direction]);
        CHECK(game.camera_mode==keyboard_baseline.camera_mode &&
            game.camera_right_x_q15==keyboard_baseline.camera_right_x_q15 &&
            game.camera_right_z_q15==keyboard_baseline.camera_right_z_q15 &&
            game.camera_forward_y_q15==keyboard_baseline.camera_forward_y_q15,53);
        if(pal3_keyboard_probe[0][1] || pal3_keyboard_probe[0][2])break;
    }
    CHECK(direction<2u && game.player.moving,54);
    pal3_keyboard_probe_passed|=1u;
    keyboard_update(1,PAL3_ACTION_CAMERA_RIGHT);
    CHECK(!pal3_keyboard_probe[1][1] && !pal3_keyboard_probe[1][2] && !game.player.moving,55);
    CHECK(game.camera_right_x_q15!=keyboard_baseline.camera_right_x_q15 ||
        game.camera_right_z_q15!=keyboard_baseline.camera_right_z_q15,56);
    pal3_keyboard_probe_passed|=2u;
    keyboard_update(2,directions[direction]|PAL3_ACTION_CAMERA_RIGHT);
    CHECK((pal3_keyboard_probe[2][1] || pal3_keyboard_probe[2][2]) && game.player.moving,57);
    CHECK(game.camera_right_x_q15!=keyboard_baseline.camera_right_x_q15 ||
        game.camera_right_z_q15!=keyboard_baseline.camera_right_z_q15,58);
    pal3_keyboard_probe_passed|=4u;
    bda_memset(&input,0,sizeof(input));
    return 0;
}
int bda_main(void)
{
    u32 i, previous_xp, scene_npc_count;
    s32 previous_x, previous_z;
    pal3_memory_reset();CHECK(!pal3_platform_init(&platform),1);
    CHECK(pal3_asset_bundle_load(&assets)==PAL3_ASSET_OK,2);
    CHECK(!pal3_renderer_init(&renderer,pal3_asset_max_actor_vertices(&assets)),3);
    CHECK(!pal3_game_init(&game,&assets),4);
    pal3_sce_vm_init(&vm,assets.script);pal3_audio_init(&audio);pal3_menu_init(&menu);
    game.sword_enabled=1;game.inventory_count=0;
    CHECK(!pal3_game_inventory_add(&game,6408,2),5);
    CHECK(!pal3_game_inventory_add(&game,83001,50),6);
    CHECK(!pal3_game_inventory_add(&game,82106,1),7);
    menu.open=1;menu.mode=PAL3_MENU_MODE_ITEMS;menu.formation_first=PAL3_MENU_ITEM_BROWSE;
    key(PAL3_ACTION_CONFIRM);CHECK(menu.mode==PAL3_MENU_MODE_SWORD,8);capture(1);
    key(PAL3_ACTION_CONFIRM);
    for(i=0;i<50;++i)key(PAL3_ACTION_RIGHT);
    CHECK(pal3_sword_menu_view()->stage==1 && pal3_sword_menu_view()->offers[0].count==50,9);capture(2);
    key(PAL3_ACTION_CONFIRM);CHECK(pal3_sword_menu_view()->stage==2,10);capture(3);
    key(PAL3_ACTION_CANCEL);CHECK(pal3_game_inventory_count(&game,6408)==2,11);
    key(PAL3_ACTION_CONFIRM);key(PAL3_ACTION_CONFIRM);
    CHECK(game.sword.attack==60 && game.sword.sync_rate==20 && game.sword.purified_mask==1,12);
    CHECK(pal3_game_inventory_count(&game,83001)==0 && pal3_game_inventory_count(&game,6408)==1,13);
    capture(4);
    pal3_sce_vm_shutdown(&vm);
    CHECK(pal3_asset_bundle_switch_scene(&assets,"M01","1")==PAL3_ASSET_OK,20);
    pal3_game_scene_changed(&game,&assets);pal3_sce_vm_init(&vm,assets.script);
    CHECK(assets.scene.pickup_count>0 && assets.scene.encounter_count>0,21);
    CHECK(!pal3_game_pickup(&game,&assets,16),22);
    CHECK(pal3_game_inventory_count(&game,6201)==1 && pal3_game_pickup(&game,&assets,16)==1,23);
    game.party_mask=31;for(i=0;i<5;++i)game.party_members[i].current_hp=100;
    game.pending_chest=15;pal3_chest_menu_open(&menu,&game,&input);
    CHECK(menu.mode==PAL3_MENU_MODE_CHEST,24);key(PAL3_ACTION_DOWN);
    CHECK(pal3_chest_menu_view()->member==1 && pal3_game_pickup_threshold(&assets,14,1)==80,25);
    capture(5);previous_xp=game.party_members[1].experience;
    game.encounter_seed=seed_for_roll(99);key(PAL3_ACTION_CONFIRM);
    CHECK(pal3_chest_menu_view()->result==-7 && pal3_game_pickup_failures(&game,&assets,14)==1,26);
    capture(6);key(PAL3_ACTION_CONFIRM);
    game.encounter_seed=seed_for_roll(0);key(PAL3_ACTION_CONFIRM);
    CHECK(pal3_chest_menu_view()->result==0 && game.party_members[1].experience==previous_xp+33,27);
    CHECK(pal3_game_inventory_count(&game,6201)==2 && pal3_game_inventory_count(&game,82111)==1,28);
    capture(7);key(PAL3_ACTION_CONFIRM);
    CHECK(!menu.open && !game.pending_chest,29);
    CHECK(!pal3_game_inventory_add(&game,6407,1),30);
    CHECK(pal3_game_item_use_outside(&game,&assets,6407,0)==PAL3_OUTSIDE_ITEM_OK,31);
    {
        const pal3_scn_node_disk_t *hint=pal3_game_treasure_hint_node(&game,&assets);
        CHECK(hint && hint->node_type==24 && pal3_game_inventory_count(&game,6407)==0,32);
        capture(8);CHECK(!pal3_game_pickup(&game,&assets,hint->index),33);
        CHECK(!pal3_game_treasure_hint_node(&game,&assets),34);
    }
    CHECK(!pal3_game_inventory_add(&game,6405,1),35);
    CHECK(pal3_game_item_use_outside(&game,&assets,6405,0)==PAL3_OUTSIDE_ITEM_OK,36);
    CHECK(game.encounter_lure_ms==60000 && pal3_game_inventory_count(&game,6405)==0,37);
    capture(9);
    /* Exercise the real exploration entry, rather than the timer helper.
     * Remove NPC contacts from this isolated fixture so no battle interrupts it. */
    scene_npc_count=game.npc_count;
    game.npc_count=0;game.triggers_enabled=1;game.combat_pending=0;
    game.treasure_hint_ticks=300;game.treasure_hint_object=1;
    pal3_game_update(&game,&assets,&input);pal3_game_update(&game,&assets,&input);
    CHECK(game.encounter_lure_ms==59934 && game.treasure_hint_ticks==298,40);
    game.triggers_enabled=0;
    pal3_game_update(&game,&assets,&input);pal3_game_update(&game,&assets,&input);
    CHECK(game.encounter_lure_ms==59934 && game.treasure_hint_ticks==298,41);
    game.triggers_enabled=1;game.encounter_lure_ms=game.field_effects_ms=34;game.treasure_hint_ticks=2;
    pal3_game_update(&game,&assets,&input);
    CHECK(game.encounter_lure_ms==1 && game.treasure_hint_ticks==1,42);
    pal3_game_update(&game,&assets,&input);
    CHECK(!game.encounter_lure_ms && !game.treasure_hint_ticks && !game.treasure_hint_object,43);
    i=(u32)keyboard_regression();if(i)return (int)i;
    /* M01 authored routes belong to type-2 enemies, whose retail enemy AI
     * correctly takes precedence over PathMode. Use Q01's actual civilian
     * Patrol for the stationary/script override/wait-and-walk regression. */
    pal3_sce_vm_shutdown(&vm);
    CHECK(pal3_asset_bundle_switch_scene(&assets,"Q01","1")==PAL3_ASSET_OK,59);
    pal3_game_scene_changed(&game,&assets);pal3_sce_vm_init(&vm,assets.script);
    scene_npc_count=game.npc_count;
    for(i=0;i<scene_npc_count;++i) {
        const pal3_npc_t *npc=&game.npcs[i];
        if(npc->visible && !npc->ai_is_enemy && !npc->ai_idle_enabled &&
            npc->path_mode==2u && npc->waypoint_count>=2u)break;
    }
    CHECK(i<scene_npc_count,44);
    game.npcs[0]=game.npcs[i];game.npc_count=1;
    game.npcs[0].collision_disabled=1;game.npcs[0].sce_proc_id=0;
    game.npcs[0].path_mode=0;game.npcs[0].moving=1;
    previous_x=game.npcs[0].world_x_q16;previous_z=game.npcs[0].world_z_q16;
    pal3_game_update(&game,&assets,&input);
    CHECK(!game.npcs[0].moving && game.npcs[0].world_x_q16==previous_x && game.npcs[0].world_z_q16==previous_z,45);
    game.npcs[0].path_mode=3;game.npcs[0].moving=1;
    pal3_game_update(&game,&assets,&input);
    CHECK(!game.npcs[0].moving && game.npcs[0].world_x_q16==previous_x && game.npcs[0].world_z_q16==previous_z,46);
    game.npcs[0].script_moving=1;game.npcs[0].moving=1;
    pal3_game_update(&game,&assets,&input);
    CHECK(game.npcs[0].moving && game.npcs[0].script_moving,47);
    game.npcs[0].script_moving=0;game.npcs[0].path_mode=2;
    /* Retail Patrol waits just over four seconds (122 exploration ticks)
     * before moving. Allow that authored delay and six movement ticks. */
    for(i=0;i<128;++i)pal3_game_update(&game,&assets,&input);
    CHECK(game.npcs[0].world_x_q16!=previous_x || game.npcs[0].world_z_q16!=previous_z,48);
    pal3_sce_vm_shutdown(&vm);pal3_audio_shutdown(&audio);
    pal3_renderer_shutdown(&renderer);pal3_asset_bundle_unload(&assets);pal3_platform_shutdown(&platform);
    CHECK(!pal3_memory_current(),14);pal3_ui_probe_result=0x600d;return 0;
}
