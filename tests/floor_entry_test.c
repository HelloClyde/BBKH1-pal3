#include <stdio.h>
#include <string.h>
#include "../src/sce_vm.c"
static pal3_sce_vm_t vm;
static pal3_game_t game;
static pal3_asset_bundle_t assets;
static pal3_script_asset_t script;
static pal3_script_procedure_disk_t procs[4];
static pal3_scn_node_disk_t node;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL %d %s\n",__LINE__,#x); return 1; } } while (0)
void *bda_memset(void *p,int n,bda_size_t s) { return memset(p,n,s); }
void pal3_log_flush(void) {}
void pal3_log_text(const char *s) { (void)s; }
void pal3_log_u32(const char *s,u32 n) { (void)s;(void)n; }
int pal3_game_object_is_active(const pal3_game_t *g,u16 id) { return id<PAL3_MAX_SCENE_OBJECTS && !g->objects[id].disabled; }
static void reset(void) { memset(&vm,0,sizeof vm);vm.script=&script;vm.state=PAL3_SCE_VM_IDLE; }
int main(void)
{
    unsigned i;const unsigned ids[]={101,102,107,108};
    for(i=0;i<4;++i)procs[i].procedure_id=ids[i];
    script.procedures=procs;script.procedure_count=4;
    assets.scene.nodes=&node;assets.scene.node_count=1;
    node.index=11;node.node_type=38;node.parameters[0]=101;
    reset();CHECK(pal3_sce_vm_open_floor(&vm,&assets,&game,11)==0);
    CHECK(vm.state==PAL3_SCE_VM_RUNNING && vm.stack_depth==1 && vm.stack[0].procedure->procedure_id==101);
    reset();node.parameters[0]=0;node.parameters[1]=108;
    CHECK(pal3_sce_vm_open_floor(&vm,&assets,&game,11)==0);CHECK(vm.stack[0].procedure->procedure_id==108);
    reset();node.parameters[0]=107;node.parameters[1]=102;
    CHECK(pal3_sce_vm_open_floor(&vm,&assets,&game,11)==0);
    CHECK(vm.state==PAL3_SCE_VM_WAIT_SELECTION && vm.dialog_option_count==2 && !vm.stack_depth);
    CHECK(!memcmp(pal3_sce_vm_selection_text(&vm,0),"向上",sizeof("向上")));
    CHECK(!memcmp(pal3_sce_vm_selection_text(&vm,1),"向下",sizeof("向下")));
    CHECK(pal3_vm_floor_select(&vm,1)==0);CHECK(vm.stack[0].procedure->procedure_id==102 && !vm.floor_up_procedure_id && !vm.floor_down_procedure_id);
    reset();CHECK(pal3_sce_vm_open_floor(&vm,&assets,&game,11)==0);
    CHECK(pal3_vm_floor_select(&vm,0)==0);CHECK(vm.stack[0].procedure->procedure_id==107);
    reset();node.parameters[0]=999;CHECK(pal3_sce_vm_open_floor(&vm,&assets,&game,11)==-3);CHECK(vm.state==PAL3_SCE_VM_IDLE && !vm.stack_depth);
    node.parameters[0]=107;game.objects[11].disabled=1;CHECK(pal3_sce_vm_open_floor(&vm,&assets,&game,11)<0);
    game.objects[11].disabled=0;node.node_type=17;CHECK(pal3_sce_vm_open_floor(&vm,&assets,&game,11)<0);
    node.node_type=38;node.parameters[0]=node.parameters[1]=0;CHECK(pal3_sce_vm_open_floor(&vm,&assets,&game,11)<0);
    reset();vm.state=PAL3_SCE_VM_WAIT_CONFIRM;node.parameters[0]=101;CHECK(pal3_sce_vm_open_floor(&vm,&assets,&game,11)<0);
    printf("floor entry checks=%u\n",checks);return 0;
}
