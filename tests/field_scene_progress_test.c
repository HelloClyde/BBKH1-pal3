#include <stdio.h>
#include <string.h>
#include "bda_sdk.h"
#include "pal3_game.h"
#include "pal3_performance.h"
void pal3_performance_release(void) {}
static pal3_game_t game;
static pal3_asset_bundle_t assets;
static pal3_scn_node_disk_t nodes[3];
static pal3_scene_pickup_disk_t pickups[3];
static pal3_scene_encounter_disk_t encounter;
static pal3_game_item_disk_t items[9];
static pal3_combat_actor_disk_t actor;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL %d %s\n",__LINE__,#x); return 1; } } while (0)
void *bda_memset(void *p,int x,bda_size_t n) { return memset(p,x,n); }
void *bda_memcpy(void *p,const void *s,bda_size_t n) { return memcpy(p,s,n); }
void pal3_log_text(const char *s) { (void)s; }
void pal3_log_u32(const char *s,u32 n) { (void)s;(void)n; }
void pal3_log_flush(void) {}
const pal3_game_item_disk_t *pal3_asset_find_game_item(const pal3_asset_bundle_t *a,u32 id)
{ unsigned i; (void)a; for(i=0;i<9;++i)if(items[i].item_id==id)return &items[i];return 0; }
const pal3_combat_actor_disk_t *pal3_asset_find_combat_actor(const pal3_asset_bundle_t *a,u32 id)
{ (void)a;return id==7301 || id==7304 ? &actor : 0; }
const pal3_combat_skill_disk_t *pal3_asset_find_combat_skill(const pal3_asset_bundle_t *a,u32 id)
{ (void)a;(void)id;return 0; }
pal3_asset_result_t pal3_asset_bundle_exit_combat_scene(pal3_asset_bundle_t *a)
{ (void)a;return PAL3_ASSET_OK; }
u8 pal3_asset_combat_level_for_experience(const pal3_asset_bundle_t *a,u32 xp)
{ (void)a;(void)xp;return 1; }

static void reset(void)
{
    unsigned i;
    memset(&game,0,sizeof game);memset(&assets,0,sizeof assets);
    memset(nodes,0,sizeof nodes);memset(items,0,sizeof items);
    memset(&encounter,0,sizeof encounter);
    assets.scene.nodes=nodes;assets.scene.node_count=3;
    assets.scene.pickups=pickups;assets.scene.pickup_count=3;
    for(i=0;i<3;++i) {
        nodes[i].index=i;nodes[i].node_type=24;nodes[i].init_active=1;
        nodes[i].parameters[0]=6201+i;
        pickups[i].object_id=i;pickups[i].persistent_slot=1022+i;
        items[i].item_id=6201+i;
    }
    items[3].item_id=6405;items[3].special_type=4;items[3].place_of_use=2;items[3].target_range=2;
    items[4].item_id=6407;items[4].special_type=5;items[4].place_of_use=2;items[4].target_range=2;
    for(i=5;i<9;++i) {items[i].item_id=i==8?6406:6397+i;items[i].place_of_use=2;items[i].target_range=2;}
    game.party_members[0].actor_id=101;game.party_members[0].level=1;
    game.party_members[0].current_hp=100;game.party_mask=2;
    assets.scene.encounters=&encounter;assets.scene.encounter_count=1;
    encounter.role_id=13;encounter.persistent_slot=1024;
    encounter.monster_count=3;encounter.monster_ids[0]=7301;encounter.monster_ids[1]=7304;
    game.npc_count=1;game.npcs[0].source_role_index=13;game.npcs[0].visible=1;
    game.triggers_enabled=1;
    game.encounter_seed=1u;
}

static u32 seed_for_roll(u32 roll)
{
    u32 seed;
    for(seed=1;seed<100000u;++seed)
        if ((seed*1664525u+1013904223u)%100u==roll) return seed;
    return 0u;
}

