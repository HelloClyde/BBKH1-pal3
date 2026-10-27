/* Isolated scene injection. Uses production loader/init/renderer, never saves. */
#include "bda_sdk.h"
#include "h1_platform.h"
#include "pal3_asset.h"
#include "pal3_audio.h"
#include "pal3_memory.h"
#include "pal3_platform.h"
#include "pal3_renderer.h"
#include "pal3_game_ui.h"
static pal3_asset_bundle_t assets;
static pal3_game_t game;
static pal3_platform_t platform;
static pal3_renderer_t renderer;
static pal3_sce_vm_t vm;
static pal3_audio_t audio;
static pal3_menu_t menu;
static pal3_input_state_t input;
static pal3_render_metrics_t metrics;
volatile u32 pal3_npc_probe_step, pal3_npc_probe_result;
volatile u32 pal3_npc_probe[12][13];
volatile u32 pal3_field_item_probe[5];
static const char *const scenes[12][2]={
    {"Q13","q13"},{"Q09","c"},{"Q03","q03"},{"Q06","q06"},
    {"Q16","q16"},{"Q01","b"},{"Q11","n03"},
    {"Q13","q13a"},{"Q01","1n01d"},{"Q13","q13"},
    {"M17","9"},{"M17","7"}};
#define CHECK(c,n) do { if(!(c)){pal3_npc_probe_result=(n);return(n);} } while(0)
static u32 clips(void)
{
    u32 i,count=0;
    for(i=0;i<PAL3_ACTOR_CLIP_CACHE_CAPACITY;++i)if(assets.actor_clip_entries[i])++count;
    return count;
}
static int same(const char *a,const char *b)
{
    while(*a && *b){char x=*a++,y=*b++;if(x>='a'&&x<='z')x-=32;
        if(y>='a'&&y<='z')y-=32;if(x!=y)return 0;}
    return *a==*b;
}
static int catalog_has(u16 actor,const char *action)
{
    u32 i;
    for(i=0;i<assets.manifest.entry_count;++i) {
        const pal3_manifest_entry_disk_t *entry=&assets.manifest.entries[i];
        if(entry->kind==PAL3_MANIFEST_ENTRY_ACTOR && entry->actor_id==actor &&
            same(assets.manifest.strings+entry->action_offset,action))return 1;
    }
    return 0;
}
static const char *default_action(u16 id)
{
    if(id==101||id==102||id==104||id==105||id==107||id==109)return "J01";
    if(id==106)return "Z04";if(id==108)return "C01";if(id==110)return "J02";
    if(id==259)return "Z2";if(id==289)return "30";return "Z1";
}
static void render(void)
{
    pal3_renderer_render(&renderer,&assets,&game,&vm,&menu,&audio,0,&input,
        PAL3_ROTATE_CW,0,0,&metrics);
}
static u32 picture_hash(void)
{
    const u16 *pixels=pal3_renderer_pixels(&renderer);
    u32 x,y,hash=2166136261u;
    for(y=40;y<PAL3_LOGICAL_HEIGHT-40;++y)
        for(x=64;x<PAL3_LOGICAL_WIDTH-64;++x)
            hash=(hash^pixels[y*PAL3_LOGICAL_WIDTH+x])*16777619u;
    return hash;
}
static void capture(u32 row)
{
    bda_gui_raw_event_t event;
    render();pal3_platform_present(&platform,pal3_renderer_pixels(&renderer),PAL3_ROTATE_CW);
    pal3_npc_probe_step=row+1;bda_gui_raw_event_fetch(&event);
}
int bda_main(void)
{
    u32 row,i,j,first_memory=0,first_clips=0;
    pal3_memory_reset();CHECK(!pal3_platform_init(&platform),1);
    CHECK(pal3_asset_bundle_load(&assets)==PAL3_ASSET_OK,2);
    CHECK(!pal3_renderer_init(&renderer,pal3_asset_max_actor_vertices(&assets)),3);
    CHECK(!pal3_game_init(&game,&assets),4);
    pal3_audio_init(&audio);pal3_menu_init(&menu);
    for(row=0;row<12;++row) {
        pal3_renderer_release_map_cache(&renderer);
        CHECK(pal3_asset_bundle_switch_scene(&assets,scenes[row][0],scenes[row][1])==PAL3_ASSET_OK,100+row);
        pal3_asset_bundle_collect_scripts(&assets,0);
        pal3_game_scene_changed(&game,&assets);
        pal3_npc_probe[row][0]=assets.scene.role_count;
        pal3_npc_probe[row][1]=game.npc_count;
        pal3_npc_probe[row][3]=clips();pal3_npc_probe[row][5]=pal3_memory_current();
        CHECK(game.npc_count==assets.scene.role_count,120+row);
        for(i=0;i<assets.scene.role_count;++i) {
            const pal3_scn_role_disk_t *source=&assets.scene.roles[i];
            pal3_npc_t *npc=0;
            for(j=0;j<game.npc_count;++j)if(game.npcs[j].source_role_index==source->index){npc=&game.npcs[j];break;}
            CHECK(npc && npc->actor_id,140+row);
            CHECK(npc->world_x_q16==source->position_x_q16 && npc->world_z_q16==source->position_z_q16,160+row);
            CHECK(npc->visible==(source->flag_0x54!=0),180+row);
            CHECK(PAL3_SCN_ROLE_HAS_HOLD_METADATA(source),200+row);
            if(npc->visible) {
                ++pal3_npc_probe[row][2];
                CHECK(pal3_asset_default_actor_clip(&assets,npc->actor_id),220+row);
                CHECK(!npc->action_name[0] || pal3_asset_find_actor_clip(&assets,npc->actor_id,npc->action_name),240+row);
            }
            if(source->path_mode==3u) {
                CHECK(npc->world_y==PAL3_SCN_ROLE_FIXED_Y(source),260+row);
                CHECK(npc->initial_hold_frozen==!PAL3_SCN_ROLE_HOLD_ANIMATED(source),280+row);
                if(npc->world_y)++pal3_npc_probe[row][8];
                if(npc->initial_hold_frozen)++pal3_npc_probe[row][9];
            }
            /* Stress all authored roles, including currently hidden ones.
             * Load only actual catalog members; optional nonexistent motions
             * are audited separately, never suppressed after an I/O failure. */
            {
                const char *actions[3]={default_action(npc->actor_id),npc->action_name,
                    pal3_game_actor_movement_action(npc->actor_id,0)};
                u32 a;
                for(a=0;a<3;++a)if(catalog_has(npc->actor_id,actions[a]))
                    CHECK(pal3_asset_bundle_load_actor_clip(&assets,npc->actor_id,actions[a])==PAL3_ASSET_OK,300+row);
            }
        }
        pal3_npc_probe[row][4]=clips();pal3_npc_probe[row][6]=pal3_memory_current();
        pal3_npc_probe[row][7]=pal3_memory_high_water();
        if(row==0){first_memory=pal3_memory_current();first_clips=clips();}
        if(row==9)CHECK(pal3_memory_current()==first_memory && clips()==first_clips,319);
        if(row==0 || row==1)CHECK(pal3_npc_probe[row][3]>64u,320+row);
        if(row==5) {
            CHECK(game.npc_count==44,330);
            for(i=1;i<=5;++i)CHECK(!pal3_game_role_set_active(&game,&assets,(s32)i,1),331+i);
            CHECK(game.npc_count==49,337);
        }
        pal3_npc_probe[row][12]=game.npc_count;
        /* Check a real authored role after slot eight changes scene pixels.
         * Camera follows its original position; no NPC is relocated. */
        game.player.visible=0;
        for(i=assets.scene.role_count;i>8;--i) {
            pal3_npc_t *npc=&game.npcs[i-1];u32 visible_hash;
            if(!npc->visible)continue;
            game.player.world_x_q16=npc->world_x_q16;game.player.world_z_q16=npc->world_z_q16;
            game.player.world_y=npc->world_y;pal3_game_camera_default(&game);
            render();visible_hash=picture_hash();npc->visible=0;render();
            npc->visible=1;
            if(picture_hash()!=visible_hash){pal3_npc_probe[row][10]=npc->source_role_index;
                pal3_npc_probe[row][11]=1;break;}
        }
        if(row<6)CHECK(pal3_npc_probe[row][11],340+row);
        capture(row);
        {
            pal3_config_t settings;u32 before=pal3_memory_current();
            pal3_config_init(&settings);pal3_menu_init(&menu);pal3_menu_open(&menu,0);
            (void)pal3_game_ui_update(&menu,&game,&assets,&input,&settings,&audio);
            render();
            /* Live book + idle model stress uses the same production UI
             * resources, on top of every fully loaded authored NPC set. */
            {
                u8 unlocked=game.justice_book_enabled;
                game.justice_book_enabled=1u;menu.ui_tab=6u;
                for(i=0u;i<assets.combat.actor_count;++i)
                    if(assets.combat.actors[i].actor_id==739u){menu.justice_selected=(u8)i;break;}
                render();game.justice_book_enabled=unlocked;
            }
            pal3_game_ui_release();pal3_menu_close(&menu);menu.ui_active=0u;
            CHECK(pal3_memory_current()==before,380+row);
            CHECK(!pal3_memory_failed_allocations(),400+row);
        }
    }
    pal3_renderer_release_map_cache(&renderer);
    CHECK(pal3_asset_bundle_switch_scene(&assets,"M01","1")==PAL3_ASSET_OK,370);
    pal3_asset_bundle_collect_scripts(&assets,0);pal3_game_scene_changed(&game,&assets);
    for(i=0;i<game.npc_count;++i)if(game.npcs[i].visible && game.npcs[i].ai_is_enemy)break;
    CHECK(i<game.npc_count,371);
    game.player.world_x_q16=game.npcs[i].world_x_q16;
    game.player.world_z_q16=game.npcs[i].world_z_q16;
    game.player.world_y=game.npcs[i].world_y;pal3_game_camera_default(&game);
    capture(12);first_memory=picture_hash();
    for(i=6402;i<=6406;++i) {
        CHECK(!pal3_game_inventory_add(&game,i,1),372);
        CHECK(pal3_game_item_use_outside(&game,&assets,i,0)==PAL3_OUTSIDE_ITEM_OK,373);
        CHECK(!pal3_game_inventory_count(&game,i),374);
    }
    CHECK(game.field_effects_mask==31 && game.field_effects_ms==60000 && game.encounter_lure_ms==60000,375);
    capture(13);CHECK(picture_hash()!=first_memory,376);
    pal3_field_item_probe[0]=game.field_effects_mask;
    pal3_field_item_probe[1]=game.field_effects_ms;
    pal3_field_item_probe[2]=game.encounter_lure_ms;
    pal3_field_item_probe[3]=1;
    for(i=0;i<1819;++i)pal3_game_field_effects_tick(&game);
    CHECK(!game.field_effects_mask && !game.field_effects_ms && !game.encounter_lure_ms,377);
    pal3_field_item_probe[4]=1;
    pal3_audio_shutdown(&audio);pal3_renderer_shutdown(&renderer);
    pal3_asset_bundle_unload(&assets);pal3_platform_shutdown(&platform);
    CHECK(!pal3_memory_current() && !pal3_memory_invalid_frees() && !pal3_memory_failed_allocations(),360);
    pal3_npc_probe_result=0x600d;return 0;
}
