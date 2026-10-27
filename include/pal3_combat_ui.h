#ifndef PAL3_COMBAT_UI_H
#define PAL3_COMBAT_UI_H
#include "pal3_renderer.h"

/* Retail widget coordinates; identical transforms serve drawing and input. */
#define PAL3_BATTLE_SCALE(n) (((s32)(n)*65+50)/100)
#define PAL3_BATTLE_LIST_X 18
#define PAL3_BATTLE_LIST_Y 43
#define PAL3_BATTLE_LIST_ROW_Y 94
#define PAL3_BATTLE_LIST_ROW_H 13
#define PAL3_BATTLE_LIST_ROWS 6u
#define PAL3_BATTLE_TOOL_X 193
#define PAL3_BATTLE_TOOL_Y 44
#define PAL3_BATTLE_WHEEL_X 17
#define PAL3_BATTLE_WHEEL_Y 35

static const s16 pal3_battle_command_rects[9][4] = {
    {53,156,46,46}, {2,153,46,46}, {57,97,46,46},
    {56,208,46,46}, {111,153,46,46}, {90,192,46,46},
    {19,192,46,46}, {90,121,46,46}, {19,121,46,46}
};
static const s16 pal3_battle_formation_rects[6][4] = {
    {104,188,40,38}, {46,148,40,38}, {136,87,40,38},
    {65,87,40,38}, {156,148,40,38}, {104,132,40,38}
};
static const s16 pal3_battle_ai_rects[8][4] = {
    {35,24,92,24}, {78,98,73,25}, {7,98,73,25},
    {7,48,73,25}, {78,73,73,25}, {7,73,73,25},
    {78,48,73,25}, {35,127,92,26}
};

u32 pal3_game_combat_ui_options(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,u16 *indices,u32 capacity);
int pal3_game_combat_ui_available(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,u32 ordinal,int item);
u32 pal3_game_combat_ui_cost(const pal3_game_t *game,
    const pal3_combat_skill_disk_t *skill,int sp);
int pal3_game_combat_result_preview(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,u32 ally,pal3_party_member_state_t *result);
int pal3_game_combat_result_stats(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,u32 ally,s32 result[7]);
u32 pal3_game_combat_result_pages(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets);
u32 pal3_game_combat_ui_target_mask(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,int *enemy);
static __inline__ u32 pal3_battle_guard_first(const pal3_combat_t *c)
{u32 i,n=0;for(i=0;i<c->ally_count;++i)if(i!=c->command_ally_index){if(i==c->selected_ally)return n>=3u?n-2u:0u;++n;}return 0u;}
int pal3_game_combat_point(const pal3_game_t *game,
    const pal3_asset_bundle_t *assets,const pal3_combatant_t *actor,
    s32 height,s32 *x,s32 *y);
s32 pal3_game_combat_head_height(const pal3_asset_bundle_t *assets,
    const pal3_combatant_t *actor);
int pal3_combat_ui_draw(pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,const pal3_game_t *game,
    const pal3_input_state_t *input);
void pal3_combat_ui_feedback(pal3_renderer_t *renderer,
    const pal3_asset_bundle_t *assets,const pal3_game_t *game,
    const pal3_combatant_t *actor,const pal3_combat_feedback_t *feedback);
void pal3_combat_ui_release(void);
#endif
