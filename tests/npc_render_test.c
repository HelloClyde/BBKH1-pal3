#include <stdio.h>
#include <string.h>
/* Exercise the exact private frame selector without adding a production API. */
#include "../src/renderer.c"
static unsigned checks;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr,"FAIL %d: %s\n",__LINE__,#c);return 1;} } while(0)
static pal3_game_t game;
static pal3_asset_bundle_t bundle;
int main(void)
{
    pal3_actor_info_t info={0};
    pal3_actor_asset_t actor={0};
    pal3_npc_t npc={0};
    pal3_manifest_entry_disk_t entries[3]={{0}};
    static const char actions[]="C01\0J02\0" "30\0";
    unsigned i;
    info.frame_count=5;actor.info=&info;actor.duration_ticks=8;
    game.logic_ticks=6;
    CHECK(pal3_npc_animation_frame(&actor,&game,&npc)==3);
    npc.initial_hold_frozen=1;
    CHECK(pal3_npc_animation_frame(&actor,&game,&npc)==0);
    npc.action_active=1;npc.action_ticks=4;
    CHECK(pal3_npc_animation_frame(&actor,&game,&npc)==2);
    npc.action_hold=1;
    CHECK(pal3_npc_animation_frame(&actor,&game,&npc)==4);
    npc.moving=1;npc.movement_ticks=2;
    CHECK(pal3_npc_animation_frame(&actor,&game,&npc)==1);
    npc.moving=0;npc.action_active=0;npc.initial_hold_frozen=0;game.logic_ticks=14;
    CHECK(pal3_npc_animation_frame(&actor,&game,&npc)==3);
    info.frame_count=1;
    CHECK(pal3_npc_animation_frame(&actor,&game,&npc)==0);
    bundle.manifest.strings=actions;bundle.manifest.strings_size=sizeof actions;
    for(i=0;i<3;++i) {
        entries[i].kind=PAL3_MANIFEST_ENTRY_ACTOR;
        entries[i].actor_id=(u16)(i==0?108:i==1?110:289);
        entries[i].action_offset=i*4;
        bundle.actor_clip_entries[i]=&entries[i];bundle.actor_clip_cache[i].info=&info;
        CHECK(pal3_asset_default_actor_clip(&bundle,entries[i].actor_id)==&bundle.actor_clip_cache[i]);
    }
    CHECK(!pal3_asset_default_actor_clip(&bundle,288));
    CHECK(PAL3_ACTOR_CLIP_CACHE_CAPACITY>=114u);
    printf("NPC render checks=%u\n",checks);
    return 0;
}
