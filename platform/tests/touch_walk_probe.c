/* Native input -> production picking/pathfinding/movement, on retail M01.
 * Only unrelated NPC/script activity is disabled in this isolated fixture. */
#include "pal3_asset.h"
#include "pal3_game.h"
#include "pal3_input.h"
#include "pal3_memory.h"
#include "pal3_renderer.h"
#include "pal3_platform.h"
#include "h1_platform.h"

static pal3_asset_bundle_t assets;
static pal3_game_t game, baseline;
static pal3_platform_t platform;
static pal3_input_state_t input;
volatile u32 pal3_touch_walk_result, pal3_touch_walk_stage;
/* logical touch x/y, nav target x/z, final world x/z, cancelled by WASD */
volatile s32 pal3_touch_walk_evidence[7];
#define CHECK(c,n) do { if (!(c)) { pal3_touch_walk_result=(n);return (n); } } while (0)

static void tick(u32 stage)
{
    pal3_touch_walk_stage=stage;
    pal3_input_poll(&input,PAL3_ROTATE_CW);
    pal3_game_update(&game,&assets,&input);
}

int bda_main(void)
{
    u32 i,layer_index,cell_index,best_distance=0,best_layer=0,best_x=0,best_z=0;
    s32 x,y,target_x=-1,target_z=-1,camera_x,camera_z;
    int chosen=0;
    const pal3_nav_layer_disk_t *layer;
    pal3_memory_reset();CHECK(!pal3_platform_init(&platform),1);
    CHECK(pal3_asset_bundle_load(&assets)==PAL3_ASSET_OK,2);
    CHECK(!pal3_game_init(&game,&assets),3);
    CHECK(pal3_asset_bundle_switch_scene(&assets,"M01","1")==PAL3_ASSET_OK,4);
    pal3_game_scene_changed(&game,&assets);
    game.npc_count=0;game.triggers_enabled=0;game.combat_pending=0;
    for(layer_index=0;layer_index<assets.scene.nav_layer_count;++layer_index) {
        layer=&assets.scene.nav_layers[layer_index];
        for(cell_index=0;cell_index<(u32)layer->width*layer->height;++cell_index) {
            u32 distance=assets.scene.nav_cells[layer->first_cell+cell_index].distance_to_border;
            if(distance>best_distance) {
                best_distance=distance;best_layer=layer_index;
                best_x=cell_index%layer->width;best_z=cell_index/layer->width;
            }
        }
    }
    CHECK(best_distance>0,5);
    CHECK(!pal3_game_role_set_nav_layer(&game,&assets,-1,(s32)best_layer),6);
    CHECK(!pal3_game_role_set_nav_position(&game,&assets,-1,(s32)best_x,(s32)best_z),7);
    pal3_game_camera_default(&game);pal3_game_camera_follow(&game,0);
    baseline=game;
    /* Pick an actual visible, reachable point. Probing path feasibility here
       selects the fixture only; reset before real native touch input. */
    /* Exercise the right-hand area absent from the old 320-wide buffer. */
    for(y=30;y<(s32)PAL3_LOGICAL_HEIGHT-10 && !chosen;y+=20)
      for(x=(s32)PAL3_LOGICAL_WIDTH-20;x>320;x-=20) {
        game=baseline;
        if(!pal3_renderer_pick_ground(&assets,&game,(u16)x,(u16)y,&target_x,&target_z))continue;
        if(pal3_game_role_move_to_start(&game,&assets,0,target_x,target_z,1)!=0 ||
           game.script_path_count<6u)continue;
        pal3_touch_walk_evidence[0]=x;pal3_touch_walk_evidence[1]=y;
        pal3_touch_walk_evidence[2]=target_x;pal3_touch_walk_evidence[3]=target_z;
        chosen=1;break;
    }
    CHECK(chosen,8);game=baseline;game.triggers_enabled=1;
    pal3_input_init(&input);
    for(i=0;i<40;++i) {
        pal3_touch_walk_stage=0;pal3_input_poll(&input,PAL3_ROTATE_CW);
    }
    CHECK(input.accepting,9);
    for(i=0;i<6;++i)tick(1);
    CHECK(game.script_path_async_active && game.script_path_active,10);
    CHECK(game.script_path_target_x==target_x && game.script_path_target_z==target_z,11);
    CHECK(game.touch_destination_active,24);
    CHECK(!input.held && input.pointer_down,12);
    tick(0);camera_x=game.camera_right_x_q15;camera_z=game.camera_right_z_q15;
    for(i=0;i<4;++i)tick(2); /* Physical Right: turn while click path continues. */
    CHECK(input.held==PAL3_ACTION_CAMERA_RIGHT,13);
    CHECK(game.script_path_async_active && game.script_path_active,14);
    CHECK(game.touch_destination_active,25);
    CHECK(game.camera_right_x_q15!=camera_x || game.camera_right_z_q15!=camera_z,15);
    tick(0);
    for(i=0;i<1000u && game.script_path_async_active;++i)tick(0);
    CHECK(!game.script_path_async_active && !game.script_path_active,16);
    CHECK(!game.touch_destination_active,26);
    layer=&assets.scene.nav_layers[game.player.nav_layer];
    CHECK(game.player.world_x_q16==layer->origin_x_q16+target_x*layer->step_x_q16 &&
          game.player.world_z_q16==layer->origin_z_q16+target_z*layer->step_z_q16,17);
    pal3_touch_walk_evidence[4]=game.player.world_x_q16;
    pal3_touch_walk_evidence[5]=game.player.world_z_q16;
    /* A new physical movement key takes control of an existing click path. */
    game=baseline;game.triggers_enabled=1;
    for(i=0;i<6;++i)tick(1);
    CHECK(game.script_path_async_active,18);
    tick(0);camera_x=game.camera_right_x_q15;camera_z=game.camera_right_z_q15;
    tick(3);CHECK(input.held==PAL3_ACTION_UP,19); /* Native W. */
    CHECK(!game.script_path_async_active && !game.script_path_active,20);
    CHECK(!game.touch_destination_active,27);
    CHECK(game.camera_right_x_q15==camera_x && game.camera_right_z_q15==camera_z,21);
    pal3_touch_walk_evidence[6]=1;
    tick(0);CHECK(!input.held && !input.pointer_down,22);
    tick(4); /* The compass resets the view, never creates a movement path. */
    CHECK(game.camera_mode==PAL3_CAMERA_FOLLOW && !game.script_path_active,28);
    /* The real complete skiing course must remain winnable within the
       retail countdown. No rendering, OS clocks or user files are faked. */
    CHECK(pal3_asset_bundle_switch_scene(&assets,"M22","6")==PAL3_ASSET_OK,29);
    CHECK(!pal3_game_init_menu_trial(&game,&assets),30);
    CHECK(!pal3_game_sailing_begin(&game,2u),31);
    pal3_game_scene_changed(&game,&assets);
    bda_memset(&input,0,sizeof(input));
    input.pressed=PAL3_ACTION_CONFIRM|PAL3_ACTION_UP;
    for(i=0;i<PAL3_SKI_TIME_LIMIT_SECONDS*30u && !game.sailing_reached_exit;++i)
        pal3_game_update(&game,&assets,&input);
    CHECK(game.sailing_reached_exit && game.ski_failed==2u,32);
    CHECK(game.ski_path_index+1u==assets.scene.ski_path_count &&
          game.ski_elapsed_ticks<PAL3_SKI_TIME_LIMIT_SECONDS*30u,33);
    CHECK(!pal3_game_init_menu_trial(&game,&assets),34);
    CHECK(!pal3_game_sailing_begin(&game,2u),35);
    pal3_game_scene_changed(&game,&assets);
    game.ski_elapsed_ticks=PAL3_SKI_TIME_LIMIT_SECONDS*30u-1u;
    game.ski_treasure_mask=7u;
    bda_memset(&input,0,sizeof(input));pal3_game_update(&game,&assets,&input);
    CHECK(game.ski_failed==1u && game.sailing_reached_exit && !game.ski_treasure_mask,36);
    CHECK(game.ski_elapsed_ticks==PAL3_SKI_TIME_LIMIT_SECONDS*30u,37);
    pal3_asset_bundle_unload(&assets);pal3_platform_shutdown(&platform);
    CHECK(!pal3_memory_current(),23);pal3_touch_walk_result=0x600du;return 0;
}
