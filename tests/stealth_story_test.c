#include <stdio.h>
#include <string.h>
#include "../src/game.c"
static pal3_game_t game;
static pal3_asset_bundle_t assets;
static pal3_nav_layer_disk_t layer;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL %d %s\n",__LINE__,#x); return 1; } } while (0)
void pal3_log_u32(const char *s,u32 n) { (void)s;(void)n; }
void pal3_log_text(const char *s) { (void)s; }
void *bda_memset(void *p,int value,bda_size_t size) { return memset(p,value,size); }
void *bda_memcpy(void *p,const void *source,bda_size_t size) { return memcpy(p,source,size); }
const pal3_scene_object_animation_disk_t *pal3_asset_find_object_animation(
    const pal3_scene_asset_t *scene,u16 object_id)
{ (void)scene;(void)object_id;return 0; }
int main(void)
{
    unsigned i;assets.current_scene[0]='Q';assets.current_scene[1]='0';assets.current_scene[2]='1';
    layer.step_x_q16=layer.step_z_q16=65536;layer.width=layer.height=256;
    assets.scene.nav_layers=&layer;assets.scene.nav_layer_count=1;
    game.player.world_x_q16=27*65536;game.player.world_z_q16=118*65536;
    game.hide_fight_active=1;game.triggers_enabled=1;game.trigger_count=7;
    CHECK(!pal3_game_hide_fight_update(&game,&assets));CHECK(game.hide_fight_active && game.trigger_count==7);
    for(i=6308;i<=6310;++i) {
        game.inventory_count=1;game.inventory[0].item_id=i;game.inventory[0].count=1;
        game.hide_fight_active=1;game.triggers_enabled=0;
        CHECK(!pal3_game_hide_fight_update(&game,&assets));CHECK(game.hide_fight_active);
        game.triggers_enabled=1;
        CHECK(pal3_game_hide_fight_update(&game,&assets)==1);
        CHECK(!game.hide_fight_active && game.last_trigger_proc_id==1701 && game.trigger_count==i-6300);
        CHECK(pal3_game_inventory_count(&game,i)==1);
    }
    assets.current_scene[2]='9';game.inventory_count=0;
    game.player.world_x_q16=23*65536;game.player.world_z_q16=93*65536;
    CHECK(pal3_game_hide_fight_succeeded(&game,&assets));
    game.player.world_x_q16=30*65536;game.player.world_z_q16=96*65536;
    CHECK(pal3_game_hide_fight_succeeded(&game,&assets));
    game.player.world_x_q16=31*65536;CHECK(!pal3_game_hide_fight_succeeded(&game,&assets));
    game.player.world_x_q16=23*65536;game.player.world_z_q16=92*65536;CHECK(!pal3_game_hide_fight_succeeded(&game,&assets));
    game.player.world_z_q16=93*65536;game.player.nav_layer=1;CHECK(!pal3_game_hide_fight_succeeded(&game,&assets));
    /* A scene transition consumes only scene-local requests. The stealth
     * course and monotonically increasing event sequence span room changes. */
    assets.scene.nav_layer_count=0;
    game.pending_chest=7;game.pending_floor=12;
    game.hide_fight_active=1;game.trigger_count=123;
    pal3_game_scene_changed(&game,&assets);
    CHECK(!game.pending_chest && !game.pending_floor);
    CHECK(game.hide_fight_active==1 && game.trigger_count==123);
    printf("stealth story checks=%u\n",checks);return 0;
}
