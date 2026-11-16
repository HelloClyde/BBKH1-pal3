/* Real save.c and game.c switch storage, with memory-backed firmware I/O.
 * Scene rendering, resource loading and audio are outside this test's scope. */
#include <stdio.h>
#include <string.h>
#define pal3_game_progression_reset test_progression_reset
#define pal3_game_scene_changed test_scene_changed
#define pal3_game_restore_player test_restore_player
#define pal3_game_equipment_item_applicable test_equipment_applicable
#define pal3_game_party_attribute_effective test_party_attribute
#define pal3_game_refresh_skills test_refresh_skills
#include "../src/save.c"
#include "field_skill_fixture.h"
#include "pal3_save_preview.h"

static unsigned char disk[65536], snapshot[65536], v5_fixture[65536];
static unsigned disk_size, position, checks;
static int exists, fail_write_at = -1;
static pal3_game_t game;
static pal3_asset_bundle_t assets;
static pal3_sce_vm_t vm;
static pal3_audio_t audio;
static char restored_music[8];
static unsigned refresh_calls;
static int refresh_result;
static char resource_drive='A';
static int path_mode, active_path=-1, deny_path_writes;
static struct {
    char path[PAL3_SAVE_PATH_CAPACITY];
    unsigned size;
    unsigned char bytes[65536];
} path_files[16];
static unsigned path_count;
char pal3_asset_resource_drive(void) { return resource_drive; }
static int text_equal(const char *a,const char *b)
{ while(*a && *a==*b){++a;++b;} return *a==*b; }
static void copy_text(char *out, const char *in)
{ while ((*out++ = *in++) != '\0') {} }
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); return 1; } } while (0)

