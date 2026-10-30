#include "pal3_input.h"
#include "pal3_viewport.h"
#ifdef H1PAL3_NATIVE
#include "h1_platform.h"
#endif

#define PAL3_RAW_EVENTS_PER_POLL 8u
#define PAL3_CANCEL_HOLD_TICKS    8u
#define PAL3_RELEASE_GUARD_TICKS 12u
#define PAL3_TOUCH_COORD_WAIT_POLLS 4u

#define PAL3_FRONTEND_KEY_UP     4
#define PAL3_FRONTEND_KEY_DOWN   5
#define PAL3_FRONTEND_KEY_LEFT   6
#define PAL3_FRONTEND_KEY_RIGHT  7
#define PAL3_FRONTEND_KEY_CANCEL 9
#define PAL3_FRONTEND_KEY_OK     10

#define PAL3_RAW_MASK_UP     (1u << 0)
#define PAL3_RAW_MASK_DOWN   (1u << 1)
#define PAL3_RAW_MASK_LEFT   (1u << 2)
#define PAL3_RAW_MASK_RIGHT  (1u << 3)
#define PAL3_RAW_MASK_CANCEL (1u << 4)
#define PAL3_RAW_MASK_OK     (1u << 5)

static u8 pal3_raw_key_mask(s32 value)
{
    switch (value) {
        case PAL3_FRONTEND_KEY_UP:
        case BDA_KEY_UP:
            return PAL3_RAW_MASK_UP;
        case PAL3_FRONTEND_KEY_DOWN:
        case BDA_KEY_DOWN:
            return PAL3_RAW_MASK_DOWN;
        case PAL3_FRONTEND_KEY_LEFT:
        case BDA_KEY_LEFT:
            return PAL3_RAW_MASK_LEFT;
        case PAL3_FRONTEND_KEY_RIGHT:
        case BDA_KEY_RIGHT:
            return PAL3_RAW_MASK_RIGHT;
        case PAL3_FRONTEND_KEY_CANCEL:
        case BDA_KEY_ESCAPE:
            return PAL3_RAW_MASK_CANCEL;
        case PAL3_FRONTEND_KEY_OK:
        case BDA_KEY_ENTER:
            return PAL3_RAW_MASK_OK;
        default: return 0u;
    }
}

static int pal3_read_physical_packet(u8 *raw_keys)
{
    bda_gui_input_packet_t packet;
    u8 keys = 0u;
    if (!raw_keys)
        return 0;
    /*
     * Some firmware/emulator revisions return success while leaving bytes
     * for unchanged keys untouched.  Start from a released packet so stale
     * stack data can never turn a touch event into a phantom key press.
     */
    bda_memset(&packet, 0, sizeof(packet));
    if (bda_gui_input_packet(&packet) < 0)
        return 0;
    if (packet.bytes[BDA_INPUT_PACKET_UP_INDEX] == 1u)
        keys |= PAL3_RAW_MASK_UP;
    if (packet.bytes[BDA_INPUT_PACKET_DOWN_INDEX] == 1u)
        keys |= PAL3_RAW_MASK_DOWN;
    if (packet.bytes[BDA_INPUT_PACKET_LEFT_INDEX] == 1u)
        keys |= PAL3_RAW_MASK_LEFT;
    if (packet.bytes[BDA_INPUT_PACKET_RIGHT_INDEX] == 1u)
        keys |= PAL3_RAW_MASK_RIGHT;
    if (packet.bytes[BDA_INPUT_PACKET_ESCAPE_INDEX] == 1u)
        keys |= PAL3_RAW_MASK_CANCEL;
    if (packet.bytes[BDA_INPUT_PACKET_ENTER_INDEX] == 1u)
        keys |= PAL3_RAW_MASK_OK;
    *raw_keys = keys;
    return 1;
}

static u8 pal3_sanitize_direction_pairs(u8 raw_keys)
{
    if ((raw_keys & (PAL3_RAW_MASK_UP | PAL3_RAW_MASK_DOWN)) ==
        (PAL3_RAW_MASK_UP | PAL3_RAW_MASK_DOWN))
        raw_keys &=
            (u8)~(PAL3_RAW_MASK_UP | PAL3_RAW_MASK_DOWN);
    if ((raw_keys & (PAL3_RAW_MASK_LEFT | PAL3_RAW_MASK_RIGHT)) ==
        (PAL3_RAW_MASK_LEFT | PAL3_RAW_MASK_RIGHT))
        raw_keys &=
            (u8)~(PAL3_RAW_MASK_LEFT | PAL3_RAW_MASK_RIGHT);
    return raw_keys;
}

