#ifndef PAL3_SKILL_VISUAL_H
#define PAL3_SKILL_VISUAL_H
#include "pal3_performance.h"
#define PAL3_SKILL_FRAME_SHUFFLE32 0x80000000u
#define PAL3_SKILL_TEXTURE_REFS 0x20023u
#define PAL3_SKILL_TEXTURE_TAG 0x20024u
#define PAL3_SKILL_POOL_INFO 0x90010u
#define PAL3_SKILL_POOL_ROWS 0x90011u
#define PAL3_SKILL_POOL_DATA 0x90012u
#define PAL3_SKILL_POOL_CRC 0x90013u
/* Geometry stays in the indexed bank. Only textures and one frame per link
 * are resident, independently of the total length of a spell animation. */
u32 pal3_skill_visual_prepare(u32 slot,u32 group);
int pal3_skill_visual_frame(u32 slot,u32 age,const pal3_performance_quad_t **quads,u32 *count);
const pal3_performance_texture_t *pal3_skill_visual_texture(u32 slot,u32 index);
const u16 *pal3_skill_visual_pixels(u32 slot);
const u8 *pal3_skill_visual_alpha(u32 slot);
void pal3_skill_visual_release(void);
#endif