void *bda_memset(void *p, int v, bda_size_t n) { return memset(p,v,n); }
void *bda_memcpy(void *p, const void *q, bda_size_t n) { return memcpy(p,q,n); }
void pal3_log_u32(const char *s, u32 n) { (void)s; (void)n; }
const pal3_combat_skill_disk_t *pal3_asset_find_combat_skill(const pal3_asset_bundle_t *a,u32 id)
{
    u32 i;
    for(i=0;i<a->combat.skill_count;++i)
        if(a->combat.skills[i].skill_id==id)return &a->combat.skills[i];
    return 0;
}
int bda_fs_fopen_raw(const char *path, const char *mode)
{
    if(path_mode) {
        unsigned i;
        if(active_path!=-1)return -1;
        if(mode[0]!='r' || mode[1]=='+') {
            if(deny_path_writes || memcmp(path+1,":\\PAL3\\",7u))return -1;
        }
        for(i=0;i<path_count;++i)if(text_equal(path,path_files[i].path))break;
        if(i==path_count) {
            if(mode[0]!='w' || path_count==16u)return -1;
            copy_text(path_files[i].path,path);++path_count;
        }
        active_path=(int)i;disk_size=path_files[i].size;exists=1;
        memcpy(disk,path_files[i].bytes,disk_size);
    }
    position=0;
    if (mode[0]=='w') { exists=1; disk_size=0; memset(disk,0,sizeof disk); }
    return exists ? 1 : -1;
}
int bda_fs_file_is_valid(int f) { return f==1; }
int bda_fs_close_raw(int f) {
    (void)f;
    if(path_mode && active_path>=0) {
        path_files[active_path].size=disk_size;
        memcpy(path_files[active_path].bytes,disk,disk_size);active_path=-1;
    }
    return 0;
}
int bda_fs_seek_raw(int f, s32 offset, int whence)
{
    (void)f;
    if (whence==BDA_SEEK_END) offset+=(s32)disk_size;
    else if (whence==BDA_SEEK_CUR) offset+=(s32)position;
    else if (whence!=BDA_SEEK_SET) return -1;
    /* Native H1 does not create sparse files by seeking beyond EOF. The
     * permissive old mock concealed failed first saves and V3 upgrades. */
    if (offset<0 || offset>(s32)disk_size) return -1;
    position=(unsigned)offset; return offset;
}
int bda_fs_read_raw(int f, void *buffer, bda_size_t size)
{
    unsigned n=(unsigned)size; (void)f;
    if(position>=disk_size)return 0;
    if(n>disk_size-position)n=disk_size-position;
    memcpy(buffer,disk+position,n); position+=n; return (int)n;
}
int bda_fs_write_raw(int f, const void *buffer, bda_size_t size)
{
    unsigned n=(unsigned)size; (void)f;
    if ((fail_write_at>=0 && position>=(unsigned)fail_write_at) ||
        n>sizeof disk-position)return -1;
    memcpy(disk+position,buffer,n); position+=n;
    if(position>disk_size)disk_size=position;
    return (int)n;
}
int test_progression_reset(pal3_game_t *g, const pal3_asset_bundle_t *a)
{
    static const u32 ids[5]={101,104,106,107,102};
    unsigned i; (void)a;
    memset(g,0,sizeof *g);
    for(i=0;i<5;++i) {
        g->party_members[i].actor_id=ids[i];
        g->party_members[i].attributes[0]=100;
        g->party_members[i].attributes[1]=50;
        g->party_members[i].attributes[2]=80;
        g->party_members[i].current_hp=100;
        g->party_members[i].formation_slot=(u8)i;
    }
    return 0;
}
void test_scene_changed(pal3_game_t *g, const pal3_asset_bundle_t *a) { (void)g;(void)a; }
int test_restore_player(pal3_game_t *g,const pal3_asset_bundle_t *a,s32 x,s32 z,u16 layer,s16 fx,s16 fz)
{ (void)a;g->player.world_x_q16=x;g->player.world_z_q16=z;g->player.nav_layer=layer;g->player.facing_x_q15=fx;g->player.facing_z_q15=fz;return 0; }
int test_equipment_applicable(const pal3_game_t *g,const pal3_asset_bundle_t *a,u8 m,u8 s,u32 id)
{ (void)g;(void)a;(void)m;(void)s;(void)id;return 1; }
s32 test_party_attribute(const pal3_game_t *g,const pal3_asset_bundle_t *a,u8 m,u8 i)
{ (void)a;return g->party_members[m].attributes[i]; }
int test_refresh_skills(pal3_game_t *g,const pal3_asset_bundle_t *a)
{ (void)g;(void)a;++refresh_calls;return refresh_result; }
pal3_asset_result_t pal3_asset_bundle_switch_scene(pal3_asset_bundle_t *a,const char *scene,const char *subscene)
{ copy_text(a->current_scene,scene);copy_text(a->current_subscene,subscene);return PAL3_ASSET_OK; }
void pal3_asset_bundle_collect_scripts(pal3_asset_bundle_t *a,const pal3_sce_vm_t *v) { (void)a;(void)v; }
void pal3_sce_vm_init(pal3_sce_vm_t *v,const pal3_script_asset_t *s) { (void)s;memset(v,0,sizeof *v); }
int pal3_sce_vm_set_global(pal3_sce_vm_t *v,s16 id,s32 value)
{ u32 i=v->global_count++;v->globals[i].id=id;v->globals[i].value=value;v->globals[i].used=1;return 0; }
int pal3_audio_play_music(pal3_audio_t *a,const char *name,s32 mode) { (void)a;(void)mode;copy_text(restored_music,name);return 0; }
void pal3_audio_stop_music(pal3_audio_t *a) { (void)a;restored_music[0]=0; }
int pal3_audio_play_scene_music(pal3_audio_t *a,const char *scene,const char *subscene)
{(void)a;(void)scene;(void)subscene;return 0;}

