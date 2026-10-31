#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* Exercise static production helpers directly, without a mock AI loop. */
#include "../src/game.c"
static pal3_game_t test_game;
static pal3_asset_bundle_t test_assets;
static pal3_scn_role_disk_t roles[64];
static pal3_scn_waypoint_disk_t points[3];
static pal3_nav_layer_disk_t layer;
static pal3_nav_cell_disk_t cells[128*128];
static pal3_scene_encounter_disk_t encounter;
static pal3_actor_asset_t idle_clip;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL %d %s\n",__LINE__,#x); return 1; } } while (0)
void *bda_memset(void *p,int x,bda_size_t n) { return memset(p,x,n); }
void *bda_memcpy(void *p,const void *s,bda_size_t n) { return memcpy(p,s,n); }
void *pal3_memory_alloc(u32 n) { return malloc(n); }
void pal3_memory_free(void *p) { free(p); }
void pal3_log_u32(const char *s,u32 n) { (void)s;(void)n; }
void pal3_log_text(const char *s) { (void)s; }
const pal3_actor_asset_t *pal3_asset_find_actor_clip(const pal3_asset_bundle_t *a,u16 id,const char *name)
{ (void)a;(void)id;(void)name;return idle_clip.duration_ticks ? &idle_clip : 0; }
pal3_asset_result_t pal3_asset_bundle_load_actor_clip(pal3_asset_bundle_t *a,u16 id,const char *name)
{ (void)a;(void)id;(void)name;return PAL3_ASSET_OK; }
const pal3_actor_asset_t *pal3_asset_default_actor_clip(const pal3_asset_bundle_t *a,u16 id)
{ (void)a;(void)id;return &idle_clip; }
void pal3_asset_bundle_unload_actor_clip(pal3_asset_bundle_t *a,u16 id,const char *name)
{ (void)a;(void)id;(void)name; }

static void reset(unsigned mode)
{
    unsigned i;
    memset(&test_game,0,sizeof test_game); memset(&test_assets,0,sizeof test_assets);
    memset(roles,0,sizeof roles); memset(points,0,sizeof points); memset(&layer,0,sizeof layer);
    memset(&encounter,0,sizeof encounter);
    memset(&idle_clip,0,sizeof idle_clip);
    layer.width=layer.height=128; layer.step_x_q16=layer.step_z_q16=12*65536;
    for(i=0;i<128*128;++i) { cells[i].distance_to_border=100;cells[i].height=7; }
    test_assets.scene.nav_layers=&layer;test_assets.scene.nav_layer_count=1;
    test_assets.scene.nav_cells=cells;test_assets.scene.nav_cell_count=128*128;
    test_assets.scene.roles=roles;test_assets.scene.role_count=1;
    test_assets.scene.waypoints=points;test_assets.scene.waypoint_count=3;
    test_assets.scene.scn_strings="233\0J01\0";test_assets.scene.scn_strings_size=8;
    test_assets.scene.encounters=&encounter;test_assets.scene.encounter_count=1;
    roles[0].index=11;roles[0].flag_0x54=1;roles[0].path_mode=mode;
    roles[0].position_x_q16=600*65536;roles[0].position_z_q16=600*65536;
    roles[0].action_offset=4;roles[0].move_speed=80;
    test_game.player.world_x_q16=1400*65536;test_game.player.world_z_q16=1400*65536;
    test_game.player.world_y=7;
    encounter.role_id=11;encounter.monster_ids[0]=7350;encounter.can_respawn=1;
}
static void init(void) { pal3_game_init_npcs(&test_game,&test_assets); }
static void tick(unsigned count)
{ while(count--) pal3_update_npc(&test_game,&test_game.npcs[0],&test_assets); }

