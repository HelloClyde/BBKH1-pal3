#include <stdio.h>
#include <string.h>
/* Include the production translation unit to exercise its internal action
 * resolution without substituting a second combat implementation. */
#include "../src/game.c"

static pal3_game_t game;
static pal3_asset_bundle_t assets;
static pal3_combat_skill_disk_t skill;
static pal3_combat_actor_disk_t reward_actor;
static pal3_actor_asset_t reward_clip;
static unsigned checks;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr,"FAIL %d: %s\n",__LINE__,#c); return 1; } } while (0)
void *bda_memset(void *p,int v,bda_size_t n) { return memset(p,v,n); }
void *bda_memcpy(void *p,const void *q,bda_size_t n) { return memcpy(p,q,n); }
void pal3_log_text(const char *s) { (void)s; }
void pal3_log_u32(const char *s,u32 v) { (void)s;(void)v; }
const pal3_combat_actor_disk_t *pal3_asset_find_combat_actor(const pal3_asset_bundle_t *a,u32 id)
{ (void)a;return id==reward_actor.actor_id ? &reward_actor : 0; }
const char *pal3_asset_combat_string(const pal3_asset_bundle_t *a,u32 offset)
{ (void)a;(void)offset;return "101"; }
const pal3_actor_asset_t *pal3_asset_default_actor_clip(const pal3_asset_bundle_t *a,u16 id)
{ (void)a;(void)id;return &reward_clip; }
u8 pal3_asset_combat_level_for_experience(const pal3_asset_bundle_t *a,u32 xp)
{ (void)a;(void)xp;return 1; }
const pal3_game_item_disk_t *pal3_asset_find_game_item(const pal3_asset_bundle_t *a,u32 id)
{ (void)a;(void)id;return 0; }
const pal3_combat_skill_disk_t *pal3_asset_find_combat_skill(const pal3_asset_bundle_t *a,u32 id)
{ (void)a;return id==skill.skill_id?&skill:0; }

static void reset(void)
{
    pal3_combat_t *c;
    unsigned i;
    memset(&game,0,sizeof game);memset(&assets,0,sizeof assets);memset(&skill,0,sizeof skill);
    c=&game.combat;c->ally_count=2;c->enemy_count=1;c->rng_state=123;
    for(i=0;i<2;++i) {
        c->allies[i].actor_id=i?101:107;c->allies[i].alive=1;
        c->allies[i].hp=100;c->allies[i].max_hp=1000;
        c->allies[i].sp=c->allies[i].max_sp=100;
        c->allies[i].mp=c->allies[i].max_mp=100;
        c->allies[i].level_before=4;c->allies[i].luck=100;
    }
    c->enemies[0].actor_id=611;c->enemies[0].alive=1;
    c->enemies[0].hp=c->enemies[0].max_hp=1000;
    skill.skill_id=4402;skill.skill_type=0;skill.target_range=3;
    skill.special_skill_id=PAL3_SPECIAL_SKILL_DRAIN_GU;skill.success_rate=1;
    skill.sp_consume_value=9;skill.special_consume_type=16;skill.special_consume_value=1;
    (void)pal3_game_inventory_add(&game,6113,5);
}

static void cast(void)
{
    pal3_combat_apply_skill(&game.combat,&game,&assets,&game.combat.allies[0],&skill,0);
}

