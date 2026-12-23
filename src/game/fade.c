/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Screen fades. See fade.h.
 */
#include "fade.h"

#include <stdlib.h>
#include <string.h>

#include "../script/vm.h"

void overlay_clear(Fade *f, Bars *b)
{
    int32_t step = f->step;

    memset(f, 0, sizeof(*f));
    f->step = step;
    b->top = 0;
    b->bottom = 480;
    memset(b->colour, 0, sizeof(b->colour));
    b->alpha = 0;
    b->mode = 0;
}

int bars_cycle(Bars *b, int32_t mode, const int32_t colour[3], int32_t percent, int32_t cycles)
{
    int32_t h = 480 * percent / 200;
    int i;

    if (b->cycle == 0) {
        for (i = 0; i < 3; i++)
            b->colour[i] = (uint8_t)colour[i];
        if (percent) {
            b->top = 0;
            b->bottom = 480;
            b->alpha = 0;
        } else {
            b->alpha = 255;
        }
        b->speed = cycles ? (h - b->top) / cycles : h;
        b->alpha_step = cycles ? 255 / cycles : 255;
        if (!percent)
            b->alpha_step = -b->alpha_step;
        if (mode == 0) {
            b->alpha_step = 0;
            b->alpha = 255;
        } else if (mode == 2) {
            b->speed = 0;
            if (percent) {
                b->top = h;
                b->bottom = 480 - h;
            }
        }
        b->mode = mode;
        if (b->speed == 0 && b->alpha_step == 0)
            return SCRIPT_FN_CONTINUE;
    }
    if (b->cycle == cycles) {
        b->cycle = 0;
        if (percent) {
            b->mode = 0;
        } else {
            b->top = 0;
            b->bottom = 480;
        }
        return SCRIPT_FN_CONTINUE;
    }
    if (abs(h - b->top) > abs(b->speed)) {
        b->top += b->speed;
        b->bottom -= b->speed;
    } else {
        b->bottom = b->top - h + b->bottom;
        b->top = h;
    }
    i = b->alpha_step + b->alpha;
    b->alpha = (uint8_t)(i > 255 ? 255 : i < 0 ? 0 : i);
    b->cycle++;
    return SCRIPT_FN_REPEAT;
}

int fade_cycle(Fade *f, int32_t blend, int up, const int32_t colour2[3],
               const int32_t colour[3], int32_t cycles)
{
    int32_t a;
    int i;

    if (f->step == 0) {
        f->lightning = 0;
        f->step = cycles ? 255 / cycles : 255;
        for (i = 0; i < 3; i++) {
            f->colour2[i] = (uint8_t)colour2[i];
            f->colour[i] = (uint8_t)colour[i];
        }
        f->alpha = up ? 0 : 255;
        f->mode = blend + 1;
    }
    a = up ? f->alpha + f->step : f->alpha - f->step;
    if (a <= 0) {
        f->mode = 0;
        f->alpha = 0;
        f->step = 0;
        return SCRIPT_FN_CONTINUE;
    }
    if (a < 255) {
        f->alpha = (uint8_t)a;
        return SCRIPT_FN_REPEAT;
    }
    f->alpha = 255;
    f->step = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ------------------------------------------------------------------ */

#define PIXELS (640 * 480)

/* pixel * keep + add, in 256ths, each channel on its own. */
static void mix(uint32_t *p, int n, uint32_t keep, const uint32_t add[3])
{
    for (; n > 0; n--, p++) {
        uint32_t r = ((*p >> 16 & 255) * keep + add[0]) >> 8;
        uint32_t g = ((*p >> 8 & 255) * keep + add[1]) >> 8;
        uint32_t b = ((*p & 255) * keep + add[2]) >> 8;

        *p = 0xFF000000u | r << 16 | g << 8 | b;
    }
}

static void solid(uint32_t *p, int n, const uint8_t c[3])
{
    for (; n > 0; n--)
        *p++ = 0xFF000000u | (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
}

void fade_draw(const Fade *f, uint32_t *screen)
{
    int32_t c[3], a = f->alpha;
    uint8_t whole[3];
    uint32_t add[3];
    int i, k;

    switch (f->mode) {
    case FADE_ADD:
    case FADE_SUBTRACT:
        if (a == 0)
            return;
        /* From the second colour to the first; no channel passes 0 or 255. */
        for (i = 0; i < 3; i++) {
            c[i] = (uint8_t)(f->colour2[i] + (a * (f->colour[i] - f->colour2[i]) >> 8));
            if (f->mode == FADE_SUBTRACT)
                c[i] = -c[i];
        }
        for (i = 0; i < PIXELS; i++) {
            uint32_t out = 0xFF;

            for (k = 0; k < 3; k++) {
                int32_t v = (int32_t)(screen[i] >> (16 - 8 * k) & 255) + c[k];

                out = out << 8 | (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v);
            }
            screen[i] = out;
        }
        break;
    case FADE_MIX:
        if (a == 0)
            return;
        for (i = 0; i < 3; i++)
            add[i] = (uint32_t)((255 - a) * f->colour2[i] + a * f->colour[i]);
        /* The picture and the second colour can add up to more than a
         * channel holds. */
        if (f->colour2[0] || f->colour2[1] || f->colour2[2]) {
            for (i = 0; i < PIXELS; i++) {
                uint32_t out = 0xFF;

                for (k = 0; k < 3; k++) {
                    uint32_t v = (screen[i] >> (16 - 8 * k) & 255) * (uint32_t)(255 - a) + add[k];

                    v = (v > 0xFFFF ? 0xFFFF : v) >> 8;
                    out = out << 8 | v;
                }
                screen[i] = out;
            }
        } else {
            mix(screen, PIXELS, (uint32_t)(255 - a), add);
        }
        break;
    case FADE_SOLID:
        for (i = 0; i < 3; i++)
            whole[i] = (uint8_t)(f->colour2[i] + a * (f->colour[i] - f->colour2[i]) / 255);
        solid(screen, PIXELS, whole);
        break;
    }
}

/* The original blends the lower bar at four times its place (0x47c8dc:
 * the row is multiplied by 4 once too often), past the end of the
 * picture; no script uses those modes. Here it is where it belongs. */
void bars_draw(const Bars *b, uint32_t *screen)
{
    int32_t top = b->top < 0 ? 0 : b->top > 480 ? 480 : b->top;
    int32_t bottom = b->bottom < 0 ? 0 : b->bottom > 480 ? 480 : b->bottom;
    uint32_t add[3];
    int i;

    if (top == 0)
        return;
    if (b->mode == 1 || b->mode == 2) {
        for (i = 0; i < 3; i++)
            add[i] = (uint32_t)b->alpha * b->colour[i];
        mix(screen, 640 * top, 255u - b->alpha, add);
        mix(screen + 640 * bottom, 640 * (480 - bottom), 255u - b->alpha, add);
    } else {
        solid(screen, 640 * top, b->colour);
        solid(screen + 640 * bottom, 640 * (480 - bottom), b->colour);
    }
}
