#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/music.c"
static pal3_music_rule_t fixture[4];
static pal3_pack_section_t section;
static unsigned checks,loads,unloads;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"music line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
void *bda_memset(void *p,int c,bda_size_t n){return memset(p,c,n);}
void *bda_memcpy(void *p,const void *q,bda_size_t n){return memcpy(p,q,n);}
void pal3_log_u32(const char *p,u32 n){(void)p;(void)n;}
pal3_asset_result_t pal3_pack_load(pal3_pack_t *p,const char *path,u32 magic)
{CHECK(path[0]=='A' && magic==PAL3_MAGIC_IMAGE);++loads;p->data=(u8 *)fixture;return PAL3_ASSET_OK;}
const pal3_pack_section_t *pal3_pack_find_section(const pal3_pack_t *p,u32 type)
{(void)p;CHECK(type==PAL3_MUSIC_RULE_SECTION);return &section;}
void pal3_pack_unload(pal3_pack_t *p){(void)p;++unloads;}
static void setup(void)
{
    static const pal3_music_rule_t input[]={
        {"q00","pi50",0},{"q00_room","NONE",0},{"q00","pi51",1},{"m00","pi52a",0}};
    memcpy(fixture,input,sizeof(fixture));memset(&section,0,sizeof(section));
    section.count=4;section.stride=sizeof(*fixture);section.size=sizeof(fixture);
    rules_tried=0;rule_count=0;
}
int main(void)
{
    setup();CHECK(equal(pal3_audio_music_lookup("Q00","street",0),"pi50"));
    CHECK(equal(pal3_audio_music_lookup("q00","ROOM",0),"none"));
    CHECK(equal(pal3_audio_music_lookup("q00","room",1),"pi51"));
    CHECK(equal(pal3_audio_music_lookup("M00","x",0),"pi52a"));
    CHECK(!pal3_audio_music_lookup("unknown","x",0));
    CHECK(!pal3_audio_music_lookup(0,"x",0) && !pal3_audio_music_lookup("q00",0,0));
    CHECK(!pal3_audio_music_lookup("01234567890123456789012345","x",0));
    CHECK(loads==1 && unloads==1);
    setup();memset(fixture[1].music,'x',sizeof(fixture[1].music));
    CHECK(!pal3_audio_music_lookup("q00","street",0) && !rule_count);
    setup();section.count=129;
    CHECK(!pal3_audio_music_lookup("q00","street",0) && !rule_count);
    printf("music rules checks=%u\n",checks);return 0;
}
