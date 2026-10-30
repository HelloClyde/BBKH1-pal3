/* Actual input.c + native H1 services, driven by keyboard_mips.py. */
#include "pal3_input.h"
#include "h1_platform.h"

volatile u32 h1pal3_keyboard_result;
volatile u32 h1pal3_keyboard_step;
volatile u32 h1pal3_keyboard_checks;
/* held, pressed, released, pointer_down, accepting; for failure reports. */
volatile u32 h1pal3_keyboard_actual[5];
volatile u32 h1pal3_keyboard_expected[3];
static pal3_rotation_t rotation = PAL3_ROTATE_CW;
static int navigation;

#define CHECK(test, code) do { \
    if (!(test)) { h1pal3_keyboard_result = (code); return (code); } \
} while (0)
#define POLL(stage, held, pressed, released) \
    CHECK(poll_input(&input, (stage), (held), (pressed), (released)), 100u)

static int poll_input(pal3_input_state_t *input, u32 step,
                      u32 held, u32 pressed, u32 released)
{
    h1pal3_keyboard_step = step;
    pal3_input_poll(input, rotation);
    if (navigation == 1) pal3_input_use_navigation(input);
    else if (navigation == 2) pal3_input_use_native_navigation(input);
    ++h1pal3_keyboard_checks;
    h1pal3_keyboard_actual[0] = input->held;
    h1pal3_keyboard_actual[1] = input->pressed;
    h1pal3_keyboard_actual[2] = input->released;
    h1pal3_keyboard_actual[3] = input->pointer_down;
    h1pal3_keyboard_actual[4] = input->accepting;
    h1pal3_keyboard_expected[0] = held;
    h1pal3_keyboard_expected[1] = pressed;
    h1pal3_keyboard_expected[2] = released;
    return input->held == held && input->pressed == pressed &&
           input->released == released;
}

static int guard_input(pal3_input_state_t *input, u32 stage, u32 action,
                       int pointer)
{
    u32 i;
    if (!poll_input(input, stage, action, action, 0u)) return 0;
    if (pointer && !input->pointer_down) return 0;
    pal3_input_require_release(input);
    /* More than the 300 ms guard elapses, but a held key/touch must still
       never become a fresh action in the newly opened menu. */
    for (i = 0; i < 40u; ++i) {
        if (!poll_input(input, stage, 0u, 0u, 0u) || input->accepting ||
            input->pointer_down) return 0;
    }
    for (i = 0; i < 40u; ++i)
        if (!poll_input(input, 0u, 0u, 0u, 0u)) return 0;
    if (!input->accepting) return 0;
    if (!poll_input(input, stage, action, action, 0u)) return 0;
    /* The same touch coordinate can intentionally wait four polls. */
    for (i = 0; i < 5u; ++i)
        if (!poll_input(input, stage, action, 0u, 0u)) return 0;
    if (pointer && !input->pointer_down) return 0;
    return poll_input(input, 0u, 0u, 0u, action);
}

