#include <stdio.h>
#include <string.h>
#include "bda_sdk.h"
#include "pal3_asset.h"
#include "pal3_game.h"
#include "field_skill_fixture.h"

static pal3_game_t game;
static pal3_asset_bundle_t assets;
static pal3_game_item_disk_t item;
static u32 experience[100];
static pal3_combat_actor_disk_t actors[5];
static unsigned checks;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
void *bda_memset(void *p, int v, bda_size_t n) { return memset(p,v,n); }
void *bda_memcpy(void *p, const void *q, bda_size_t n) { return memcpy(p,q,n); }
void pal3_log_text(const char *s) { (void)s; }
void pal3_log_u32(const char *s, u32 n) { (void)s; (void)n; }
const pal3_game_item_disk_t *pal3_asset_find_game_item(const pal3_asset_bundle_t *a, u32 id)
{ (void)a; return id==item.item_id ? &item : 0; }
const pal3_combat_actor_disk_t *pal3_asset_find_combat_actor(const pal3_asset_bundle_t *a, u32 id)
{ u32 i;(void)a;for(i=0;i<5;++i)if(actors[i].actor_id==id)return &actors[i];return 0; }
const pal3_combat_skill_disk_t *pal3_asset_find_combat_skill(const pal3_asset_bundle_t *a, u32 id)
{
    u32 i;
    for(i=0;i<a->combat.skill_count;++i)
        if(a->combat.skills[i].skill_id==id) return &a->combat.skills[i];
    return 0;
}
static void reset(void)
{
    static const u32 ids[5]={101,104,106,107,102};
    u32 i;
    memset(&game,0,sizeof game); memset(&assets,0,sizeof assets); memset(&item,0,sizeof item);
    assets.combat.skills=retail_skills;
    assets.combat.skill_count=sizeof retail_skills/sizeof retail_skills[0];
    assets.combat.level_experience=experience; assets.combat.level_count=100;
    for(i=0;i<100;++i) experience[i]=i*100;
    for(i=0;i<5;++i) {
        static const s32 levels[5]={1,1,14,10,13};
        memset(&actors[i],0,sizeof actors[i]);actors[i].actor_id=ids[i];actors[i].level=levels[i];actors[i].hp=100;
        game.party_members[i].actor_id=ids[i]; game.party_members[i].level=1;
        game.party_members[i].attributes[0]=500; game.party_members[i].current_hp=20;
        game.party_members[i].attributes[1]=500; game.party_members[i].current_sp=500;
        game.party_members[i].attributes[2]=500; game.party_members[i].current_mp=500;
    }
}
static u8 *seed(u32 member, u32 id, u8 level)
{
    pal3_party_member_state_t *m=&game.party_members[member];
    u32 i=m->skill_count++;
    m->skill_ids[i]=id; m->skill_levels[i]=level;
    return &m->skill_usage_counts[i];
}
static int has(u32 member,u32 id)
{
    u32 i;
    for(i=0;i<game.party_members[member].skill_count;++i)
        if(game.party_members[member].skill_ids[i]==id) return 1;
    return 0;
}
int main(void)
{
    u32 i,actor,pass;
    u8 *usage;
    reset(); game.party_members[0].level=3;
    CHECK(pal3_game_refresh_skills(&game,&assets)==0 && !has(0,4102));
    game.party_members[0].level=4;
    CHECK(pal3_game_refresh_skills(&game,&assets)==1 && has(0,4102));
    CHECK(pal3_game_refresh_skills(&game,&assets)==0);
    game.party_members[0].level=43; pal3_game_refresh_skills(&game,&assets);
    CHECK(!has(0,4105));
    game.party_members[0].level=44; pal3_game_refresh_skills(&game,&assets);
    CHECK(has(0,4105) && !has(0,4106));
    game.party_members[0].level=58; pal3_game_refresh_skills(&game,&assets);
    CHECK(!has(0,4106) && !has(0,4103) && !has(0,4104) && !has(0,4202));
    game.party_members[0].level=99;pal3_game_refresh_skills(&game,&assets);
    CHECK(!has(0,4106));
    CHECK(pal3_game_skill_add(&game,&assets,101,4106)>=0 && has(0,4106));
    game.party_members[1].level=14; pal3_game_refresh_skills(&game,&assets);
    CHECK(!has(1,4202));
    game.party_members[1].level=15; pal3_game_refresh_skills(&game,&assets);
    CHECK(has(1,4202) && !has(1,4102));
    reset(); game.party_members[0].level=34; seed(0,302,3); seed(0,319,2);
    CHECK(pal3_game_refresh_skills(&game,&assets)>0 && !has(0,326));
    game.party_members[0].level=35;
    CHECK(pal3_game_refresh_skills(&game,&assets)==1 && has(0,326));
    CHECK(pal3_game_refresh_skills(&game,&assets)==0);
    reset(); game.party_members[0].level=35; usage=seed(0,302,2); *usage=34; seed(0,319,2);
    CHECK(pal3_game_refresh_skills(&game,&assets)>0 && !has(0,326));
    CHECK(pal3_game_skill_use_outside(&game,&assets,0,302,0)==PAL3_OUTSIDE_SKILL_OK);
    CHECK(game.party_members[0].skill_levels[0]==3 && *usage==35 && has(0,326));
    reset(); game.party_members[0].level=35; seed(0,302,3); seed(0,319,1);
    pal3_game_refresh_skills(&game,&assets); CHECK(!has(0,326));
    game.party_members[0].skill_levels[1]=2;
    CHECK(pal3_game_refresh_skills(&game,&assets)==1 && has(0,326));
    reset(); game.party_members[2].level=35; seed(2,302,3); seed(2,319,2);
    CHECK(pal3_game_refresh_skills(&game,&assets)>0 && !has(2,326));
    reset(); game.party_members[0].level=45;
    seed(0,319,4); seed(0,302,3); seed(0,313,4); seed(0,303,4);
    CHECK(pal3_game_refresh_skills(&game,&assets)>0);
    CHECK(has(0,326) && has(0,328) && has(0,329));
    reset(); game.party_members[0].level=3;
    item.item_id=6426; item.special_type=15; item.place_of_use=2; item.target_range=1;
    pal3_game_inventory_add(&game,6426,1);
    CHECK(pal3_game_item_use_outside(&game,&assets,6426,0)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(game.party_members[0].level==4 && has(0,4102));
    reset(); game.party_members[0].level=4;
    item.item_id=6409; item.special_type=7; item.place_of_use=2; item.target_range=1;
    pal3_game_inventory_add(&game,6409,1);
    CHECK(pal3_game_item_use_outside(&game,&assets,6409,0)==PAL3_OUTSIDE_ITEM_OK);
    CHECK(has(0,306) && has(0,4102) && !has(0,307));
    reset(); game.party_mask=2; game.party_members[1].level=44;
    CHECK(pal3_game_average_level(&game,&assets,0,0)==44);
    CHECK(has(0,4102) && has(0,4105));
    reset(); game.party_members[0].level=4;
    for(i=0;i<64;++i) seed(0,60000+i,1);
    CHECK(pal3_game_refresh_skills(&game,&assets)==-4);
    CHECK(game.party_members[0].skill_count==64 && !has(0,4102));
    /* All five actors' real eligible elemental chains, composites and
     * level-earned techniques fit together, including proficiency unlocks. */
    reset();
    for(actor=0;actor<5;++actor) {
        static const u32 base[]={301,306,311,316,321};
        game.party_members[actor].level=99;
        for(i=0;i<5;++i) {
            const pal3_combat_skill_disk_t *s=pal3_asset_find_combat_skill(&assets,base[i]);
            if(s->applicable_actors[actor]) seed(actor,base[i],4);
        }
    }
    for(pass=0;pass<8;++pass) {
        CHECK(pal3_game_refresh_skills(&game,&assets)>=0);
        for(actor=0;actor<5;++actor)
            for(i=0;i<game.party_members[actor].skill_count;++i)
                game.party_members[actor].skill_levels[i]=4;
    }
    for(actor=0;actor<5;++actor) {
        CHECK(game.party_members[actor].skill_count>16 && game.party_members[actor].skill_count<64);
        for(i=0;i<game.party_members[actor].skill_count;++i)
            CHECK(pal3_asset_find_combat_skill(&assets,game.party_members[actor].skill_ids[i])->skill_type!=4);
    }
    CHECK(!has(0,4103) && !has(0,4104) && !has(0,4106) && !has(2,4305) && !has(3,4402));
    reset();usage=seed(0,301,4);*usage=200;
    CHECK(pal3_game_seed_initial_skills(&game,&assets)==13);
    CHECK(game.party_members[0].skill_levels[0]==4 && game.party_members[0].skill_usage_counts[0]==200);
    CHECK(pal3_game_seed_initial_skills(&game,&assets)==0);
    CHECK(!has(0,4101) && !has(1,4201) && !has(3,4402));
    /* Seed transactions must not add to early members if a later member
     * is full; existing skills and usage remain untouched. */
    reset();for(i=0;i<64;++i)seed(4,60000+i,1);
    CHECK(pal3_game_seed_initial_skills(&game,&assets)==-4);
    CHECK(game.party_members[0].skill_count==0 && game.party_members[4].skill_count==64);
    reset();CHECK(pal3_game_progression_reset(&game,&assets)==0);
    CHECK(!has(0,4101) && !has(1,4201));
    /* M10/1005 and Q06/1204 are the actual story grants, after which
     * later migration must preserve them rather than remove them. */
    CHECK(pal3_game_skill_add(&game,&assets,101,4101)>=0 && has(0,4101));
    CHECK(pal3_game_skill_add(&game,&assets,104,4201)>=0 && has(1,4201));
    CHECK(pal3_game_seed_initial_skills(&game,&assets)==0);
    CHECK(has(0,4101) && has(1,4201));
    CHECK(has(0,301) && has(1,321) && has(2,311) && has(2,312));
    CHECK(has(3,316) && has(3,317) && has(3,318));
    CHECK(has(4,306) && has(4,307) && has(4,308));
    for(actor=2;actor<5;++actor) {
        const u32 ids[3]={311,316,306};int found=0;
        for(i=0;i<game.party_members[actor].skill_count;++i)
            if(game.party_members[actor].skill_ids[i]==ids[actor-2]) {
                CHECK(game.party_members[actor].skill_levels[i]==4);
                CHECK(game.party_members[actor].skill_usage_counts[i]==45);found=1;
            }
        CHECK(found);
    }
    printf("field skill growth checks=%u\n",checks);
    return 0;
}
