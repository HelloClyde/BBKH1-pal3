#ifndef PAL3_SAVE_PREVIEW_H
#define PAL3_SAVE_PREVIEW_H
#include "pal3_save.h"
#define PAL3_SAVE_PREVIEW_WIDTH 48u
#define PAL3_SAVE_PREVIEW_HEIGHT 27u
typedef struct pal3_save_preview {
    u32 magic,version,save_fingerprint,money,actor_id,level,reserved,crc32;
    u16 pixels[PAL3_SAVE_PREVIEW_WIDTH*PAL3_SAVE_PREVIEW_HEIGHT];
} pal3_save_preview_t;
_Static_assert(sizeof(pal3_save_preview_t)==2624u,"Save preview layout changed");
void pal3_save_preview_capture(u16 *preview,const u16 *scene);
int pal3_save_preview_write(u8 slot,const u16 *pixels,const pal3_game_t *game);
int pal3_save_preview_read(u8 slot,pal3_save_preview_t *preview);
#endif
