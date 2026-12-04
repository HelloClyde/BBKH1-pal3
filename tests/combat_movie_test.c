#include <stdio.h>
#include <string.h>
#include "pal3_combat_movie.h"
static unsigned opens,closes,audio_stops,fail_audio,fail_decode,frames;
static pal3_combat_effect_disk_t effect;
static const char *names[2]={"t102","t103"};
static unsigned starts[2]={0,2};
#define CHECK(x) do{if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
void *bda_memset(void *d,int v,bda_size_t n){return memset(d,v,n);}
void pal3_movie_init(pal3_movie_t *m){memset(m,0,sizeof(*m));m->file=-1;}
int pal3_movie_open(pal3_movie_t *m,const char *n){(void)n;++opens;m->active=1;frames=0;return 0;}
int pal3_movie_update(pal3_movie_t *m,int skip){(void)skip;if(fail_decode)return -1;if(++frames<3)return 0;m->active=0;return 1;}
void pal3_movie_close(pal3_movie_t *m){if(m->active)++closes;m->active=0;}
int pal3_audio_play_movie(pal3_audio_t *a,const char *n){(void)a;(void)n;return fail_audio?-1:0;}
void pal3_audio_stop_movie(pal3_audio_t *a){(void)a;++audio_stops;}
void pal3_log_text(const char *s){(void)s;}
u32 pal3_skill_visual_prepare(u32 slot,u32 group){(void)slot;(void)group;return 30;}
const char *pal3_skill_visual_movie(u32 slot,u32 *start){*start=starts[slot];return names[slot];}
const pal3_combat_effect_disk_t *pal3_asset_find_combat_effect(const pal3_asset_bundle_t *a,u32 id){(void)a;(void)id;return &effect;}
int main(void)
{
    pal3_combat_movie_t s;pal3_game_t g;pal3_audio_t a;
    memset(&g,0,sizeof(g));memset(&a,0,sizeof(a));memset(&effect,0,sizeof(effect));
    g.combat.active=1;g.combat.event_effect_ticks=30;g.combat.event_serial=1;
    effect.effect_ids[0]=552;effect.effect_ids[1]=553;pal3_combat_movie_init(&s);
    CHECK(pal3_combat_movie_tick(&s,&g,0,&a)==1 && opens==1);
    CHECK(pal3_combat_movie_tick(&s,&g,0,&a)==1);
    CHECK(pal3_combat_movie_tick(&s,&g,0,&a)==1);
    CHECK(pal3_combat_movie_tick(&s,&g,0,&a)==0 && audio_stops==1);
    CHECK(pal3_combat_movie_tick(&s,&g,0,&a)==0 && opens==1);
    g.combat.event_effect_age=2;
    CHECK(pal3_combat_movie_tick(&s,&g,0,&a)==1 && opens==2);
    g.combat.active=0;
    CHECK(pal3_combat_movie_tick(&s,&g,0,&a)==0 && !s.movie.active && audio_stops==2);
    g.combat.active=1;g.combat.event_effect_age=0;++g.combat.event_serial;
    fail_audio=1;CHECK(pal3_combat_movie_tick(&s,&g,0,&a)==-1 && !s.movie.active);
    CHECK(pal3_combat_movie_tick(&s,&g,0,&a)==-1 && opens==3);
    fail_audio=0;pal3_combat_movie_close(&s,&a);++g.combat.event_serial;
    CHECK(pal3_combat_movie_tick(&s,&g,0,&a)==1 && opens==4);
    fail_decode=1;CHECK(pal3_combat_movie_tick(&s,&g,0,&a)==-1 && !s.movie.active);
    CHECK(pal3_combat_movie_tick(&s,&g,0,&a)==-1 && opens==4);
    pal3_combat_movie_close(&s,&a);
    puts("blocking Bink lifecycle, repeated items, audio/decode errors and cleanup passed");return 0;
}
