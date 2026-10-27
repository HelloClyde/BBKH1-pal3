#include <stdio.h>
#include <string.h>
#include "bda_sdk.h"
#include "pal3_asset.h"
#include "pal3_game.h"
#include "pal3_menu.h"

static pal3_game_t game;
static pal3_asset_bundle_t assets;
static pal3_game_item_disk_t item;
static pal3_combat_skill_disk_t skill;
static unsigned checks;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
void *bda_memset(void *p, int v, bda_size_t n) { return memset(p,v,n); }
void *bda_memcpy(void *p, const void *q, bda_size_t n) { return memcpy(p,q,n); }
void pal3_log_text(const char *s) { (void)s; }
void pal3_log_u32(const char *s, u32 n) { (void)s; (void)n; }
const pal3_game_item_disk_t *pal3_asset_find_game_item(const pal3_asset_bundle_t *a, u32 id)
{ (void)a; return id == item.item_id ? &item : 0; }
const pal3_combat_skill_disk_t *pal3_asset_find_combat_skill(const pal3_asset_bundle_t *a, u32 id)
{ (void)a; return id == skill.skill_id ? &skill : 0; }

static void reset(void)
{
    static const u32 ids[5] = {101,104,106,107,102};
    u32 i;
    memset(&game,0,sizeof game); memset(&assets,0,sizeof assets);
    memset(&item,0,sizeof item); memset(&skill,0,sizeof skill);
    game.party_mask = 2u;
    game.inventory_count = 1;
    game.inventory[0].item_id = 6201; game.inventory[0].count = 2;
    item.item_id = 6201; item.place_of_use = 3; item.target_range = 1;
    item.attribute_impact_values[0] = 40;
    skill.skill_id = 302; skill.usable_outside_combat = 1; skill.target_range = 1;
    skill.attribute_impact_values[0] = 40; skill.mp_consume_value = 6;
    skill.applicable_actors[0] = 1;
    for (i=0;i<5;++i) {
        game.party_members[i].actor_id = ids[i]; game.party_members[i].level=1;
        game.party_members[i].attributes[0] = 100;
        game.party_members[i].attributes[1] = 50;
        game.party_members[i].attributes[2] = 80;
        game.party_members[i].current_hp = 20;
        game.party_members[i].current_sp = 10;
        game.party_members[i].current_mp = 40;
    }
    game.party_members[0].skill_count=1; game.party_members[0].skill_ids[0]=302;
    game.party_members[0].skill_levels[0]=1;
}

