/* Real-resource framing checks, isolated from the user's saves and device. */
#include "bda_sdk.h"
#include "h1_platform.h"
#include "pal3_combat_ui.h"
#include "pal3_memory.h"
#include "pal3_viewport.h"
static pal3_asset_bundle_t assets;
static pal3_game_t game;
static pal3_platform_t platform;
static pal3_renderer_t renderer;
static pal3_sce_vm_t vm;
static pal3_audio_t audio;
static pal3_menu_t menu;
static pal3_input_state_t input;
static pal3_render_metrics_t metrics;
volatile u32 pal3_camera_probe_step,pal3_camera_probe_result,pal3_camera_probe_checks;
volatile s32 pal3_camera_probe_cases[10][12];
#define CHECK(c,n) do { ++pal3_camera_probe_checks; if(!(c)){pal3_camera_probe_result=(n);return(n);} } while(0)

static int check_model(u16 model,const pal3_combatant_t *actor,int ally,s32 bounds[4])
{
    const pal3_actor_asset_t *clip=pal3_asset_find_actor_clip(&assets,model,ally?"Z04":"Z1");
    const pal3_combat_position_disk_t *pos=ally?assets.combat.formation->ally:assets.combat.formation->enemy;
    s32 lo[3]={32767,32767,32767},hi[3]={-32768,-32768,-32768};
    s32 fx=actor->facing_x_q15,fz=actor->facing_z_q15;
    u32 i,axis,slot,corner;
    CHECK(clip && clip->frames && clip->info,20);
    /* Extrema from every frame of the real mesh, checked with the production
     * projection rather than the camera fitting helper. */
    for(i=0;i<clip->info->frame_count*clip->info->vertex_count;++i) {
        const pal3_vec3_disk_t *v=&clip->frames[i];s32 p[3]={v->x,v->y,v->z};
        for(axis=0;axis<3u;++axis){if(p[axis]<lo[axis])lo[axis]=p[axis];if(p[axis]>hi[axis])hi[axis]=p[axis];}
    }
    slot=actor->slot; {
        pal3_combatant_t point={0};s32 x,y;
        for(corner=0;corner<8u;++corner) {
            s32 vx=corner&1u?hi[0]:lo[0],vy=corner&2u?hi[1]:lo[1],vz=corner&4u?hi[2]:lo[2];
            point.world_x_q16=((pos[slot].x_q16>>16)+(vx*fz+vz*fx)/32768)*65536;
            point.world_z_q16=((pos[slot].z_q16>>16)+(-vx*fx+vz*fz)/32768)*65536;
            point.world_y=(s16)vy;
            CHECK(pal3_game_combat_point(&game,&assets,&point,0,&x,&y),21);
            CHECK(x>=120 && x<=472 && y>=52 && y<=222,22);
            if(x<bounds[0])bounds[0]=x;if(x>bounds[2])bounds[2]=x;
            if(y<bounds[1])bounds[1]=y;if(y>bounds[3])bounds[3]=y;
        }
        point.world_x_q16=pos[slot].x_q16;point.world_z_q16=pos[slot].z_q16;point.world_y=0;
        {pal3_combatant_t headed=*actor;headed.model_actor_id=model;
         CHECK(pal3_game_combat_point(&game,&assets,&point,pal3_game_combat_head_height(&assets,&headed),&x,&y),23);}
        CHECK(x-12>=8 && x+11<480 && y-31>=24 && y<224,24);
    }
    return 0;
}

static void capture(u32 step)
{
    bda_gui_raw_event_t event;
    pal3_renderer_render(&renderer,&assets,&game,&vm,&menu,&audio,0,&input,PAL3_ROTATE_CW,0,0,&metrics);
    pal3_platform_present(&platform,pal3_renderer_pixels(&renderer),PAL3_ROTATE_CW);
    pal3_camera_probe_step=step;bda_gui_raw_event_fetch(&event);
}

