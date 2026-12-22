/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * weather.c
 *
 * Rain, snow and lightning. See weather.h. Addresses are In Cold Blood's.
 *
 * The original moves the particles as it draws them, once a cycle; here
 * drawing can happen more often, so the two are apart.
 */
#include "weather.h"

#include <stdlib.h>

#include "../core/random.h"
#include "session.h"

#define W 640
#define H 480

/* A coordinate that has left the box comes back on the other side. */
static int16_t wrap(int v, int half)
{
    v = (int16_t)v;
    return (int16_t)(v >= half ? v - 2 * half : v <= -half ? v + 2 * half : v);
}

/* The rain's is a little larger: it can be on the side itself. */
static int16_t wrap_rain(int v, int half)
{
    v = (int16_t)v;
    return (int16_t)(v > half ? v - 2 * half : v < -half ? v + 2 * half : v);
}

static int8_t limit(int v, int low, int high)
{
    v = (int8_t)v;
    return (int8_t)(v < low ? low : v > high ? high : v);
}

static void move_rain(Weather *w)
{
    int i;

    for (i = w->count - 1; i >= 0; i--) {
        w->x[i] = wrap_rain(w->x[i] + w->wind[0], 320);
        w->y[i] = wrap_rain(w->y[i] + w->wind[1] + w->dy[i], 240);
        w->z[i] = wrap_rain(w->z[i] + w->wind[2], 256);
    }
}

/* Each cycle all the flakes are pushed the same way, those whose bit is
 * set; the three axes read the bits 7 and 17 flakes apart. */
static void move_snow(Weather *w, const uint32_t bits[8])
{
    int px = msvc_rand() % 3 - 1, py = msvc_rand() % 4 - 1, pz = msvc_rand() % 3 - 1, i;

    for (i = w->count - 1; i >= 0; i--) {
        int j = (i + 7) & 255, k = (i + 17) & 255;

        w->dx[i] = limit(w->dx[i] + (bits[i >> 5] >> (i & 31) & 1 ? px : 0), -5, 5);
        w->dy[i] = limit(w->dy[i] + (bits[j >> 5] >> (j & 31) & 1 ? py : 0), -1, 9);
        w->dz[i] = limit(w->dz[i] + (bits[k >> 5] >> (k & 31) & 1 ? pz : 0), -5, 5);
        w->x[i] = wrap(w->x[i] + w->wind[0] + w->dx[i], 320);
        w->y[i] = wrap(w->y[i] + w->wind[1] + w->dy[i], 240);
        w->z[i] = wrap(w->z[i] + w->wind[2] + w->dz[i], 256);
    }
}

/* About once in 80 cycles, a flash of 2 to 11 cycles that dies away. The
 * original keeps the count with the camera only: a flash under way when
 * the camera changes leaves the screen lit there. Here it ends. */
static void lightning(Weather *w, Fade *f)
{
    int i;

    if (f->lightning && !w->flash) {
        f->lightning = 0;
        f->mode = 0;
    }
    if (!w->lightning)
        return;
    if (w->flash) {
        if (--w->flash) {
            f->alpha = (uint8_t)(f->alpha - 32);
            for (i = 0; i < 3; i++)
                f->colour[i] >>= 1;
        } else {
            f->mode = 0;
            f->lightning = 0;
        }
    } else if (msvc_rand() % 80 == 0 && f->mode == 0) {
        static const uint8_t colour[3] = { 160, 176, 255 };

        w->flash = msvc_rand() % 10 + 2;
        f->mode = 1;
        f->alpha = 255;
        f->lightning = 1;
        for (i = 0; i < 3; i++)
            f->colour[i] = f->colour2[i] = colour[i];
    }
}

void weather_move(Session *s)
{
    Weather *w = &s->cameras.set.weather;
    uint32_t bits[8];
    int i;

    if (!s->cameras.set.loaded)
        return;
    /* These are drawn whatever the weather, so scripts' random numbers
     * depend on them. */
    for (i = 0; i < 8; i++) {
        uint32_t high = (uint32_t)msvc_rand(), low;

        high += (uint32_t)msvc_rand();
        high += (uint32_t)msvc_rand();
        low = (uint32_t)msvc_rand();
        low += (uint32_t)msvc_rand();
        low += (uint32_t)msvc_rand();
        bits[i] = high << 16 | low;
    }
    if (w->type == 1)
        move_rain(w);
    else if (w->type == 2)
        move_snow(w, bits);
    lightning(w, &s->game->fade);
}

/* ------------------------------------------------------------------ */

/* The particles turn with the camera's tilt only. */
typedef struct {
    float down, away;   /* the axes' parts of a step down */
    int32_t focal;
} Tilt;

static int depth_of(const Tilt *t, int y, int z)
{
    return (int16_t)(int64_t)((double)t->down * z + (double)t->away * y);
}

