#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/asset.c"
#include "pal3_renderer.h"
extern char *strstr(const char *,const char *);
extern int memcmp(const void *,const void *,size_t);
static const char *root;
static FILE *files[16];
static unsigned live,allocations,fail_after,checks,missing;
static unsigned pumps;
static void fake_pump(void *p){++*(unsigned *)p;}
int fixture_lod_texel_checks(void);
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"LOD line %d: %s\n",__LINE__,#c);exit(1);}}while(0)
void *bda_memset(void *p,int c,bda_size_t n){return memset(p,c,n);}
void *bda_memcpy(void *p,const void *s,bda_size_t n){return memcpy(p,s,n);}
void pal3_log_u32(const char *label,u32 value){(void)label;(void)value;}
void *pal3_memory_alloc(u32 n){
    if(fail_after && !--fail_after)return 0;
    u32 *p=malloc(n+8u);CHECK(p);p[0]=n;live+=n;++allocations;return p+2;
}
void pal3_memory_free(void *p){if(p){u32 *h=(u32 *)p-2;live-=h[0];--allocations;free(h);}}
int bda_fs_file_is_valid(int f){return f>0 && f<16 && files[f];}
int bda_fs_fopen_raw(const char *path,const char *mode){
    char name[1024];const char *relative=strstr(path,"PAL3\\");
    if(!relative)return -1;
    relative+=5;
    if(missing && (strstr(relative,"PAL3LOD.PAK") || strstr(relative,"lod1\\") || strstr(relative,"lod2\\") ||
                   strstr(relative,"LOD1\\") || strstr(relative,"LOD2\\")))return -1;
    snprintf(name,sizeof(name),"%s/%s",root,relative);
    for(char *p=name;*p;++p)if(*p=='\\')*p='/';
    for(int i=1;i<16;++i)if(!files[i]){files[i]=fopen(name,mode);return files[i]?i:-1;}
    return -1;
}
int bda_fs_close_raw(int f){CHECK(bda_fs_file_is_valid(f));fclose(files[f]);files[f]=0;return 0;}
int bda_fs_tell_raw(int f){return(int)ftell(files[f]);}
int bda_fs_seek_raw(int f,s32 n,int whence){return fseek(files[f],n,whence)?-1:(int)ftell(files[f]);}
int bda_fs_read_raw(int f,void *p,bda_size_t n){return(int)fread(p,1,n,files[f]);}
s32 pal3_div_s64_s32(long long n,s32 d){return(s32)(n/d);}
const char *pal3_game_actor_movement_action(u16 id,s32 mode){(void)id;(void)mode;return "C01";}
static void load(pal3_asset_bundle_t *b,unsigned slot,pal3_manifest_entry_disk_t *entry){
    char path[128];CHECK(pal3_manifest_entry_path(b,entry,path));
    pal3_actor_asset_t *a=&b->actor_clip_cache[slot];
    CHECK(pal3_pack_load(&a->pack,path,PAL3_MAGIC_ACTOR)==PAL3_ASSET_OK);
    CHECK(pal3_actor_bind(a)==PAL3_ASSET_OK);
    CHECK(pal3_actor_share_texture(b,a)==PAL3_ASSET_OK);
    b->actor_clip_entries[slot]=entry;
}
int main(int argc,char **argv){
    static pal3_asset_bundle_t b;static pal3_game_t game;
    pal3_manifest_entry_disk_t entry={0};
    CHECK(argc==2);root=argv[1];g_resource_drive='B';
    pal3_asset_actor_lod_pump(fake_pump,&pumps);
    CHECK(!fixture_lod_texel_checks());
    static const char strings[]="role/102_C01.p3a\0C01\0";
    b.manifest.strings=strings;b.manifest.strings_size=sizeof(strings);
    entry.kind=PAL3_MANIFEST_ENTRY_ACTOR;entry.path_length=16;entry.actor_id=102;
    entry.action_offset=17;entry.action_length=3;b.manifest.entries=&entry;b.manifest.entry_count=1;
    /* The metadata fixture is generated from this exact full pack. */
    FILE *meta;
    char name[1024];snprintf(name,sizeof(name),"%s/metadata.bin",root);meta=fopen(name,"rb");CHECK(meta);
    u8 bytes[96];CHECK(fread(bytes,1,96,meta)==96);fclose(meta);
    entry.file_size=pal3_read_u32_le(bytes+8);entry.actor_vertex_count=pal3_read_u32_le(bytes+12);
    memcpy(entry.sha256,bytes+64,32);
    load(&b,0,&entry);load(&b,1,&entry);
    unsigned full_bytes=live;const u16 *full_texture=b.actor_clip_cache[0].texture;
    CHECK(b.actor_clip_cache[0].shared_texture->references==2);
    CHECK(pal3_asset_actor_lod_replace(&b,0,1)==1);
    CHECK(b.actor_clip_cache[0].lod_level==1 && b.actor_clip_cache[1].texture==full_texture);
    CHECK(b.actor_clip_cache[0].duration_ticks==123 && b.actor_clip_cache[0].info->frame_count==2);
    CHECK(b.actor_clip_cache[0].info->vertex_count==3 && b.actor_clip_cache[0].info->texture_width==64);
    CHECK(pal3_asset_actor_lod_replace(&b,1,1)==1);
    CHECK(live<full_bytes && b.actor_clip_cache[0].texture==b.actor_clip_cache[1].texture);
    CHECK(b.actor_clip_cache[0].shared_texture->references==2);
    unsigned low_bytes=live;
    for(unsigned round=0;round<80;++round){
        CHECK(pal3_asset_actor_lod_replace(&b,0,0)==1);CHECK(pal3_asset_actor_lod_replace(&b,1,0)==1);
        CHECK(b.actor_clip_cache[0].info->vertex_count==4);
        CHECK(pal3_asset_actor_lod_replace(&b,0,1)==1);CHECK(pal3_asset_actor_lod_replace(&b,1,1)==1);
        CHECK(live==low_bytes);
    }
    /* Pack, compaction and texture allocation failures retain a valid owner. */
    for(unsigned failure=1;failure<=3;++failure){
        u8 *owner=b.actor_clip_cache[0].pack.data;unsigned before=live;
        fail_after=failure;CHECK(!pal3_asset_actor_lod_replace(&b,0,0));fail_after=0;
        CHECK(live==before && b.actor_clip_cache[0].pack.data==owner && b.actor_clip_cache[0].lod_level==1);
    }
    CHECK(pal3_asset_actor_lod_replace(&b,0,0));entry.sha256[0]^=1;
    u8 *owner=b.actor_clip_cache[0].pack.data;
    CHECK(!pal3_asset_actor_lod_replace(&b,0,1));CHECK(b.actor_clip_cache[0].pack.data==owner);
    entry.sha256[0]^=1;b.actor_clip_cache[0].lod_unavailable=0;
    CHECK(pal3_asset_actor_lod_replace(&b,0,1));
    /* Largest shared instance, cinematic/battle protection and hysteresis. */
    pal3_scene_info_t scene={480,272,0,1,1,1,851,136};b.scene.info=&scene;
    game.npc_count=1;game.npcs[0].actor_id=102;game.npcs[0].scale_q8=256;
    game.npcs[0].visible=1;game.npcs[0].opacity=255;game.npcs[0].facing_z_q15=32767;
    memcpy(game.npcs[0].action_name,"C01",4);
    game.npcs[0].world_x_q16=222*65536;game.npcs[0].world_z_q16=334*65536;
    for(unsigned i=0;i<3;++i)pal3_renderer_update_actor_lod(&b,&game,0,1);
    CHECK(b.actor_clip_cache[0].lod_level==0 && b.actor_clip_cache[1].lod_level==0);
    game.npcs[0].world_x_q16=-1000*65536;game.npcs[0].world_z_q16=-1400*65536;
    for(unsigned i=0;i<4;++i)pal3_renderer_update_actor_lod(&b,&game,0,1);
    CHECK(b.actor_clip_cache[0].lod_level==2 && b.actor_clip_cache[1].lod_level==2);
    unsigned swaps=b.actor_lod_swaps;
    for(unsigned i=0;i<60;++i)pal3_renderer_update_actor_lod(&b,&game,0,1);
    CHECK(swaps==b.actor_lod_swaps);
    static pal3_game_t unchanged;unchanged=game;
    pal3_renderer_update_actor_lod(&b,&game,0,0);
    CHECK(!memcmp(&game,&unchanged,sizeof(game)) && swaps==b.actor_lod_swaps);
    /* Walking restores the active close-up, deferring unused actions. */
    game.npcs[0].world_x_q16=222*65536;game.npcs[0].world_z_q16=334*65536;
    pal3_renderer_update_actor_lod(&b,&game,0,0);
    CHECK(!b.actor_clip_cache[0].lod_level && b.actor_clip_cache[1].lod_level==2u);
    game.npcs[0].world_x_q16=-1000*65536;game.npcs[0].world_z_q16=-1400*65536;
    for(unsigned i=0;i<4;++i)pal3_renderer_update_actor_lod(&b,&game,0,1);
    game.npc_count=2;game.npcs[1]=game.npcs[0];game.npcs[1].world_x_q16=222*65536;game.npcs[1].world_z_q16=334*65536;
    for(unsigned i=0;i<3;++i)pal3_renderer_update_actor_lod(&b,&game,0,1);
    CHECK(b.actor_clip_cache[0].lod_level==0 && b.actor_clip_cache[1].lod_level==0);
    game.npc_count=1;for(unsigned i=0;i<4;++i)pal3_renderer_update_actor_lod(&b,&game,0,1);
    game.combat.active=1;pal3_renderer_update_actor_lod(&b,&game,0,1);
    CHECK(!b.actor_clip_cache[0].lod_level && !b.actor_clip_cache[1].lod_level);
    game.combat.active=0;for(unsigned i=0;i<4;++i)pal3_renderer_update_actor_lod(&b,&game,0,1);
    game.camera_mode=PAL3_CAMERA_SCRIPT;pal3_renderer_update_actor_lod(&b,&game,1,1);
    CHECK(!b.actor_clip_cache[0].lod_level && !b.actor_clip_cache[1].lod_level);
    pal3_resource_bundle_cache_close_all();missing=1;b.actor_clip_cache[0].lod_unavailable=0;
    owner=b.actor_clip_cache[0].pack.data;CHECK(!pal3_asset_actor_lod_replace(&b,0,1));
    CHECK(b.actor_clip_cache[0].pack.data==owner && !b.actor_clip_cache[0].lod_level);
    pal3_actor_unload(&b.actor_clip_cache[0]);pal3_actor_unload(&b.actor_clip_cache[1]);
    pal3_resource_bundle_cache_close_all();CHECK(!live && !allocations);
    pal3_asset_actor_lod_pump(0,0);CHECK(pumps>100u);
    for(unsigned i=1;i<16;++i)CHECK(!files[i]);
    printf("LOD PASS: %u checks; full=%u, far=%u bytes; switches=%u; no live allocations/handles\n",checks,full_bytes,low_bytes,b.actor_lod_swaps);
    return 0;
}
