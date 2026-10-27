#include <stdio.h>
#include <string.h>
#include "bda_sdk.h"
#include "pal3_asset.h"
#include "pal3_game.h"
#include "pal3_menu.h"
#include "pal3_combo_camera.h"
#include "pal3_performance.h"

static pal3_game_t game;
static pal3_asset_bundle_t assets;
static pal3_game_item_disk_t items[PAL3_INVENTORY_CAPACITY];
static pal3_combat_skill_disk_t skills[PAL3_LEARNED_SKILL_CAPACITY + 1];
static unsigned checks;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
void *bda_memset(void *p, int v, bda_size_t n) { return memset(p,v,n); }
void *bda_memcpy(void *p, const void *q, bda_size_t n) { return memcpy(p,q,n); }
void pal3_log_text(const char *s) { (void)s; }
void pal3_log_u32(const char *s, u32 n) { (void)s; (void)n; }
void pal3_log_flush(void) {}
/* This harness intentionally uses a legacy resource set without performances. */
u32 pal3_performance_duration(const pal3_asset_bundle_t *a,u16 id)
{ (void)a;(void)id;return 0; }
int pal3_performance_prepare(pal3_asset_bundle_t *a,u16 id)
{ (void)a;(void)id;return 0; }
void pal3_performance_release(void) {}
int pal3_performance_frame(u32 age,const pal3_performance_quad_t **p,u32 *count)
{ (void)age;(void)p;(void)count;return 0; }
int pal3_combo_weapon_prepare(pal3_asset_bundle_t *a,u32 id)
{ (void)a;(void)id;return 0; }
int pal3_combo_camera_sample(const pal3_asset_bundle_t *a,u16 id,u8 t,u32 age,pal3_combo_camera_pose_t *p)
{ (void)a;(void)id;(void)t;(void)age;(void)p;return 0; }
const pal3_game_item_disk_t *pal3_asset_find_game_item(const pal3_asset_bundle_t *a, u32 id)
{ (void)a; return id >= 10000 && id < 10000 + PAL3_INVENTORY_CAPACITY ? &items[id-10000] : 0; }
const pal3_combat_skill_disk_t *pal3_asset_find_combat_skill(const pal3_asset_bundle_t *a, u32 id)
{ (void)a; return id >= 20000 && id <= 20000 + PAL3_LEARNED_SKILL_CAPACITY ? &skills[id-20000] : 0; }
/* Rendering/database services outside the item behavior under test. */
const pal3_combat_actor_disk_t *pal3_asset_find_combat_actor(const pal3_asset_bundle_t *a, u32 id)
{ (void)a; (void)id; return 0; }
const pal3_combat_effect_disk_t *pal3_asset_find_combat_effect(const pal3_asset_bundle_t *a, u32 id)
{ (void)a; (void)id; return 0; }
const char *pal3_asset_combat_string(const pal3_asset_bundle_t *a, u32 offset)
{ (void)a; (void)offset; return ""; }
const pal3_actor_asset_t *pal3_asset_default_actor_clip(const pal3_asset_bundle_t *a, u16 id)
{ (void)a; (void)id; return 0; }
const pal3_actor_asset_t *pal3_asset_find_actor_clip(const pal3_asset_bundle_t *a,u16 id,const char *action)
{ (void)a;(void)id;(void)action;return 0; }
pal3_asset_result_t pal3_asset_bundle_load_actor_clip(pal3_asset_bundle_t *a, u16 id, const char *action)
{ (void)a; (void)id; (void)action; return PAL3_ASSET_ERR_CONTENT; }
u8 pal3_asset_combat_level_for_experience(const pal3_asset_bundle_t *a, u32 experience)
{ (void)a; (void)experience; return 1; }

static void reset(int equipment)
{
    u32 i;
    memset(&game,0,sizeof game); memset(&assets,0,sizeof assets);
    memset(items,0,sizeof items); memset(skills,0,sizeof skills);
    game.party_members[0].actor_id=101;
    game.party_members[0].attributes[0]=100;
    game.party_members[0].attributes[1]=50;
    game.party_members[0].attributes[2]=80;
    game.party_members[0].current_hp=20;
    for (i=0;i<PAL3_INVENTORY_CAPACITY;++i) {
        items[i].item_id=10000+i; items[i].place_of_use=3;
        items[i].target_range=1; items[i].attribute_impact_values[0]=10;
        items[i].item_type=equipment ? 11 : 3;
        items[i].applicable_actors[0]=1;
        (void)pal3_game_inventory_add(&game,10000+i,2);
    }
    for (i=0;i<=PAL3_LEARNED_SKILL_CAPACITY;++i) {
        skills[i].skill_id=20000+i; skills[i].applicable_actors[0]=1;
        skills[i].skill_type=1;
    }
}

