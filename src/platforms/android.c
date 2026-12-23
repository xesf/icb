/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * platforms/android.c
 *
 * Android backend (NDK NativeActivity), built by platforms/android/build.sh.
 * It comes from ../ecstatica.
 *
 *   Entry     android_main, on the native_app_glue thread, which then runs the
 *             game's main() (compiled as icb_main). platform_pump_events
 *             drains the looper.
 *   Video     The window buffer has the screen's shape at no more than 960
 *             lines and the compositor scales it up. screen.c scales the
 *             frame into it and the on-screen pad is drawn on top.
 *   Input     Touch (on-screen pad and pointer), keyboards, gamepads, and the
 *             Back button as Escape.
 *   Audio     An AAudio callback calls pcm.c.
 *
 * The launcher (platforms/android/java) brings the games' folders into the
 * app's external files folder and starts this activity with the one to play,
 * "icb" or "eldorado", as the intent extra "game".
 */

#ifdef __ANDROID__

#include "../platform.h"
#include "pcm.h"
#include "screen.h"
#include "touch_controls.h"

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <jni.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int icb_main(int argc, char *argv[]);

#define PKEY_TABLE_SIZE 256
/* Window buffers taller than this cost time without looking better: the
 * picture has 480 lines. */
#define MAX_BUFFER_H 960

struct platform_t {
    int render_w, render_h;

    bool keys_now[PKEY_TABLE_SIZE];
    bool keys_prev[PKEY_TABLE_SIZE];
    bool keys_latch[PKEY_TABLE_SIZE];

    int mouse_x, mouse_y;
    int mouse_buttons;
    bool real_mouse;        /* a mouse moved last, not a touch */

    unsigned char text[32];     /* typed and not taken yet */
    int text_count;

    uint64_t start_ns;
};

static platform_t g_plat;
static struct android_app *s_app;
static ANativeWindow *s_window;
static int  s_buf_w, s_buf_h;           /* window buffer geometry */
static int  s_win_w, s_win_h;           /* window in pixels, for input */
static bool s_resumed, s_focused;
static char s_files_dir[512];

static platform_gamepad_state_t s_pad;
static bool s_pad_seen;
/* The buttons that went down since the last pump: a tap can be over by then. */
static platform_gamepad_state_t s_tap;
/* Some pads report the triggers as axes, some as L2/R2 keys, some as both. */
static bool s_key_lt, s_key_rt, s_axis_lt, s_axis_rt;

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/* ── Window ──────────────────────────────────────────────── */

static void window_setup(ANativeWindow *win) {
    s_window = win;
    if (!win) return;
    s_win_w = ANativeWindow_getWidth(win);
    s_win_h = ANativeWindow_getHeight(win);
    int div = (s_win_h + MAX_BUFFER_H - 1) / MAX_BUFFER_H;
    if (div < 1) div = 1;
    s_buf_w = s_win_w / div;
    s_buf_h = s_win_h / div;
    ANativeWindow_setBuffersGeometry(win, s_buf_w, s_buf_h, WINDOW_FORMAT_RGBX_8888);
    touch_layout(s_buf_w, s_buf_h);
}

/* Window pixels to buffer pixels. */
static void to_buffer(float x, float y, int *bx, int *by) {
    *bx = s_win_w > 0 ? (int)(x * s_buf_w / s_win_w) : 0;
    *by = s_win_h > 0 ? (int)(y * s_buf_h / s_win_h) : 0;
}

/* ── Audio ───────────────────────────────────────────────── */

static AAudioStream *s_stream;

