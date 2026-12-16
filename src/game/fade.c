/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Screen fades. See fade.h.
 */
#include "fade.h"

#include "../script/vm.h"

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
