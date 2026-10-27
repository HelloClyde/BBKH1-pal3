/* Real battle updates with isolated fixture state; never opens user saves. */
#include "bda_sdk.h"
#include "h1_platform.h"
#include "pal3_combat_ui.h"
#include "pal3_memory.h"
static pal3_asset_bundle_t assets;
static pal3_game_t game;
static pal3_platform_t platform;
static pal3_renderer_t renderer;
static pal3_sce_vm_t vm;
static pal3_audio_t audio;
static pal3_menu_t menu;
static pal3_input_state_t input;
static pal3_render_metrics_t metrics;
volatile u32 pal3_battle_probe_step,pal3_battle_probe_result,pal3_battle_probe_checks;
volatile u32 pal3_battle_probe_state[16];
#define CHECK(c,n) do{++pal3_battle_probe_checks;if(!(c)){pal3_battle_probe_result=(n);return(n);}}while(0)
static void capture(u32 step)
{
    bda_gui_raw_event_t event;
    pal3_renderer_render(&renderer,&assets,&game,&vm,&menu,&audio,0,&input,PAL3_ROTATE_CW,0,0,&metrics);
    pal3_platform_present(&platform,pal3_renderer_pixels(&renderer),PAL3_ROTATE_CW);
    pal3_battle_probe_state[0]=game.combat.phase;pal3_battle_probe_state[1]=game.combat.selected_action;
    pal3_battle_probe_state[2]=game.combat.ui_category;pal3_battle_probe_state[3]=game.combat.selected_skill;
    pal3_battle_probe_state[4]=game.combat.selected_item;pal3_battle_probe_state[5]=game.combat.selected_enemy;
    pal3_battle_probe_state[6]=game.combat.selected_ally;pal3_battle_probe_state[7]=game.combat.result_page;
    pal3_battle_probe_state[8]=game.combat.allies[0].hp;pal3_battle_probe_state[9]=game.combat.allies[0].sp;
    pal3_battle_probe_state[10]=game.combat.allies[0].mp;pal3_battle_probe_state[11]=pal3_memory_current();
    pal3_battle_probe_state[12]=game.combat.ally_commands[0];pal3_battle_probe_state[13]=game.combat.ally_targets[0];
    pal3_battle_probe_step=step;bda_gui_raw_event_fetch(&event);
}
static void press(u32 action)
{bda_memset(&input,0,sizeof(input));input.pressed=input.held=action;pal3_game_combat_update(&game,&assets,&input);input.pressed=input.held=0u;}
static void tap(s32 x,s32 y)
{bda_memset(&input,0,sizeof(input));input.pointer_x=(u16)x;input.pointer_y=(u16)y;input.pointer_down=1u;pal3_game_combat_update(&game,&assets,&input);input.pointer_down=0u;pal3_game_combat_update(&game,&assets,&input);}
static void open_command(u8 action)
{pal3_combat_t *c=&game.combat;c->phase=PAL3_COMBAT_PHASE_COMMAND;c->command_ally_index=0u;c->selected_action=action;c->ui_phase=0u;c->ui_detail=0u;c->ui_touch_latched=0u;c->combo_pending=0u;c->event_ticks=c->event_effect_ticks=0u;}
int bda_main(void)
{
    u32 i,j,count,item_id=0u,spell_index=0u,old_count;u16 rows[PAL3_COMBAT_ITEM_OPTION_CAPACITY];s32 before_hp,x,y;
    pal3_combat_t *c=&game.combat;
    pal3_memory_reset();CHECK(!pal3_platform_init(&platform),1);
    CHECK(pal3_asset_bundle_load(&assets)==PAL3_ASSET_OK,2);
    CHECK(!pal3_renderer_init(&renderer,pal3_asset_max_actor_vertices(&assets)),3);
    CHECK(!pal3_game_init(&game,&assets),4);pal3_audio_init(&audio);pal3_menu_init(&menu);
    game.party_mask=31u;game.sword_enabled=game.sword_skill_enabled=1u;game.sword.charge=200u;
    game.party_members[0].equipment_item_ids[0]=6603u;
    if(assets.combat.level_count>1u)game.party_members[0].experience=assets.combat.level_experience[1]-1u;
    for(i=0;i<5u;++i){pal3_party_member_state_t *p=&game.party_members[i];
        p->current_hp=p->attributes[0]=10000;p->current_sp=p->attributes[1]=999;p->current_mp=p->attributes[2]=999;
        p->skill_count=0u;p->ai_settings=0u;
        for(j=0;j<assets.combat.skill_count && p->skill_count<60u;++j){const pal3_combat_skill_disk_t *s=&assets.combat.skills[j];
            if((s->skill_id>=301u && s->skill_id<=333u) || (s->skill_type==0u && s->applicable_actors[i])){
                p->skill_ids[p->skill_count]=s->skill_id;p->skill_levels[p->skill_count]=s->skill_id==301u && i==0u?1u:2u;
                if(s->skill_id==301u && i==0u && s->times_before_level_up[1])p->skill_usage_counts[p->skill_count]=s->times_before_level_up[1]-1u;
                ++p->skill_count;
            }
        }
    }
    for(i=0;i<assets.combat.item_count;++i){const pal3_game_item_disk_t *obj=&assets.combat.items[i];
        if(obj->item_type<=3u && (obj->place_of_use==1u || obj->place_of_use==3u)){CHECK(!pal3_game_inventory_add(&game,obj->item_id,9u),5);if(!item_id && obj->item_type==1u && obj->attribute_impact_values[0]>0)item_id=obj->item_id;}
    }
    game.combat_monster_ids[0]=701u;game.combat_monster_ids[1]=702u;game.combat_monster_ids[2]=701u;
    game.combat_pending=1u;
    CHECK(!pal3_game_combat_begin(&game,&assets),6);CHECK(c->ally_count==5u && c->enemy_count==3u,7);
    for(i=0;i<c->enemy_count;++i){c->enemies[i].hp=c->enemies[i].max_hp=100000;c->enemies[i].defense=1;}
    c->phase=PAL3_COMBAT_PHASE_TIME;capture(1u);
    for(i=0;i<c->ally_count;++i)c->allies[i].time_gauge=0u;
    for(i=0;i<c->enemy_count;++i)c->enemies[i].time_gauge=0u;
    for(i=0;i<5u;++i)press(0u);CHECK(c->allies[0].time_gauge>0u,107);capture(38u);
    open_command(PAL3_COMBAT_ACTION_ATTACK);capture(2u);
    press(PAL3_ACTION_UP);CHECK(c->selected_action==PAL3_COMBAT_ACTION_TECHNIQUE,8);press(PAL3_ACTION_DOWN);CHECK(c->selected_action==PAL3_COMBAT_ACTION_ATTACK,9);
    open_command(PAL3_COMBAT_ACTION_MAGIC);press(PAL3_ACTION_CONFIRM);CHECK(c->phase==PAL3_COMBAT_PHASE_SKILL_SELECT,10);
    press(0u);capture(3u);
    c->allies[0].mp=0;c->allies[0].sp=0;CHECK(!pal3_game_combat_ui_available(&game,&assets,c->selected_skill,0),108);
    capture(33u);press(PAL3_ACTION_CONFIRM);CHECK(c->phase==PAL3_COMBAT_PHASE_SKILL_SELECT,109);c->allies[0].sp=c->allies[0].mp=999;
    for(i=1u;i<6u;++i){press(PAL3_ACTION_RIGHT);CHECK(c->ui_category==i,11+i);CHECK(pal3_game_combat_ui_options(&game,&assets,rows,PAL3_COMBAT_ITEM_OPTION_CAPACITY)>0u,20+i);capture(3u+i);}
    for(i=0;i<6u;++i)press(PAL3_ACTION_DOWN);capture(9u);
    press(PAL3_ACTION_MENU);press(PAL3_ACTION_DOWN);CHECK(c->ui_detail && c->ui_detail_line==1u,30);capture(10u);press(PAL3_ACTION_CANCEL);CHECK(!c->ui_detail && c->phase==PAL3_COMBAT_PHASE_SKILL_SELECT,31);
    press(PAL3_ACTION_CANCEL);CHECK(c->phase==PAL3_COMBAT_PHASE_COMMAND,32);
    open_command(PAL3_COMBAT_ACTION_TECHNIQUE);press(PAL3_ACTION_CONFIRM);press(0u);capture(11u);press(PAL3_ACTION_RIGHT);capture(12u);
    CHECK(c->ui_category==1u && pal3_game_combat_ui_options(&game,&assets,rows,PAL3_COMBAT_ITEM_OPTION_CAPACITY)==1u,33);
    open_command(PAL3_COMBAT_ACTION_ITEM);press(PAL3_ACTION_CONFIRM);press(0u);capture(13u);
    press(PAL3_ACTION_RIGHT);capture(14u);press(PAL3_ACTION_RIGHT);capture(15u);CHECK(c->ui_category==2u,34);
    open_command(PAL3_COMBAT_ACTION_MAGIC);press(PAL3_ACTION_CONFIRM);press(0u);
    for(i=0;i<c->skill_option_count;++i)if(c->skill_option_ids[i]==301u){spell_index=i;break;}
    c->selected_skill=(u8)spell_index;c->ui_category=0u;
    press(PAL3_ACTION_CONFIRM);CHECK(c->phase==PAL3_COMBAT_PHASE_SKILL_ENEMY_TARGET,35);capture(16u);
    press(PAL3_ACTION_RIGHT);CHECK(c->selected_enemy==1u,136);press(PAL3_ACTION_LEFT);
    CHECK(pal3_game_combat_point(&game,&assets,&c->enemies[0],0,&x,&y),36);
    pal3_battle_probe_state[14]=(u32)x;pal3_battle_probe_state[15]=(u32)y;tap(x,y);
    capture(161u);CHECK(c->ally_commands[0]==PAL3_COMBAT_COMMAND_SKILL && c->ally_targets[0]==0u,37);
    c->phase=PAL3_COMBAT_PHASE_ALLY_ACTION;c->acting_index=0u;c->phase_ticks=0u;c->allies[0].casting=0u;c->allies[0].cast_ticks=0u;
    press(0u);CHECK(c->ui_spell_experience[0][0]==1u,137);
    open_command(PAL3_COMBAT_ACTION_ITEM);press(PAL3_ACTION_CONFIRM);press(0u);
    for(i=0;i<c->item_option_count;++i)if(c->item_option_ids[i]==item_id)break;
    CHECK(i<c->item_option_count,38);c->selected_item=(u16)i;c->ui_category=0u;c->allies[0].hp=100;
    press(PAL3_ACTION_CONFIRM);CHECK(c->phase==PAL3_COMBAT_PHASE_ITEM_TARGET,39);capture(17u);
    old_count=pal3_game_inventory_count(&game,item_id);before_hp=c->allies[0].hp;tap(25,248);
    CHECK(c->ally_commands[0]==PAL3_COMBAT_COMMAND_ITEM,40);
    c->phase=PAL3_COMBAT_PHASE_ALLY_ACTION;c->acting_index=0u;c->phase_ticks=0u;press(0u);
    CHECK(c->allies[0].hp>before_hp && pal3_game_inventory_count(&game,item_id)==old_count-1u,41);
    open_command(PAL3_COMBAT_ACTION_ITEM);press(PAL3_ACTION_CONFIRM);press(0u);
    for(i=0;i<c->item_option_count;++i){const pal3_game_item_disk_t *p=pal3_asset_find_game_item(&assets,c->item_option_ids[i]);if(p && p->target_range==3u && p->item_type==2u)break;}
    CHECK(i<c->item_option_count,138);c->selected_item=(u16)i;c->ui_category=1u;old_count=pal3_game_inventory_count(&game,c->item_option_ids[i]);
    press(PAL3_ACTION_CONFIRM);CHECK(c->phase==PAL3_COMBAT_PHASE_ITEM_ENEMY_TARGET,139);capture(34u);press(PAL3_ACTION_CANCEL);CHECK(c->phase==PAL3_COMBAT_PHASE_ITEM_SELECT && pal3_game_inventory_count(&game,c->item_option_ids[c->selected_item])==old_count,140);
    open_command(PAL3_COMBAT_ACTION_ITEM);press(PAL3_ACTION_CONFIRM);press(0u);
    for(i=0;i<c->item_option_count;++i)if(c->item_option_ids[i]==item_id)break;
    c->selected_item=(u16)i;c->ui_category=0u;c->allies[1].alive=0u;c->allies[1].hp=0;press(PAL3_ACTION_CONFIRM);
    old_count=pal3_game_inventory_count(&game,item_id);tap(120,248);CHECK(c->phase==PAL3_COMBAT_PHASE_ITEM_TARGET && pal3_game_inventory_count(&game,item_id)==old_count,141);capture(35u);
    press(PAL3_ACTION_CANCEL);open_command(PAL3_COMBAT_ACTION_ITEM);press(PAL3_ACTION_CONFIRM);press(0u);
    for(i=0;i<c->item_option_count;++i){const pal3_game_item_disk_t *p=pal3_asset_find_game_item(&assets,c->item_option_ids[i]);if(p && (p->combat_state_impact_types[PAL3_COMBAT_STATE_DEATH]==2u || p->combat_state_impact_values[PAL3_COMBAT_STATE_DEATH]==2) && p->target_range==1u)break;}
    CHECK(i<c->item_option_count,142);c->selected_item=(u16)i;c->ui_category=0u;press(PAL3_ACTION_CONFIRM);tap(120,248);
    c->phase=PAL3_COMBAT_PHASE_ALLY_ACTION;c->acting_index=0u;c->phase_ticks=0u;press(0u);CHECK(c->allies[1].alive && c->allies[1].hp>0,144);capture(36u);
    open_command(PAL3_COMBAT_ACTION_MAGIC);press(PAL3_ACTION_CONFIRM);press(0u);
    for(i=0;i<c->skill_option_count;++i){const pal3_combat_skill_disk_t *s=pal3_asset_find_combat_skill(&assets,c->skill_option_ids[i]);if(s && s->target_range==2u){c->selected_skill=(u8)i;break;}}
    for(j=0;j<6u;++j){u32 k,n;c->ui_category=(u8)j;n=pal3_game_combat_ui_options(&game,&assets,rows,PAL3_COMBAT_ITEM_OPTION_CAPACITY);for(k=0;k<n;++k)if(rows[k]==i)break;if(k<n)break;}
    CHECK(i<c->skill_option_count,145);press(PAL3_ACTION_CONFIRM);
    CHECK(c->phase==PAL3_COMBAT_PHASE_SKILL_TARGET,146);{int enemy;CHECK(pal3_game_combat_ui_target_mask(&game,&assets,&enemy)==31u && !enemy,147);}capture(37u);press(PAL3_ACTION_CANCEL);
    open_command(PAL3_COMBAT_ACTION_LINEUP);press(PAL3_ACTION_CONFIRM);CHECK(c->phase==PAL3_COMBAT_PHASE_LINEUP_SELECT,42);capture(18u);
    {u16 slot=c->allies[0].slot;u32 target=(slot+1u)%5u;const s16 *rect=pal3_battle_formation_rects[target];press(PAL3_ACTION_CONFIRM);tap(PAL3_BATTLE_TOOL_X+PAL3_BATTLE_SCALE(rect[0]+20),PAL3_BATTLE_TOOL_Y+PAL3_BATTLE_SCALE(rect[1]+19));CHECK(c->allies[0].slot==target,43);}
    capture(19u);open_command(PAL3_COMBAT_ACTION_AI);press(PAL3_ACTION_CONFIRM);CHECK(c->phase==PAL3_COMBAT_PHASE_AI_CONFIG,44);capture(20u);
    {const s16 *rect=pal3_battle_ai_rects[1];tap(PAL3_BATTLE_TOOL_X+PAL3_BATTLE_SCALE(rect[0]+20),PAL3_BATTLE_TOOL_Y+PAL3_BATTLE_SCALE(rect[1]+12));CHECK(c->ai_settings[0]&PAL3_COMBAT_AI_CONTROL,45);}
    {const s16 *rect=pal3_battle_ai_rects[7];tap(PAL3_BATTLE_TOOL_X+PAL3_BATTLE_SCALE(rect[0]+20),PAL3_BATTLE_TOOL_Y+PAL3_BATTLE_SCALE(rect[1]+12));CHECK(game.party_members[0].ai_settings&PAL3_COMBAT_AI_CONTROL,46);}
    open_command(PAL3_COMBAT_ACTION_LINEUP);press(PAL3_ACTION_CONFIRM);press(PAL3_ACTION_CONFIRM);
    {const s16 *rect=pal3_battle_formation_rects[5];tap(PAL3_BATTLE_TOOL_X+PAL3_BATTLE_SCALE(rect[0]+20),PAL3_BATTLE_TOOL_Y+PAL3_BATTLE_SCALE(rect[1]+19));CHECK(c->allies[0].slot==5u,143);}
    open_command(PAL3_COMBAT_ACTION_PROTECT);for(i=0;i<c->ally_count;++i)if(c->allies[i].slot==5u)c->command_ally_index=(u8)i;
    press(PAL3_ACTION_CONFIRM);CHECK(c->phase==PAL3_COMBAT_PHASE_PROTECT_SELECT,47);capture(21u);press(PAL3_ACTION_CONFIRM);CHECK(c->allies[c->command_ally_index].protect_target!=255u,48);
    for(i=0;i<c->enemy_count;++i){c->enemies[i].alive=0u;c->enemies[i].hp=0;}
    open_command(PAL3_COMBAT_ACTION_DEFEND);press(PAL3_ACTION_CONFIRM);c->phase_ticks=0u;press(0u);
    for(i=0;i<100u && c->phase!=PAL3_COMBAT_PHASE_VICTORY;++i)press(0u);
    CHECK(c->phase==PAL3_COMBAT_PHASE_VICTORY,49);c->phase_ticks=0u;capture(22u);
    {pal3_party_member_state_t preview;u32 experience=game.party_members[0].experience;u8 level=game.party_members[0].level;
        for(i=0;i<3u;++i)CHECK(pal3_game_combat_result_preview(&game,&assets,0u,&preview),148);
        CHECK(game.party_members[0].experience==experience && game.party_members[0].level==level && preview.level>level,149);}
    count=c->result_page_count;
    for(i=1u;i<count;++i){press(PAL3_ACTION_DOWN);capture(22u+i);}
    c->phase=PAL3_COMBAT_PHASE_DEFEAT;c->phase_ticks=15u;capture(30u);
    c->phase=PAL3_COMBAT_PHASE_FLEE;c->flee_succeeded=0u;capture(31u);
    c->phase=PAL3_COMBAT_PHASE_FLEE;c->flee_succeeded=1u;capture(32u);
    {pal3_party_member_state_t expected;CHECK(pal3_game_combat_result_preview(&game,&assets,0u,&expected),150);c->result=PAL3_COMBAT_RESULT_WIN;
        CHECK(pal3_game_combat_end(&game,&assets)==PAL3_ASSET_OK,151);
        CHECK(game.party_members[0].experience==expected.experience && game.party_members[0].level==expected.level && game.party_members[0].current_hp==expected.current_hp,152);}
    pal3_renderer_shutdown(&renderer);pal3_audio_shutdown(&audio);pal3_asset_bundle_unload(&assets);pal3_platform_shutdown(&platform);
    CHECK(pal3_memory_current()==0u,50);
    pal3_battle_probe_result=0x600du;return 0;
}
