#include "bda_sdk.h"
#include "pal3_combat_movie.h"
#include "pal3_skill_visual.h"
#include "pal3_diagnostics.h"
void pal3_combat_movie_init(pal3_combat_movie_t *s)
{bda_memset(s,0,sizeof(*s));pal3_movie_init(&s->movie);}
void pal3_combat_movie_close(pal3_combat_movie_t *s,pal3_audio_t *audio)
{
    if(s->movie.active)pal3_audio_stop_movie(audio);
    pal3_movie_close(&s->movie);s->serial=0;s->played=0;s->failed=0;
}
int pal3_combat_movie_tick(pal3_combat_movie_t *s,const pal3_game_t *g,
    const pal3_asset_bundle_t *assets,pal3_audio_t *audio)
{
    const pal3_combat_t *c=&g->combat;
    if(!c->active) {pal3_combat_movie_close(s,audio);return 0;}
    if(s->movie.active) {
        int result=pal3_movie_update(&s->movie,0);
        if(result==0)return 1;
        pal3_movie_close(&s->movie);pal3_audio_stop_movie(audio);
        if(result<0) {s->failed=1u;return -1;}
    }
    if(s->serial!=c->event_serial) {s->serial=c->event_serial;s->played=0;s->failed=0;}
    if(s->failed)return -1;
    if(!c->event_effect_ticks || c->event_kind==PAL3_COMBAT_EVENT_ALLY_COMBO)return 0;
    const pal3_combat_effect_disk_t *effect=pal3_asset_find_combat_effect(assets,c->event_id);
    if(!effect)return 0;
    for(u32 slot=0;slot<2u;++slot) {
        u32 start;
        if(s->played&(1u<<slot))continue;
        if(!effect->effect_ids[slot] || effect->effect_ids[slot]==0xffffu)continue;
        (void)pal3_skill_visual_prepare(slot,effect->effect_ids[slot]);
        const char *name=pal3_skill_visual_movie(slot,&start);
        if(!name || !effect->effect_ids[slot])continue;
        start+=((u32)effect->wait_q4[slot]*30u+8u)/16u;
        if(c->event_effect_age<start)continue;
        s->played|=(u8)(1u<<slot);
        if(pal3_movie_open(&s->movie,name)!=0 || pal3_audio_play_movie(audio,name)!=0) {
            pal3_movie_close(&s->movie);pal3_audio_stop_movie(audio);s->failed=1u;
            pal3_log_text("COMBAT_BINK=RESOURCE_ERROR");return -1;
        }
        pal3_log_text("COMBAT_BINK=PLAY");pal3_log_text(name);return 1;
    }
    return 0;
}
