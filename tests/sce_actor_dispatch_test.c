#include <stdio.h>
#include <string.h>
#include "../src/sce_vm.c"
static pal3_game_t game;
static pal3_asset_bundle_t assets;
static pal3_scn_role_disk_t roles[2];
static unsigned checks;
static unsigned preparations;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL %d %s\n",__LINE__,#x); return 1; } } while (0)
void pal3_log_u32(const char *s,u32 n) { (void)s;(void)n; }
int pal3_game_prepare_main_role(pal3_game_t *g,pal3_asset_bundle_t *a,s32 id)
{ (void)g;(void)a;++preparations;return id>=1 && id<=5 ? 0 : -1; }
int main(void)
{
    pal3_script_instruction_disk_t ins;
    static const unsigned commands[]={20,21,22,23,24,28,29,71,72,89,116,
        135,136,201,203,205,206,207,208,209,210,214,221};
    unsigned i;
    memset(&ins,0,sizeof ins);assets.scene.roles=roles;
    for(i=0;i<sizeof commands/sizeof commands[0];++i) {
        ins.opcode=commands[i];ins.operands[0]=285;
        CHECK(pal3_vm_absent_scene_actor_command(&ins,&assets,&game));
        /* An authored NPC lost by the loader must still report an error. */
        roles[0].index=285;assets.scene.role_count=1;
        CHECK(!pal3_vm_absent_scene_actor_command(&ins,&assets,&game));
        assets.scene.role_count=0;game.npc_count=1;
        game.npcs[0].source_role_index=285;
        CHECK(!pal3_vm_absent_scene_actor_command(&ins,&assets,&game));
        game.npc_count=0;
    }
    ins.opcode=22;
    for(i=0;i<=5;++i) {
        ins.operands[0]=i;
        CHECK(!pal3_vm_absent_scene_actor_command(&ins,&assets,&game));
    }
    ins.operands[0]=0xfffffffeu;
    CHECK(!pal3_vm_absent_scene_actor_command(&ins,&assets,&game));
    ins.operands[0]=65536;
    CHECK(!pal3_vm_absent_scene_actor_command(&ins,&assets,&game));
    ins.operands[0]=0xffffffffu;game.controlled_actor_id=12;
    CHECK(pal3_vm_absent_scene_actor_command(&ins,&assets,&game));
    game.controlled_actor_id=0;
    CHECK(!pal3_vm_absent_scene_actor_command(&ins,&assets,&game));
    /* Party attributes, dialogue portraits and scene objects use other IDs. */
    ins.operands[0]=12;
    ins.opcode=41;CHECK(!pal3_vm_absent_scene_actor_command(&ins,&assets,&game));
    ins.opcode=67;CHECK(!pal3_vm_absent_scene_actor_command(&ins,&assets,&game));
    ins.opcode=85;CHECK(!pal3_vm_absent_scene_actor_command(&ins,&assets,&game));
    preparations=0;ins.operands[0]=1;ins.opcode=28;
    CHECK(!pal3_vm_absent_scene_actor_command(&ins,&assets,&game));
    CHECK(preparations==0); /* RoleActive(1,0) must not load optional models. */
    ins.opcode=23;
    CHECK(!pal3_vm_absent_scene_actor_command(&ins,&assets,&game));
    CHECK(preparations==1); /* Facing before TeamOpen needs a hidden actor. */
    CHECK(pal3_vm_path_unreachable(-2));CHECK(pal3_vm_path_unreachable(-3));
    CHECK(pal3_vm_path_unreachable(-4));CHECK(pal3_vm_path_unreachable(-6));
    CHECK(!pal3_vm_path_unreachable(-1));CHECK(!pal3_vm_path_unreachable(-5));
    CHECK(!pal3_vm_path_unreachable(-7));CHECK(!pal3_vm_path_unreachable(0));
    printf("scene actor dispatch checks=%u\n",checks);return 0;
}
