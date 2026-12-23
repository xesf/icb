/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The props' pictures, on a hand-made "Prop" section saved at address
 * 0x1000: one prop with two states. State 1's high-resolution background
 * picture is 3 x 1, one run (skip 1, then indexes 5 and 6); index 6 is the
 * colour key, so only one pixel shows. It is drawn twice: once inside the
 * screen and once half off its left edge. State 0 draws nothing. */
#include "../src/gfx/props.h"
#include "../src/gfx/backdrop.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

#define BASE 0x1000u

static uint8_t sec[4096];
static uint32_t px[BACKDROP_W * BACKDROP_H];
static uint32_t state;

static void w16(uint32_t at, uint32_t v) { sec[at] = (uint8_t)v, sec[at + 1] = (uint8_t)(v >> 8); }
static void w32(uint32_t at, uint32_t v) { w16(at, v & 0xffff), w16(at + 2, v >> 16); }

static uint32_t state_of(void *ctx, const char *name)
{
    CHECK(ctx == &state);
    CHECK(strcmp(name, "door") == 0);
    return state;
}

static void rect(uint32_t at, int sx0, int sy0, int sx1, int sy1, int dx0, int dy0, int dx1, int dy1)
{
    int v[8] = { sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1 }, i;

    for (i = 0; i < 8; i++)
        w32(at + 4 * (uint32_t)i, (uint32_t)v[i]);
}

int main(void)
{
    const uint32_t prop = 32, st0 = 128, st1 = 1024, pal = 2048, rle = 3200;
    int i;

    memcpy(sec, "Prop", 4);
    w32(4, 3);
    w32(8, BASE);
    w32(12, 1);
    w32(16, BASE + prop);
    strcpy((char *)sec + prop, "door");
    w32(prop + 32, 2);
    w32(prop + 36, BASE + st0);
    w32(prop + 40, BASE + st1);
    /* State 0: no rectangles. State 1: one low bg, one low fg (both
     * skipped: the high-resolution parts are drawn), two high bg. */
    w32(st0 + 808, BASE + pal);
    w16(st1 + 800, 1);
    w16(st1 + 802, 1);
    w16(st1 + 804, 2);
    w32(st1 + 808, BASE + pal);
    w16(st1 + 820, 3);
    w16(st1 + 822, 1);
    w32(st1 + 836, BASE + rle);
    rect(st1 + 844 + 64, 0, 0, 3, 1, 10, 20, 13, 21);
    rect(st1 + 844 + 96, 0, 0, 3, 1, -1, 30, 2, 31);
    w32(pal + 4 * 5, 0x55112233);
    w32(pal + 4 * 6, 0x00ff00ff);
    sec[rle] = 1, sec[rle + 1] = 2, sec[rle + 2] = 5, sec[rle + 3] = 6;

    for (i = 0; i < BACKDROP_W * BACKDROP_H; i++)
        px[i] = 0xff000007;
    state = 0;
    props_draw(sec, sizeof(sec), state_of, &state, NULL, px);
    for (i = 0; i < BACKDROP_W * BACKDROP_H; i++)
        if (px[i] != 0xff000007)
            break;
    CHECK(i == BACKDROP_W * BACKDROP_H);

    state = 1;
    props_draw(sec, sizeof(sec), state_of, &state, NULL, px);
    CHECK(px[20 * BACKDROP_W + 10] == 0xff000007);   /* skipped: key colour */
    CHECK(px[20 * BACKDROP_W + 11] == 0xff112233);   /* top byte dropped */
    CHECK(px[20 * BACKDROP_W + 12] == 0xff000007);   /* the key colour */
    CHECK(px[30 * BACKDROP_W + 0] == 0xff112233);    /* clipped at the left */
    CHECK(px[30 * BACKDROP_W + 1] == 0xff000007);

    state = 2;   /* no such state */
    props_draw(sec, sizeof(sec), state_of, &state, NULL, px);

    if (failures == 0)
        printf("props: ok\n");
    return failures != 0;
}