int main(void)
{
    pal3_menu_t menu;
    pal3_input_state_t input;
    static const u32 experience[3]={0,100,300};
    reset();
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(game.party_members[1].current_hp==60 && game.inventory[0].count==1);
    game.party_members[1].current_hp=100;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_NO_EFFECT);
    CHECK(game.inventory[0].count==1);
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,2)==PAL3_OUTSIDE_ITEM_INVALID_TARGET);
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,255)==PAL3_OUTSIDE_ITEM_INVALID_TARGET);
    item.place_of_use=1;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_WRONG_PLACE);
    CHECK(game.inventory[0].count==1);
    reset(); item.applicable_actors[0]=1;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_INVALID_TARGET);
    reset(); game.party_members[1].current_hp=0;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_NO_EFFECT);
    item.combat_state_impact_values[24]=2; item.attribute_impact_types[0]=1; item.attribute_impact_values[0]=10;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(game.party_members[1].current_hp==10);
    reset(); item.attribute_impact_values[0]=0; item.combat_state_impact_values[2]=2;
    game.party_members[1].persistent_status_mask=1u<<2;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(game.party_members[1].persistent_status_mask==0);
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_NO_EFFECT);
    CHECK(game.inventory[0].count==1);
    reset(); item.attribute_impact_values[1]=30; item.attribute_impact_types[2]=1; item.attribute_impact_values[2]=100;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(game.party_members[1].current_hp==60 && game.party_members[1].current_sp==40 && game.party_members[1].current_mp==80);
    reset(); item.attribute_impact_types[0]=3; item.attribute_impact_values[0]=10; item.special_type=12;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(game.party_members[1].attributes[0]==110 && game.party_members[1].current_hp==20);
    item.attribute_impact_types[0]=0; item.attribute_impact_values[0]=0; item.special_type=0;
    item.attribute_impact_types[3]=3; item.attribute_impact_values[3]=2;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(game.party_members[1].attributes[3]==2 && game.inventory_count==0);
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_NOT_OWNED);
    reset(); item.target_range=2;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,255)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(game.party_members[0].current_hp==60 && game.party_members[1].current_hp==60);
    CHECK(game.party_members[2].current_hp==20 && game.inventory[0].count==1);
    reset(); item.special_type=5;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_SPECIAL);
    CHECK(game.inventory[0].count==2);
    {
        static const u32 book_skills[5] = {306,311,301,316,321};
        u32 book;
        for (book=0; book<5; ++book) {
            reset(); item.special_type=(u8)(7+book); skill.skill_id=book_skills[book];
            skill.applicable_actors[1]=1;
            CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_OK);
            CHECK(game.party_members[1].skill_count==1 && game.party_members[1].skill_ids[0]==book_skills[book]);
            CHECK(game.party_members[1].skill_levels[0]==1 && game.party_members[1].skill_usage_counts[0]==0);
            CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_NO_EFFECT);
            CHECK(game.inventory[0].count==1);
        }
        reset(); item.special_type=7; skill.skill_id=306;
        CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_INVALID_TARGET);
        CHECK(game.inventory[0].count==2 && game.party_members[1].skill_count==0);
        skill.applicable_actors[1]=1; game.party_members[1].skill_count=PAL3_LEARNED_SKILL_CAPACITY;
        CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_INVALID);
        CHECK(game.inventory[0].count==2);
    }
    reset(); item.special_type=15; assets.combat.level_experience=experience; assets.combat.level_count=3;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(game.party_members[1].level==2 && game.party_members[1].experience==100);
    CHECK(game.party_members[1].attributes[0]==107 && game.party_members[1].current_hp==107);
    reset(); item.attribute_impact_types[3]=3; item.attribute_impact_values[3]=10; item.attribute_impact_values[0]=0;
    game.party_members[1].attributes[3]=2147483646;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(game.party_members[1].attributes[3]==2147483647);
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_NO_EFFECT);
    reset(); skill.attribute_impact_values[0]=0; skill.attribute_impact_values[1]=20; skill.attribute_impact_values[2]=30;
    CHECK(pal3_game_skill_use_outside(&game,&assets,0,302,1)==PAL3_OUTSIDE_SKILL_OK);
    CHECK(game.party_members[1].current_sp==30 && game.party_members[1].current_mp==70);
    CHECK(game.party_members[0].current_mp==34 && game.party_members[0].skill_usage_counts[0]==1);
    reset(); skill.attribute_impact_values[0]=0; skill.combat_state_impact_types[3]=2;
    game.party_members[1].persistent_status_mask=1u<<3;
    CHECK(pal3_game_skill_use_outside(&game,&assets,0,302,1)==PAL3_OUTSIDE_SKILL_OK);
    CHECK(!game.party_members[1].persistent_status_mask && game.party_members[0].current_mp==34);
    CHECK(pal3_game_skill_use_outside(&game,&assets,0,302,1)==PAL3_OUTSIDE_SKILL_NO_EFFECT);
    CHECK(game.party_members[0].current_mp==34 && game.party_members[0].skill_usage_counts[0]==1);
    reset(); game.party_members[0].current_mp=5;
    CHECK(pal3_game_skill_use_outside(&game,&assets,0,302,1)==PAL3_OUTSIDE_SKILL_NO_RESOURCE);
    CHECK(game.party_members[1].current_hp==20);
    reset(); game.party_members[1].current_hp=0; skill.combat_state_impact_types[24]=2;
    CHECK(pal3_game_skill_use_outside(&game,&assets,0,302,1)==PAL3_OUTSIDE_SKILL_OK);
    CHECK(game.party_members[1].current_hp==40);
    reset(); skill.attribute_impact_values[0]=0; skill.combat_state_impact_types[11]=1;
    CHECK(pal3_game_skill_use_outside(&game,&assets,0,302,1)==PAL3_OUTSIDE_SKILL_NO_EFFECT);
    CHECK(game.party_members[0].current_mp==40);
    reset(); skill.target_range=2;
    CHECK(pal3_game_skill_use_outside(&game,&assets,0,302,255)==PAL3_OUTSIDE_SKILL_OK);
    CHECK(game.party_members[0].current_hp==60 && game.party_members[1].current_hp==60);
    CHECK(game.party_members[2].current_hp==20 && game.party_members[0].current_mp==34);
    reset(); skill.applicable_actors[0]=0;
    CHECK(pal3_game_skill_use_outside(&game,&assets,0,302,1)==PAL3_OUTSIDE_SKILL_INVALID);
    CHECK(game.party_members[0].current_mp==40);
    reset(); game.combat.active=1;
    CHECK(pal3_game_item_use_outside(&game,&assets,6201,1)==PAL3_OUTSIDE_ITEM_INVALID);
    CHECK(pal3_game_skill_use_outside(&game,&assets,0,302,1)==PAL3_OUTSIDE_SKILL_INVALID);
    CHECK(game.inventory[0].count==2 && game.party_members[0].current_mp==40);
    reset(); memset(&input,0,sizeof input); pal3_menu_init(&menu); menu.open=1;
    menu.mode=PAL3_MENU_MODE_ITEMS; menu.formation_first=PAL3_MENU_ITEM_BROWSE;
    input.pressed=PAL3_ACTION_CONFIRM;
    CHECK(pal3_menu_update(&menu,&game,&assets,&input)==PAL3_MENU_COMMAND_NONE);
    CHECK(menu.formation_first!=PAL3_MENU_ITEM_BROWSE && menu.formation_selected==0);
    input.pressed=PAL3_ACTION_DOWN;
    pal3_menu_update(&menu,&game,&assets,&input); CHECK(menu.formation_selected==1);
    input.pressed=PAL3_ACTION_CONFIRM; pal3_menu_update(&menu,&game,&assets,&input);
    CHECK(game.party_members[1].current_hp==60 && game.inventory[0].count==1);
    CHECK(menu.formation_first==PAL3_MENU_ITEM_BROWSE && menu.status[0]=='I' && menu.status[5]=='U');
    /* Touch targets use the same row positions as the rendered target panel. */
    memset(&input,0,sizeof input); input.pointer_down=1; input.pointer_y=51;
    pal3_menu_update(&menu,&game,&assets,&input);
    CHECK(menu.formation_first!=PAL3_MENU_ITEM_BROWSE && game.inventory[0].count==1);
    input.pointer_down=0; pal3_menu_update(&menu,&game,&assets,&input);
    input.pointer_down=1; input.pointer_y=79;
    pal3_menu_update(&menu,&game,&assets,&input);
    CHECK(game.party_members[1].current_hp==100 && game.inventory_count==0);
    reset(); memset(&input,0,sizeof input); pal3_menu_init(&menu); menu.open=1;
    menu.mode=PAL3_MENU_MODE_ITEMS; menu.formation_first=PAL3_MENU_ITEM_BROWSE;
    input.pressed=PAL3_ACTION_CONFIRM; pal3_menu_update(&menu,&game,&assets,&input);
    input.pressed=PAL3_ACTION_CANCEL; pal3_menu_update(&menu,&game,&assets,&input);
    CHECK(menu.mode==PAL3_MENU_MODE_ITEMS && menu.formation_first==PAL3_MENU_ITEM_BROWSE);
    CHECK(game.inventory[0].count==2 && game.party_members[0].current_hp==20);
    item.item_id=6401; item.special_type=3; item.place_of_use=2; game.inventory[0].item_id=6401;
    input.pressed=PAL3_ACTION_CONFIRM;
    CHECK(pal3_menu_update(&menu,&game,&assets,&input)==PAL3_MENU_COMMAND_USE_ITEM);
    CHECK(game.inventory[0].count==2);
    item.item_id=6427; game.inventory[0].item_id=6427;
    CHECK(pal3_menu_update(&menu,&game,&assets,&input)==PAL3_MENU_COMMAND_USE_ITEM);
    CHECK(game.inventory[0].count==2);
    printf("field actions checks=%u\n",checks);
    return 0;
}