int bda_main(void)
{
    pal3_input_state_t input;
    static const u32 directions[4] = {
        PAL3_ACTION_UP, PAL3_ACTION_DOWN, PAL3_ACTION_LEFT, PAL3_ACTION_RIGHT
    };
    static const u32 camera[4] = {
        PAL3_ACTION_CAMERA_UP, PAL3_ACTION_CAMERA_DOWN,
        PAL3_ACTION_CAMERA_LEFT, PAL3_ACTION_CAMERA_RIGHT
    };
    static const u16 pointer_x[9] = {58u, 286u, 224u, 300u, 160u, 0u, 479u, 479u, 0u};
    static const u16 pointer_y[9] = {140u, 192u, 210u, 20u, 120u, 0u, 271u, 0u, 271u};
    u32 i, repeat;
    CHECK(h1pal3_video_open(), 1u);
    pal3_input_init(&input);
    for (i = 0; i < 40u; ++i) POLL(0u, 0u, 0u, 0u);
    CHECK(input.accepting, 2u);

    /* Physical arrows rotate the view; WASD is independent movement. */
    for (repeat = 0; repeat < 2u; ++repeat) {
        rotation = repeat ? PAL3_ROTATE_CCW : PAL3_ROTATE_CW;
        for (i = 0; i < 4u; ++i) {
            POLL(1u + i, camera[i], camera[i], 0u);
            POLL(1u + i, camera[i], 0u, 0u);
            POLL(0u, 0u, 0u, camera[i]);
        }
    }
    for (i = 0; i < 4u; ++i) {
        POLL(11u + i, directions[i], directions[i], 0u);
        POLL(11u + i, directions[i], 0u, 0u);
        POLL(0u, 0u, 0u, directions[i]);
    }
    POLL(20u, PAL3_ACTION_UP | PAL3_ACTION_CAMERA_RIGHT,
         PAL3_ACTION_UP | PAL3_ACTION_CAMERA_RIGHT, 0u);
    POLL(0u, 0u, 0u, PAL3_ACTION_UP | PAL3_ACTION_CAMERA_RIGHT);
    POLL(21u, 0u, 0u, 0u); /* Opposite keys cancel on both independent axes. */
    POLL(0u, 0u, 0u, 0u);
    POLL(22u, PAL3_ACTION_CAMERA_UP | PAL3_ACTION_CAMERA_RIGHT,
         PAL3_ACTION_CAMERA_UP | PAL3_ACTION_CAMERA_RIGHT, 0u);
    POLL(0u, 0u, 0u, PAL3_ACTION_CAMERA_UP | PAL3_ACTION_CAMERA_RIGHT);

    /* Title, menus, combat and minigames accept arrows and WASD as normal
       navigation. Context projection must not corrupt physical edge history. */
    navigation = 1;
    for (i = 0; i < 4u; ++i) {
        POLL(1u + i, directions[i], directions[i], 0u);
        POLL(1u + i, directions[i], 0u, 0u);
        POLL(0u, 0u, 0u, directions[i]);
        POLL(11u + i, directions[i], directions[i], 0u);
        POLL(0u, 0u, 0u, directions[i]);
    }
    POLL(23u, 0u, 0u, 0u); /* Arrow Up + S cancel in a list. */
    POLL(0u, 0u, 0u, 0u);
    navigation = 0;

    for (i = 30u; i <= 32u; ++i) {
        POLL(i, PAL3_ACTION_CONFIRM, PAL3_ACTION_CONFIRM, 0u);
        POLL(i, PAL3_ACTION_CONFIRM, 0u, 0u);
        POLL(0u, 0u, 0u, PAL3_ACTION_CONFIRM);
    }
    for (i = 40u; i <= 41u; ++i) {
        /* First poll, no 9588-style delayed Escape hold. */
        POLL(i, PAL3_ACTION_CANCEL, PAL3_ACTION_CANCEL, 0u);
        POLL(0u, 0u, 0u, PAL3_ACTION_CANCEL);
    }
    POLL(50u, PAL3_ACTION_MENU, PAL3_ACTION_MENU, 0u);
    for (i = 0; i < 20u; ++i) {
        /* The main loop can hide public held while a modal owns input;
           native edge history must not turn this into repeated presses. */
        input.held = 0u;
        POLL(50u, PAL3_ACTION_MENU, 0u, 0u);
    }
    POLL(0u, 0u, 0u, PAL3_ACTION_MENU);
    POLL(50u, PAL3_ACTION_MENU, PAL3_ACTION_MENU, 0u);
    POLL(0u, 0u, 0u, PAL3_ACTION_MENU);

    /* The removed D-pad/A/B/MENU hot spots and a real menu point all
       remain usable coordinates, but never synthesize held actions. */
    for (i = 0; i < 9u; ++i) {
        for (repeat = 0; repeat < 6u; ++repeat) POLL(100u + i, 0u, 0u, 0u);
        CHECK(input.pointer_down, 110u + i);
        CHECK(input.pointer_x == pointer_x[i] && input.pointer_y == pointer_y[i], 120u + i);
        POLL(0u, 0u, 0u, 0u);
        CHECK(!input.pointer_down, 130u + i);
    }

    navigation=1;
    for(repeat=0;repeat<6u;++repeat)POLL(115u,0u,0u,0u);
    CHECK(input.pointer_down && input.pointer_x==76u && input.pointer_y==72u,150u);
    POLL(0u,0u,0u,0u);
    for(repeat=0;repeat<6u;++repeat)POLL(116u,0u,0u,0u);
    CHECK(!input.pointer_down,151u);POLL(0u,0u,0u,0u);
    for(repeat=0;repeat<6u;++repeat)POLL(117u,0u,0u,0u);
    CHECK(!input.pointer_down,152u);POLL(0u,0u,0u,0u);
    navigation=2;
    for(repeat=0;repeat<6u;++repeat)
        POLL(118u,PAL3_ACTION_RIGHT,repeat ? 0u:PAL3_ACTION_RIGHT,0u);
    CHECK(input.pointer_down && input.pointer_x==479u && input.pointer_y==271u,153u);
    POLL(0u,0u,0u,PAL3_ACTION_RIGHT);
    navigation=0;

    /* A physical H1 cancel remains immediate during a real touch. The
       9588 touch-generated Escape workaround must not suppress either key. */
    POLL(110u, PAL3_ACTION_CANCEL, PAL3_ACTION_CANCEL, 0u);
    CHECK(input.pointer_down, 140u);
    POLL(110u, PAL3_ACTION_CANCEL, 0u, 0u);
    POLL(0u, 0u, 0u, PAL3_ACTION_CANCEL); /* Both released together. */
    CHECK(!input.pointer_down, 141u);
    POLL(0u, 0u, 0u, 0u);

    POLL(100u, 0u, 0u, 0u); /* A touch already held when Escape arrives. */
    CHECK(input.pointer_down, 142u);
    POLL(110u, PAL3_ACTION_CANCEL, PAL3_ACTION_CANCEL, 0u);
    CHECK(input.pointer_down, 143u);
    POLL(112u, PAL3_ACTION_CANCEL, 0u, 0u); /* Touch up, Escape still held. */
    CHECK(!input.pointer_down, 144u);
    POLL(0u, 0u, 0u, PAL3_ACTION_CANCEL);
    POLL(0u, 0u, 0u, 0u);

    POLL(111u, PAL3_ACTION_CANCEL, PAL3_ACTION_CANCEL, 0u); /* X + touch. */
    CHECK(input.pointer_down, 145u);
    POLL(114u, 0u, 0u, PAL3_ACTION_CANCEL); /* X up, touch still held. */
    CHECK(input.pointer_down, 146u);
    POLL(114u, 0u, 0u, 0u);
    POLL(0u, 0u, 0u, 0u);
    CHECK(!input.pointer_down, 147u);
    POLL(0u, 0u, 0u, 0u);
    CHECK(guard_input(&input, 50u, PAL3_ACTION_MENU, 0), 201u);
    CHECK(guard_input(&input, 11u, PAL3_ACTION_UP, 0), 202u);
    CHECK(guard_input(&input, 30u, PAL3_ACTION_CONFIRM, 0), 203u);
    CHECK(guard_input(&input, 100u, 0u, 1), 204u);
    /* A returning script consumes only its closing Z. Camera and WASD
       work in the very next poll, even while Z is still physically held. */
    POLL(31u, PAL3_ACTION_CONFIRM, PAL3_ACTION_CONFIRM, 0u);
    pal3_input_consume_modal(&input);
    CHECK(input.accepting && !input.held && !input.pressed, 210u);
    POLL(200u, PAL3_ACTION_UP | PAL3_ACTION_CAMERA_RIGHT,
         PAL3_ACTION_UP | PAL3_ACTION_CAMERA_RIGHT, 0u);
    for (i = 0u; i < 40u; ++i)
        POLL(200u, PAL3_ACTION_UP | PAL3_ACTION_CAMERA_RIGHT, 0u, 0u);
    POLL(201u, PAL3_ACTION_UP | PAL3_ACTION_CAMERA_RIGHT, 0u,
         PAL3_ACTION_CONFIRM);
    POLL(200u, PAL3_ACTION_UP | PAL3_ACTION_CAMERA_RIGHT | PAL3_ACTION_CONFIRM,
         PAL3_ACTION_CONFIRM, 0u);
    POLL(0u, 0u, 0u, PAL3_ACTION_UP | PAL3_ACTION_CAMERA_RIGHT | PAL3_ACTION_CONFIRM);

    /* A closing touch cannot fall through onto the world. A lift followed
       by a new tap is immediately usable, with no all-input quiet timer. */
    POLL(100u, 0u, 0u, 0u);
    CHECK(input.pointer_down, 211u);
    pal3_input_consume_modal(&input);
    for (i = 0u; i < 6u; ++i) {
        POLL(100u, 0u, 0u, 0u);
        CHECK(!input.pointer_down && input.raw_touch_down, 212u);
    }
    POLL(202u, PAL3_ACTION_CAMERA_RIGHT, PAL3_ACTION_CAMERA_RIGHT, 0u);
    CHECK(!input.pointer_down, 213u);
    POLL(4u, PAL3_ACTION_CAMERA_RIGHT, 0u, 0u);
    POLL(203u, PAL3_ACTION_CAMERA_RIGHT, 0u, 0u);
    CHECK(input.pointer_down && input.pointer_x == 400u && input.pointer_y == 210u, 214u);
    pal3_input_consume_modal(&input);
    POLL(204u, PAL3_ACTION_CAMERA_RIGHT, 0u, 0u);
    CHECK(input.pointer_down && input.pointer_x == 390u, 215u);
    POLL(0u, 0u, 0u, PAL3_ACTION_CAMERA_RIGHT);
    pal3_input_consume_modal(&input); /* Automatic caption expiry: nothing held. */
    POLL(31u, PAL3_ACTION_CONFIRM, PAL3_ACTION_CONFIRM, 0u);
    POLL(0u, 0u, 0u, PAL3_ACTION_CONFIRM);
    CHECK(!h1pal3_is_closing(), 205u);
    h1pal3_keyboard_result = 0x600du;
    return 0;
}
