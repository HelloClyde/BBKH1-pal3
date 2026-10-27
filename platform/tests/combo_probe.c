/* Isolated real-resource battle fixture; never reads or writes a user save. */
#include "bda_sdk.h"
#include "h1_platform.h"
#include "pal3_asset.h"
#include "pal3_audio.h"
#include "pal3_combo.h"
#include "pal3_memory.h"
#include "pal3_performance.h"
#include "pal3_platform.h"
#include "pal3_renderer.h"
static pal3_asset_bundle_t assets;
static pal3_game_t game;
static pal3_platform_t platform;
static pal3_renderer_t renderer;
static pal3_sce_vm_t vm;
static pal3_audio_t audio;
static pal3_menu_t menu;
static pal3_input_state_t input;
static pal3_render_metrics_t metrics;
volatile u32 pal3_combo_probe_step, pal3_combo_probe_result;
volatile u32 pal3_combo_probe[10][9];
#define CHECK(c,n) do {if(!(c)){pal3_combo_probe_result=(n);return(n);}}while(0)

static void capture(u32 step)
{
    bda_gui_raw_event_t event;
    pal3_renderer_render(&renderer,&assets,&game,&vm,&menu,&audio,0,&input,
        PAL3_ROTATE_CW,0,0,&metrics);
    pal3_platform_present(&platform,pal3_renderer_pixels(&renderer),PAL3_ROTATE_CW);
    pal3_combo_probe_step=step;bda_gui_raw_event_fetch(&event);
}