static aaudio_data_callback_result_t audio_cb(AAudioStream *stream, void *user,
                                              void *data, int32_t frames) {
    (void)user;
    pcm_render((int16_t *)data, frames, AAudioStream_getSampleRate(stream));
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

static void audio_pause(bool pause) {
    if (!s_stream) return;
    if (pause) AAudioStream_requestPause(s_stream);
    else AAudioStream_requestStart(s_stream);
}

void platform_audio_init(void) {
    if (s_stream) return;
    AAudioStreamBuilder *b;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return;
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setChannelCount(b, 2);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(b, audio_cb, NULL);
    AAudioStream *st = NULL;
    aaudio_result_t r = AAudioStreamBuilder_openStream(b, &st);
    AAudioStreamBuilder_delete(b);
    if (r != AAUDIO_OK || !st) {
        fprintf(stderr, "AAudio open failed: %s\n", AAudio_convertResultToText(r));
        return;
    }
    s_stream = st;
    if (s_resumed) AAudioStream_requestStart(st);
}

void platform_audio_shutdown(void) {
    if (!s_stream) return;
    AAudioStream_requestStop(s_stream);
    AAudioStream_close(s_stream);
    s_stream = NULL;
}

/* ── Lifecycle ───────────────────────────────────────────── */

static void on_cmd(struct android_app *app, int32_t cmd) {
    switch (cmd) {
    case APP_CMD_INIT_WINDOW:
        window_setup(app->window);
        break;
    case APP_CMD_TERM_WINDOW:
        s_window = NULL;
        touch_cancel_all();
        break;
    case APP_CMD_WINDOW_RESIZED:
    case APP_CMD_CONFIG_CHANGED:
        if (app->window) window_setup(app->window);
        break;
    case APP_CMD_GAINED_FOCUS:
        s_focused = true;
        break;
    case APP_CMD_LOST_FOCUS:
        s_focused = false;
        touch_cancel_all();
        memset(g_plat.keys_now, 0, sizeof(g_plat.keys_now));
        memset(&s_pad, 0, sizeof(s_pad));
        s_key_lt = s_key_rt = s_axis_lt = s_axis_rt = false;
        break;
    case APP_CMD_RESUME:
        s_resumed = true;
        audio_pause(false);
        break;
    case APP_CMD_PAUSE:
        s_resumed = false;
        audio_pause(true);
        break;
    default:
        break;
    }
}

/* ── Input ───────────────────────────────────────────────── */

static int keycode_to_pkey(int32_t k) {
    switch (k) {
    case AKEYCODE_ESCAPE: case AKEYCODE_BACK: return PKEY_ESCAPE;
    case AKEYCODE_ENTER: return PKEY_RETURN;
    case AKEYCODE_NUMPAD_ENTER: return PKEY_NUMENTER;
    case AKEYCODE_SPACE: return PKEY_SPACE;
    case AKEYCODE_DPAD_UP: return PKEY_UP;
    case AKEYCODE_DPAD_DOWN: return PKEY_DOWN;
    case AKEYCODE_DPAD_LEFT: return PKEY_LEFT;
    case AKEYCODE_DPAD_RIGHT: return PKEY_RIGHT;
    case AKEYCODE_F1: return PKEY_F1;   case AKEYCODE_F2: return PKEY_F2;
    case AKEYCODE_F3: return PKEY_F3;   case AKEYCODE_F4: return PKEY_F4;
    case AKEYCODE_F5: return PKEY_F5;   case AKEYCODE_F6: return PKEY_F6;
    case AKEYCODE_F7: return PKEY_F7;   case AKEYCODE_F8: return PKEY_F8;
    case AKEYCODE_F9: return PKEY_F9;   case AKEYCODE_F10: return PKEY_F10;
    case AKEYCODE_F11: return PKEY_F11; case AKEYCODE_F12: return PKEY_F12;
    case AKEYCODE_A: return PKEY_A; case AKEYCODE_B: return PKEY_B;
    case AKEYCODE_C: return PKEY_C; case AKEYCODE_D: return PKEY_D;
    case AKEYCODE_E: return PKEY_E; case AKEYCODE_F: return PKEY_F;
    case AKEYCODE_G: return PKEY_G; case AKEYCODE_H: return PKEY_H;
    case AKEYCODE_I: return PKEY_I; case AKEYCODE_L: return PKEY_L;
    case AKEYCODE_M: return PKEY_M; case AKEYCODE_N: return PKEY_N;
    case AKEYCODE_O: return PKEY_O; case AKEYCODE_P: return PKEY_P;
    case AKEYCODE_Q: return PKEY_Q; case AKEYCODE_R: return PKEY_R;
    case AKEYCODE_S: return PKEY_S; case AKEYCODE_T: return PKEY_T;
    case AKEYCODE_V: return PKEY_V; case AKEYCODE_W: return PKEY_W;
    case AKEYCODE_X: return PKEY_X; case AKEYCODE_Z: return PKEY_Z;
    case AKEYCODE_CTRL_LEFT: return PKEY_LCTRL;
    case AKEYCODE_CTRL_RIGHT: return PKEY_RCTRL;
    case AKEYCODE_ALT_LEFT: return PKEY_LALT;
    case AKEYCODE_ALT_RIGHT: return PKEY_RALT;
    case AKEYCODE_SHIFT_LEFT: return PKEY_LSHIFT;
    case AKEYCODE_SHIFT_RIGHT: return PKEY_RSHIFT;
    case AKEYCODE_NUMPAD_1: return PKEY_NUM1; case AKEYCODE_NUMPAD_2: return PKEY_NUM2;
    case AKEYCODE_NUMPAD_3: return PKEY_NUM3; case AKEYCODE_NUMPAD_4: return PKEY_NUM4;
    case AKEYCODE_NUMPAD_5: return PKEY_NUM5; case AKEYCODE_NUMPAD_6: return PKEY_NUM6;
    case AKEYCODE_NUMPAD_7: return PKEY_NUM7; case AKEYCODE_NUMPAD_8: return PKEY_NUM8;
    case AKEYCODE_NUMPAD_9: return PKEY_NUM9;
    case AKEYCODE_1: return PKEY_1; case AKEYCODE_2: return PKEY_2; case AKEYCODE_3: return PKEY_3;
    case AKEYCODE_TAB: return PKEY_TAB;
    case AKEYCODE_MINUS: return PKEY_MINUS;
    case AKEYCODE_EQUALS: return PKEY_EQUALS;
    case AKEYCODE_LEFT_BRACKET: return PKEY_LBRACKET;
    case AKEYCODE_RIGHT_BRACKET: return PKEY_RBRACKET;
    case AKEYCODE_COMMA: return PKEY_COMMA;
    case AKEYCODE_PERIOD: return PKEY_PERIOD;
    case AKEYCODE_MOVE_HOME: return PKEY_HOME;
    case AKEYCODE_PAGE_UP: return PKEY_PGUP;
    case AKEYCODE_MOVE_END: return PKEY_END;
    case AKEYCODE_PAGE_DOWN: return PKEY_PGDN;
    case AKEYCODE_4: return PKEY_4; case AKEYCODE_5: return PKEY_5; case AKEYCODE_6: return PKEY_6;
    case AKEYCODE_7: return PKEY_7; case AKEYCODE_8: return PKEY_8; case AKEYCODE_9: return PKEY_9;
    case AKEYCODE_0: return PKEY_0;
    case AKEYCODE_J: return PKEY_J; case AKEYCODE_K: return PKEY_K;
    case AKEYCODE_U: return PKEY_U; case AKEYCODE_Y: return PKEY_Y;
    case AKEYCODE_DEL: return PKEY_BACKSPACE;
    case AKEYCODE_FORWARD_DEL: return PKEY_DELETE;
    case AKEYCODE_INSERT: return PKEY_INSERT;
    case AKEYCODE_SEMICOLON: return PKEY_SEMICOLON;
    case AKEYCODE_APOSTROPHE: return PKEY_APOSTROPHE;
    case AKEYCODE_GRAVE: return PKEY_GRAVE;
    case AKEYCODE_BACKSLASH: return PKEY_HASH;
    case AKEYCODE_SLASH: return PKEY_SLASH;
    case AKEYCODE_CAPS_LOCK: return PKEY_CAPS;
    case AKEYCODE_NUMPAD_0: return PKEY_NUM0;
    case AKEYCODE_NUMPAD_DOT: return PKEY_NUMDOT;
    case AKEYCODE_NUMPAD_ADD: return PKEY_NUMADD;
    case AKEYCODE_NUMPAD_SUBTRACT: return PKEY_NUMSUB;
    case AKEYCODE_NUMPAD_MULTIPLY: return PKEY_NUMMUL;
    case AKEYCODE_NUMPAD_DIVIDE: return PKEY_NUMDIV;
    default: return -1;
    }
}

/* What a key types: the letters, digits and signs a saved game's name needs. */
static int typed_char(int32_t k, int32_t meta) {
    bool upper = ((meta & AMETA_SHIFT_ON) != 0) != ((meta & AMETA_CAPS_LOCK_ON) != 0);
    if (k >= AKEYCODE_A && k <= AKEYCODE_Z) return (upper ? 'A' : 'a') + (k - AKEYCODE_A);
    if (k >= AKEYCODE_0 && k <= AKEYCODE_9) return '0' + (k - AKEYCODE_0);
    if (k >= AKEYCODE_NUMPAD_0 && k <= AKEYCODE_NUMPAD_9) return '0' + (k - AKEYCODE_NUMPAD_0);
    switch (k) {
    case AKEYCODE_SPACE: return ' ';
    case AKEYCODE_MINUS: return '-';
    case AKEYCODE_PERIOD: return '.';
    case AKEYCODE_COMMA: return ',';
    case AKEYCODE_APOSTROPHE: return 39;
    case AKEYCODE_DEL: return 8;
    case AKEYCODE_ENTER: case AKEYCODE_NUMPAD_ENTER: return 13;
    default: return 0;
    }
}

/* Gamepad buttons; false if the key is not one. */
static bool *pad_button_of(platform_gamepad_state_t *g, int32_t k) {
    switch (k) {
    case AKEYCODE_BUTTON_A: return &g->btn_south;
    case AKEYCODE_BUTTON_B: return &g->btn_east;
    case AKEYCODE_BUTTON_X: return &g->btn_west;
    case AKEYCODE_BUTTON_Y: return &g->btn_north;
    case AKEYCODE_BUTTON_L1: return &g->btn_lb;
    case AKEYCODE_BUTTON_R1: return &g->btn_rb;
    case AKEYCODE_BUTTON_START: return &g->btn_start;
    case AKEYCODE_BUTTON_SELECT: return &g->btn_select;
    case AKEYCODE_BUTTON_THUMBL: return &g->btn_lstick;
    case AKEYCODE_BUTTON_THUMBR: return &g->btn_rstick;
    case AKEYCODE_DPAD_UP: return &g->dpad_up;
    case AKEYCODE_DPAD_DOWN: return &g->dpad_down;
    case AKEYCODE_DPAD_LEFT: return &g->dpad_left;
    case AKEYCODE_DPAD_RIGHT: return &g->dpad_right;
    default: return NULL;
    }
}

static bool pad_button(int32_t k, bool down) {
    bool *b = pad_button_of(&s_pad, k);
    if (k == AKEYCODE_BUTTON_L2) s_key_lt = down;
    else if (k == AKEYCODE_BUTTON_R2) s_key_rt = down;
    else if (!b) return false;
    else {
        *b = down;
        if (down) *pad_button_of(&s_tap, k) = true;
    }
    return true;
}

static bool from_gamepad(int32_t source) {
    return (source & AINPUT_SOURCE_GAMEPAD) == AINPUT_SOURCE_GAMEPAD ||
           (source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK;
}

static int16_t axis(float v) {
    int i = (int)(v * 32767.0f);
    return (int16_t)(i > 32767 ? 32767 : (i < -32767 ? -32767 : i));
}

static int32_t on_key(const AInputEvent *e) {
    int32_t k = AKeyEvent_getKeyCode(e);
    int32_t action = AKeyEvent_getAction(e);
    if (action != AKEY_EVENT_ACTION_DOWN && action != AKEY_EVENT_ACTION_UP)
        return 0;
    bool down = action == AKEY_EVENT_ACTION_DOWN;

    /* Volume keys stay the system's. */
    if (k == AKEYCODE_VOLUME_UP || k == AKEYCODE_VOLUME_DOWN || k == AKEYCODE_VOLUME_MUTE)
        return 0;

    if (from_gamepad(AInputEvent_getSource(e)) && pad_button(k, down)) {
        s_pad_seen = true;
        touch_hide();
        return 1;
    }
    int key = keycode_to_pkey(k);
    if (key < 0) return 0;
    if (down && AKeyEvent_getRepeatCount(e) == 0) g_plat.keys_latch[key] = true;
    int c = down ? typed_char(k, AKeyEvent_getMetaState(e)) : 0;
    if (c && g_plat.text_count < (int)sizeof(g_plat.text))
        g_plat.text[g_plat.text_count++] = (unsigned char)c;
    g_plat.keys_now[key] = down;
    if (k != AKEYCODE_BACK) touch_hide();
    return 1;
}

static int32_t on_motion(const AInputEvent *e) {
    int32_t source = AInputEvent_getSource(e);
    int32_t action = AMotionEvent_getAction(e);
    int32_t masked = action & AMOTION_EVENT_ACTION_MASK;

    if ((source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
        s_pad_seen = true;
        s_pad.left_x  = axis(AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_X, 0));
        s_pad.left_y  = (int16_t)-axis(AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_Y, 0));
        s_pad.right_x = axis(AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_Z, 0));
        s_pad.right_y = (int16_t)-axis(AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_RZ, 0));
        float hx = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_HAT_X, 0);
        float hy = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_HAT_Y, 0);
        s_pad.dpad_left = hx < -0.5f;
        s_pad.dpad_right = hx > 0.5f;
        s_pad.dpad_up = hy < -0.5f;
        s_pad.dpad_down = hy > 0.5f;
        float lt = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_LTRIGGER, 0);
        float rt = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_RTRIGGER, 0);
        float brake = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_BRAKE, 0);
        float gas = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_GAS, 0);
        s_axis_lt = (lt > brake ? lt : brake) > 0.3f;
        s_axis_rt = (rt > gas ? rt : gas) > 0.3f;
        touch_hide();
        return 1;
    }

    if ((source & AINPUT_SOURCE_MOUSE) == AINPUT_SOURCE_MOUSE) {
        int bx, by;
        to_buffer(AMotionEvent_getX(e, 0), AMotionEvent_getY(e, 0), &bx, &by);
        screen_rect_t pic = screen_picture_rect(s_buf_w, s_buf_h);
        int rx, ry;
        screen_to_render(&pic, g_plat.render_w, g_plat.render_h, bx, by, &rx, &ry);
        g_plat.mouse_x = rx;
        g_plat.mouse_y = ry;
        int32_t b = AMotionEvent_getButtonState(e);
        g_plat.mouse_buttons = ((b & AMOTION_EVENT_BUTTON_PRIMARY) ? PMOUSE_LEFT : 0) |
                               ((b & AMOTION_EVENT_BUTTON_SECONDARY) ? PMOUSE_RIGHT : 0) |
                               ((b & AMOTION_EVENT_BUTTON_TERTIARY) ? PMOUSE_MIDDLE : 0);
        g_plat.real_mouse = true;
        return 1;
    }

    if ((source & AINPUT_SOURCE_TOUCHSCREEN) == AINPUT_SOURCE_TOUCHSCREEN) {
        g_plat.real_mouse = false;
        size_t n = AMotionEvent_getPointerCount(e);
        if (masked == AMOTION_EVENT_ACTION_MOVE) {
            for (size_t i = 0; i < n; i++) {
                int bx, by;
                to_buffer(AMotionEvent_getX(e, i), AMotionEvent_getY(e, i), &bx, &by);
                touch_event(AMotionEvent_getPointerId(e, i), TOUCH_MOVE, bx, by);
            }
        } else if (masked == AMOTION_EVENT_ACTION_CANCEL) {
            touch_cancel_all();
        } else {
            size_t i = (size_t)((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                                AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
            int phase = (masked == AMOTION_EVENT_ACTION_DOWN ||
                         masked == AMOTION_EVENT_ACTION_POINTER_DOWN) ? TOUCH_DOWN : TOUCH_UP;
            if (i < n) {
                int bx, by;
                to_buffer(AMotionEvent_getX(e, i), AMotionEvent_getY(e, i), &bx, &by);
                touch_event(AMotionEvent_getPointerId(e, i), phase, bx, by);
            }
        }
        return 1;
    }
    return 0;
}

static int32_t on_input(struct android_app *app, AInputEvent *e) {
    (void)app;
    switch (AInputEvent_getType(e)) {
    case AINPUT_EVENT_TYPE_KEY: return on_key(e);
    case AINPUT_EVENT_TYPE_MOTION: return on_motion(e);
    default: return 0;
    }
}

/* Drains the looper; blocks while the app is in the background, so a game in
 * the background is paused rather than running blind. */
static bool drain_events(void) {
    for (;;) {
        bool active = s_resumed && s_window;
        int events;
        struct android_poll_source *src = NULL;
        int r = ALooper_pollOnce(active ? 0 : 250, NULL, &events, (void **)&src);
        if (src) src->process(s_app, src);
        if (s_app->destroyRequested) return false;
        if (r == ALOOPER_POLL_TIMEOUT && (s_resumed && s_window)) return true;
        if (r == ALOOPER_POLL_ERROR) return true;
    }
}

/* ── platform.h ──────────────────────────────────────────── */

platform_t *platform_init(const char *title, int fb_width, int fb_height, int scale) {
    (void)title;
    (void)scale;
    platform_t *p = &g_plat;
    p->render_w = fb_width;
    p->render_h = fb_height;
    p->mouse_x = fb_width / 2;
    p->mouse_y = fb_height / 2;
    p->start_ns = now_ns();
    return p;
}

void platform_blit_rgba(platform_t *p, const uint8_t *framebuffer) {
    if (!p || !framebuffer || !s_window) return;
    ANativeWindow_Buffer buf;
    if (ANativeWindow_lock(s_window, &buf, NULL) != 0) return;
    screen_present((uint32_t *)buf.bits, buf.width, buf.height, buf.stride,
                   (const uint32_t *)(const void *)framebuffer, p->render_w, p->render_h);
    touch_draw((uint32_t *)buf.bits, buf.width, buf.height, buf.stride);
    ANativeWindow_unlockAndPost(s_window);
}

void platform_set_title(platform_t *p, const char *title) {
    (void)p;
    (void)title;
}

bool platform_pump_events(platform_t *p) {
    if (!p) return false;
    memcpy(p->keys_prev, p->keys_now, sizeof(p->keys_now));
    memset(&s_tap, 0, sizeof(s_tap));
    if (!drain_events()) return false;

    if (!p->real_mouse) {
        platform_gamepad_state_t unused;
        memset(&unused, 0, sizeof(unused));
        bool down = false;
        int x = 0, y = 0;
        touch_poll(&unused, &down, &x, &y);
        if (down) {
            screen_rect_t pic = screen_picture_rect(s_buf_w, s_buf_h);
            screen_to_render(&pic, p->render_w, p->render_h, x, y, &p->mouse_x, &p->mouse_y);
        }
        p->mouse_buttons = down ? PMOUSE_LEFT : 0;
    }
    return true;
}

bool platform_key_down(platform_t *p, int keycode) {
    if (!p || keycode < 0 || keycode >= PKEY_TABLE_SIZE) return false;
    return p->keys_now[keycode];
}

bool platform_key_pressed(platform_t *p, int keycode) {
    if (!p || keycode < 0 || keycode >= PKEY_TABLE_SIZE) return false;
    return p->keys_now[keycode] && !p->keys_prev[keycode];
}

bool platform_key_hit(platform_t *p, int keycode) {
    if (!p || keycode < 0 || keycode >= PKEY_TABLE_SIZE) return false;
    bool hit = p->keys_latch[keycode];
    p->keys_latch[keycode] = false;
    return hit;
}

void platform_message(const char *text) {
    fprintf(stderr, "%s\n", text);
}

int platform_text(platform_t *p) {
    if (!p || p->text_count == 0) return 0;
    int c = p->text[0];
    memmove(p->text, p->text + 1, (size_t)--p->text_count);
    return c;
}

int platform_mouse_state(platform_t *p, int *out_x, int *out_y) {
    if (!p) return 0;
    if (out_x) *out_x = p->mouse_x;
    if (out_y) *out_y = p->mouse_y;
    return p->mouse_buttons;
}

void platform_gamepad_poll(platform_t *p, platform_gamepad_state_t *state) {
    (void)p;
    *state = s_pad;
    state->connected = s_pad_seen;
    state->btn_lt = s_key_lt || s_axis_lt;
    state->btn_rt = s_key_rt || s_axis_rt;
    for (int k = AKEYCODE_DPAD_UP; k <= AKEYCODE_BUTTON_SELECT; k++) {
        const bool *tap = pad_button_of(&s_tap, k);
        if (tap && *tap) *pad_button_of(state, k) = true;
    }
    bool down;
    int x, y;
    touch_poll(state, &down, &x, &y);
}

uint32_t platform_ticks(platform_t *p) {
    uint64_t start = p ? p->start_ns : g_plat.start_ns;
    return (uint32_t)((now_ns() - start) / 1000000ull);
}

void platform_delay(uint32_t ms) {
    if (ms) usleep(ms * 1000u);
}

/* ── Which game ──────────────────────────────────────────── */

/* The intent extra "game", through JNI: NativeActivity has no C accessor. */
static void intent_game(char *out, size_t outlen) {
    snprintf(out, outlen, "icb");
    JavaVM *vm = s_app->activity->vm;
    JNIEnv *env = NULL;
    if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK || !env) return;

    jobject act = s_app->activity->clazz;
    jclass act_cls = (*env)->GetObjectClass(env, act);
    jmethodID get_intent = (*env)->GetMethodID(env, act_cls, "getIntent", "()Landroid/content/Intent;");
    jobject intent = (*env)->CallObjectMethod(env, act, get_intent);
    if (intent) {
        jclass intent_cls = (*env)->GetObjectClass(env, intent);
        jmethodID get_extra = (*env)->GetMethodID(env, intent_cls, "getStringExtra",
                                                  "(Ljava/lang/String;)Ljava/lang/String;");
        jstring key = (*env)->NewStringUTF(env, "game");
        jstring val = (jstring)(*env)->CallObjectMethod(env, intent, get_extra, key);
        if (val) {
            const char *s = (*env)->GetStringUTFChars(env, val, NULL);
            if (s && (strcmp(s, "icb") == 0 || strcmp(s, "eldorado") == 0))
                snprintf(out, outlen, "%s", s);
            if (s) (*env)->ReleaseStringUTFChars(env, val, s);
        }
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*vm)->DetachCurrentThread(vm);
}

