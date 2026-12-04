#ifndef PAL3_COMBAT_MOVIE_H
#define PAL3_COMBAT_MOVIE_H
#include "pal3_game.h"
#include "pal3_audio.h"
#include "pal3_movie.h"
typedef struct pal3_combat_movie {
    pal3_movie_t movie;
    u32 serial;
    u8 played,failed;
} pal3_combat_movie_t;
void pal3_combat_movie_init(pal3_combat_movie_t *state);
/* Returns 1 while the original blocking Bink owns the stage, -1 on an error. */
int pal3_combat_movie_tick(pal3_combat_movie_t *state,
    const pal3_game_t *game,const pal3_asset_bundle_t *assets,pal3_audio_t *audio);
void pal3_combat_movie_close(pal3_combat_movie_t *state,pal3_audio_t *audio);
#endif
