/* Licensed, controlled five-party UI fixture. Native input is supplied by the
 * modeled H1 services; menu state and transactions run production functions. */
#include "bda_sdk.h"
#include "h1_platform.h"
#include "pal3_game_ui.h"
#include "pal3_memory.h"
#include "pal3_diagnostics.h"
#include "pal3_save.h"
#include "pal3_sword_menu.h"
#include "pal3_save_preview.h"
static pal3_asset_bundle_t assets;
static pal3_game_t game;
static pal3_platform_t platform;
static pal3_renderer_t renderer;
static pal3_sce_vm_t vm;
static pal3_audio_t audio;
static pal3_menu_t menu;
static pal3_input_state_t input;
static pal3_config_t config;
static pal3_render_metrics_t metrics;
volatile u32 pal3_game_menu_result,pal3_game_menu_state[29];
static u32 seen,saves,loads,closes,baseline,first_save_money,book_phases;
static u32 fixture_case=1u;
#define CHECK(c,n) do {if(!(c)){pal3_game_menu_result=(n);return(n);}}while(0)
static void state(void)
{
    u32 *s=(u32 *)pal3_game_menu_state;
    s[0]=menu.open;s[1]=menu.ui_tab;s[2]=menu.ui_focus;s[3]=menu.mode;
    s[4]=menu.ui_index;s[5]=menu.ui_category;s[6]=menu.ui_confirm;s[7]=menu.ui_slot;
    s[8]=menu.ui_system;s[9]=saves;s[10]=loads;s[11]=game.money;
    s[12]=pal3_game_inventory_count(&game,6201);s[13]=game.party_members[0].equipment_item_ids[0];
    s[14]=game.sword.purified_mask;s[15]=pal3_game_inventory_count(&game,6408);
    s[16]=pal3_sword_menu_view()->stage;s[17]=pal3_memory_current();s[18]=closes;
    s[19]=config.music_volume;s[20]=config.sfx_volume;s[21]=audio.music_volume;s[22]=audio.sfx_volume;
    s[23]=game.party_members[0].current_hp;s[24]=game.party_members[0].formation_slot;
    s[25]=game.party_members[0].ai_settings;
    s[26]=pal3_game_ui_book_phase();book_phases|=1u<<s[26];s[27]=book_phases;s[28]=menu.ui_detail;
}

