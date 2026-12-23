/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * platforms/windows.c
 *
 * Windows backend: GDI, XInput and waveOut. It comes from ../ecstatica.
 * Alt+Enter is the full screen.
 */

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include "../platform.h"
#include "pcm.h"

#define MAX_KEYS 256

struct platform_t {
    int fb_width;
    int fb_height;
    int render_width;
    int render_height;
    int scale;
    uint32_t *rgba_buffer;
    bool quit_requested;

    bool key_state[MAX_KEYS];
    bool key_hit[MAX_KEYS];
    bool key_prev[MAX_KEYS];
    unsigned char text[32];   /* typed and not taken yet */
    int  text_count;
    int  mouse_x;
    int  mouse_y;
    int  mouse_buttons;

    LARGE_INTEGER start_ticks;
    LARGE_INTEGER freq;

    HWND hwnd;
    BITMAPINFO bmi;

    bool  fullscreen;
    bool  mode_changed;      /* display mode was switched, restore on the way out */
    DWORD saved_style;
    RECT  saved_rect;        /* window rect to come back to */

    /* Destination rect in the client area, letterboxed when aspects differ. */
    int dst_x, dst_y, dst_w, dst_h;

};

static platform_t *s_platform = NULL;

/* Largest fb-aspect rect that fits the client area, centred. Per frame, so it
 * cannot go stale after a resize or mode change. */
static void compute_dest_rect(platform_t *p) {
    RECT rc;
    int cw, ch, sw, sh;

    if (!GetClientRect(p->hwnd, &rc)) {
        p->dst_x = p->dst_y = 0;
        p->dst_w = p->fb_width * p->scale;
        p->dst_h = p->fb_height * p->scale;
        return;
    }

    cw = rc.right - rc.left;
    ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) { cw = p->fb_width; ch = p->fb_height; }

    sw = cw;
    sh = (int)((int64_t)cw * p->fb_height / p->fb_width);
    if (sh > ch) {
        sh = ch;
        sw = (int)((int64_t)ch * p->fb_width / p->fb_height);
    }

    p->dst_x = (cw - sw) / 2;
    p->dst_y = (ch - sh) / 2;
    p->dst_w = sw;
    p->dst_h = sh;
}

/* Alt+Enter fullscreen. Switches the display mode to the framebuffer size
 * when available so the blit stays 1:1; otherwise goes borderless and
 * stretches. */
