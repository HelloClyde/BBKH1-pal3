#include <stdio.h>
#include <string.h>
#include "pal3_chest_menu.h"
static pal3_game_t game;
static pal3_asset_bundle_t assets;
static pal3_menu_t menu;
static unsigned calls, checks;
static int outcome;
static u8 last_member;
#define CHECK(c) do { ++checks;if(!(c)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#c);return 1;} } while(0)
void pal3_menu_open(pal3_menu_t *m,const pal3_input_state_t *i)
{m->open=1;m->touch_latched=i?i->pointer_down:0;}
void pal3_menu_close(pal3_menu_t *m) {m->open=0;m->mode=0;}
void pal3_menu_set_status(pal3_menu_t *m,const char *s) {(void)m;(void)s;}
int pal3_game_actor_in_team(const pal3_game_t *g,u32 actor)
{(void)g;return actor==101 || actor==106 || actor==107;}
int pal3_game_pickup_as(pal3_game_t *g,const pal3_asset_bundle_t *a,u16 object,u8 member)
{(void)a;if(object!=39)return -1;++calls;last_member=member;g->pending_chest=0;return outcome;}
static void key(u32 pressed)
{
    pal3_input_state_t i;memset(&i,0,sizeof i);i.pressed=pressed;menu.touch_latched=0;
    pal3_chest_menu_update(&menu,&game,&assets,&i);
}
static void touch(u16 x,u16 y)
{
    pal3_input_state_t i;memset(&i,0,sizeof i);i.pointer_down=1;i.pointer_x=x;i.pointer_y=y;
    menu.touch_latched=0;pal3_chest_menu_update(&menu,&game,&assets,&i);
}
static void open(void)
{game.pending_chest=40;pal3_chest_menu_open(&menu,&game,0);}
int main(void)
{
    const pal3_chest_menu_view_t *v=pal3_chest_menu_view();
    static const u32 ids[5]={101,104,106,107,102};unsigned n;
    memset(&game,0,sizeof game);memset(&assets,0,sizeof assets);memset(&menu,0,sizeof menu);
    for(n=0;n<5;++n) {game.party_members[n].actor_id=ids[n];game.party_members[n].current_hp=100;}
    game.party_members[2].current_hp=0;
    open();CHECK(menu.open && menu.mode==PAL3_MENU_MODE_CHEST && v->member==0 && v->object_id==39);
    key(PAL3_ACTION_DOWN);CHECK(v->member==3); /* Skip absent and knocked-out members. */
    key(PAL3_ACTION_DOWN);CHECK(v->member==0);
    key(PAL3_ACTION_UP);CHECK(v->member==3);
    key(PAL3_ACTION_CANCEL);CHECK(!menu.open && !calls && !game.pending_chest);
    open();touch(60,90);CHECK(v->member==0 && !calls);
    touch(60,145);CHECK(v->member==3 && !calls);
    outcome=-7;touch(220,215);CHECK(v->stage==1 && v->result==-7 && calls==1 && last_member==3);
    CHECK(!game.pending_chest && menu.open);
    {
        pal3_input_state_t i;memset(&i,0,sizeof i);i.pointer_down=1;i.pointer_x=220;i.pointer_y=215;
        pal3_chest_menu_update(&menu,&game,&assets,&i);CHECK(calls==1 && v->stage==1);
    }
    key(PAL3_ACTION_CONFIRM);CHECK(v->stage==0 && calls==1);
    key(PAL3_ACTION_DOWN);CHECK(v->member==0);
    outcome=-8;key(PAL3_ACTION_CONFIRM);CHECK(v->stage==1 && calls==2 && last_member==0);
    key(PAL3_ACTION_CONFIRM);CHECK(!menu.open && calls==2);
    open();outcome=0;key(PAL3_ACTION_CONFIRM);CHECK(v->stage==1 && calls==3);
    key(PAL3_ACTION_CONFIRM);CHECK(!menu.open && calls==3);
    open();outcome=-6;key(PAL3_ACTION_CONFIRM);CHECK(v->result==-6 && calls==4);
    key(PAL3_ACTION_CONFIRM);CHECK(v->stage==0 && calls==4);
    touch(50,215);CHECK(!menu.open && !game.pending_chest && calls==4);
    for(n=0;n<5;++n)game.party_members[n].current_hp=0;
    open();key(PAL3_ACTION_CONFIRM);CHECK(v->member==PAL3_MENU_PARTY_NONE && calls==4);
    key(PAL3_ACTION_CANCEL);CHECK(!menu.open);
    printf("chest menu checks=%u\n",checks);return 0;
}