int main(void)
{
    pal3_combat_t *c=&game.combat;
    unsigned i;
    reset();
    CHECK(pal3_combat_skill_has_special_resources(c,&game,&c->allies[0],&skill));
    cast();
    CHECK(c->enemies[0].gu_turn==1 && c->enemies[0].hp==1000);
    CHECK(c->allies[0].sp==91 && pal3_game_inventory_count(&game,6113)==4);
    pal3_combat_tick_gu(c,&c->allies[0]);
    CHECK(c->enemies[0].hp==1000); /* Caster turn does not tick the target. */
    pal3_combat_tick_gu(c,&c->enemies[0]);
    CHECK(c->enemies[0].hp==950 && c->allies[0].hp==150);
    pal3_combat_tick_gu(c,&c->enemies[0]);
    CHECK(c->enemies[0].hp==850 && c->allies[0].hp==250);
    pal3_combat_tick_gu(c,&c->enemies[0]);
    CHECK(c->enemies[0].hp==700 && c->allies[0].hp==400);
    pal3_combat_tick_gu(c,&c->enemies[0]);
    CHECK(c->enemies[0].gu_turn==0 && c->enemies[0].hp==700);
    reset();cast();pal3_combat_tick_gu(c,&c->enemies[0]);cast();
    CHECK(c->enemies[0].gu_turn==1);
    pal3_combat_tick_gu(c,&c->enemies[0]);
    CHECK(c->enemies[0].hp==900 && c->allies[0].hp==200);
    reset();c->enemies[0].hp=1;cast();pal3_combat_tick_gu(c,&c->enemies[0]);
    CHECK(!c->enemies[0].alive && c->allies[0].hp==150); /* Nominal transfer. */
    reset();c->allies[0].hp=990;cast();pal3_combat_tick_gu(c,&c->enemies[0]);
    CHECK(c->allies[0].hp==1000);
    reset();c->allies[0].luck=0;c->enemies[0].luck=100;cast();
    CHECK(c->enemies[0].gu_turn==0 && c->allies[0].sp==91 && pal3_game_inventory_count(&game,6113)==4);
    reset();(void)pal3_game_inventory_remove(&game,6113,5);
    CHECK(!pal3_combat_skill_has_special_resources(c,&game,&c->allies[0],&skill));
    cast();CHECK(c->enemies[0].gu_turn==0 && c->allies[0].sp==100);
    reset();c->allies[0].sp=8;cast();
    CHECK(c->enemies[0].gu_turn==0 && c->allies[0].sp==8 && pal3_game_inventory_count(&game,6113)==5);
    /* The five Zi Xuan techniques all require one Gu; selection checks do
     * not spend it, and changing a target or canceling therefore cannot. */
    for(i=4401;i<=4405;++i) {
        reset();skill.skill_id=i;
        CHECK(pal3_combat_skill_has_special_resources(c,&game,&c->allies[0],&skill));
        CHECK(pal3_game_inventory_count(&game,6113)==5 && c->allies[0].sp==100);
        pal3_combat_consume_special_resources(&game,&skill,0);
        CHECK(pal3_game_inventory_count(&game,6113)==4);
    }
    reset();skill.skill_id=4305;skill.special_skill_id=0;skill.special_consume_type=10;
    skill.special_consume_value=3000;skill.success_rate=100;skill.attribute_impact_values[0]=-1000;
    game.money=2999;cast();CHECK(c->enemies[0].hp==1000 && c->allies[0].sp==100 && game.money==2999);
    game.money=3000;cast();CHECK(c->enemies[0].hp<1000 && c->allies[0].sp==91 && game.money==0);
    /* Multi-target techniques use absolute HP. Retail singles force %. */
    reset();skill.skill_id=4102;skill.special_skill_id=0;skill.target_range=2;
    skill.special_consume_type=10;skill.special_consume_value=80;
    skill.sp_consume_value=4;skill.attribute_impact_values[0]=80;skill.success_rate=100;
    game.money=95;cast();CHECK(c->allies[0].hp==100 && c->allies[0].sp==100);
    game.money=96;cast();
    CHECK(c->allies[0].hp==148 && c->allies[1].hp==148 && game.money==48 && c->allies[0].sp==96);
    game.money=100;c->allies[1].hp=990;cast();
    CHECK(c->allies[1].hp==1000 && game.money==52);
    game.money=100;cast();CHECK(game.money==52 && c->allies[0].sp==88);
    /* Original 0x4F2FEF returns nominal healing even at full HP. */
    game.money=100;c->allies[0].hp=1000;cast();CHECK(game.money==52);
    skill.skill_id=4204;skill.special_consume_type=-1;skill.attribute_impact_values[0]=350;
    c->allies[0].hp=100;c->allies[1].hp=100;cast();
    CHECK(c->allies[0].hp==450 && c->allies[1].hp==450);
    skill.skill_id=4202;skill.target_range=1;skill.attribute_impact_values[0]=50;
    c->allies[0].hp=100;cast();CHECK(c->allies[0].hp==600);
    {
        pal3_combat_position_disk_t position={0};
        reset();reward_actor.actor_id=101;
        game.party_members[0].actor_id=101;game.party_members[0].level=1;
        game.party_members[0].attributes[0]=100;game.party_members[0].current_hp=100;
        game.field_effects_mask=PAL3_FIELD_EXPERIENCE;
        CHECK(pal3_combatant_init(&c->allies[0],1,&game,&assets,101,
            &game.party_members[0],0,&position,32767)==0);
        CHECK(c->allies[0].field_experience_bonus==20);
        game.field_effects_mask=0; /* bonus was captured at entry, like retail */
        c->ally_count=1;c->enemy_count=0;c->earned_experience=100;
        c->allies[0].equipment_special_modifiers=2; /* equipment +10% */
        pal3_combat_begin_victory(c,&game,&assets,1);
        CHECK(c->allies[0].reward_experience==130);
        pal3_combat_begin_victory(c,&game,&assets,0);
        CHECK(!c->allies[0].reward_experience); /* forced result has no rewards */
        CHECK(pal3_combatant_init(&c->allies[0],1,&game,&assets,101,
            &game.party_members[0],0,&position,32767)==0);
        CHECK(!c->allies[0].field_experience_bonus);
    }
    printf("combat special checks=%u\n",checks);return 0;
}