int main(void)
{
    static const u16 positions[] = {128,255,256,511};
    pal3_menu_t menu;
    pal3_input_state_t input;
    u32 i;
    CHECK(PAL3_INVENTORY_CAPACITY==512 && PAL3_LEARNED_SKILL_CAPACITY==64);
    reset(0);
    CHECK(game.inventory_count==512 && pal3_menu_item_candidate_count(&game,&assets)==512);
    CHECK(pal3_game_inventory_add(&game,30000,1)==-3);
    for (i=0;i<sizeof positions/sizeof positions[0];++i) {
        u16 selected=positions[i];
        pal3_menu_init(&menu); menu.open=1; menu.mode=PAL3_MENU_MODE_ITEMS;
        menu.formation_first=PAL3_MENU_ITEM_BROWSE; menu.justice_selected=selected;
        memset(&input,0,sizeof input); input.pressed=PAL3_ACTION_DOWN;
        pal3_menu_update(&menu,&game,&assets,&input);
        CHECK(menu.justice_selected==(selected+1u)%512);
        input.pressed=PAL3_ACTION_UP; pal3_menu_update(&menu,&game,&assets,&input);
        CHECK(menu.justice_selected==selected);
        CHECK(pal3_menu_item_candidate_item_id(&game,&assets,selected)==10000u+selected);
        game.party_members[0].current_hp=20;
        input.pressed=PAL3_ACTION_CONFIRM; pal3_menu_update(&menu,&game,&assets,&input);
        pal3_menu_update(&menu,&game,&assets,&input);
        CHECK(game.party_members[0].current_hp==30);
        CHECK(pal3_game_inventory_count(&game,10000u+selected)==1);
    }
    /* Touch a row beyond 255; it must keep the full ordinal. */
    menu.formation_first=PAL3_MENU_ITEM_BROWSE; menu.justice_selected=511;
    memset(&input,0,sizeof input); input.pointer_down=1; input.pointer_y=50;
    pal3_menu_update(&menu,&game,&assets,&input);
    CHECK(menu.justice_selected==505 && menu.formation_first!=PAL3_MENU_ITEM_BROWSE);
    reset(1);
    CHECK(pal3_menu_equipment_candidate_count(&game,&assets,0,0)==513);
    for (i=0;i<sizeof positions/sizeof positions[0];++i) {
        u16 selected=positions[i];
        pal3_menu_init(&menu); menu.open=1; menu.mode=PAL3_MENU_MODE_EQUIPMENT;
        menu.party_selected=0; menu.formation_selected=0; menu.formation_first=0;
        menu.justice_selected=selected+1; /* Equipment row zero is Unequip. */
        memset(&input,0,sizeof input); input.pressed=PAL3_ACTION_CONFIRM;
        pal3_menu_update(&menu,&game,&assets,&input);
        CHECK(game.party_members[0].equipment_item_ids[0]==10000u+selected);
        CHECK(pal3_game_inventory_count(&game,10000u+selected)==1);
    }
    reset(0);
    for (i=0;i<64;++i) CHECK(pal3_game_skill_add(&game,&assets,101,20000+i)==1);
    CHECK(game.party_members[0].skill_count==64 && game.party_members[0].skill_ids[63]==20063);
    CHECK(pal3_game_skill_add(&game,&assets,101,20063)==0);
    CHECK(pal3_game_skill_add(&game,&assets,101,20064)==-4);
    for (i=0;i<sizeof positions/sizeof positions[0];++i) {
        u16 selected=positions[i];
        reset(0); game.combat.active=1; game.combat.phase=PAL3_COMBAT_PHASE_COMMAND;
        game.combat.ally_count=1; game.combat.enemy_count=1;
        game.combat.allies[0].actor_id=101; game.combat.allies[0].alive=1;
        game.combat.allies[0].hp=20; game.combat.allies[0].max_hp=100;
        game.combat.enemies[0].alive=1; game.combat.enemies[0].hp=100;
        game.combat.selected_action=PAL3_COMBAT_ACTION_ITEM;
        memset(&input,0,sizeof input); input.pressed=PAL3_ACTION_CONFIRM;
        pal3_game_combat_update(&game,&assets,&input);
        CHECK(game.combat.phase==PAL3_COMBAT_PHASE_ITEM_SELECT && game.combat.item_option_count==512);
        game.combat.selected_item=selected;
        input.pressed=PAL3_ACTION_DOWN; pal3_game_combat_update(&game,&assets,&input);
        CHECK(game.combat.selected_item==(selected+1u)%512);
        input.pressed=PAL3_ACTION_UP; pal3_game_combat_update(&game,&assets,&input);
        CHECK(game.combat.selected_item==selected);
        input.pressed=PAL3_ACTION_CONFIRM; pal3_game_combat_update(&game,&assets,&input);
        CHECK(game.combat.phase==PAL3_COMBAT_PHASE_ITEM_TARGET);
        pal3_game_combat_update(&game,&assets,&input);
        CHECK(game.combat.ally_item_ids[0]==10000u+selected);
        game.combat.phase_ticks=0; input.pressed=0;
        pal3_game_combat_update(&game,&assets,&input);
        CHECK(pal3_game_inventory_count(&game,10000u+selected)==1);
        CHECK(game.combat.allies[0].hp==30);
    }
    printf("field capacity checks=%u\n",checks);
    return 0;
}