static u32 pal3_sanitize_action_direction_pairs(u32 actions)
{
    if ((actions & (PAL3_ACTION_UP | PAL3_ACTION_DOWN)) ==
        (PAL3_ACTION_UP | PAL3_ACTION_DOWN))
        actions &= ~(PAL3_ACTION_UP | PAL3_ACTION_DOWN);
    if ((actions & (PAL3_ACTION_LEFT | PAL3_ACTION_RIGHT)) ==
        (PAL3_ACTION_LEFT | PAL3_ACTION_RIGHT))
        actions &= ~(PAL3_ACTION_LEFT | PAL3_ACTION_RIGHT);
    return actions;
}

void pal3_input_transform_touch(
    u16 raw_x,
    u16 raw_y,
    pal3_rotation_t rotation,
    u16 *logical_x,
    u16 *logical_y
)
{
#ifdef H1PAL3_NATIVE
    /* H1 screen and world picking both use native landscape coordinates. */
    (void)rotation;
    if (logical_x) *logical_x = raw_x < PAL3_LOGICAL_WIDTH ? raw_x : PAL3_LOGICAL_WIDTH - 1u;
    if (logical_y) *logical_y = raw_y < PAL3_LOGICAL_HEIGHT ? raw_y : PAL3_LOGICAL_HEIGHT - 1u;
#else
    u32 native_x = raw_x < 240u ? raw_x : 239u;
    u32 native_y = raw_y < 320u ? raw_y : 319u;
    u32 x;
    u32 y;
    /*
     * bda_gui_touch_position() already returns calibrated screen-space
     * coordinates.  framebuffer.rotate_180 belongs only to the scan-buffer
     * copy path, whose presenter applies that compensation internally.
     * Applying it again here swaps both touch axes end-for-end.
     */
    if (rotation == PAL3_ROTATE_CW) {
        x = native_y;
        y = 239u - native_x;
    } else {
        x = 319u - native_y;
        y = native_x;
    }
    if (logical_x)
        *logical_x = (u16)x;
    if (logical_y)
        *logical_y = (u16)y;
#endif
}

void pal3_input_init(pal3_input_state_t *input)
{
    if (input)
        bda_memset(input, 0, sizeof(*input));
}

void pal3_input_require_release(pal3_input_state_t *input)
{
    if (!input)
        return;
    input->held = 0u;
    input->edge_held = 0u;
    input->pressed = 0u;
    input->released = 0u;
    input->pointer_down = 0u;
    input->accepting = 0u;
    input->quiet_polls = 0u;
    input->release_accept_tick =
        bda_gui_tick_count_25ms() + PAL3_RELEASE_GUARD_TICKS;
}

void pal3_input_consume_modal(pal3_input_state_t *input)
{
    const u32 actions = PAL3_ACTION_CONFIRM | PAL3_ACTION_CANCEL;
    if (!input)
        return;
    input->modal_blocked_actions |=
        (input->edge_held | input->held) & actions;
    input->modal_touch_blocked |= input->raw_touch_down != 0u;
    input->held &= ~actions;
    input->pressed &= ~actions;
    input->released &= ~actions;
    input->pointer_down = 0u;
}

static u32 pal3_physical_actions(
    u8 raw_keys,
    pal3_rotation_t rotation
)
{
    u32 actions = 0u;
#ifdef H1PAL3_NATIVE
    (void)rotation;
    if (raw_keys & PAL3_RAW_MASK_UP) actions |= PAL3_ACTION_CAMERA_UP;
    if (raw_keys & PAL3_RAW_MASK_DOWN) actions |= PAL3_ACTION_CAMERA_DOWN;
    if (raw_keys & PAL3_RAW_MASK_LEFT) actions |= PAL3_ACTION_CAMERA_LEFT;
    if (raw_keys & PAL3_RAW_MASK_RIGHT) actions |= PAL3_ACTION_CAMERA_RIGHT;
#else
    if (rotation == PAL3_ROTATE_CW) {
        if (raw_keys & PAL3_RAW_MASK_RIGHT) actions |= PAL3_ACTION_UP;
        if (raw_keys & PAL3_RAW_MASK_LEFT) actions |= PAL3_ACTION_DOWN;
        if (raw_keys & PAL3_RAW_MASK_UP) actions |= PAL3_ACTION_LEFT;
        if (raw_keys & PAL3_RAW_MASK_DOWN) actions |= PAL3_ACTION_RIGHT;
    } else {
        if (raw_keys & PAL3_RAW_MASK_LEFT) actions |= PAL3_ACTION_UP;
        if (raw_keys & PAL3_RAW_MASK_RIGHT) actions |= PAL3_ACTION_DOWN;
        if (raw_keys & PAL3_RAW_MASK_DOWN) actions |= PAL3_ACTION_LEFT;
        if (raw_keys & PAL3_RAW_MASK_UP) actions |= PAL3_ACTION_RIGHT;
    }
#endif
    if (raw_keys & PAL3_RAW_MASK_OK)
        actions |= PAL3_ACTION_CONFIRM;
    if (raw_keys & PAL3_RAW_MASK_CANCEL)
        actions |= PAL3_ACTION_CANCEL;
    return actions;
}