int bda_main(void)
{
    u32 id,i,j,k;
    pal3_memory_reset();CHECK(!pal3_platform_init(&platform),1);
    CHECK(pal3_asset_bundle_load(&assets)==PAL3_ASSET_OK,2);
    CHECK(!pal3_renderer_init(&renderer,pal3_asset_max_actor_vertices(&assets)),3);
    CHECK(!pal3_game_init(&game,&assets),4);
    pal3_audio_init(&audio);pal3_menu_init(&menu);
    game.party_mask=31;
    for(id=501;id<=510;++id) {
        const pal3_combo_definition_t *r=pal3_combo_find(id);
        pal3_combat_t *c=&game.combat;
        u32 caster=99,duration,peak=0,frames=0;
        s32 before_hp[6],camera_x,camera_y,camera_z;
        for(i=0;i<PAL3_PARTY_MEMBER_CAPACITY;++i) {
            pal3_party_member_state_t *m=&game.party_members[i];
            m->current_hp=1000;m->current_sp=m->current_mp=100;
            m->persistent_status_mask=0;m->formation_slot=(u8)(i%6);
        }
        for(i=0;i<4 && r->actors[i];++i) {
            pal3_party_member_state_t *m=pal3_game_party_member(&game,r->actors[i]);
            CHECK(m,10+id);
            for(j=0;j<assets.combat.item_count;++j) {
                const pal3_game_item_disk_t *item=&assets.combat.items[j];
                if(item->item_type==11 && item->weapon_type==r->weapons[i]) {
                    m->equipment_item_ids[PAL3_EQUIPMENT_WEAPON]=item->item_id;break;
                }
            }
            CHECK(j<assets.combat.item_count,20+id);
        }
        game.combat_monster_ids[0]=7301;game.combat_monster_ids[1]=7301;
        for(i=2;i<6;++i)game.combat_monster_ids[i]=0;
        game.combat_pending=1;
        CHECK(!pal3_game_combat_begin(&game,&assets),30+id);
        for(i=0;i<c->ally_count;++i) {
            pal3_combatant_t *a=&c->allies[i];
            a->hp=a->max_hp=1000;a->sp=a->max_sp=a->mp=a->max_mp=100;
            a->alive=1;a->status_mask=0;a->attack=200;a->defense=10;
            a->casting=0;a->time_gauge=600;
            for(j=0;j<4 && r->actors[j];++j)if(a->actor_id==r->actors[j]) {
                u32 position=r->positions[j];
                if(!j)caster=i;
                a->slot=position?position-1u:j;
                if(position==7)a->slot=1u+(j-1u)%3u;
                if(position==8){static const u8 slots[3]={0,1,4};a->slot=slots[(j-1u)%3u];}
                if(j && r->states[j]>=0) {
                    a->status_mask=1u<<r->states[j];
                    if(r->states[j]==PAL3_COMBAT_STATE_POISON_ANY)
                        a->status_mask=1u<<PAL3_COMBAT_STATE_POISON_WATER;
                    if(r->states[j]==PAL3_COMBAT_STATE_DYING)a->hp=100;
                    if(r->states[j]==PAL3_COMBAT_STATE_DEATH){a->hp=0;a->alive=0;}
                }
            }
        }
        CHECK(caster<c->ally_count,40+id);
        for(i=0;i<c->enemy_count;++i) {
            c->enemies[i].hp=c->enemies[i].max_hp=100000;
            c->enemies[i].defense=10;before_hp[i]=c->enemies[i].hp;
        }
        camera_x=game.camera_eye_x_q16;camera_y=game.camera_eye_y_q16;camera_z=game.camera_eye_z_q16;
        c->phase=PAL3_COMBAT_PHASE_ALLY_ACTION;c->phase_ticks=0;c->acting_index=(u8)caster;
        c->ally_commands[caster]=r->trigger_skill?PAL3_COMBAT_COMMAND_SKILL:PAL3_COMBAT_COMMAND_ATTACK;
        c->ally_skill_ids[caster]=r->trigger_skill;c->ally_targets[caster]=1;
        pal3_game_combat_update(&game,&assets,&input);
        CHECK(c->combo_pending==1 && !c->presentation_error && c->event_id==id,50+id);
        duration=c->event_effect_ticks;CHECK(duration>=300 && duration<=3600,60+id);
        pal3_combo_probe[id-501][0]=duration;
        {
            char name[6]="cb000";
            name[2]=(char)('0'+id/100);name[3]=(char)('0'+id/10%10);name[4]=(char)('0'+id%10);
            CHECK(!pal3_audio_play_combo(&audio,name),170+id);
            pal3_combo_probe[id-501][8]=audio.combo.sample_count;
            CHECK(audio.combo.active && audio.combo.sample_count>=duration*11025u/30u,180+id);
        }
        capture((id-501)*3+1);
        for(k=0;c->combo_pending==1 && k<=3600;++k) {
            const pal3_performance_quad_t *quads;u32 count;
            CHECK(pal3_performance_frame(c->event_effect_age,&quads,&count)==1,70+id);
            if(count>peak)peak=count;++frames;
            for(i=0;i<c->enemy_count;++i)CHECK(c->enemies[i].hp==before_hp[i],80+id);
            if(k==duration/2)capture((id-501)*3+2);
            pal3_game_combat_update(&game,&assets,&input);
            (void)pal3_platform_time_ms();
            pal3_audio_pump(&audio);
            CHECK(!c->presentation_error,90+id);
        }
        CHECK(!c->combo_pending && !pal3_performance_current() && frames==duration,100+id);
        CHECK(game.camera_eye_x_q16==camera_x && game.camera_eye_y_q16==camera_y && game.camera_eye_z_q16==camera_z,110+id);
        CHECK(c->event_id==id && c->event_kind==PAL3_COMBAT_EVENT_ALLY_COMBO,120+id);
        if(r->range==3)CHECK(c->enemies[0].hp<before_hp[0] && c->enemies[1].hp<before_hp[1],130+id);
        if(r->range==2)CHECK(c->enemies[0].hp==before_hp[0] && c->enemies[1].hp<before_hp[1],140+id);
        if(r->range==1)CHECK(c->enemies[0].hp==before_hp[0] && c->enemies[1].hp==before_hp[1],150+id);
        pal3_combo_probe[id-501][1]=frames;pal3_combo_probe[id-501][2]=peak;
        pal3_combo_probe[id-501][3]=1;pal3_combo_probe[id-501][4]=1;
        pal3_combo_probe[id-501][5]=pal3_memory_current();
        pal3_combo_probe[id-501][6]=pal3_memory_high_water();
        pal3_combo_probe[id-501][7]=c->combo_target;
        capture((id-501)*3+3);
        {
            u32 drain_start=pal3_platform_time_ms();
            u32 drain_limit=pal3_combo_probe[id-501][8]*1000u/11025u+1000u;
            while(audio.combo.active && pal3_platform_time_ms()-drain_start<drain_limit)
                pal3_audio_pump(&audio);
        }
        CHECK(!audio.combo.active,190+id);
        CHECK(pal3_game_combat_end(&game,&assets)==PAL3_ASSET_OK,160+id);
    }
    pal3_performance_release();pal3_audio_shutdown(&audio);pal3_renderer_shutdown(&renderer);
    pal3_asset_bundle_unload(&assets);pal3_platform_shutdown(&platform);
    CHECK(!pal3_memory_current() && !pal3_memory_invalid_frees() && !pal3_memory_failed_allocations(),9);
    pal3_combo_probe_result=0x600d;return 0;
}