void platform_shutdown(platform_t *p) {
    (void)p;
    platform_audio_shutdown();
}

/* ── Entry ───────────────────────────────────────────────── */

/* What the game prints goes to the system's log. */
static void *log_thread(void *arg) {
    FILE *f = fdopen((int)(intptr_t)arg, "r");
    char line[512];

    while (f && fgets(line, sizeof(line), f))
        __android_log_write(ANDROID_LOG_INFO, "icb", line);
    return NULL;
}

static void log_redirect(void) {
    int fds[2];
    pthread_t t;

    if (pipe(fds) != 0) return;
    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IOLBF, 0);
    dup2(fds[1], 1);
    dup2(fds[1], 2);
    if (pthread_create(&t, NULL, log_thread, (void *)(intptr_t)fds[0]) == 0) pthread_detach(t);
}

void android_main(struct android_app *app) {
    char game[16], dir[600];

    s_app = app;
    app->onAppCmd = on_cmd;
    app->onInputEvent = on_input;
    snprintf(s_files_dir, sizeof(s_files_dir), "%s",
             app->activity->externalDataPath ? app->activity->externalDataPath
                                             : app->activity->internalDataPath);
    touch_init();
    log_redirect();

    /* The engine draws from its first frame; wait until there is a window. */
    while (!(s_window && s_resumed)) {
        int events;
        struct android_poll_source *src = NULL;
        ALooper_pollOnce(-1, NULL, &events, (void **)&src);
        if (src) src->process(app, src);
        if (app->destroyRequested) return;
    }

    intent_game(game, sizeof(game));
    snprintf(dir, sizeof(dir), "%s/%s", s_files_dir, game);
    char *argv[] = { "icb", dir, NULL };
    icb_main(2, argv);
    ANativeActivity_finish(app->activity);
    /* The game keeps its state in globals: the next start needs a new
     * process (the activity has its own, so the launcher stays). */
    _exit(0);
}

#endif /* __ANDROID__ */