static u32 pal3_touch_actions(const pal3_input_state_t *input)
{
#ifdef H1PAL3_NATIVE
    /* Native H1 uses its keyboard. Pointer input remains available to real
     * menu items, but the removed virtual buttons have no invisible hitboxes. */
    (void)input;
    return 0u;
#else
    s32 dx;
    s32 dy;
    u32 actions = 0u;
    if (!input->pointer_down)
        return 0u;
    if (input->pointer_x >= 280u && input->pointer_y <= 48u)
        return PAL3_ACTION_MENU;
    if (input->pointer_x >= 250u && input->pointer_y >= 150u)
        return PAL3_ACTION_CONFIRM;
    if (input->pointer_x >= 198u && input->pointer_y >= 176u)
        return PAL3_ACTION_CANCEL;
    if (input->pointer_x > 118u || input->pointer_y < 124u)
        return 0u;
    dx = (s32)input->pointer_x - 58;
    dy = (s32)input->pointer_y - 186;
    if (dx * dx + dy * dy < 18 * 18)
        return 0u;
    if (dy < -12)
        actions |= PAL3_ACTION_UP;
    if (dy > 12)
        actions |= PAL3_ACTION_DOWN;
    if (dx < -12)
        actions |= PAL3_ACTION_LEFT;
    if (dx > 12)
        actions |= PAL3_ACTION_RIGHT;
    return actions;
#endif
}

#ifdef H1PAL3_NATIVE
static u32 pal3_navigation_actions(u32 actions)
{
    u32 navigation = actions & ~(
        PAL3_ACTION_CAMERA_UP | PAL3_ACTION_CAMERA_DOWN |
        PAL3_ACTION_CAMERA_LEFT | PAL3_ACTION_CAMERA_RIGHT
    );
    if (actions & PAL3_ACTION_CAMERA_UP) navigation |= PAL3_ACTION_UP;
    if (actions & PAL3_ACTION_CAMERA_DOWN) navigation |= PAL3_ACTION_DOWN;
    if (actions & PAL3_ACTION_CAMERA_LEFT) navigation |= PAL3_ACTION_LEFT;
    if (actions & PAL3_ACTION_CAMERA_RIGHT) navigation |= PAL3_ACTION_RIGHT;
    return pal3_sanitize_action_direction_pairs(navigation);
}
#endif

void pal3_input_use_navigation(pal3_input_state_t *input)
{
#ifdef H1PAL3_NATIVE
    if (!input) return;
    input->held = pal3_navigation_actions(input->held);
    input->pressed = pal3_navigation_actions(input->pressed);
    input->released = pal3_navigation_actions(input->released);
    /* Polling always restores native coordinates before this projection. */
    {
        s32 x = pal3_ui_reference_x(input->pointer_x);
        s32 y = pal3_ui_reference_y(input->pointer_y);
        input->pointer_x = (u16)(x < 0 ? 0 : x > 319 ? 319 : x);
        input->pointer_y = (u16)(y < 0 ? 0 : y > 239 ? 239 : y);
        if ((s32)input->raw_x < pal3_ui_x(0) ||
            (s32)input->raw_x >= pal3_ui_x(320))
            input->pointer_down = 0u;
    }
#else
    (void)input;
#endif
}

void pal3_input_use_native_navigation(pal3_input_state_t *input)
{
#ifdef H1PAL3_NATIVE
    if(!input)return;
    input->held=pal3_navigation_actions(input->held);
    input->pressed=pal3_navigation_actions(input->pressed);
    input->released=pal3_navigation_actions(input->released);
#else
    (void)input;
#endif
}