static void reset(int erase_disk)
{
    test_progression_reset(&game,&assets);
    memset(&assets,0,sizeof assets);memset(&vm,0,sizeof vm);memset(&audio,0,sizeof audio);
    assets.combat.skills=retail_skills;
    assets.combat.skill_count=sizeof retail_skills/sizeof retail_skills[0];
    copy_text(assets.current_scene,"M17");copy_text(assets.current_subscene,"7");
    if(erase_disk) { memset(disk,0,sizeof disk);disk_size=0;exists=0; }
    fail_write_at=-1;
}
static int populate(unsigned count)
{
    unsigned i;
    for(i=0;i<count;++i)
        if(pal3_game_maze_switch_set_key(&game,1000+i,(u16)(300+i),i&1))return -1;
    return 0;
}
static int skill_slot(unsigned member,unsigned id)
{
    unsigned i;
    for(i=0;i<game.party_members[member].skill_count;++i)
        if(game.party_members[member].skill_ids[i]==id)return (int)i;
    return -1;
}
static int verify(unsigned count)
{
    unsigned i;
    if(game.maze_switch_count!=count)return 0;
    for(i=0;i<count;++i) {
        pal3_maze_switch_t *s=&game.maze_switches[i];
        if(!s->used || s->scene_key!=1000+i || s->object_id!=300+i || s->value!=(i&1))return 0;
    }
    return 1;
}
static void make_legacy(unsigned version)
{
    pal3_save_file_disk_t f;
    pal3_save_slot_disk_t *s=&f.slots[0];
    unsigned i;
    memset(&f,0,sizeof f);
    s->magic=PAL3_SAVE_MAGIC;s->format_version=(u16)version;s->header_size=24;
    s->sequence=9;s->payload_size=1068;
    if(version==1) {
        copy_text(s->payload.v1.scene,"M06");copy_text(s->payload.v1.subscene,"2");
        s->payload.v1.global_count=1;s->payload.v1.globals[0].id=-32768;s->payload.v1.globals[0].value=21500;
    } else {
        copy_text(s->payload.v2.scene,"M06");copy_text(s->payload.v2.subscene,"2");
        s->payload.v2.global_count=1;s->payload.v2.globals[0].id=-32768;s->payload.v2.globals[0].value=21500;
        s->payload.v2.switch_count=32;
        for(i=0;i<32;++i) {
            if(version==2) {
                s->payload.v2.switches[i].scene_key=1000+i;
                s->payload.v2.switches[i].object_id=(u16)(30+i);
                s->payload.v2.switches[i].value=(u8)(i&1);
            } else {
                s->payload.v3.switches[i].scene_key=1000+i;
                s->payload.v3.switches[i].object_id=(u8)(30+i);
                s->payload.v3.switches[i].value=(u8)(i&1);
            }
        }
        if(version==3)s->payload.v3.treasure_open_words[0]=0x80000105u;
    }
    s->payload_crc32=pal3_save_crc32(&s->payload,sizeof s->payload);
    memcpy(disk,&f,sizeof f);disk_size=sizeof f;exists=1;
}
static int path_index(const char *path)
{
    unsigned i;
    for(i=0u;i<path_count;++i)if(text_equal(path,path_files[i].path))return (int)i;
    return -1;
}

