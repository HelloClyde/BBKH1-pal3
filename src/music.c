#include "bda_sdk.h"
#include "pal3_audio.h"
#include "pal3_asset.h"
#include "pal3_diagnostics.h"

/* Entries are extracted from the owner's datascript/music.txt. No retail
 * scene/song mapping is embedded in the source tree. */
#define PAL3_MUSIC_RULE_SECTION 0x00090001u
typedef struct pal3_music_rule {
    char key[24],music[8];
    u32 combat;
} pal3_music_rule_t;
static pal3_music_rule_t rules[128];
static u32 rule_count;
static u8 rules_tried;

static char lower(char c) {return c>='A' && c<='Z' ? (char)(c+'a'-'A') : c;}
static int equal(const char *a,const char *b)
{while(*a && lower(*a)==lower(*b)){++a;++b;}return lower(*a)==lower(*b);}
static int terminated(const char *s,u32 size)
{for(u32 i=0;i<size;++i)if(!s[i])return i!=0u;return 0;}

static void load_rules(void)
{
    pal3_pack_t pack;
    const pal3_pack_section_t *section;
    if(rules_tried)return;
    rules_tried=1u;bda_memset(&pack,0,sizeof(pack));
    if(pal3_pack_load(&pack,"A:\\PAL3\\retail\\music\\rules.p3i",PAL3_MAGIC_IMAGE)!=PAL3_ASSET_OK)
        goto done;
    section=pal3_pack_find_section(&pack,PAL3_MUSIC_RULE_SECTION);
    if(!section || section->stride!=sizeof(*rules) || !section->count ||
       section->count>128u || section->size!=section->count*sizeof(*rules))goto done;
    bda_memcpy(rules,pack.data+section->offset,section->size);
    for(u32 i=0;i<section->count;++i) {
        if(!terminated(rules[i].key,sizeof(rules[i].key)) ||
           !terminated(rules[i].music,sizeof(rules[i].music)) || rules[i].combat>1u)goto done;
    }
    rule_count=section->count;
done:
    pal3_pack_unload(&pack);
    pal3_log_u32("MUSIC_RULES=",rule_count);
}

const char *pal3_audio_music_lookup(const char *scene,const char *subscene,int combat)
{
    char key[24];u32 n=0u;
    if(!scene || !subscene)return 0;
    load_rules();
    for(u32 i=0;scene[i];++i){if(n+1u>=sizeof(key))return 0;key[n++]=scene[i];}
    if(n+1u>=sizeof(key))return 0;
    key[n++]='_';
    for(u32 i=0;subscene[i];++i){if(n+1u>=sizeof(key))return 0;key[n++]=subscene[i];}
    key[n]=0;
    /* A specific subscene overrides the general scene, including NONE. */
    for(u32 i=0;i<rule_count;++i)
        if(rules[i].combat==(u32)(combat!=0) && equal(rules[i].key,key))return rules[i].music;
    for(u32 i=0;i<rule_count;++i)
        if(rules[i].combat==(u32)(combat!=0) && equal(rules[i].key,scene))return rules[i].music;
    return 0;
}