/* Where it is on the screen; 0 if it is at the eye. */
static int project(const Tilt *t, int x, int y, int z, int depth, int *sx, int *sy)
{
    int64_t up = (int64_t)((double)t->down * y - (double)t->away * z);

    if (depth == -512)
        return 0;
    *sx = (int)(t->focal * x / (depth + 512)) + 320;
    *sy = (int)((int32_t)((int64_t)t->focal * up) / (depth + 512)) + 240;
    return 1;
}

static uint32_t add1(uint32_t a, uint32_t b)
{
    return a + b > 255 ? 255 : a + b;
}

/* Adds a grey to a pixel. */
static void add_grey(uint32_t *p, uint32_t g)
{
    *p = 0xFF000000u | add1(*p >> 16 & 255, g) << 16 | add1(*p >> 8 & 255, g) << 8 | add1(*p & 255, g);
}

/* 0x439840 adds with a slip: it asks whether green and red are full of
 * the new blue. */
static void add_line_pixel(uint32_t *screen, int x, int y, uint32_t g)
{
    uint32_t *p, b, all;

    if (x < 0 || x >= W || y < 0 || y >= H)
        return;
    p = &screen[y * W + x];
    b = add1(*p & 255, g);
    all = b + g > 255;
    *p = 0xFF000000u | (all ? 0xFF0000u : (((*p >> 16) + g) & 255) << 16) |
         (all ? 0xFF00u : (((*p >> 8) + g) & 255) << 8) | b;
}

/* 0x439840: a line from one grey to another, both ends drawn. */
static void add_line(uint32_t *screen, int x0, int y0, int g0, int x1, int y1, int g1)
{
    int dx, dy, wide, n, d, i, g, step, long_side, short_side;

    x0 = (int16_t)x0, y0 = (int16_t)y0, x1 = (int16_t)x1, y1 = (int16_t)y1;
    dx = x1 - x0, dy = y1 - y0;
    wide = abs(dx) >= abs(dy);
    if (wide ? dx < 0 : dy < 0) {
        int t;

        t = x0, x0 = x1, x1 = t;
        t = y0, y0 = y1, y1 = t;
        t = g0, g0 = g1, g1 = t;
        dx = -dx, dy = -dy;
    }
    n = long_side = wide ? dx : dy;
    short_side = abs(wide ? dy : dx);
    step = n ? (g1 - g0) / n : 0;
    d = 2 * short_side - long_side;
    g = g0;
    add_line_pixel(screen, x0, y0, (uint32_t)g);
    for (i = 0; i < n; i++) {
        g += step;
        if (d > 0) {
            d += 2 * (short_side - long_side);
            if (wide)
                y0 += dy > 0 ? 1 : -1;
            else
                x0 += dx > 0 ? 1 : -1;
        } else {
            d += 2 * short_side;
        }
        if (wide)
            x0++;
        else
            y0++;
        add_line_pixel(screen, x0, y0, (uint32_t)(g & 255));
    }
}

/* A drop is a line from where it is to where it was. */
static void draw_drop(const Weather *w, const Tilt *t, int i, uint32_t *screen)
{
    int x = w->x[i], y = w->y[i], z = w->z[i], x0, y0, x1, y1, a, b;
    int was_x = x - w->wind[0] - w->dx[i], was_y = y - w->wind[1] - w->dy[i], was_z = z - w->wind[2] - w->dz[i];
    int depth = depth_of(t, y, z), was_depth = depth_of(t, was_y, was_z);

    if (!project(t, x, y, z, depth, &x0, &y0) || !project(t, was_x, was_y, was_z, was_depth, &x1, &y1))
        return;
    a = (256 - depth) / 32;
    b = (256 - was_depth) / 32;
    add_line(screen, x0, y0, (a < 0 ? 0 : a) + 6, x1, y1, (b < 0 ? 0 : b) + 8);
}

/* A flake is one pixel, or four when it is in the far half of the box. */
static void draw_flake(const Weather *w, const Tilt *t, int i, uint32_t *screen)
{
    int depth = depth_of(t, w->y[i], w->z[i]), x, y;
    uint32_t grey = (uint8_t)((depth >> 1) + 40), *p;

    if (!project(t, w->x[i], w->y[i], w->z[i], depth, &x, &y))
        return;
    x = (int16_t)x, y = (int16_t)y;
    if (x < 0 || y < 0 || x >= W - 2 || y >= H - 2)
        return;
    p = &screen[y * W + x];
    add_grey(p, grey);
    if (depth >= 0) {
        add_grey(p + 1, add1(grey, 32));
        add_grey(p + W, add1(grey, 32));
        add_grey(p + W + 1, grey);
    }
}

void weather_draw(const CameraSet *c, uint32_t *screen)
{
    const Weather *w = &c->weather;
    Tilt t;
    int i;

    if (!c->loaded || (w->type != 1 && w->type != 2))
        return;
    t.down = (float)((double)c->m[4] * -0.000244140625);
    t.away = (float)((double)c->m[7] * -0.000244140625);
    t.focal = c->focal >> 2;
    for (i = w->count - 1; i >= 0; i--) {
        if (w->type == 1)
            draw_drop(w, &t, i, screen);
        else
            draw_flake(w, &t, i, screen);
    }
}
