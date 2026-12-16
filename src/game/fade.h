/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The screen overlay that the scripts fade in and out (ICB 0x921d28
 * +72..+82, ED 0x5f49f8 +72..+86); the weather's lightning flashes it
 * too. Nothing draws it yet.
 */
#ifndef ICB_GAME_FADE_H
#define ICB_GAME_FADE_H

#include <stdint.h>

typedef struct {
    int32_t mode;        /* +72: 0 off, else the blend (0..3) + 1 */
    uint8_t colour[3];   /* +76..+78 */
    uint8_t colour2[3];  /* +79..+81: blend 3's second colour */
    uint8_t alpha;       /* +82 */
    /* ICB 0x4df7f4, ED 0x4ccf54: alpha per cycle while a fade runs;
     * 0 when none does. */
    int32_t step;
} Fade;

/* ICB 0x427550, ED 0x432ce0: one cycle of a fade to (up) or from the
 * overlay over `cycles` cycles. Returns the script code: REPEAT until
 * it ends. Up leaves the overlay on at full alpha; down turns it off. */
int fade_cycle(Fade *f, int32_t blend, int up, const int32_t colour2[3],
               const int32_t colour[3], int32_t cycles);

#endif