static void set_fullscreen(platform_t *p, bool on) {
    if (!p || !p->hwnd || p->fullscreen == on) return;

    if (on) {
        DEVMODEA dm;

        p->saved_style = (DWORD)GetWindowLongA(p->hwnd, GWL_STYLE);
        GetWindowRect(p->hwnd, &p->saved_rect);

        memset(&dm, 0, sizeof(dm));
        dm.dmSize = sizeof(dm);
        if (EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &dm)) {
            dm.dmPelsWidth  = (DWORD)p->fb_width;
            dm.dmPelsHeight = (DWORD)p->fb_height;
            dm.dmFields     = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
            if (ChangeDisplaySettingsA(&dm, CDS_FULLSCREEN) == DISP_CHANGE_SUCCESSFUL)
                p->mode_changed = true;
        }

        SetWindowLongA(p->hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(p->hwnd, HWND_TOP, 0, 0,
                     GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        p->fullscreen = true;
    } else {
        if (p->mode_changed) {
            ChangeDisplaySettingsA(NULL, 0);
            p->mode_changed = false;
        }
        SetWindowLongA(p->hwnd, GWL_STYLE, p->saved_style | WS_VISIBLE);
        SetWindowPos(p->hwnd, HWND_NOTOPMOST,
                     p->saved_rect.left, p->saved_rect.top,
                     p->saved_rect.right - p->saved_rect.left,
                     p->saved_rect.bottom - p->saved_rect.top,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        p->fullscreen = false;
    }

    InvalidateRect(p->hwnd, NULL, TRUE);
}

static int win32_scancode(LPARAM lParam) {
    int scancode = (lParam >> 16) & 0xFF;
    bool extended = (lParam >> 24) & 1;

    if (extended) {
        switch (scancode) {
            case 0x48: return 0xC8;  /* up */
            case 0x50: return 0xD0;  /* down */
            case 0x4B: return 0xCB;  /* left */
            case 0x4D: return 0xCD;  /* right */
            default:   return scancode | 0x80;
        }
    }
    return scancode;
}

static void update_mouse_pos(platform_t *p, LPARAM lParam) {
    int raw_x = (short)LOWORD(lParam);
    int raw_y = (short)HIWORD(lParam);
    int rw = p->render_width;
    int rh = p->render_height;

    /* Map through the picture rect, not the window. */
    compute_dest_rect(p);
    if (p->dst_w <= 0 || p->dst_h <= 0) return;

    p->mouse_x = (raw_x - p->dst_x) * rw / p->dst_w;
    p->mouse_y = (raw_y - p->dst_y) * rh / p->dst_h;

    if (p->mouse_x < 0) p->mouse_x = 0;
    if (p->mouse_y < 0) p->mouse_y = 0;
    if (p->mouse_x >= rw) p->mouse_x = rw - 1;
    if (p->mouse_y >= rh) p->mouse_y = rh - 1;
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    platform_t *p = s_platform;
    if (!p) return DefWindowProcA(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_CLOSE:
            p->quit_requested = true;
            return 0;

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            int sc;
            /* Bit 29 is Alt. Swallowed, so Enter does not reach an open menu. */
            if (msg == WM_SYSKEYDOWN && wParam == VK_RETURN && (lParam & (1 << 29))) {
                set_fullscreen(p, !p->fullscreen);
                return 0;
            }
            sc = win32_scancode(lParam);
            if (sc >= 0 && sc < MAX_KEYS) {
                if (!p->key_state[sc]) p->key_hit[sc] = true;
                p->key_state[sc] = true;
            }
            return 0;
        }

        case WM_KEYUP:
        case WM_SYSKEYUP: {
            int sc = win32_scancode(lParam);
            if (sc >= 0 && sc < MAX_KEYS) p->key_state[sc] = false;
            return 0;
        }

        case WM_CHAR:
            if (wParam > 0 && wParam < 256 && p->text_count < (int)sizeof(p->text))
                p->text[p->text_count++] = (unsigned char)wParam;
            return 0;

        case WM_KILLFOCUS:   /* the releases go to another window */
            memset(p->key_state, 0, sizeof(p->key_state));
            break;

        case WM_MOUSEMOVE:
            update_mouse_pos(p, lParam);
            return 0;

        case WM_LBUTTONDOWN:
            update_mouse_pos(p, lParam);
            p->mouse_buttons |= PMOUSE_LEFT;
            SetCapture(hwnd);
            return 0;

        case WM_LBUTTONUP:
            update_mouse_pos(p, lParam);
            p->mouse_buttons &= ~PMOUSE_LEFT;
            if (!(p->mouse_buttons & (PMOUSE_RIGHT | PMOUSE_MIDDLE)))
                ReleaseCapture();
            return 0;

        case WM_RBUTTONDOWN:
            update_mouse_pos(p, lParam);
            p->mouse_buttons |= PMOUSE_RIGHT;
            SetCapture(hwnd);
            return 0;

        case WM_RBUTTONUP:
            update_mouse_pos(p, lParam);
            p->mouse_buttons &= ~PMOUSE_RIGHT;
            if (!(p->mouse_buttons & (PMOUSE_LEFT | PMOUSE_MIDDLE)))
                ReleaseCapture();
            return 0;

        case WM_DESTROY:
            p->quit_requested = true;
            return 0;

        default:
            break;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

platform_t *platform_init(const char *title, int fb_width, int fb_height, int scale) {
    platform_t *p = (platform_t *)calloc(1, sizeof(platform_t));
    if (!p) return NULL;

    p->fb_width      = fb_width;
    p->fb_height     = fb_height;
    p->render_width  = fb_width;
    p->render_height = fb_height;
    p->scale         = scale;
    p->rgba_buffer   = (uint32_t *)calloc(fb_width * fb_height, sizeof(uint32_t));

    QueryPerformanceFrequency(&p->freq);
    QueryPerformanceCounter(&p->start_ticks);
    /* The frame wait sleeps between 70 Hz ticks; the default 15.6 ms timer
     * would oversleep past one. */
    timeBeginPeriod(1);

    s_platform = p;

    WNDCLASSA wc = {0};
    wc.lpfnWndProc   = wnd_proc;
    wc.hInstance      = GetModuleHandleA(NULL);
    wc.lpszClassName  = "InColdBlood";
    wc.hCursor        = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&wc);

    /* Twice the size where the screen has room for it. */
    if (scale == 1 && GetSystemMetrics(SM_CXSCREEN) >= 2 * fb_width + 100 &&
        GetSystemMetrics(SM_CYSCREEN) >= 2 * fb_height + 100)
        p->scale = scale = 2;
    int win_w = fb_width * scale;
    int win_h = fb_height * scale;

    RECT rc;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    rc.left = 0; rc.top = 0; rc.right = win_w; rc.bottom = win_h;
    AdjustWindowRect(&rc, style, FALSE);

    p->hwnd = CreateWindowExA(
        0, "InColdBlood", title, style,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        NULL, NULL, GetModuleHandleA(NULL), NULL
    );

    memset(&p->bmi, 0, sizeof(p->bmi));
    p->bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    p->bmi.bmiHeader.biWidth       = fb_width;
    p->bmi.bmiHeader.biHeight      = -fb_height;  /* top-down */
    p->bmi.bmiHeader.biPlanes      = 1;
    p->bmi.bmiHeader.biBitCount    = 32;
    p->bmi.bmiHeader.biCompression = BI_RGB;

    ShowWindow(p->hwnd, SW_SHOW);
    UpdateWindow(p->hwnd);

    return p;
}

static void present(platform_t *p) {
    HDC hdc = GetDC(p->hwnd);
    if (!hdc) return;

    compute_dest_rect(p);

    /* Only the bars, only when present: a full repaint flickers. */
    if (p->dst_x > 0 || p->dst_y > 0) {
        RECT rc;
        HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
        if (GetClientRect(p->hwnd, &rc)) {
            RECT bar;
            if (p->dst_y > 0) {
                bar = rc; bar.bottom = p->dst_y;                    FillRect(hdc, &bar, black);
                bar = rc; bar.top    = p->dst_y + p->dst_h;         FillRect(hdc, &bar, black);
            }
            if (p->dst_x > 0) {
                bar = rc; bar.right  = p->dst_x;                    FillRect(hdc, &bar, black);
                bar = rc; bar.left   = p->dst_x + p->dst_w;         FillRect(hdc, &bar, black);
            }
        }
    }

    StretchDIBits(
        hdc,
        p->dst_x, p->dst_y, p->dst_w, p->dst_h,
        0, 0, p->fb_width, p->fb_height,
        p->rgba_buffer, &p->bmi,
        DIB_RGB_COLORS, SRCCOPY
    );
    ReleaseDC(p->hwnd, hdc);
}

void platform_blit_rgba(platform_t *p, const uint8_t *framebuffer) {
    if (!p || !framebuffer) return;

    memcpy(p->rgba_buffer, framebuffer, p->fb_width * p->fb_height * 4);

    present(p);
}

bool platform_pump_events(platform_t *p) {
    if (!p) return false;

    memcpy(p->key_prev, p->key_state, sizeof(p->key_prev));

    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    return !p->quit_requested;
}

bool platform_key_down(platform_t *p, int keycode) {
    if (!p || keycode < 0 || keycode >= MAX_KEYS) return false;
    return p->key_state[keycode];
}

bool platform_key_hit(platform_t *p, int keycode) {
    if (!p || keycode < 0 || keycode >= MAX_KEYS) return false;
    bool hit = p->key_hit[keycode];
    p->key_hit[keycode] = false;
    return hit;
}

bool platform_key_pressed(platform_t *p, int keycode) {
    if (!p || keycode < 0 || keycode >= MAX_KEYS) return false;
    return p->key_state[keycode] && !p->key_prev[keycode];
}

void platform_message(const char *text) {
    MessageBoxA(s_platform ? s_platform->hwnd : NULL, text, "In Cold Blood / El Dorado", MB_OK | MB_ICONINFORMATION);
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

uint32_t platform_ticks(platform_t *p) {
    static LARGE_INTEGER s_start = {0};
    static LARGE_INTEGER s_freq = {0};
    LARGE_INTEGER now;
    LARGE_INTEGER *ref_start;
    LARGE_INTEGER *freq;

    if (p) {
        ref_start = &p->start_ticks;
        freq = &p->freq;
    } else {
        if (!s_freq.QuadPart) {
            QueryPerformanceFrequency(&s_freq);
            QueryPerformanceCounter(&s_start);
        }
        ref_start = &s_start;
        freq = &s_freq;
    }

    QueryPerformanceCounter(&now);
    return (uint32_t)((now.QuadPart - ref_start->QuadPart) * 1000 / freq->QuadPart);
}

void platform_delay(uint32_t ms) {
    Sleep(ms);
}

void platform_shutdown(platform_t *p) {
    if (!p) return;
    /* Restore the desktop mode after fullscreen. */
    if (p->mode_changed) {
        ChangeDisplaySettingsA(NULL, 0);
        p->mode_changed = false;
    }
    if (p->hwnd) {
        DestroyWindow(p->hwnd);
        p->hwnd = NULL;
    }
    if (p->rgba_buffer) {
        free(p->rgba_buffer);
        p->rgba_buffer = NULL;
    }
    timeEndPeriod(1);
    if (s_platform == p) s_platform = NULL;
    free(p);
}

void platform_set_title(platform_t *p, const char *title) {
    if (!p || !title) return;
    SetWindowTextA(p->hwnd, title);
}

/* Gamepad: XInput. */

void platform_gamepad_poll(platform_t *p, platform_gamepad_state_t *state) {
    memset(state, 0, sizeof(*state));
    (void)p;

    XINPUT_STATE xs;
    if (XInputGetState(0, &xs) != ERROR_SUCCESS) return;

    state->connected = true;
    WORD b = xs.Gamepad.wButtons;

    state->dpad_up    = (b & XINPUT_GAMEPAD_DPAD_UP) != 0;
    state->dpad_down  = (b & XINPUT_GAMEPAD_DPAD_DOWN) != 0;
    state->dpad_left  = (b & XINPUT_GAMEPAD_DPAD_LEFT) != 0;
    state->dpad_right = (b & XINPUT_GAMEPAD_DPAD_RIGHT) != 0;

    state->left_x  = xs.Gamepad.sThumbLX;
    state->left_y  = xs.Gamepad.sThumbLY;
    state->right_x = xs.Gamepad.sThumbRX;
    state->right_y = xs.Gamepad.sThumbRY;

    state->btn_south  = (b & XINPUT_GAMEPAD_A) != 0;
    state->btn_east   = (b & XINPUT_GAMEPAD_B) != 0;
    state->btn_west   = (b & XINPUT_GAMEPAD_X) != 0;
    state->btn_north  = (b & XINPUT_GAMEPAD_Y) != 0;
    state->btn_lb     = (b & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
    state->btn_rb     = (b & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
    state->btn_lt     = xs.Gamepad.bLeftTrigger > 76;
    state->btn_rt     = xs.Gamepad.bRightTrigger > 76;
    state->btn_start  = (b & XINPUT_GAMEPAD_START) != 0;
    state->btn_select = (b & XINPUT_GAMEPAD_BACK) != 0;
    state->btn_lstick = (b & XINPUT_GAMEPAD_LEFT_THUMB) != 0;
    state->btn_rstick = (b & XINPUT_GAMEPAD_RIGHT_THUMB) != 0;
}

/* Sound: waveOut, fed by a thread that the device wakes. */

#define AUDIO_OUT_RATE   44100
#define AUDIO_OUT_CH     2
#define AUDIO_BUF_FRAMES 1024
#define AUDIO_NUM_BUFS   4

static HWAVEOUT s_wave_out;
static WAVEHDR s_wave_hdrs[AUDIO_NUM_BUFS];
static int16_t s_wave_bufs[AUDIO_NUM_BUFS][AUDIO_BUF_FRAMES * AUDIO_OUT_CH];
static HANDLE s_audio_event, s_audio_thread;
static volatile LONG s_audio_running;

static DWORD WINAPI audio_thread(LPVOID arg) {
    (void)arg;
    while (s_audio_running) {
        for (int i = 0; i < AUDIO_NUM_BUFS; ++i) {
            if (s_wave_hdrs[i].dwFlags & WHDR_INQUEUE) continue;
            pcm_render(s_wave_bufs[i], AUDIO_BUF_FRAMES, AUDIO_OUT_RATE);
            waveOutWrite(s_wave_out, &s_wave_hdrs[i], sizeof(WAVEHDR));
        }
        WaitForSingleObject(s_audio_event, 100);
    }
    return 0;
}

void platform_audio_init(void) {
    if (s_wave_out) return;

    WAVEFORMATEX wfx = {0};
    wfx.wFormatTag      = WAVE_FORMAT_PCM;
    wfx.nChannels       = AUDIO_OUT_CH;
    wfx.nSamplesPerSec  = AUDIO_OUT_RATE;
    wfx.wBitsPerSample  = 16;
    wfx.nBlockAlign     = wfx.nChannels * wfx.wBitsPerSample / 8;
    wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;

    s_audio_event = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!s_audio_event) return;
    if (waveOutOpen(&s_wave_out, WAVE_MAPPER, &wfx, (DWORD_PTR)s_audio_event, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        s_wave_out = NULL;
        CloseHandle(s_audio_event);
        return;
    }
    for (int i = 0; i < AUDIO_NUM_BUFS; ++i) {
        memset(&s_wave_hdrs[i], 0, sizeof(WAVEHDR));
        s_wave_hdrs[i].lpData = (LPSTR)s_wave_bufs[i];
        s_wave_hdrs[i].dwBufferLength = sizeof(s_wave_bufs[i]);
        waveOutPrepareHeader(s_wave_out, &s_wave_hdrs[i], sizeof(WAVEHDR));
    }
    s_audio_running = 1;
    s_audio_thread = CreateThread(NULL, 0, audio_thread, NULL, 0, NULL);
    if (s_audio_thread) SetThreadPriority(s_audio_thread, THREAD_PRIORITY_ABOVE_NORMAL);
}

void platform_audio_shutdown(void) {
    if (!s_wave_out) return;
    s_audio_running = 0;
    SetEvent(s_audio_event);
    if (s_audio_thread) {
        WaitForSingleObject(s_audio_thread, INFINITE);
        CloseHandle(s_audio_thread);
        s_audio_thread = NULL;
    }
    waveOutReset(s_wave_out);
    for (int i = 0; i < AUDIO_NUM_BUFS; ++i)
        waveOutUnprepareHeader(s_wave_out, &s_wave_hdrs[i], sizeof(WAVEHDR));
    waveOutClose(s_wave_out);
    s_wave_out = NULL;
    CloseHandle(s_audio_event);
}
