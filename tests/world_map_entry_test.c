#include <stdio.h>
#include <string.h>
#include "../src/sce_vm.c"
static pal3_sce_vm_t vm;
static pal3_game_t game;
static pal3_asset_bundle_t assets;
static pal3_script_asset_t script;
static pal3_asset_result_t script_result, image_result;
static unsigned loads, checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL %d %s\n",__LINE__,#x); return 1; } } while (0)
void pal3_log_text(const char *s) { (void)s; }
void pal3_log_u32(const char *s,u32 n) { (void)s;(void)n; }
u8 pal3_game_world_map_region_get(const pal3_game_t *g,u32 region) { return g->world_map_regions[region]; }
u32 pal3_game_world_map_selectable_count(const pal3_game_t *g) { u32 n=0,i;for(i=0;i<38;++i)n+=g->world_map_regions[i]==2;return n; }
pal3_asset_result_t pal3_asset_bundle_load_script(pal3_asset_bundle_t *a,const char *name,const pal3_script_asset_t **out)
{ (void)a;if(memcmp(name,"BIGMAP",7))return PAL3_ASSET_ERR_READ; ++loads;*out=script_result==PAL3_ASSET_OK ? &script:0;return script_result; }
pal3_asset_result_t pal3_asset_bundle_load_portrait(pal3_asset_bundle_t *a,const char *name)
{ (void)a;(void)name;return image_result; }
int main(void)
{
    game.sword_enabled=1;
    CHECK(pal3_sce_vm_open_world_map(&vm,&assets,&game)<0 && !loads);
    game.sword_skill_enabled=1;game.combat.active=1;
    CHECK(pal3_sce_vm_open_world_map(&vm,&assets,&game)<0 && !loads);
    game.combat.active=0;vm.state=PAL3_SCE_VM_RUNNING;
    CHECK(pal3_sce_vm_open_world_map(&vm,&assets,&game)<0 && !loads);
    vm.state=PAL3_SCE_VM_IDLE;vm.stack_depth=1;
    CHECK(pal3_sce_vm_open_world_map(&vm,&assets,&game)<0 && !loads);
    vm.stack_depth=0;game.world_map_regions[9]=1;game.world_map_regions[10]=2;
    CHECK(pal3_sce_vm_open_world_map(&vm,&assets,&game)==0);
    CHECK(vm.state==PAL3_SCE_VM_WAIT_WORLD_MAP && vm.world_map_script==&script);
    CHECK(vm.world_map_selection==10 && vm.world_map_touch_latched && !vm.stack_depth);
    vm.state=PAL3_SCE_VM_IDLE;image_result=PAL3_ASSET_ERR_READ;
    CHECK(pal3_sce_vm_open_world_map(&vm,&assets,&game)<0 && vm.state==PAL3_SCE_VM_IDLE);
    image_result=PAL3_ASSET_OK;script_result=PAL3_ASSET_ERR_READ;
    CHECK(pal3_sce_vm_open_world_map(&vm,&assets,&game)<0 && vm.state==PAL3_SCE_VM_IDLE);
    /* An authored SwitchRS(13) remains independent of the menu's unlock. */
    script_result=PAL3_ASSET_OK;game.sword_skill_enabled=0;
    CHECK(pal3_vm_world_map_begin(&vm,&assets,&game)==0 && vm.state==PAL3_SCE_VM_WAIT_WORLD_MAP);
    printf("world map entry checks=%u\n",checks);return 0;
}
