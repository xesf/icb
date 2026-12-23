/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The screen overlay that the scripts fade in and out (ICB 0x921d28
 * +72..+82, ED 0x5f49f8 +72..+86); the weather's lightning flashes it
 * too. And the bars over the top and bottom of the picture.
 */
#ifndef ICB_GAME_FADE_H
#define ICB_GAME_FADE_H

#include <stdint.h>

/* The overlay's modes, by what they do to the picture. */
#define FADE_ADD       1
#define FADE_SUBTRACT  2
#define FADE_MIX       3
#define FADE_SOLID     4

typedef struct {
    int32_t mode;        /* +72: 0 off, else the blend (0..3) + 1 */
    uint8_t colour[3];   /* +76..+78 */
    uint8_t colour2[3];  /* +79..+81: blend 3's second colour */
    uint8_t alpha;       /* +82 */
    uint8_t lightning;   /* ours: it is a flash of lightning */
    /* ICB 0x4df7f4, ED 0x4ccf54: alpha per cycle while a fade runs;
     * 0 when none does. */
    int32_t step;
} Fade;

/* The bars over the top and bottom of the screen (ICB 0x921d28 +48..+68):
 * a rectangle between them is the picture. */
typedef struct {
    int32_t top, bottom;   /* +52, +60: in lines of 480; 0 and 480 without bars */
    uint8_t colour[3];     /* +64..+66 */
    uint8_t alpha;         /* +67 */
    int32_t mode;          /* +68: 0 bars drawn at once, 1 faded in, 2 ... */
    int32_t speed;         /* ICB 0x4df7e8: lines a cycle */
    int32_t alpha_step;    /* ICB 0x4df7ec */
    int32_t cycle;         /* ICB 0x4df7f0: 0 when no change runs */
} Bars;

/* ICB 0x479dc0, ED 0x473b40: a mission starts with neither. A change that
 * was running is not forgotten, as in the original. */
void overlay_clear(Fade *f, Bars *b);

/* ICB 0x427300: one cycle of the bars moving to `percent` of half the
 * screen (0: away) over `cycles` cycles. Returns the script code. */
int bars_cycle(Bars *b, int32_t mode, const int32_t colour[3], int32_t percent, int32_t cycles);

/* ICB 0x427550, ED 0x432ce0: one cycle of a fade to (up) or from the
 * overlay over `cycles` cycles. Returns the script code: REPEAT until
 * it ends. Up leaves the overlay on at full alpha; down turns it off. */
int fade_cycle(Fade *f, int32_t blend, int up, const int32_t colour2[3],
               const int32_t colour[3], int32_t cycles);

/* ICB 0x47c2b0, ED 0x476290 and 0x475f60: over a 640 x 480 picture,
 * 0xAARRGGBB. */
void fade_draw(const Fade *f, uint32_t *screen);
void bars_draw(const Bars *b, uint32_t *screen);

#endif