int bda_main(void)
{
    static const u32 enemies[10][6]={
        {701,702,701,0,0,0},{701,701,701,701,701,701},
        {701,702,7370,7301,7368,7369},{731,0,0,0,0,0},
        {725,0,0,0,0,0},{738,0,0,0,0,0},
        {739,0,0,0,0,0},{731,731,731,731,731,731},
        {701,0,0,0,0,0},{701,0,0,0,0,0}};
    u32 c,i;pal3_combat_t *battle=&game.combat;
    pal3_memory_reset();CHECK(!pal3_platform_init(&platform),1);
    CHECK(pal3_asset_bundle_load(&assets)==PAL3_ASSET_OK,2);
    CHECK(!pal3_renderer_init(&renderer,pal3_asset_max_actor_vertices(&assets)),3);
    CHECK(!pal3_game_init(&game,&assets),4);pal3_audio_init(&audio);pal3_menu_init(&menu);
    for(c=0;c<10u;++c) {
        s32 bounds[4]={480,272,0,0},before_x=game.camera_eye_x_q16;
        s32 before_y=game.camera_eye_y_q16,before_z=game.camera_eye_z_q16;
        s32 focal,center_x,center_y;
        game.party_mask=c>=8u?1u:31u;
        for(i=0;i<5u;++i){game.party_members[i].current_hp=10000;game.party_members[i].attributes[0]=10000;
            game.party_members[i].formation_slot=(u8)((i+(c==9u?0u:c))%6u);game.party_members[i].ai_settings=0u;}
        for(i=0;i<6u;++i)game.combat_monster_ids[i]=enemies[c][i];
        game.combat_pending=1u;CHECK(!pal3_game_combat_begin(&game,&assets),5);
        CHECK(battle->ally_count==(c>=8u?1u:5u),6);
        CHECK(game.camera_eye_x_q16==-70*65536 && game.camera_eye_y_q16==337*65536 && game.camera_eye_z_q16==-534*65536,7);
        for(i=0;i<battle->ally_count;++i)CHECK(!check_model(battle->allies[i].model_actor_id,&battle->allies[i],1,bounds),8);
        for(i=0;i<battle->enemy_count;++i)CHECK(!check_model(battle->enemies[i].model_actor_id,&battle->enemies[i],0,bounds),9);
        if(c==5u)CHECK(!check_model(0xb000u+39u,&battle->enemies[0],0,bounds),10);
        if(c>=8u) {
            s32 px,feet,head;
            CHECK(pal3_game_combat_point(&game,&assets,&battle->allies[0],0,&px,&feet),25);
            CHECK(pal3_game_combat_point(&game,&assets,&battle->allies[0],pal3_game_combat_head_height(&assets,&battle->allies[0])-8,&px,&head),26);
            pal3_camera_probe_cases[c][10]=feet-head;
            /* At least 12% of the 272-line screen for a solo party member. */
            CHECK(feet-head>=32,27);
        }
        focal=pal3_camera_focal_length(assets.scene.info,&game);
        center_x=pal3_camera_center_x(&game);center_y=pal3_camera_center_y(assets.scene.info,&game);
        CHECK(focal>0 && focal<pal3_scene_focal_length(assets.scene.info),11);
        battle->combo_pending=1u;
        CHECK(pal3_camera_focal_length(assets.scene.info,&game)==pal3_scene_focal_length(assets.scene.info),12);
        CHECK(pal3_camera_center_x(&game)==240 && pal3_camera_center_y(assets.scene.info,&game)==assets.scene.info->screen_center_y,13);
        battle->combo_pending=0u;
        pal3_camera_probe_cases[c][0]=(s32)battle->ally_count;pal3_camera_probe_cases[c][1]=(s32)battle->enemy_count;
        pal3_camera_probe_cases[c][2]=focal;pal3_camera_probe_cases[c][3]=center_x;pal3_camera_probe_cases[c][4]=center_y;
        for(i=0;i<4u;++i)pal3_camera_probe_cases[c][5u+i]=bounds[i];
        battle->phase=PAL3_COMBAT_PHASE_COMMAND;battle->command_ally_index=0u;battle->selected_action=PAL3_COMBAT_ACTION_ATTACK;
        capture(c*3u+1u);
        battle->phase=PAL3_COMBAT_PHASE_ATTACK_TARGET;battle->selected_enemy=(u8)(battle->enemy_count-1u);
        capture(c*3u+2u);
        battle->phase=PAL3_COMBAT_PHASE_TIME;
        for(i=0;i<15u;++i){bda_memset(&input,0,sizeof(input));pal3_game_combat_update(&game,&assets,&input);}
        CHECK(pal3_camera_focal_length(assets.scene.info,&game)==focal && pal3_camera_center_x(&game)==center_x && pal3_camera_center_y(assets.scene.info,&game)==center_y,14);
        capture(c*3u+3u);
        pal3_camera_probe_cases[c][9]=(s32)pal3_memory_high_water();
        CHECK(pal3_game_combat_end(&game,&assets)==PAL3_ASSET_OK,15);
        CHECK(game.camera_eye_x_q16==before_x && game.camera_eye_y_q16==before_y && game.camera_eye_z_q16==before_z,16);
        CHECK(!pal3_camera_is_overview(&game),17);
    }
    pal3_renderer_shutdown(&renderer);pal3_audio_shutdown(&audio);pal3_asset_bundle_unload(&assets);pal3_platform_shutdown(&platform);
    CHECK(!pal3_memory_current() && !pal3_memory_invalid_frees() && !pal3_memory_failed_allocations(),18);
    pal3_camera_probe_result=0x600du;return 0;
}
