#ifndef PAL3_GAME_UI_H
#define PAL3_GAME_UI_H
#include "pal3_renderer.h"
#include "pal3_config.h"

pal3_menu_command_t pal3_game_ui_update(pal3_menu_t *menu,pal3_game_t *game,
    const pal3_asset_bundle_t *assets,const pal3_input_state_t *input,
    pal3_config_t *config,pal3_audio_t *audio);
int pal3_game_ui_draw(pal3_renderer_t *renderer,const pal3_asset_bundle_t *assets,
    const pal3_game_t *game,const pal3_menu_t *menu,u8 edge_aa,u8 bilinear);
void pal3_game_ui_release(void);
int pal3_game_ui_has_backdrop(void);
void pal3_game_ui_invalidate_backdrop(void);
int pal3_game_ui_save_preview(u8 slot,const pal3_game_t *game);
u32 pal3_game_ui_book_phase(void);
const char *pal3_game_ui_item_description(u32 id);
#endif
