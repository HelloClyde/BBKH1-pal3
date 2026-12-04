#ifndef PAL3_SKILL_VISUAL_H
#define PAL3_SKILL_VISUAL_H
#include "pal3_performance.h"
#include "pal3_combo_camera.h"
typedef struct pal3_skill_actor_sample {
    s32 x_q16,y_q16,z_q16;
    s16 facing_x_q15,facing_z_q15;
    u16 action;
    u8 alpha,flags;
    u32 clip_seconds_q16;
    u16 frame,next_frame;
    u32 fraction_q16;
} pal3_skill_actor_sample_t;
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
/* Retail Bink effects are blocking movies, not world-space particles. */
const char *pal3_skill_visual_movie(u32 slot,u32 *start_tick);
int pal3_skill_actor_sample(u32 slot,u32 age,u32 role,u32 formation,pal3_skill_actor_sample_t *pose);
int pal3_skill_actor_native_frame(u32 slot,u32 actor,pal3_skill_actor_sample_t *pose);
const s32 *pal3_skill_actor_weapon(u32 slot,u32 age,u32 role,u32 formation);
int pal3_skill_camera_sample(u32 slot,u32 age,u32 side,u32 source,u32 target,pal3_combo_camera_pose_t *pose);
int pal3_skill_camera_relative(const pal3_combo_camera_pose_t *base,pal3_combo_camera_pose_t *delta);
int pal3_skill_visual_frame(u32 slot,u32 age,const pal3_performance_quad_t **quads,u32 *count);
const pal3_performance_texture_t *pal3_skill_visual_texture(u32 slot,u32 index);
const u16 *pal3_skill_visual_pixels(u32 slot);
const u8 *pal3_skill_visual_alpha(u32 slot);
void pal3_skill_visual_release(void);
#endif