int main(void)
{
    pal3_npc_t *npc=&test_game.npcs[0];
    unsigned i;
    s32 x,z;
    reset(0);roles[0].position_x_q16=-4309840;roles[0].position_z_q16=-2381108;init();
    CHECK(test_game.npc_count==1 && npc->actor_id==233 && npc->visible);
    CHECK(npc->world_x_q16==-4309840 && npc->sce_proc_id==0);
    tick(1000);CHECK(npc->world_x_q16==-4309840 && !npc->moving);
    reset(3);roles[0].reserved=0x8000ffadu;init();
    CHECK(npc->world_y==-83 && npc->initial_hold_frozen);tick(1000);
    CHECK(npc->world_y==-83 && !npc->moving);
    reset(3);roles[0].reserved=0x80010099u;init();CHECK(npc->world_y==153 && !npc->initial_hold_frozen);
    reset(0);roles[0].waypoint_count=3;init();tick(1000);CHECK(npc->world_x_q16==600*65536);
    reset(0);roles[0].flags=3;roles[0].action_offset=4;init();
    CHECK(npc->ai_idle_enabled && pal3_action_name_equal(npc->action_name,"Z1"));
    npc->ai_seed=0;idle_clip.duration_ticks=7;tick(90);CHECK(!npc->action_active);
    tick(1);CHECK(npc->action_active && npc->action_duration_ticks==7 && pal3_action_name_equal(npc->action_name,"J01"));
    CHECK(npc->action_loop_count==1 && npc->world_x_q16==600*65536);
    reset(2);roles[0].waypoint_count=3;
    points[0].x_q16=600*65536;points[1].x_q16=660*65536;points[2].x_q16=720*65536;
    for(i=0;i<3;++i) { points[i].z_q16=600*65536;points[i].y_q16=999*65536; }
    init();tick(121);CHECK(!npc->moving && npc->ai_state==0 && npc->world_x_q16==600*65536);
    tick(1);CHECK(npc->ai_state==1 && !npc->moving);tick(3);CHECK(npc->world_x_q16>600*65536);
    tick(60);CHECK(npc->world_x_q16==720*65536 && npc->patrol_reverse && !npc->moving);
    CHECK(npc->world_y==7); /* authored path Y must not override NAV ground */
    for(i=0;i<200 && npc->world_x_q16==720*65536;++i) tick(1);
    CHECK(i>50 && npc->world_x_q16<720*65536);tick(60);
    CHECK(npc->world_x_q16==600*65536 && !npc->patrol_reverse && !npc->moving);
    /* Retail authored patrols can cross cells forbidden to free walkers. */
    for(i=0;i<128*128;++i) cells[i].distance_to_border=0;
    tick(200);CHECK(npc->world_x_q16==720*65536 && npc->world_y==7);
    reset(1);init();tick(20);CHECK(npc->moving && npc->waypoint_count==0);
    CHECK(npc->world_x_q16!=600*65536 || npc->world_z_q16!=600*65536);
    tick(223);CHECK(npc->ai_state==0 && !npc->moving);x=npc->world_x_q16;z=npc->world_z_q16;
    tick(200);CHECK(npc->world_x_q16==x && npc->world_z_q16==z);
    npc->visible=0;npc->ai_state=1;x=npc->ai_elapsed_ms;tick(20);CHECK(npc->ai_elapsed_ms==x);
    npc->visible=1;npc->script_moving=1;npc->moving=1;tick(20);CHECK(npc->moving && npc->ai_elapsed_ms==x);
    npc->script_moving=0;npc->action_active=1;tick(20);CHECK(npc->ai_elapsed_ms==x);
    reset(0);roles[0].flags=2;init();CHECK(npc->ai_is_enemy && npc->ai_radius==100);
    CHECK(npc->ai_walk_speed==50 && npc->ai_chase_speed==210 && npc->ai_can_wander);
    test_game.player.world_x_q16=600*65536;test_game.player.world_z_q16=800*65536;
    CHECK(pal3_npc_can_see(&test_game,&test_assets.scene,npc));tick(1);
    CHECK(npc->ai_state==1 && npc->moving && npc->world_z_q16>600*65536);
    CHECK(npc->world_z_q16<608*65536 && npc->movement_mode==0);
    npc->facing_z_q15=-32767;npc->facing_x_q15=0;npc->ai_state=0;
    CHECK(!pal3_npc_can_see(&test_game,&test_assets.scene,npc));
    test_game.player.world_z_q16=npc->world_z_q16+100*65536;
    CHECK(pal3_npc_can_see(&test_game,&test_assets.scene,npc));
    test_game.player.nav_layer=1;CHECK(!pal3_npc_can_see(&test_game,&test_assets.scene,npc));
    test_game.player.nav_layer=0;test_game.player.world_z_q16=850*65536;npc->facing_z_q15=32767;
    for(i=0;i<128;++i) cells[60*128+i].distance_to_border=0;
    CHECK(!pal3_npc_can_see(&test_game,&test_assets.scene,npc));
    /* Pursuit continues after LOS is lost, and uses a distinct NAV route. */
    cells[60*128+56].distance_to_border=100;npc->ai_state=1;
    CHECK(pal3_npc_route(npc,&test_assets.scene,600*65536,850*65536));
    CHECK(npc->ai_route_active && test_game.script_path_count==0);
    tick(500);CHECK(npc->world_z_q16>720*65536);
    /* Leave the leash: switch to home and walk back; no teleport. */
    npc->ai_radius=40;npc->world_x_q16=1100*65536;npc->world_z_q16=600*65536;
    test_game.player.world_x_q16=1400*65536;test_game.player.world_z_q16=600*65536;
    npc->ai_state=1;tick(1);CHECK(npc->ai_state==2 && npc->world_x_q16<1100*65536);
    CHECK(npc->world_x_q16>1097*65536);
    reset(0);roles[0].flags=2;init();
    test_game.player.world_x_q16=600*65536;test_game.player.world_z_q16=700*65536;
    test_game.field_effects_mask=PAL3_FIELD_REPEL;
    CHECK(!pal3_npc_can_see(&test_game,&test_assets.scene,npc));
    tick(1);CHECK(npc->ai_state!=1);
    test_game.field_effects_mask=0;tick(1);CHECK(npc->ai_state==1);
    z=npc->world_z_q16;test_game.field_effects_mask=PAL3_FIELD_REPEL;tick(1);
    CHECK(npc->ai_state==1 && npc->world_z_q16>z); /* no retroactive chase cancellation */
    reset(0);roles[0].flags=2;init();
    test_game.player.world_x_q16=600*65536;test_game.player.world_z_q16=700*65536;
    test_game.field_effects_mask=PAL3_FIELD_FLEE;tick(1);
    CHECK(npc->ai_state==3 && npc->moving && npc->world_z_q16<600*65536);
    test_game.field_effects_mask=0;z=npc->world_z_q16;tick(1);
    CHECK(npc->ai_state==1 && npc->world_z_q16>z);
    /* Existing pursuit retains its last destination when 6404 starts. */
    test_game.field_effects_mask=PAL3_FIELD_FLEE;
    test_game.player.world_x_q16=700*65536;test_game.player.world_z_q16=600*65536;
    x=npc->world_x_q16;z=npc->world_z_q16;tick(1);
    CHECK(npc->ai_state==1 && npc->world_x_q16==x && npc->world_z_q16>z);
    npc->ai_state=3;npc->world_x_q16=600*65536;npc->world_z_q16=200*65536;
    test_game.player.world_x_q16=600*65536;test_game.player.world_z_q16=800*65536;
    tick(1);CHECK(npc->ai_state==2 && npc->world_z_q16>200*65536);
    reset(1);init();test_game.npc_count=2;test_game.npcs[1]=*npc;
    test_game.npcs[1].world_z_q16+=48*65536;
    CHECK(!pal3_npc_move(&test_game,npc,&test_assets,600*65536,700*65536,80,0));
    CHECK(npc->world_z_q16==600*65536);
    npc->collision_disabled=1;pal3_npc_move(&test_game,npc,&test_assets,600*65536,700*65536,80,0);
    CHECK(npc->world_z_q16>600*65536);
    /* Q01/b's 44 authored IDs exclude the five dynamic main roles. */
    reset(0);test_assets.scene.role_count=44;
    for(i=1;i<44;++i) { roles[i]=roles[0];roles[i].index=11+i; }
    init();CHECK(test_game.npc_count==44);
    for(i=1;i<=5;++i) CHECK(pal3_game_role_set_active(&test_game,&test_assets,i,1)==0);
    CHECK(test_game.npc_count==49);
    for(i=0;i<44;++i) CHECK(test_game.npcs[i].source_role_index==11+i);
    /* Q08/hn01 assigns Chang Qing's callback before showing role 4. */
    reset(0);idle_clip.duration_ticks=1;init();
    CHECK(pal3_game_role_set_script(&test_game,&test_assets,4,1041)==0);
    CHECK(test_game.npc_count==2);
    CHECK(test_game.npcs[1].source_role_index==4 && test_game.npcs[1].actor_id==102);
    CHECK(test_game.npcs[1].sce_proc_id==1041 && !test_game.npcs[1].visible);
    CHECK(pal3_game_role_set_script(&test_game,&test_assets,4,1042)==0);
    CHECK(test_game.npc_count==2 && !test_game.npcs[1].visible);
    CHECK(pal3_game_role_set_active(&test_game,&test_assets,4,1)==0);
    CHECK(test_game.npcs[1].visible && test_game.npcs[1].sce_proc_id==1042);
    CHECK(pal3_game_role_set_script(&test_game,&test_assets,4,1043)==0);
    CHECK(test_game.npcs[1].visible && test_game.npcs[1].sce_proc_id==1043);
    CHECK(pal3_game_role_set_script(&test_game,&test_assets,12,1041)==-2);
    CHECK(test_game.npc_count==2);
    /* Authored retreat beyond NAV applies to player and NPC alike. */
    reset(0);init();test_game.player.visible=1;
    test_game.player.world_x_q16=126*12*65536;test_game.player.world_z_q16=0;
    CHECK(pal3_game_role_path_step(&test_game,&test_assets,-1,170,-27,1)<0);
    for(i=0;i<100;++i) {
        int result=pal3_game_role_path_out_step(&test_game,&test_assets,-1,170,-27,1);
        CHECK(result>=0);
        if(result) break;
        CHECK(test_game.player.visible);
    }
    CHECK(i<100 && !test_game.player.visible && !test_game.player.moving);
    CHECK(test_game.player.world_x_q16==127*12*65536);
    npc->world_x_q16=12*65536;npc->world_z_q16=0;
    for(i=0;i<100;++i) {
        int result=pal3_game_role_path_out_step(&test_game,&test_assets,11,-27,0,1);
        CHECK(result>=0);if(result) break;
    }
    CHECK(i<100 && !npc->visible);
    /* Only verified absent retail animations are harmless no-ops. */
    reset(0);init();npc->actor_id=0xb00a;
    CHECK(pal3_game_role_action_start(&test_game,&test_assets,11,"14",-2)==0);
    CHECK(pal3_game_role_action_start(&test_game,&test_assets,11,"99",1)<0);
    npc->actor_id=0xb006;
    CHECK(pal3_game_role_action_start(&test_game,&test_assets,11,"15",-2)==0);
    npc->actor_id=0xb00f;
    CHECK(pal3_game_role_action_start(&test_game,&test_assets,11,"15",1)==0);
    CHECK(pal3_game_role_action_start(&test_game,&test_assets,-1,"j10",-2)==0);
    CHECK(pal3_game_role_action_start(&test_game,&test_assets,-1,"j16",1)==0);
    CHECK(pal3_game_role_action_start(&test_game,&test_assets,-1,"j99",1)<0);
    printf("npc AI checks=%u\n",checks);return 0;
}
