#include <stdio.h>
#include <string.h>
#include "pal3_game.h"
static pal3_game_t game, before;
static pal3_asset_bundle_t assets;
static pal3_scn_role_disk_t role;
static pal3_actor_asset_t clip;
static u16 loaded;
static unsigned loads, checks;
static int fail;
static char name[16];
static int same(const char *a,const char *b) { while(*a && *a==*b){++a;++b;} return *a==*b; }
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL %d %s\n",__LINE__,#x);return 1; } } while(0)
const pal3_actor_asset_t *pal3_asset_find_actor_clip(
    const pal3_asset_bundle_t *a,u16 actor,const char *action)
{ (void)a;return loaded==actor && same(name,action)?&clip:0; }
pal3_asset_result_t pal3_asset_bundle_load_actor_clip(
    pal3_asset_bundle_t *a,u16 actor,const char *action)
{ (void)a;++loads;loaded=actor;snprintf(name,sizeof(name),"%s",action);return fail?PAL3_ASSET_ERR_READ:PAL3_ASSET_OK; }
int main(void)
{
    /* Actual Q01/1902 LoadAct(12,j27): hidden actor, no pose mutation. */
    game.npc_count=1;game.npcs[0].source_role_index=12;
    game.npcs[0].actor_id=103;game.npcs[0].action_ticks=17;
    memcpy(game.npcs[0].action_name,"C01",4);before=game;
    CHECK(pal3_game_role_preload_action(&game,&assets,12,"j27")==0);
    CHECK(loaded==103 && loads==1 && same(name,"j27"));
    CHECK(memcmp(&before,&game,sizeof(game))==0);
    CHECK(pal3_game_role_preload_action(&game,&assets,12,"j27")==0 && loads==1);
    /* Original Q16/1301 still prefetches Snow's Z12 without spawning her. */
    game.npc_count=0;before=game;
    CHECK(pal3_game_role_preload_action(&game,&assets,1,"z12")==0);
    CHECK(loaded==104 && same(name,"z12"));
    CHECK(memcmp(&before,&game,sizeof(game))==0);
    /* Scene metadata also resolves a role not instantiated yet. */
    role.index=12;role.name_offset=0;assets.scene.roles=&role;
    assets.scene.role_count=1;assets.scene.scn_strings="103";
    assets.scene.scn_strings_size=4;
    CHECK(pal3_game_role_preload_action(&game,&assets,12,"J27")==0 && loaded==103);
    game.controlled_actor_id=0;
    CHECK(pal3_game_role_preload_action(&game,&assets,-1,"C01")==0 && loaded==101);
    game.controlled_actor_id=1;
    CHECK(pal3_game_role_preload_action(&game,&assets,-1,"Z12")==0 && loaded==104);
    CHECK(pal3_game_role_preload_action(&game,&assets,77,"J27")==-2);
    CHECK(pal3_game_role_preload_action(0,&assets,1,"Z12")==-1);
    CHECK(pal3_game_role_preload_action(&game,0,1,"Z12")==-1);
    CHECK(pal3_game_role_preload_action(&game,&assets,1,"")==-1);
    fail=1;CHECK(pal3_game_role_preload_action(&game,&assets,12,"missing")==-3);
    printf("action preload checks=%u\n",checks);return 0;
}