static int test_save_paths(void)
{
    static u16 pixels[PAL3_SAVE_PREVIEW_WIDTH*PAL3_SAVE_PREVIEW_HEIGHT];
    pal3_save_preview_t preview;
    unsigned old_size,old_preview_size;
    unsigned char old_preview[sizeof(preview)];
    int s,p,latest;
    u32 old_stamp,new_stamp;
    char path[PAL3_SAVE_PATH_CAPACITY];
    path_mode=1;path_count=0;active_path=-1;resource_drive='A';
    reset(1);refresh_result=0;game.money=111u;
    CHECK(pal3_save_write_slot(0,&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK(pal3_save_preview_write(0,pixels,&game));
    s=path_index("A:\\PAL3\\PAL3S000.DAT");p=path_index("A:\\PAL3\\PAL3P000.DAT");
    latest=path_index(PAL3_SAVE_PATH);CHECK(s>=0 && p>=0 && latest>=0);
    /* An old installation has the same file contents in the root. */
    copy_text(path_files[s].path,"A:\\PAL3S000.DAT");
    copy_text(path_files[p].path,"A:\\PAL3P000.DAT");
    copy_text(path_files[latest].path,"A:\\PAL3SAVE.DAT");
    old_size=path_files[s].size;memcpy(snapshot,path_files[s].bytes,old_size);
    old_preview_size=path_files[p].size;memcpy(old_preview,path_files[p].bytes,old_preview_size);
    CHECK(pal3_save_slot_exists(0));
    CHECK(pal3_save_slot_fingerprint(0,&old_stamp));
    CHECK(pal3_save_preview_read(0,&preview) && preview.money==111u);
    CHECK(pal3_save_slot_preview_path(0,0,path) && text_equal(path,"A:\\PAL3P000.DAT"));
    reset(0);CHECK(pal3_save_read_slot(0,&assets,&game,&vm,&audio)==PAL3_SAVE_OK && game.money==111u);
    reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK && game.money==111u);

    /* Reading never migrates or rewrites a file. A subsequent save writes
     * both the chosen slot and the latest entry only in the data directory. */
    game.money=222u;game.player.world_x_q16+=65536;
    CHECK(pal3_save_write_slot(0,&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK(pal3_save_preview_write(0,pixels,&game));
    CHECK(pal3_save_slot_fingerprint(0,&new_stamp) && new_stamp!=old_stamp);
    reset(0);CHECK(pal3_save_read_slot(0,&assets,&game,&vm,&audio)==PAL3_SAVE_OK && game.money==222u);
    CHECK(pal3_save_preview_read(0,&preview) && preview.money==222u);
    CHECK(pal3_save_slot_preview_path(0,0,path) && text_equal(path,"A:\\PAL3\\PAL3P000.DAT"));
    CHECK(path_files[s].size==old_size && !memcmp(snapshot,path_files[s].bytes,old_size));
    CHECK(path_files[p].size==old_preview_size && !memcmp(old_preview,path_files[p].bytes,old_preview_size));
    CHECK(path_files[latest].size==old_size && !memcmp(snapshot,path_files[latest].bytes,old_size));

    /* All numbered legacy slots are supported, not just the old latest slot. */
    path_files[path_count]=path_files[s];copy_text(path_files[path_count++].path,"A:\\PAL3S019.DAT");
    CHECK(pal3_save_slot_exists(19));
    reset(0);CHECK(pal3_save_read_slot(19,&assets,&game,&vm,&audio)==PAL3_SAVE_OK && game.money==111u);
    /* Existing corrupt new files must not silently load an older root save. */
    s=path_index("A:\\PAL3\\PAL3S000.DAT");CHECK(s>=0);
    memset(path_files[s].bytes,0,path_files[s].size);
    reset(0);CHECK(pal3_save_read_slot(0,&assets,&game,&vm,&audio)==PAL3_SAVE_ERR_EMPTY);
    CHECK(!pal3_save_preview_read(0,&preview));

    /* A B-drive resource installation writes to B; root A stays readable. */
    resource_drive='B';game.money=333u;
    CHECK(pal3_save_write_slot(3,&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK(path_index("B:\\PAL3\\PAL3S003.DAT")>=0 && path_index("B:\\PAL3\\PAL3SAVE.DAT")>=0);
    CHECK(pal3_save_preview_write(3,pixels,&game));
    CHECK(pal3_save_preview_read(3,&preview) && preview.money==333u);
    CHECK(pal3_save_slot_preview_path(3,0,path) && text_equal(path,"B:\\PAL3\\PAL3P003.DAT"));
    reset(0);CHECK(pal3_save_read_slot(3,&assets,&game,&vm,&audio)==PAL3_SAVE_OK && game.money==333u);
    reset(0);CHECK(pal3_save_read_slot(0,&assets,&game,&vm,&audio)==PAL3_SAVE_OK && game.money==111u);
    CHECK(pal3_save_preview_read(0,&preview) && preview.money==111u);
    CHECK(pal3_save_slot_preview_path(19,1,path) && text_equal(path,"B:\\PAL3\\PAL3P019.DAT"));
    deny_path_writes=1;
    CHECK(pal3_save_write_slot(5,&assets,&game,&vm,&audio)==PAL3_SAVE_ERR_OPEN);
    CHECK(path_index("A:\\PAL3S005.DAT")==-1 && path_index("B:\\PAL3\\PAL3S005.DAT")==-1);
    deny_path_writes=0;
    /* Legacy PAL3SAVE is still the fallback for UI slot zero. */
    copy_text(path_files[path_index("A:\\PAL3S000.DAT")].path,"unused");
    CHECK(pal3_save_slot_exists(0));
    reset(0);CHECK(pal3_save_read_slot(0,&assets,&game,&vm,&audio)==PAL3_SAVE_OK && game.money==333u);
    copy_text(path_files[path_index("B:\\PAL3\\PAL3SAVE.DAT")].path,"unused2");
    reset(0);CHECK(pal3_save_read_slot(0,&assets,&game,&vm,&audio)==PAL3_SAVE_OK && game.money==111u);
    CHECK(active_path==-1 && !g_save_slot_path[0]);
    return 0;
}

int main(void)
{
    unsigned version,i,old_size;
    pal3_save_world_file_disk_t *world;
    CHECK(PAL3_MAZE_SWITCH_CAPACITY>=256u);
    CHECK(PAL3_SAVE_SWITCH_OFFSET==5792);
    reset(1);CHECK(populate(92)==0);game.treasure_open_words[0]=0x105;
    game.party_members[0].experience=123456;game.party_members[0].level=58;
    game.party_members[0].equipment_item_ids[2]=8302;
    game.money=98765;game.favor[1]=128;
    game.world_map_regions[37]=2;game.justice_book_entries[12]=0x8001;
    game.pawnshop_investment=375000;game.pawnshop_manage_type=3;
    game.pawnshop_stock_seed=123;game.pawnshop_stock_level=3;
    game.pawnshop_stock_bought_words[4]=0x12;
    game.sword.purified_mask=0x3f;game.sword.attack=145;game.sword.skill_id=2224;
    game.sword.sync_rate=20;game.sword.element=3;game.sword.charge=200;
    game.encounter_lure_ms=60000u;
    for(i=0;i<32;++i) {
        game.pickup_taken_words[i]=0x10101u*(i+1u);
        game.encounter_defeated_words[i]=0xf0010000u+i;
    }
    for(i=0;i<64;++i)game.pickup_failure_words[i]=0xe4e4e4e4u ^ (i<<2);
    game.pickup_taken_words[31]|=0x80000000u;
    game.encounter_defeated_words[31]|=0x80000000u;
    audio.music.active=1;copy_text(audio.music.name,"pi17a");
    for(i=0;i<512;++i)CHECK(pal3_game_inventory_add(&game,6000+i,i+1)==0);
    for(i=0;i<64;++i) {
        game.party_members[0].skill_ids[i]=300+i;
        game.party_members[0].skill_levels[i]=(u8)(i%4+1);
        game.party_members[0].skill_usage_counts[i]=(u8)(i*3);
    }
    game.party_members[0].skill_count=64;
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK(disk_size==41936);
    reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK(refresh_calls==1);
    CHECK(verify(92));CHECK(game.treasure_open_words[0]==0x105);
    CHECK(game.party_members[0].experience==123456 && game.party_members[0].level==58);
    CHECK(game.party_members[0].equipment_item_ids[2]==8302);
    CHECK(game.money==98765 && game.favor[1]==128 && game.world_map_regions[37]==2);
    CHECK(game.justice_book_entries[12]==0x8001);
    CHECK(game.pawnshop_investment==375000 && game.pawnshop_manage_type==3);
    CHECK(game.pawnshop_stock_seed==123 && game.pawnshop_stock_bought_words[4]==0x12);
    CHECK(!memcmp(restored_music,"pi17a",6));
    CHECK(game.inventory_count==512 && game.party_members[0].skill_count==64);
    CHECK(game.sword.purified_mask==0x3f && game.sword.attack==145 && game.sword.skill_id==2224);
    CHECK(game.sword.sync_rate==20 && game.sword.element==3 && game.sword.charge==200);
    CHECK(game.encounter_lure_ms==60000u);
    for(i=0;i<32;++i) {
        CHECK(game.pickup_taken_words[i]==(0x10101u*(i+1u)|(i==31?0x80000000u:0u)));
        CHECK(game.encounter_defeated_words[i]==(0xf0010000u+i));
    }
    for(i=0;i<64;++i)CHECK(game.pickup_failure_words[i]==(0xe4e4e4e4u ^ (i<<2)));
    for(i=0;i<512;++i)CHECK(game.inventory[i].item_id==6000+i && game.inventory[i].count==i+1);
    for(i=0;i<64;++i)CHECK(game.party_members[0].skill_ids[i]==300+i &&
        game.party_members[0].skill_levels[i]==i%4+1 && game.party_members[0].skill_usage_counts[i]==i*3);
    /* Upgrade both actual early V4 layouts without overwriting old state. */
    memcpy(v5_fixture,disk,sizeof disk);
    for(version=0;version<2;++version) {
        pal3_save_switch_slot_disk_t state;
        unsigned state_size=version?8768u:8756u;
        memcpy(disk,v5_fixture,sizeof disk);
        state=((pal3_save_world_file_disk_t *)(disk+PAL3_SAVE_WORLD_OFFSET))->slots[0].payload.state;
        state.reserved=0u;
        if(!version) {
            state.payload_size=state_size-24u;
            state.payload_crc32=pal3_save_crc32(&state.payload,state.payload_size);
        }
        memcpy(disk+PAL3_SAVE_SWITCH_OFFSET,&state,state_size);
        memset(disk+PAL3_SAVE_SWITCH_OFFSET+state_size,0,state_size);
        ((pal3_save_file_disk_t *)disk)->slots[0].format_version=4;
        disk_size=PAL3_SAVE_SWITCH_OFFSET+2*state_size;
        reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
        CHECK(verify(92) && game.inventory_count==512 && game.party_members[0].skill_count==64);
        CHECK(game.sword.attack==(version?145u:35u));
        CHECK(game.encounter_lure_ms==0u);
        /* The old slots had no other actors' innate entries. The real
         * migration helper (not a stub) restores their retail baselines. */
        CHECK(skill_slot(1,321)>=0 && skill_slot(2,311)>=0 && skill_slot(3,316)>=0 && skill_slot(4,306)>=0);
        CHECK(game.party_members[2].skill_levels[skill_slot(2,311)]==4);
        CHECK(game.party_members[2].skill_usage_counts[skill_slot(2,311)]==45);
        CHECK(game.party_members[0].skill_levels[skill_slot(0,301)]==2);
        CHECK(game.party_members[0].skill_usage_counts[skill_slot(0,301)]==3);
        CHECK(skill_slot(0,4101)<0 && skill_slot(1,4201)<0 && skill_slot(3,4402)<0);
        for(i=0;i<32;++i)CHECK(game.pickup_taken_words[i]==0 && game.encounter_defeated_words[i]==0);
        for(i=0;i<64;++i)CHECK(game.pickup_failure_words[i]==0);
        fail_write_at=PAL3_SAVE_WORLD_OFFSET;
        CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_ERR_WRITE);
        reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
        CHECK(verify(92) && game.inventory_count==512 && game.sword.attack==(version?145u:35u));
        game.pickup_taken_words[31]=0x80000000u;game.encounter_defeated_words[31]=0x80000000u;
        CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
        reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
        CHECK(game.pickup_taken_words[31]==0x80000000u && game.encounter_defeated_words[31]==0x80000000u);
        /* Bad new world CRC falls back to the untouched early V4 slot. */
        world=(pal3_save_world_file_disk_t *)(disk+PAL3_SAVE_WORLD_OFFSET);
        world->slots[1].payload.pickups[31]^=1u;
        reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
        CHECK(game.pickup_taken_words[31]==0 && game.inventory_count==512);
    }
    memcpy(disk,v5_fixture,sizeof disk);disk_size=41936;
    /* The unchanged 5792-byte prefix is also a complete legacy V3 fixture. */
    ((pal3_save_file_disk_t *)disk)->slots[0].format_version=3;
    disk_size=PAL3_SAVE_SWITCH_OFFSET;
    reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK(game.inventory_count==96 && game.party_members[0].skill_count==16);
    CHECK(game.maze_switch_count==32 && game.party_members[0].experience==123456);
    CHECK(game.party_members[0].equipment_item_ids[2]==8302 && !memcmp(restored_music,"pi17a",6));
    CHECK(game.pawnshop_investment==375000 && game.pawnshop_stock_bought_words[4]==0x12);
    CHECK(pal3_sword_current(&game).attack==35 && game.sword.purified_mask==0);
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK(game.inventory_count==96 && game.party_members[0].skill_count==16);
    CHECK(game.party_members[0].equipment_item_ids[2]==8302 && game.pawnshop_stock_seed==123);
    refresh_result=-1;
    CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_ERR_GLOBALS);
    refresh_result=0;
    reset(1);CHECK(populate(PAL3_MAZE_SWITCH_CAPACITY)==0);
    memcpy(snapshot,&game.maze_switches,sizeof game.maze_switches);
    CHECK(pal3_game_maze_switch_set_key(&game,99999,999,1)==-2);
    CHECK(game.maze_switch_count==PAL3_MAZE_SWITCH_CAPACITY);
    CHECK(!memcmp(snapshot,&game.maze_switches,sizeof game.maze_switches));
    CHECK(pal3_game_maze_switch_set_key(&game,1000,300,1)==0);
    CHECK(pal3_game_maze_switch_set_key(&game,1000,300,0)==0);
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK(verify(PAL3_MAZE_SWITCH_CAPACITY));
    memcpy(snapshot,disk,sizeof disk);old_size=disk_size;
    game.maze_switch_count=PAL3_MAZE_SWITCH_CAPACITY+1;
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_ERR_GLOBALS);
    CHECK(disk_size==old_size && !memcmp(disk,snapshot,sizeof disk));
    game.maze_switch_count=PAL3_MAZE_SWITCH_CAPACITY;
    game.inventory_count=PAL3_INVENTORY_CAPACITY+1;
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_ERR_GLOBALS);
    CHECK(!memcmp(disk,snapshot,sizeof disk));
    game.inventory_count=0;game.party_members[0].skill_count=0;game.sword.attack=221;
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_ERR_GLOBALS);
    CHECK(!memcmp(disk,snapshot,sizeof disk));
    game.sword.attack=35;game.party_members[0].skill_count=65;
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_ERR_GLOBALS);
    CHECK(!memcmp(disk,snapshot,sizeof disk));
    for(version=1;version<=3;++version) {
        reset(1);make_legacy(version);
        CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
        CHECK(game.encounter_lure_ms==0u);
        CHECK(skill_slot(0,301)>=0 && skill_slot(1,321)>=0);
        CHECK(skill_slot(2,311)>=0 && skill_slot(3,316)>=0 && skill_slot(4,306)>=0);
        CHECK(game.maze_switch_count==(version==1?0u:32u));
        CHECK(vm.global_count==1 && vm.globals[0].value==21500);
        if(version==3)CHECK(game.treasure_open_words[0]==0x80000105u);
        for(i=0;i<game.maze_switch_count;++i)CHECK(game.maze_switches[i].object_id==30+i);
        CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
        reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
        CHECK(game.maze_switch_count==(version==1?0u:32u));
    }
    reset(1);CHECK(populate(92)==0);
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK(populate(120)==0);
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    world=(pal3_save_world_file_disk_t *)(disk+PAL3_SAVE_WORLD_OFFSET);
    world->slots[1].payload.state.payload.entries[80].value^=1;
    reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);CHECK(verify(92));
    CHECK(populate(120)==0);fail_write_at=PAL3_SAVE_WORLD_OFFSET;
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_ERR_WRITE);
    reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);CHECK(verify(92));
    CHECK(populate(120)==0);CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    disk_size=PAL3_SAVE_WORLD_OFFSET+sizeof(pal3_save_world_file_disk_t)-1;
    reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);CHECK(verify(92));
    disk_size=PAL3_SAVE_WORLD_OFFSET+sizeof(pal3_save_world_slot_disk_t)-1;
    CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_ERR_EMPTY);
    CHECK(verify(92));
    /* Persist a partly failed elemental chest; the next attempt reaches three.
     * Failure slots are independent of the collected/destroyed bitset. */
    reset(1);game.pickup_failure_words[63]=2u<<30;
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK((game.pickup_failure_words[63]>>30)==2u && game.pickup_taken_words[31]==0);
    game.pickup_failure_words[63]+=1u<<30;game.pickup_taken_words[31]|=1u<<31;
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK((game.pickup_failure_words[63]>>30)==3u && game.pickup_taken_words[31]==0x80000000u);
    /* Timer bounds are checked before touching the file and on read even if
     * a corrupt value has a matching CRC. Fall back to the prior snapshot. */
    reset(1);game.encounter_lure_ms=12345u;
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    memcpy(snapshot,disk,sizeof disk);game.encounter_lure_ms=60001u;
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_ERR_GLOBALS);
    CHECK(!memcmp(snapshot,disk,sizeof disk));
    game.encounter_lure_ms=60000u;
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    world=(pal3_save_world_file_disk_t *)(disk+PAL3_SAVE_WORLD_OFFSET);
    world->slots[1].payload.state.reserved=60001u;
    world->slots[1].payload_crc32=pal3_save_crc32(&world->slots[1].payload,sizeof world->slots[1].payload);
    reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK(game.encounter_lure_ms==12345u);
    CHECK(game.field_effects_mask==PAL3_FIELD_LURE && game.field_effects_ms==12345u);
    for(i=1;i<=31;++i) {
        reset(1);game.field_effects_mask=(u8)i;game.field_effects_ms=43210;
        game.encounter_lure_ms=(i&PAL3_FIELD_LURE)?43210:0;
        CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
        reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
        CHECK(game.field_effects_mask==i && game.field_effects_ms==43210);
        CHECK(game.encounter_lure_ms==((i&PAL3_FIELD_LURE)?43210:0));
    }
    CHECK(!pal3_save_field_word_valid(0x80210001u)); /* unknown flag */
    CHECK(!pal3_save_field_word_valid(0x80010000u)); /* active with zero duration */
    CHECK(!pal3_save_field_word_valid(0x8000ea60u)); /* no active flags */
    CHECK(!pal3_save_field_word_valid(0x8001ea61u)); /* over 60 seconds */
    /* Failed file extension may append zeros but cannot replace a valid
     * committed legacy snapshot with the new state. */
    reset(1);make_legacy(3);old_size=disk_size;memcpy(snapshot,disk,sizeof disk);
    fail_write_at=8192;
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_ERR_WRITE);
    CHECK(disk_size>old_size && disk_size<(unsigned)PAL3_SAVE_WORLD_OFFSET);
    CHECK(!memcmp(snapshot,disk,old_size));
    reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK(vm.global_count==1 && vm.globals[0].value==21500);
    /* Reproduce the observed half-written first file: no base record was
     * committed. It is invalid, but an explicit new save can replace it. */
    reset(1);exists=1;disk_size=5792;
    CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_ERR_EMPTY);
    CHECK(pal3_save_write(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK(disk_size==41936);
    reset(0);CHECK(pal3_save_read(&assets,&game,&vm,&audio)==PAL3_SAVE_OK);
    CHECK(test_save_paths()==0);
    printf("save switch checks=%u\n",checks);return 0;
}


