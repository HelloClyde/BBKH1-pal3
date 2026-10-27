#include <stdio.h>
#include <string.h>
#include "../src/game.c"

static pal3_game_t game;
static pal3_asset_bundle_t assets;
static pal3_game_item_disk_t weapons[5];
static pal3_combat_skill_disk_t skills[65];
static unsigned checks;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr,"FAIL %d: %s\n",__LINE__,#c); return 1; } } while (0)
void *bda_memset(void *p,int v,bda_size_t n) { return memset(p,v,n); }
void *bda_memcpy(void *p,const void *q,bda_size_t n) { return memcpy(p,q,n); }
void pal3_log_text(const char *s) { (void)s; }
void pal3_log_u32(const char *s,u32 v) { (void)s;(void)v; }
const pal3_combat_actor_disk_t *pal3_asset_find_combat_actor(const pal3_asset_bundle_t *a,u32 id)
{ (void)a;(void)id;return 0; }
const pal3_game_item_disk_t *pal3_asset_find_game_item(const pal3_asset_bundle_t *a,u32 id)
{ unsigned i;(void)a;for(i=0;i<5;++i)if(weapons[i].item_id==id)return &weapons[i];return 0; }
const pal3_combat_skill_disk_t *pal3_asset_find_combat_skill(const pal3_asset_bundle_t *a,u32 id)
{ unsigned i;(void)a;for(i=0;i<65;++i)if(skills[i].skill_id==id && id)return &skills[i];return 0; }

static void setup(u32 combo_id)
{
    const pal3_combo_definition_t *r=pal3_combo_find(combo_id);
    unsigned i;
    memset(&game,0,sizeof game);memset(&assets,0,sizeof assets);
    memset(weapons,0,sizeof weapons);memset(skills,0,sizeof skills);
    game.combat.active=1;game.combat.rng_state=123;
    game.combat.enemy_count=2;
    game.party_mask=31;
    for(i=0;i<4 && r->actors[i];++i) {
        pal3_combatant_t *a=&game.combat.allies[i];
        a->actor_id=r->actors[i];a->hp=a->max_hp=1000;a->alive=1;
        a->attack=200;a->defense=10;a->level_before=4;
        a->sp=a->max_sp=a->mp=a->max_mp=100;
        a->slot=r->positions[i] ? r->positions[i]-1u : i;
        if(r->positions[i]==7) a->slot=1u+(i-1u)%3u;
        if(r->positions[i]==8) { static const u16 slots[]={0,1,4};a->slot=slots[(i-1u)%3u]; }
        if(i && r->states[i]>=0) {
            a->status_mask=1u<<r->states[i];
            if(r->states[i]==PAL3_COMBAT_STATE_POISON_ANY)a->status_mask=1u<<PAL3_COMBAT_STATE_POISON_WATER;
            if(r->states[i]==PAL3_COMBAT_STATE_DYING)a->hp=100;
            if(r->states[i]==PAL3_COMBAT_STATE_DEATH){a->hp=0;a->alive=0;}
        }
        a->time_gauge=700;a->casting=1;a->cast_ticks=3;
        game.combat.ally_commands[i]=PAL3_COMBAT_COMMAND_DEFEND;
        game.party_members[i].actor_id=a->actor_id;
        game.party_members[i].equipment_item_ids[0]=8000+i;
        game.party_members[i].level=4;
        weapons[i].item_id=8000+i;weapons[i].item_type=11;weapons[i].weapon_type=r->weapons[i];
    }
    game.combat.ally_count=(u8)i;
    for(i=0;i<2;++i) {
        game.combat.enemies[i].alive=1;
        game.combat.enemies[i].hp=game.combat.enemies[i].max_hp=10000;
        game.combat.enemies[i].defense=10;
    }
    skills[0].skill_id=r->trigger_skill;skills[0].skill_type=0;
    skills[0].sp_consume_value=10;skills[0].target_range=3;
    skills[0].success_rate=100;skills[0].attribute_impact_values[0]=-50;
    game.party_members[0].skill_count=1;
    game.party_members[0].skill_ids[0]=r->trigger_skill;
    game.party_members[0].skill_levels[0]=1;
}

