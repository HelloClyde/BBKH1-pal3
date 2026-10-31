#include <stdio.h>
#include <string.h>
#include "../src/sce_vm.c"
static pal3_game_t game;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL %d %s\n",__LINE__,#x); return 1; } } while (0)
void *bda_memset(void *p,int n,bda_size_t size) { return memset(p,n,size); }
void pal3_log_u32(const char *s,u32 n) { (void)s;(void)n; }
int main(void)
{
    static const u32 orbs[]={6119,6120,6122,6123};
    unsigned i,pass;
    for(i=0;i<4;++i) {
        game.inventory[i].item_id=orbs[i];game.inventory[i].count=1;
    }
    game.inventory[4].item_id=6307;game.inventory[4].count=5;
    game.inventory_count=5;
    /* The actual Q08 branch removes each unique orb twice. */
    for(pass=0;pass<2;++pass)for(i=0;i<4;++i) {
        CHECK(pal3_vm_remove_story_item(&game,(s32)orbs[i])==0);
        CHECK(pal3_game_inventory_count(&game,orbs[i])==0);
    }
    CHECK(game.inventory_count==1);
    CHECK(game.inventory[0].item_id==6307 && game.inventory[0].count==5);
    CHECK(pal3_vm_remove_story_item(&game,6307)==0);
    CHECK(pal3_game_inventory_count(&game,6307)==4);
    /* Trading/crafting still cannot spend unavailable quantities. */
    CHECK(pal3_game_inventory_remove(&game,6119,1)==-2);
    CHECK(pal3_game_inventory_remove(&game,6307,5)==-2);
    CHECK(pal3_game_inventory_count(&game,6307)==4);
    CHECK(pal3_vm_remove_story_item(&game,0)<0);
    CHECK(pal3_vm_remove_story_item(&game,-1)<0);
    CHECK(pal3_vm_remove_story_item(0,6119)<0);
    printf("story inventory checks=%u\n",checks);return 0;
}