void pal3_input_poll(
    pal3_input_state_t *input,
    pal3_rotation_t rotation
)
{
    bda_gui_raw_event_t event;
    u32 previous;
    u32 event_count;
    u32 held;
    u32 physical_held;
    u8 packet_keys = 0u;
    u8 previous_touch_down;
    u8 event_touch_down;
    u8 saw_touch_up = 0u;
    u16 previous_raw_x;
    u16 previous_raw_y;
    u16 sampled_x;
    u16 sampled_y;
    int coordinate_changed;
    int touch_coordinate_ready;
    int have_physical_packet;
    if (!input)
        return;
    /* Main-loop guards may mask the public held state while a modal or
       startup transition waits for release.  Keep physical edge history
       separate so the same held key cannot become a fresh press on every
       high-frequency poll. */
    previous = input->edge_held;
    previous_touch_down = input->raw_touch_down;
    previous_raw_x = input->raw_x;
    previous_raw_y = input->raw_y;
    input->pointer_moved = 0u;
    for (event_count = 0u;
         event_count < PAL3_RAW_EVENTS_PER_POLL;
         ++event_count) {
        int code = bda_gui_raw_event_fetch(&event);
        if (code < 0)
            break;
        if ((u32)event.code == BDA_INPUT_EVENT_TOUCH_DOWN) {
            input->raw_event_touch_down = 1u;
            bda_gui_touch_position(&input->raw_x, &input->raw_y);
            input->pointer_moved = 1u;
        } else if ((u32)event.code == BDA_INPUT_EVENT_TOUCH_MOVE) {
            if (input->raw_event_touch_down) {
                bda_gui_touch_position(&input->raw_x, &input->raw_y);
                input->pointer_moved = 1u;
            }
        } else if ((u32)event.code == BDA_INPUT_EVENT_TOUCH_UP) {
            bda_gui_touch_position(&input->raw_x, &input->raw_y);
            input->raw_event_touch_down = 0u;
            saw_touch_up = 1u;
            input->pointer_moved = 1u;
        } else if ((u32)event.code == BDA_INPUT_EVENT_KEY_DOWN) {
            input->raw_event_keys |= pal3_raw_key_mask(event.value);
        } else if ((u32)event.code == BDA_INPUT_EVENT_KEY_UP) {
            input->raw_event_keys &=
                (u8)~pal3_raw_key_mask(event.value);
        }
    }
    event_touch_down = input->raw_event_touch_down;
    sampled_x = input->raw_x;
    sampled_y = input->raw_y;
    bda_gui_touch_position(&sampled_x, &sampled_y);
    coordinate_changed =
        sampled_x != input->raw_x || sampled_y != input->raw_y;
    if (coordinate_changed) {
        input->raw_x = sampled_x;
        input->raw_y = sampled_y;
        if (event_touch_down || input->inferred_touch_down)
            input->pointer_moved = 1u;
    }
    have_physical_packet =
        pal3_read_physical_packet(&packet_keys);
#ifdef H1PAL3_NATIVE
    /* Native H1 provides independent key and touch services. A held touch
       must not swallow a physical Escape/X press or create a phantom tap. */
    (void)saw_touch_up;
    input->raw_touch_down = event_touch_down;
    if (previous_touch_down && !event_touch_down)
        input->pointer_moved = 1u;
#else
    /*
     * Some direct-framebuffer firmware revisions expose touch as a changing
     * calibrated position plus a transient ESC packet, without delivering
     * TOUCH_DOWN/UP into the raw stream.  Infer that lifecycle only when the
     * coordinate actually changes; a real ESC press leaves the cached touch
     * position unchanged and remains available below.
     */
    if (event_touch_down) {
        input->inferred_touch_down = 0u;
        input->raw_touch_down = 1u;
    } else if (input->inferred_touch_down) {
        if (packet_keys & PAL3_RAW_MASK_CANCEL) {
            input->raw_touch_down = 1u;
        } else {
            input->inferred_touch_down = 0u;
            input->raw_touch_down = 0u;
            input->pointer_moved = 1u;
        }
    } else if (!saw_touch_up && coordinate_changed &&
               (packet_keys & PAL3_RAW_MASK_CANCEL)) {
        input->inferred_touch_down = 1u;
        input->raw_touch_down = 1u;
        input->raw_event_keys &= (u8)~PAL3_RAW_MASK_CANCEL;
        input->pointer_moved = 1u;
    } else {
        input->raw_touch_down = 0u;
        if (previous_touch_down)
            input->pointer_moved = 1u;
    }
#endif
    input->raw_keys = pal3_sanitize_direction_pairs(
        have_physical_packet
            ? packet_keys : input->raw_event_keys
    );
#ifndef H1PAL3_NATIVE
    /*
     * The 9588 input packet briefly exposes ESC while the resistive touch
     * path changes state.  Keep the real ESC key available, but mask that
     * firmware quirk from TOUCH_DOWN until both touch and ESC are released.
     */
    if (input->raw_touch_down) {
        input->suppress_touch_cancel = 1u;
        input->raw_keys &= (u8)~PAL3_RAW_MASK_CANCEL;
    } else if (input->suppress_touch_cancel) {
        if (!(input->raw_keys & PAL3_RAW_MASK_CANCEL))
            input->suppress_touch_cancel = 0u;
        input->raw_keys &= (u8)~PAL3_RAW_MASK_CANCEL;
    }
    /*
     * A physical ESC remains deliberate (200 ms), while the delay gives the
     * calibrated coordinate cache time to reveal a touch-generated ESC.
     */
    if (input->raw_keys & PAL3_RAW_MASK_CANCEL) {
        u32 now_tick = bda_gui_tick_count_25ms();
        if (!input->cancel_tracking) {
            input->cancel_tracking = 1u;
            input->cancel_start_tick = now_tick;
        }
        if ((u32)(now_tick - input->cancel_start_tick) <
            PAL3_CANCEL_HOLD_TICKS) {
            input->raw_keys &= (u8)~PAL3_RAW_MASK_CANCEL;
        }
    } else {
        input->cancel_tracking = 0u;
    }
#endif
    pal3_input_transform_touch(
        input->raw_x,
        input->raw_y,
        rotation,
        &input->pointer_x,
        &input->pointer_y
    );
    input->pointer_down = input->raw_touch_down;
    if (!input->raw_touch_down || saw_touch_up)
        input->modal_touch_blocked = 0u;
    if (input->modal_touch_blocked)
        input->pointer_down = 0u;
    if (!input->raw_touch_down) {
        input->touch_coordinate_wait_polls = 0u;
    } else {
        if (!previous_touch_down)
            input->touch_coordinate_wait_polls =
                PAL3_TOUCH_COORD_WAIT_POLLS;
        if (input->raw_x != previous_raw_x ||
            input->raw_y != previous_raw_y) {
            input->touch_coordinate_wait_polls = 0u;
        } else if (input->touch_coordinate_wait_polls != 0u) {
            --input->touch_coordinate_wait_polls;
        }
    }
    held = pal3_physical_actions(input->raw_keys, rotation);
#ifdef H1PAL3_NATIVE
    held |= h1pal3_keyboard_actions();
#else
    /* Mark physical directions before touch actions are merged.  Free
       exploration uses them for the camera while touch remains movement;
       retaining the direction bits preserves menu/combat navigation. */
    if ((held & (PAL3_ACTION_LEFT | PAL3_ACTION_RIGHT)) != 0u) {
        held |= (held & PAL3_ACTION_LEFT)
            ? PAL3_ACTION_CAMERA_LEFT : PAL3_ACTION_CAMERA_RIGHT;
    }
    if ((held & (PAL3_ACTION_UP | PAL3_ACTION_DOWN)) != 0u) {
        held |= (held & PAL3_ACTION_UP)
            ? PAL3_ACTION_CAMERA_UP : PAL3_ACTION_CAMERA_DOWN;
    }
#endif
    /* On some 9588 revisions TOUCH_DOWN is visible one poll before the
     * calibrated position changes.  Do not apply the previous tap's cached
     * coordinate to a new touch; the next held poll will use the new point. */
    touch_coordinate_ready =
        input->touch_coordinate_wait_polls == 0u;
    if (touch_coordinate_ready)
        held |= pal3_touch_actions(input);
    held = pal3_sanitize_action_direction_pairs(held);
    physical_held = held;
    input->modal_blocked_actions &= held;
    held &= ~input->modal_blocked_actions;
    if (!input->accepting) {
        u32 now_tick = bda_gui_tick_count_25ms();
        if ((s32)(now_tick - input->release_accept_tick) >= 0 &&
            held == 0u && !input->raw_touch_down &&
            (have_physical_packet || input->raw_event_keys == 0u) &&
            !input->raw_event_touch_down &&
            !input->pointer_moved) {
            if (input->quiet_polls < 4u)
                ++input->quiet_polls;
            if (input->quiet_polls >= 4u)
                input->accepting = 1u;
        } else {
            input->quiet_polls = 0u;
        }
        input->held = 0u;
        input->pressed = 0u;
        input->released = 0u;
        input->pointer_down = 0u;
        return;
    }
    input->held = held;
    input->pressed = held & ~previous;
    input->released = previous & ~physical_held;
    input->edge_held = physical_held;
}
