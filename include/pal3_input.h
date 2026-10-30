#ifndef PAL3_INPUT_H
#define PAL3_INPUT_H

#include "bda_sdk.h"
#include "pal3_platform.h"

#define PAL3_ACTION_UP      (1u << 0)
#define PAL3_ACTION_DOWN    (1u << 1)
#define PAL3_ACTION_LEFT    (1u << 2)
#define PAL3_ACTION_RIGHT   (1u << 3)
#define PAL3_ACTION_CONFIRM (1u << 4)
#define PAL3_ACTION_CANCEL  (1u << 5)
#define PAL3_ACTION_MENU    (1u << 6)
#define PAL3_ACTION_CAMERA_LEFT  (1u << 7)
#define PAL3_ACTION_CAMERA_RIGHT (1u << 8)
#define PAL3_ACTION_CAMERA_UP    (1u << 9)
#define PAL3_ACTION_CAMERA_DOWN  (1u << 10)

typedef struct pal3_input_state {
    u32 held;
    u32 edge_held;
    u32 pressed;
    u32 released;
    u16 pointer_x;
    u16 pointer_y;
    u8 pointer_down;
    u8 pointer_moved;
    u16 raw_x;
    u16 raw_y;
    u8 raw_touch_down;
    u8 raw_event_touch_down;
    u8 inferred_touch_down;
    u8 raw_event_keys;
    u8 raw_keys;
    u8 suppress_touch_cancel;
    u8 accepting;
    u8 quiet_polls;
    u8 cancel_tracking;
    u8 touch_coordinate_wait_polls;
    u8 modal_touch_blocked;
    u32 cancel_start_tick;
    u32 release_accept_tick;
    u32 modal_blocked_actions;
} pal3_input_state_t;

void pal3_input_init(pal3_input_state_t *input);
void pal3_input_require_release(pal3_input_state_t *input);
/* Consume a modal's closing press until its own release, without pausing
 * independent movement, camera keys or a subsequent fresh touch. */
void pal3_input_consume_modal(pal3_input_state_t *input);
void pal3_input_poll(
    pal3_input_state_t *input,
    pal3_rotation_t rotation
);
/* In menus, battles and authored minigames the camera arrows navigate too.
 * Exploration keeps those arrows separate from the WASD movement actions. */
void pal3_input_use_navigation(pal3_input_state_t *input);
/* Full-width native menus: arrow navigation without projecting touch to 4:3. */
void pal3_input_use_native_navigation(pal3_input_state_t *input);
void pal3_input_transform_touch(
    u16 raw_x,
    u16 raw_y,
    pal3_rotation_t rotation,
    u16 *logical_x,
    u16 *logical_y
);

#endif
