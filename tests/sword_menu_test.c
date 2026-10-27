#include <stdio.h>
#include <string.h>
#include "pal3_game.h"
#include "pal3_sword_menu.h"

static pal3_game_t game, before;
static pal3_asset_bundle_t assets;
static pal3_menu_t menu;
static pal3_game_item_disk_t items[3];
static unsigned checks;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr,"FAIL %d: %s\n",__LINE__,#c);return 1; } } while(0)
void *bda_memset(void *p,int v,bda_size_t n) { return memset(p,v,n); }
void *bda_memcpy(void *p,const void *q,bda_size_t n) { return memcpy(p,q,n); }
void pal3_menu_set_status(pal3_menu_t *m,const char *s)
{ snprintf(m->status,sizeof m->status,"%s",s); }
const pal3_game_item_disk_t *pal3_asset_find_game_item(const pal3_asset_bundle_t *a,u32 id)
{ unsigned i;(void)a;for(i=0;i<3;++i)if(items[i].item_id==id)return &items[i];return 0; }

static void key(u32 pressed)
{
    pal3_input_state_t input;
    memset(&input,0,sizeof input);input.pressed=pressed;
    pal3_sword_menu_update(&menu,&game,&assets,&input);
}
static void touch(u16 x,u16 y)
{
    pal3_input_state_t input;
    memset(&input,0,sizeof input);input.pointer_down=1;input.pointer_x=x;input.pointer_y=y;
    menu.touch_latched=0;pal3_sword_menu_update(&menu,&game,&assets,&input);
}
static void reset(void)
{
    memset(&game,0,sizeof game);memset(&assets,0,sizeof assets);memset(&menu,0,sizeof menu);
    memset(items,0,sizeof items);items[0].item_id=83001;items[0].item_type=9;
    items[0].attribute_impact_values[4]=1;items[1].item_id=82106;items[1].item_type=11;
    items[1].attribute_impact_values[3]=90;items[2].item_id=6603;items[2].item_type=11;
    pal3_sword_reset(&game);game.sword_enabled=1;
    pal3_game_inventory_add(&game,6408,2);pal3_game_inventory_add(&game,83001,50);
    pal3_game_inventory_add(&game,82106,1);pal3_game_inventory_add(&game,6603,1);
    menu.open=1;menu.mode=PAL3_MENU_MODE_ITEMS;menu.justice_selected=300;
}
int main(void)
{
    const pal3_sword_menu_view_t *v=pal3_sword_menu_view();
    unsigned i;
    reset();game.sword_enabled=0;before=game;
    pal3_sword_menu_open(&menu,&game,&assets);
    CHECK(menu.mode==PAL3_MENU_MODE_ITEMS && !memcmp(menu.status,"STORY LOCKED",13));
    CHECK(!memcmp(&game,&before,sizeof game));
    game.sword_enabled=1;pal3_sword_menu_open(&menu,&game,&assets);before=game;
    CHECK(menu.mode==PAL3_MENU_MODE_SWORD && v->stage==0 && v->count==2);
    CHECK(v->offers[0].item_id==83001 && v->offers[1].item_id==82106);
    key(PAL3_ACTION_UP);CHECK(v->region==8);
    key(PAL3_ACTION_RIGHT);CHECK(v->region==9);
    key(PAL3_ACTION_DOWN);CHECK(v->region==1);
    key(PAL3_ACTION_LEFT);CHECK(v->region==0);
    key(PAL3_ACTION_CONFIRM);CHECK(v->stage==1);
    key(PAL3_ACTION_CONFIRM);CHECK(v->stage==1 && v->preview.status==PAL3_SWORD_NO_MATERIAL);
    for(i=0;i<55;++i)key(PAL3_ACTION_RIGHT);
    CHECK(v->offers[0].count==50 && v->preview.soul_used==100);
    key(PAL3_ACTION_CONFIRM);CHECK(v->stage==2 && v->preview.state.attack==60);
    CHECK(v->preview.state.sync_rate==20 && !memcmp(&game,&before,sizeof game));
    key(PAL3_ACTION_CANCEL);CHECK(v->stage==1 && v->offers[0].count==50);
    key(PAL3_ACTION_CANCEL);CHECK(v->stage==0);
    key(PAL3_ACTION_CANCEL);CHECK(menu.mode==PAL3_MENU_MODE_ITEMS && menu.justice_selected==300);
    CHECK(!memcmp(&game,&before,sizeof game));
    pal3_sword_menu_open(&menu,&game,&assets);key(PAL3_ACTION_CONFIRM);
    touch(180,215);CHECK(v->offers[0].count==1);
    {
        pal3_input_state_t held;memset(&held,0,sizeof held);
        held.pointer_down=1;held.pointer_x=180;held.pointer_y=215;
        pal3_sword_menu_update(&menu,&game,&assets,&held);
        CHECK(v->offers[0].count==1); /* One change per touch, no repeated consumption. */
    }
    touch(100,215);CHECK(v->offers[0].count==0);
    touch(100,215);CHECK(v->offers[0].count==0);
    touch(180,215);touch(260,215);CHECK(v->stage==2);
    touch(220,215);CHECK(v->stage==0 && game.sword.purified_mask==1);
    CHECK(pal3_game_inventory_count(&game,6408)==1 && pal3_game_inventory_count(&game,83001)==49);
    CHECK(v->offers[0].count==0 && !memcmp(menu.status,"PURIFIED",9));
    before=game;key(PAL3_ACTION_CONFIRM);
    CHECK(v->stage==0 && !memcmp(menu.status,"ALREADY PURIFIED",17));
    CHECK(!memcmp(&game,&before,sizeof game));
    touch(170,60);CHECK(v->region==1 && v->stage==0);
    touch(170,60);CHECK(v->stage==1);
    touch(60,70);CHECK(v->selected==1);
    touch(180,215);touch(260,215);CHECK(v->stage==2);
    /* Revalidate at final confirmation, even if inventory changed during review. */
    pal3_game_inventory_remove(&game,6408,1);before=game;
    touch(220,215);CHECK(v->stage==1 && v->preview.status==PAL3_SWORD_NO_STONE);
    CHECK(!memcmp(&game,&before,sizeof game));
    pal3_game_inventory_add(&game,6408,1);touch(260,215);touch(220,215);
    CHECK(game.sword.purified_mask==3 && game.sword.skill_id==2203);
    CHECK(pal3_game_inventory_count(&game,82106)==0 && v->count==1);
    CHECK(v->selected==0 && v->offers[0].count==0);
    printf("sword menu checks=%u\n",checks);return 0;
}
