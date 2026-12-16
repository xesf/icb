/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Screen fades. See fade.h.
 */
#include "fade.h"

#include <stdlib.h>

#include "../script/vm.h"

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
