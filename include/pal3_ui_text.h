#ifndef PAL3_UI_TEXT_H
#define PAL3_UI_TEXT_H
#include "pal3_renderer.h"

/* Retail 20-point glyphs reduced for the native H1 menu panels. */
const pal3_font_asset_t *pal3_ui_text_font(u8 small);
u32 pal3_ui_text_next(const char **cursor);
s32 pal3_ui_text_advance(u32 codepoint,u8 small);
s32 pal3_ui_text_width(const char *text,u8 small);
void pal3_ui_text_draw(pal3_renderer_t *r,const char *text,s32 x,s32 y,u16 color,u8 small);
void pal3_ui_text_fit(pal3_renderer_t *r,const char *text,s32 x,s32 y,s32 width,u16 color,u8 small);
#endif