int bda_main(void)
{
    u32 i,frame=0;int was_open=0;
    pal3_memory_reset();pal3_log_reset();
    CHECK(!pal3_platform_init(&platform),1);
    {
        int file=bda_fs_fopen_raw("A:\\UICASE.DAT","rb");
        if(bda_fs_file_is_valid(file)) {
            CHECK(bda_fs_read_raw(file,&fixture_case,4u)==4,36);(void)bda_fs_close_raw(file);
        }
    }
    CHECK(pal3_asset_bundle_load(&assets)==PAL3_ASSET_OK,2);
    CHECK(!pal3_renderer_init(&renderer,pal3_asset_max_actor_vertices(&assets)),3);
    CHECK(!pal3_game_init(&game,&assets),4);
    pal3_sce_vm_init(&vm,assets.script);pal3_audio_init(&audio);pal3_config_init(&config);pal3_menu_init(&menu);
    if(fixture_case==2u)CHECK(pal3_config_load(&config)==PAL3_CONFIG_OK,32);
    else CHECK(pal3_config_save(&config)==PAL3_CONFIG_OK,32);
    pal3_audio_set_volumes(&audio,config.music_volume,config.sfx_volume);
    CHECK(!pal3_game_team_set_mask(&game,31u),5);
    game.sword_enabled=game.justice_book_enabled=1u;game.money=12345u;game.inventory_count=0u;
    for(i=0u;i<5u;++i) {
        game.party_members[i].current_hp=pal3_game_party_attribute_effective(&game,&assets,(u8)i,0u)/2;
        game.party_members[i].current_mp=pal3_game_party_attribute_effective(&game,&assets,(u8)i,2u);
        game.party_members[i].formation_slot=(u8)i;
    }
    CHECK(!pal3_game_inventory_add(&game,6408,2),6);
    CHECK(!pal3_game_inventory_add(&game,83001,50),7);
    CHECK(!pal3_game_inventory_add(&game,82106,1),8);
    CHECK(!pal3_game_inventory_add(&game,6201,3),9);
    CHECK(!pal3_game_inventory_add(&game,6603,1),10);
    for(i=0u;i<assets.combat.actor_count;++i)
        if(assets.combat.actors[i].actor_id==701u || assets.combat.actors[i].actor_id==702u ||
           assets.combat.actors[i].actor_id==732u || assets.combat.actors[i].actor_id==7312u)
            game.justice_book_entries[i/16u]|=(u16)(1u<<(i%16u));
    for(i=0u;i<assets.combat.skill_count && game.party_members[0].skill_count<8u;++i) {
        const pal3_combat_skill_disk_t *s=&assets.combat.skills[i];
        if(s->usable_outside_combat && s->applicable_actors[0]) {
            u8 n=game.party_members[0].skill_count++;
            game.party_members[0].skill_ids[n]=s->skill_id;game.party_members[0].skill_levels[n]=1u;
        }
    }
    if(fixture_case==2u)CHECK(pal3_save_read_slot(7u,&assets,&game,&vm,&audio)==PAL3_SAVE_OK && game.money==12352u,37);
    pal3_input_init(&input);pal3_input_require_release(&input);
    (void)pal3_audio_play_music(&audio,"PI01",-1);
    pal3_renderer_render(&renderer,&assets,&game,&vm,0,&audio,0,&input,PAL3_ROTATE_CW,0,0,&metrics);
    if(fixture_case==4u){pal3_menu_open(&menu,&input);menu.mode=PAL3_MENU_MODE_CUTSCENE;}
    state();
    while(!h1pal3_is_closing() && frame<4000u) {
        pal3_menu_command_t command=PAL3_MENU_COMMAND_NONE;
        (void)pal3_platform_time_ms();
        pal3_input_poll(&input,PAL3_ROTATE_CW);pal3_input_use_native_navigation(&input);
        if(!menu.open && (input.pressed&PAL3_ACTION_MENU)) {
            pal3_menu_open(&menu,&input);
            input.pressed&=~PAL3_ACTION_MENU;
        }
        if(menu.open)command=pal3_game_ui_update(&menu,&game,&assets,&input,&config,&audio);
        if(command==PAL3_MENU_COMMAND_SAVE) {
            CHECK(pal3_save_write_slot(menu.ui_slot,&assets,&game,&vm,&audio)==PAL3_SAVE_OK,20);
            CHECK(pal3_game_ui_save_preview(menu.ui_slot,&game),31);
            ++saves;if(saves==1u){first_save_money=game.money;(void)pal3_game_money_add(&game,7);}
            pal3_menu_set_status(&menu,"OK");
        } else if(command==PAL3_MENU_COMMAND_LOAD) {
            CHECK(pal3_save_read_slot(menu.ui_slot,&assets,&game,&vm,&audio)==PAL3_SAVE_OK,21);
            pal3_game_ui_invalidate_backdrop();
            ++loads;
            CHECK(game.money==first_save_money+(menu.ui_slot==7u ? 7u:0u),22);
        } else if(command==PAL3_MENU_COMMAND_EDGE_AA)config.edge_aa^=1u;
        else if(command==PAL3_MENU_COMMAND_BILINEAR)config.bilinear_filter^=1u;
        if(menu.open) {
            seen|=1u<<menu.ui_tab;
            pal3_renderer_render(&renderer,&assets,&game,&vm,&menu,&audio,frame,&input,PAL3_ROTATE_CW,config.edge_aa,config.bilinear_filter,&metrics);
        } else if(was_open) {
            pal3_game_ui_release();menu.ui_active=0u;++closes;
            if(loads>=2u) {
                if(baseline)CHECK(pal3_memory_current()==baseline,23);
                else baseline=pal3_memory_current();
            }
            CHECK(pal3_config_load(&config)==PAL3_CONFIG_OK,24);
            pal3_renderer_render(&renderer,&assets,&game,&vm,0,&audio,frame,&input,PAL3_ROTATE_CW,0,0,&metrics);
        }
        was_open=menu.open;
        pal3_audio_pump(&audio);
        (void)pal3_platform_present(&platform,renderer.pixels,PAL3_ROTATE_CW);
        ++frame;state();
    }
    if(fixture_case==4u) {
        CHECK(frame<4000u && closes==1u && !saves && !loads,44);goto cleanup;
    }
    if(fixture_case==3u) {
        CHECK(frame<4000u && (seen&(1u<<6u)) && closes==1u && !saves && !loads,38);
        CHECK((book_phases&27u)==27u,39);goto cleanup;
    }
    if(fixture_case==2u) {
        pal3_save_preview_t preview;
        CHECK(frame<4000u && (seen&(1u<<7u)) && closes==1u && !saves && !loads,40);
        CHECK(pal3_save_preview_read(0u,&preview) && preview.money==12345u,41);
        CHECK(pal3_save_preview_read(7u,&preview) && preview.money==12352u,42);
        CHECK(config.music_volume==50u && config.sfx_volume==0u,43);goto cleanup;
    }
    CHECK(frame<4000u && seen==255u && saves==2u && loads==2u && closes>=4u,25);
    CHECK(game.sword.purified_mask&1u,26);
    CHECK(pal3_game_inventory_count(&game,6201)==2u,27);
    CHECK(config.music_volume<100u && config.sfx_volume==0u,28);
    CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK && game.money==first_save_money+7u,30);
    {
        pal3_save_preview_t preview;
        CHECK(pal3_save_preview_read(0u,&preview) && preview.money==first_save_money,33);
        CHECK(pal3_save_preview_read(7u,&preview) && preview.money==first_save_money+7u,34);
        CHECK((book_phases&31u)==31u,35);
    }
cleanup:
    pal3_sce_vm_shutdown(&vm);pal3_audio_shutdown(&audio);pal3_renderer_shutdown(&renderer);
    pal3_asset_bundle_unload(&assets);pal3_platform_shutdown(&platform);
    CHECK(!pal3_memory_current() && !pal3_memory_failed_allocations() && !pal3_memory_invalid_frees(),29);
    pal3_game_menu_result=0x600du;return 0;
}