int main(void)
{
    u32 id;u8 mask;
    pal3_combat_t *c=&game.combat;
    CHECK(!pal3_combo_find(500) && !pal3_combo_find(511));
    for(id=501;id<=510;++id) {
        const pal3_combo_definition_t *r=pal3_combo_find(id);
        setup(id);
        CHECK(pal3_combo_match(&game,&assets,0,r->trigger_skill,&mask)==r);
        CHECK(mask==(1u<<c->ally_count)-1u);
        CHECK(!pal3_combo_match(&game,&assets,1,r->trigger_skill,&mask) && !mask);
        CHECK(!pal3_combo_match(&game,&assets,0,r->trigger_skill+1,&mask));
        weapons[1].weapon_type=0;
        CHECK(!pal3_combo_match(&game,&assets,0,r->trigger_skill,&mask));
        weapons[1].weapon_type=r->weapons[1];c->allies[1].slot=99;
        CHECK(!pal3_combo_match(&game,&assets,0,r->trigger_skill,&mask));
        setup(id);c->allies[1].actor_id=999;
        CHECK(!pal3_combo_match(&game,&assets,0,r->trigger_skill,&mask));
        setup(id);c->allies[1].escaped=1;
        CHECK(!pal3_combo_match(&game,&assets,0,r->trigger_skill,&mask));
        setup(id);c->allies[1].hp=1000;c->allies[1].alive=1;c->allies[1].status_mask=0;
        CHECK(!pal3_combo_match(&game,&assets,0,r->trigger_skill,&mask));
        setup(id);c->allies[1].sp=0;c->allies[1].mp=0;c->allies[1].time_gauge=0;
        CHECK(pal3_combo_match(&game,&assets,0,r->trigger_skill,&mask)==r);
        setup(id);
        CHECK(pal3_game_combat_try_combo(&game,&assets,0,r->trigger_skill,1)==id);
        CHECK(c->event_id==id && c->event_kind==PAL3_COMBAT_EVENT_ALLY_COMBO);
        CHECK(c->allies[0].sp==100 && c->allies[1].sp==100);
        CHECK(game.party_members[0].skill_usage_counts[0]==0);
        CHECK(c->allies[1].time_gauge==700 && c->allies[1].casting==1 && c->allies[1].cast_ticks==3);
        CHECK(c->ally_commands[1]==PAL3_COMBAT_COMMAND_DEFEND);
        if(r->range==2) CHECK(c->enemies[0].hp==10000 && c->enemies[1].hp<10000);
        if(r->range==3) CHECK(c->enemies[0].hp<10000 && c->enemies[1].hp<10000);
        if(r->range==1) CHECK(c->enemies[0].hp==10000 && c->enemies[1].hp==10000);
    }
    setup(507);c->allies[1].slot=0;
    CHECK(!pal3_combo_match(&game,&assets,0,309,&mask));
    c->allies[1].slot=4;CHECK(!pal3_combo_match(&game,&assets,0,309,&mask));
    setup(509);c->allies[1].slot=2;
    CHECK(!pal3_combo_match(&game,&assets,0,325,&mask));
    c->allies[1].slot=3;CHECK(!pal3_combo_match(&game,&assets,0,325,&mask));
    setup(502);c->allies[1].hp=101;
    CHECK(!pal3_combo_match(&game,&assets,0,4101,&mask));
    c->allies[1].hp=100;CHECK(pal3_combo_match(&game,&assets,0,4101,&mask));
    c->allies[1].hp=0;c->allies[1].alive=0;CHECK(!pal3_combo_match(&game,&assets,0,4101,&mask));
    setup(501);c->allies[1].status_mask=0;
    skills[0].target_range=2;skills[0].attribute_impact_values[0]=80;
    c->allies[0].hp=50;
    CHECK(!pal3_game_combat_try_combo(&game,&assets,0,4102,0));
    pal3_combat_apply_skill(c,&game,&assets,&c->allies[0],&skills[0],0);
    CHECK(c->allies[0].sp==90 && c->allies[0].hp>50 && c->enemies[0].hp==10000);
    setup(501);c->enemies[0].status_mask=PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_WALL);
    c->enemies[1].status_mask=PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_INVISIBLE);
    CHECK(pal3_game_combat_try_combo(&game,&assets,0,4102,0)==501);
    CHECK(c->enemies[0].hp==10000 && c->enemies[1].hp==10000);
    setup(501);c->enemies[0].hp=1;
    CHECK(pal3_game_combat_try_combo(&game,&assets,0,4102,0)==501);
    CHECK(!c->enemies[0].alive && c->enemies[0].hp==0);
    setup(503);c->allies[0].hp=50;c->allies[1].hp=0;c->allies[1].alive=0;
    c->allies[1].status_mask|=PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_DEATH);
    CHECK(pal3_game_combat_try_combo(&game,&assets,0,4502,0)==503);
    CHECK(c->allies[0].hp>50 && c->allies[1].alive && c->allies[1].hp>0);
    CHECK(!(c->allies[1].status_mask & PAL3_COMBAT_STATE_BIT(PAL3_COMBAT_STATE_DEATH)));
    setup(501);c->rng_state=123;CHECK(pal3_combo_scale(c,-100,-300)==-200);
    c->rng_state=123;CHECK(pal3_combo_scale(c,-100,500)==200);
    c->rng_state=123;CHECK(pal3_combo_scale(c,0,-300)==0 && c->rng_state==123);
    /* A charged sword appears only in Jing Tian's technique list; a full
     * learned list still keeps all 64 ordinary entries and the sword. */
    setup(501);game.sword_skill_enabled=1;pal3_sword_reset(&game);
    game.party_members[0].equipment_item_ids[0]=6603;
    skills[64].skill_id=2224;skills[64].skill_type=4;skills[64].attribute_impact_values[0]=-100;
    game.party_members[0].skill_count=64;
    for(id=0;id<64;++id) {skills[id].skill_id=4000+id;skills[id].skill_type=0;game.party_members[0].skill_ids[id]=4000+id;}
    game.sword.charge=199;
    CHECK(pal3_combat_load_skill_options(c,&game,&assets,&c->allies[0],1)==64);
    CHECK(pal3_sword_charge_attack(&game,101));
    CHECK(game.sword.charge==200);
    CHECK(pal3_combat_load_skill_options(c,&game,&assets,&c->allies[0],1)==65);
    CHECK(c->skill_option_ids[64]==2224 && c->skill_option_ids[63]==4063);
    CHECK(pal3_combat_load_skill_options(c,&game,&assets,&c->allies[0],0)==0);
    CHECK(game.sword.charge==200); /* Merely visiting/canceling consumes nothing. */
    printf("combo checks=%u\n",checks);return 0;
}
