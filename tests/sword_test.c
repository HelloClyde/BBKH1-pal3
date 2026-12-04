#include <stdio.h>
#include <string.h>
#include "pal3_game.h"
#include "pal3_sword.h"

static pal3_game_t game, before;
static pal3_asset_bundle_t assets;
static pal3_game_item_disk_t items[9];
static pal3_combat_skill_disk_t skill_source;
static unsigned checks;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr,"FAIL %d: %s\n",__LINE__,#c);return 1; } } while(0)
void *bda_memset(void *p,int v,bda_size_t n) {return memset(p,v,n);}
void *bda_memcpy(void *p,const void *q,bda_size_t n) {return memcpy(p,q,n);}
const pal3_combat_skill_disk_t *pal3_asset_find_combat_skill(const pal3_asset_bundle_t *a,u32 id)
{
    (void)a;return id==skill_source.skill_id?&skill_source:0;
}
const pal3_game_item_disk_t *pal3_asset_find_game_item(const pal3_asset_bundle_t *a,u32 id)
{
    unsigned i;(void)a;
    for(i=0;i<9;++i)if(items[i].item_id==id)return &items[i];
    return 0;
}
static void reset(void)
{
    /* Numeric fixtures read from the retail GDB. */
    static const u32 ids[9]={83001,82106,82212,82213,82004,6603,82111,8101,84001};
    static const u8 types[9]={9,11,11,11,11,11,11,10,7};
    static const s16 attacks[9]={0,90,105,120,200,0,10,0,0};
    static const s16 defenses[9]={1,0,0,0,0,0,0,0,3};
    unsigned i;
    memset(&game,0,sizeof game);memset(&assets,0,sizeof assets);memset(items,0,sizeof items);
    pal3_sword_reset(&game);game.sword_enabled=1;game.party_members[0].actor_id=101;
    for(i=0;i<9;++i) {
        items[i].item_id=ids[i];items[i].item_type=types[i];
        items[i].attribute_impact_values[3]=attacks[i];
        items[i].attribute_impact_values[4]=defenses[i];
    }
    (void)pal3_game_inventory_add(&game,6408,10);
    (void)pal3_game_inventory_add(&game,83001,200);
    (void)pal3_game_inventory_add(&game,82106,1);
    (void)pal3_game_inventory_add(&game,82212,1);
    (void)pal3_game_inventory_add(&game,82213,1);
    (void)pal3_game_inventory_add(&game,82004,1);
    (void)pal3_game_inventory_add(&game,82111,100);
}
int main(void)
{
    pal3_sword_preview_t p;
    pal3_combat_skill_disk_t skill;
    pal3_sword_offering_t offer[2]={{83001,50,0},{82106,1,0}};
    unsigned i;
    reset();CHECK(game.sword.attack==35 && game.sword.sync_rate==10 && game.sword.skill_id==2224);
    CHECK(pal3_sword_ancient_value(83001)==2 && pal3_sword_ancient_value(82106)==67);
    CHECK(pal3_sword_ancient_value(6603)==0 && pal3_sword_ancient_value(123456)==0);
    CHECK(pal3_sword_material_count(&game,&assets,83001)==200);
    game.party_members[0].equipment_item_ids[0]=6603;
    CHECK(pal3_sword_material_count(&game,&assets,6603)==0);
    before=game;
    CHECK(pal3_sword_preview(&game,&assets,0,offer,1,&p)==PAL3_SWORD_OK);
    CHECK(p.state.attack==60 && p.state.sync_rate==20 && p.state.skill_id==2224);
    CHECK(p.soul_used==100 && p.soul_limit==300 && p.state.purified_mask==1);
    CHECK(!memcmp(&game,&before,sizeof game)); /* Cancel just discards preview. */
    CHECK(pal3_sword_purify(&game,&assets,0,offer,1,&p)==PAL3_SWORD_OK);
    CHECK(pal3_game_inventory_count(&game,6408)==9 && pal3_game_inventory_count(&game,83001)==150);
    CHECK(game.sword.sync_rate==20 && game.sword.attack==60);
    before=game;
    CHECK(pal3_sword_purify(&game,&assets,0,offer,1,&p)==PAL3_SWORD_ALREADY_PURIFIED);
    CHECK(!memcmp(&game,&before,sizeof game));
    offer[0].count=1;
    CHECK(pal3_sword_purify(&game,&assets,1,offer,1,&p)==PAL3_SWORD_OK);
    CHECK(game.sword.skill_id==2203); /* Both water sides. */
    offer[0].item_id=82212;
    CHECK(pal3_sword_purify(&game,&assets,4,offer,1,&p)==PAL3_SWORD_OK);
    CHECK(game.sword.attack==111 && game.sword.skill_id==2203 && game.sword.element==3);
    offer[0].item_id=82213;
    CHECK(pal3_sword_purify(&game,&assets,5,offer,1,&p)==PAL3_SWORD_OK);
    CHECK(game.sword.attack==130 && game.sword.skill_id==2210); /* Water/thunder. */
    offer[0].item_id=83001;
    CHECK(pal3_sword_purify(&game,&assets,2,offer,1,&p)==PAL3_SWORD_OK);
    CHECK(game.sword.skill_id==2210);
    CHECK(pal3_sword_purify(&game,&assets,3,offer,1,&p)==PAL3_SWORD_OK);
    CHECK(game.sword.skill_id==2224); /* This three-element mask is a retail fallback. */
    for(i=6;i<9;++i)CHECK(pal3_sword_purify(&game,&assets,(u8)i,offer,1,&p)==PAL3_SWORD_OK);
    offer[0].item_id=82004;
    CHECK(pal3_sword_purify(&game,&assets,9,offer,1,&p)==PAL3_SWORD_OK);
    CHECK(game.sword.attack==220 && game.sword.skill_id==2223 && game.sword.purified_mask==0x3ff);
    CHECK(pal3_sword_purification_count(&game.sword)==10 && pal3_game_inventory_count(&game,6408)==0);
    before=game;
    CHECK(pal3_sword_purify(&game,&assets,9,offer,1,&p)==PAL3_SWORD_ALREADY_PURIFIED);
    CHECK(!memcmp(&game,&before,sizeof game));
    reset();offer[0].item_id=83001;offer[0].count=151;before=game;
    CHECK(pal3_sword_purify(&game,&assets,0,offer,1,&p)==PAL3_SWORD_SOUL_OVERFLOW);
    CHECK(p.soul_used==302 && !memcmp(&game,&before,sizeof game));
    offer[0].count=150;
    CHECK(pal3_sword_preview(&game,&assets,0,offer,1,&p)==PAL3_SWORD_OK && p.soul_used==300);
    offer[0].count=201;
    CHECK(pal3_sword_purify(&game,&assets,0,offer,1,&p)==PAL3_SWORD_NOT_OWNED);
    CHECK(!memcmp(&game,&before,sizeof game));
    offer[0].count=1;offer[1]=offer[0];
    CHECK(pal3_sword_purify(&game,&assets,0,offer,2,&p)==PAL3_SWORD_BAD_MATERIAL);
    offer[0].item_id=6603;
    CHECK(pal3_sword_purify(&game,&assets,0,offer,1,&p)==PAL3_SWORD_BAD_MATERIAL);
    CHECK(!memcmp(&game,&before,sizeof game));
    CHECK(pal3_sword_preview(&game,&assets,10,offer,1,&p)==PAL3_SWORD_INVALID);
    CHECK(pal3_sword_preview(&game,&assets,0,0,0,&p)==PAL3_SWORD_NO_MATERIAL);
    game.sword_enabled=0;
    CHECK(pal3_sword_preview(&game,&assets,0,offer,1,&p)==PAL3_SWORD_LOCKED);
    game.sword_enabled=1;(void)pal3_game_inventory_remove(&game,6408,10);
    CHECK(pal3_sword_preview(&game,&assets,0,offer,1,&p)==PAL3_SWORD_NO_STONE);
    reset();offer[0].item_id=82111;offer[0].count=100;
    CHECK(pal3_sword_purify(&game,&assets,0,offer,1,&p)==PAL3_SWORD_OK);
    CHECK(game.sword.sync_rate==1); /* Clamp, cannot wrap. */
    reset();game.sword_skill_enabled=1;
    game.party_members[0].equipment_item_ids[PAL3_EQUIPMENT_WEAPON]=6603;
    for(i=0;i<19;++i)CHECK(!pal3_sword_charge_attack(&game,101));
    CHECK(game.sword.charge==190 && !pal3_sword_ready(&game,101));
    CHECK(pal3_sword_charge_attack(&game,101) && game.sword.charge==200);
    CHECK(pal3_sword_charge_attack(&game,101) && game.sword.charge==200);
    CHECK(!pal3_sword_charge_attack(&game,104) && game.sword.charge==200);
    game.party_members[0].equipment_item_ids[PAL3_EQUIPMENT_WEAPON]=82106;
    CHECK(!pal3_sword_ready(&game,101));
    game.party_members[0].equipment_item_ids[PAL3_EQUIPMENT_WEAPON]=6603;
    game.sword.charge=0;game.sword.sync_rate=1;
    for(i=0;i<199;++i)CHECK(!pal3_sword_charge_attack(&game,101));
    CHECK(pal3_sword_charge_attack(&game,101) && game.sword.charge==200);
    game.sword.charge=0;game.sword.sync_rate=20;
    for(i=0;i<9;++i)CHECK(!pal3_sword_charge_attack(&game,101));
    CHECK(pal3_sword_charge_attack(&game,101));
    game.sword_skill_enabled=0;CHECK(pal3_sword_ready(&game,101));
    game.sword_enabled=0;CHECK(pal3_sword_ready(&game,101));
    memset(&skill_source,0,sizeof skill_source);
    skill_source.skill_id=2224;skill_source.skill_type=4;skill_source.target_range=4;
    skill_source.attribute_impact_values[0]=-100;
    CHECK(pal3_sword_build_skill(&game,&assets,&skill)==0 && skill.attribute_impact_values[0]==-100);
    game.sword.purified_mask=0x1ff;
    CHECK(pal3_sword_build_skill(&game,&assets,&skill)==0 && skill.attribute_impact_values[0]==-550);
    game.sword.purified_mask=0x3ff;
    CHECK(pal3_sword_build_skill(&game,&assets,&skill)==0 && skill.attribute_impact_values[0]==-550);
    CHECK(skill_source.attribute_impact_values[0]==-100 && game.sword.charge==200);
    game.sword.skill_id=2203;skill_source.skill_id=2203;
    skill_source.attribute_impact_values[0]=-150;skill_source.combat_state_impact_types[7]=1;
    CHECK(pal3_sword_build_skill(&game,&assets,&skill)==0 && skill.attribute_impact_values[0]==-150 &&
        skill.combat_state_impact_types[7]==1 && skill.target_range==4);
    skill_source.skill_type=2;
    CHECK(pal3_sword_build_skill(&game,&assets,&skill)<0);
    printf("sword checks=%u\n",checks);return 0;
}