int main(void)
{
    unsigned i,n,a,b;
    reset();
    CHECK(pal3_game_pickup(&game,&assets,2)==0);
    CHECK(pal3_game_inventory_count(&game,6203)==1);
    CHECK(game.pickup_taken_words[31]==0x80000000u);
    CHECK(game.objects[2].disabled && game.objects[2].triggered);
    CHECK(pal3_game_pickup(&game,&assets,2)==1);
    CHECK(pal3_game_inventory_count(&game,6203)==1 && game.treasure_open_words[15]==0);
    reset();nodes[0].parameters[0]=0;nodes[0].parameters[1]=100;
    CHECK(pal3_game_pickup(&game,&assets,0)==0 && game.money==100);
    reset();nodes[0].parameters[0]=0;nodes[0].parameters[1]=1;nodes[0].parameters[2]=200;
    CHECK(pal3_game_pickup(&game,&assets,0)==0 && game.money==200);
    reset();nodes[0].parameters[0]=0;nodes[0].parameters[2]=200;game.money=0xfffffff0u;
    CHECK(pal3_game_pickup(&game,&assets,0)<0 && game.pickup_taken_words[31]==0);
    reset();nodes[0].node_type=26;nodes[0].parameters[1]=6202;nodes[0].parameters[2]=6201;
    CHECK(pal3_game_pickup(&game,&assets,0)==0);
    CHECK(pal3_game_inventory_count(&game,6201)==2 && pal3_game_inventory_count(&game,6202)==1);
    CHECK(game.party_members[0].experience==55);
    reset();nodes[0].node_type=26;game.encounter_seed=seed_for_roll(50);
    CHECK(pal3_game_pickup_as(&game,&assets,0,0)==0);
    reset();nodes[0].node_type=26;game.encounter_seed=seed_for_roll(51);
    CHECK(pal3_game_pickup_as(&game,&assets,0,0)==-7);
    CHECK(pal3_game_pickup_failures(&game,&assets,0)==1 && !game.objects[0].disabled && game.inventory_count==0);
    game.encounter_seed=seed_for_roll(0);
    CHECK(pal3_game_pickup_as(&game,&assets,0,0)==0 && game.party_members[0].experience==33);
    reset();nodes[0].node_type=26;
    for(i=0;i<3;++i) {
        game.encounter_seed=seed_for_roll(99);
        CHECK(pal3_game_pickup_as(&game,&assets,0,0)==(i<2?-7:-8));
        CHECK(pal3_game_pickup_failures(&game,&assets,0)==i+1);
    }
    CHECK(game.inventory_count==0 && game.objects[0].disabled && game.party_members[0].experience==0);
    CHECK(pal3_game_pickup(&game,&assets,0)==1);
    CHECK(pal3_game_chest_threshold(0,3)==80 && pal3_game_chest_threshold(0,4)==30);
    CHECK(pal3_game_chest_threshold(1,4)==80 && pal3_game_chest_threshold(2,0)==80);
    CHECK(pal3_game_chest_threshold(3,2)==80 && pal3_game_chest_threshold(4,1)==80);
    reset();nodes[0].node_type=26;
    CHECK(pal3_game_pickup_as(&game,&assets,0,4)==-9 && pal3_game_pickup_failures(&game,&assets,0)==0);
    reset();nodes[0].node_type=26;nodes[0].parameters[1]=999999;
    CHECK(pal3_game_pickup(&game,&assets,0)<0 && game.inventory_count==0);
    CHECK(!game.objects[0].disabled && game.pickup_taken_words[31]==0);
    reset();nodes[0].node_type=26;nodes[0].parameters[1]=6202;
    for(i=0;i<PAL3_INVENTORY_CAPACITY;++i) CHECK(pal3_game_inventory_add(&game,10000+i,1)==0);
    CHECK(pal3_game_pickup(&game,&assets,0)<0 && game.inventory_count==512);
    CHECK(!game.objects[0].disabled && game.pickup_taken_words[31]==0);
    reset();CHECK(pal3_game_inventory_add(&game,6201,65535)==0);
    CHECK(pal3_game_pickup(&game,&assets,0)<0 && !game.objects[0].disabled);
    reset();game.objects[0].disabled=1;
    CHECK(pal3_game_pickup(&game,&assets,0)<0 && game.inventory_count==0);
    reset();pickups[0].persistent_slot=0;
    CHECK(pal3_game_pickup(&game,&assets,0)<0 && game.inventory_count==0);

    reset();CHECK(pal3_game_encounter_begin(&game,&assets,13)==0);
    n=a=b=0;for(i=0;i<6;++i) { u32 id=game.combat_monster_ids[i]; n+=id!=0;a+=id==7301;b+=id==7304;CHECK(!id||id==7301||id==7304); }
    CHECK(n==3 && a && b && game.encounter_role==14 && game.combat_pending);
    CHECK(pal3_game_encounter_begin(&game,&assets,13)<0);
    game.combat.active=1;game.combat.result=PAL3_COMBAT_RESULT_WIN;
    game.combat.earned_money=7;game.combat.loot_count=1;game.combat.loot_item_ids[0]=6201;game.combat.loot_item_counts[0]=2;
    game.combat.ally_count=1;game.combat.allies[0].actor_id=101;game.combat.allies[0].hp=43;
    game.combat.allies[0].reward_experience=13;
    CHECK(pal3_game_combat_end(&game,&assets)==PAL3_ASSET_OK);
    CHECK(game.money==7 && pal3_game_inventory_count(&game,6201)==2);
    CHECK(game.party_members[0].current_hp==43 && game.party_members[0].experience==13);
    CHECK(!game.npcs[0].visible && game.encounter_defeated_words[31]==0x80000000u);
    CHECK(!game.combat.active && !game.combat_pending && game.encounter_cooldown==90);
    game.npcs[0].visible=1;game.encounter_cooldown=0;
    CHECK(pal3_game_encounter_begin(&game,&assets,13)<0);
    reset();encounter.can_respawn=1;CHECK(pal3_game_encounter_begin(&game,&assets,13)==0);
    pal3_game_encounter_resolve(&game,PAL3_COMBAT_RESULT_WIN);
    CHECK(!game.npcs[0].visible && game.encounter_defeated_words[31]==0);
    game.combat_pending=0;game.npcs[0].visible=1;game.encounter_cooldown=0;
    CHECK(pal3_game_encounter_begin(&game,&assets,13)==0);
    pal3_game_encounter_resolve(&game,PAL3_COMBAT_RESULT_FLEE);
    CHECK(game.npcs[0].visible && game.encounter_defeated_words[31]==0 && game.encounter_cooldown==90);
    reset();encounter.monster_ids[1]=999;
    CHECK(pal3_game_encounter_begin(&game,&assets,13)<0 && !game.combat_pending);
    reset();game.triggers_enabled=0;
    CHECK(pal3_game_encounter_begin(&game,&assets,13)<0 && !game.combat_pending);
    reset();game.npcs[0].nav_layer=1;
    CHECK(pal3_game_encounter_begin(&game,&assets,13)<0);
    reset();CHECK(pal3_game_inventory_add(&game,6405,2)==0);
    game.triggers_enabled=0; /* Item menu pauses field control. */
    CHECK(pal3_game_item_use_outside(&game,&assets,6405,0)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(game.encounter_lure_ms==60000 && pal3_game_inventory_count(&game,6405)==1);
    CHECK(pal3_game_item_use_outside(&game,&assets,6405,0)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(pal3_game_inventory_count(&game,6405)==0);
    game.triggers_enabled=1;
    CHECK(pal3_game_encounter_begin(&game,&assets,13)==0);
    n=0;for(i=0;i<6;++i)n+=game.combat_monster_ids[i]!=0;
    CHECK(n==6);
    for(i=0;i<1818;++i)pal3_game_field_effects_tick(&game);
    CHECK(game.encounter_lure_ms==6);
    pal3_game_field_effects_tick(&game);CHECK(game.encounter_lure_ms==0);
    pal3_game_field_effects_tick(&game);CHECK(game.encounter_lure_ms==0);
    reset();encounter.monster_count=6;CHECK(pal3_game_inventory_add(&game,6405,1)==0);
    CHECK(pal3_game_item_use_outside(&game,&assets,6405,0)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(pal3_game_inventory_count(&game,6405)==0 && game.encounter_lure_ms==60000);
    reset();
    /* Retail's five field effects preserve flags and restart ONE clock. */
    for(i=6402;i<=6406;++i) {
        CHECK(pal3_game_item_use_outside(&game,&assets,i,0)==PAL3_OUTSIDE_ITEM_NOT_OWNED);
        CHECK(pal3_game_inventory_add(&game,i,2)==0);
        CHECK(pal3_game_item_use_outside(&game,&assets,i,0)==PAL3_OUTSIDE_ITEM_OK);
        CHECK(pal3_game_inventory_count(&game,i)==1 && game.field_effects_ms==60000);
        CHECK(game.field_effects_mask==(1u<<(i-6401u))-1u);
        pal3_game_field_effects_tick(&game);CHECK(game.field_effects_ms==59967);
    }
    CHECK(game.field_effects_mask==31 && game.encounter_lure_ms==59967);
    CHECK(pal3_game_item_use_outside(&game,&assets,6402,0)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(game.field_effects_ms==60000 && game.encounter_lure_ms==60000 && game.field_effects_mask==31);
    for(i=0;i<1819;++i)pal3_game_field_effects_tick(&game);
    CHECK(!game.field_effects_ms && !game.field_effects_mask && !game.encounter_lure_ms);
    reset();CHECK(pal3_game_inventory_add(&game,6407,3)==0);
    nodes[0].node_type=26;game.objects[1].disabled=1;
    CHECK(pal3_game_item_use_outside(&game,&assets,6407,0)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(pal3_game_treasure_hint_node(&game,&assets)==&nodes[2]);
    CHECK(game.treasure_hint_object==3 && game.treasure_hint_ticks>30);
    unsigned hint_ticks=game.treasure_hint_ticks;
    CHECK(pal3_game_inventory_count(&game,6407)==2);
    CHECK(pal3_game_item_use_outside(&game,&assets,6407,0)==PAL3_OUTSIDE_ITEM_NO_EFFECT);
    CHECK(pal3_game_inventory_count(&game,6407)==2);
    for(i=0;i<hint_ticks;++i)pal3_game_field_effects_tick(&game);
    CHECK(!pal3_game_treasure_hint_node(&game,&assets) && !game.treasure_hint_object);
    CHECK(pal3_game_item_use_outside(&game,&assets,6407,0)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(pal3_game_pickup(&game,&assets,2)==0);
    CHECK(!pal3_game_treasure_hint_node(&game,&assets));
    CHECK(pal3_game_item_use_outside(&game,&assets,6407,0)==PAL3_OUTSIDE_ITEM_NO_EFFECT);
    CHECK(pal3_game_inventory_count(&game,6407)==1);
    printf("scene progress checks=%u OK\n",checks);return 0;
}
