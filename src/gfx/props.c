/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * props.c
 *
 * Draws the props' pictures over the camera's background, as the
 * original's set drawing does (ICB 0x46c760, ED 0x466380).
 *
 * The original makes a surface per picture when it loads the camera
 * (ICB 0x46bbb0, ED 0x4655c0): the surface is filled with the colour key
 * 0xff00ff and the run-length rows are written into it. Each frame it
 * blits the rectangles of the props' current states, with the colour key,
 * onto the screen: first every prop's background part, then every prop's
 * foreground part. It takes the high-resolution pictures, and falls back
 * to the half-size ones (drawn stretched twice as large) only when it runs
 * out of video memory; we always take the high-resolution ones.
 *
 */
#include "gfx/props.h"

#include <stdlib.h>
#include <string.h>

#include "core/hash.h"

#include "gfx/backdrop.h"

#define COLOUR_KEY 0x00ff00ffu

/* Offsets in a prop's state. +0 and +400 are 100 addresses each, the
 * depth data the characters are drawn against (not used yet). */
enum {
    ST_RECTS = 800,   /* u16 x 4: rectangles of the low bg, low fg, high bg, high fg */
    ST_PALETTE = 808, /* address of 256 colours, 0x..RRGGBB */
    ST_SIZES = 812,   /* u16 width, height x 4, in the same order */
    ST_DATA = 828,    /* addresses of the four run-length pictures */
    ST_RECT0 = 844,   /* the rectangles: 32 bytes each */
    ST_SIZE = 844
};

enum { PART_LOW_BG, PART_LOW_FG, PART_HIGH_BG, PART_HIGH_FG };

typedef struct {
    const uint8_t *data;
    uint32_t size;
    uint32_t base; /* the address the section was saved at */
} Section;

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

/* ICB 0x46c640, 0x46cf80 turn the section's addresses into pointers once;
 * we turn each into an offset when it is read.
 * An address in the section, as an offset, if at least need bytes follow. */
static int at(const Section *s, uint32_t address, uint32_t need, uint32_t *off)
{
    uint32_t o = address - s->base;

    if (o > s->size || need > s->size - o)
        return 0;
    *off = o;
    return 1;
}

/* ICB 0x46bbb0, ED 0x4655c0 (the unpacking part of Set_Load_props).
 * Writes a run-length picture into a w x h surface already filled with
 * the colour key. Each row is pairs of (skip, count) followed by count
 * palette indexes, until the row's width is used up. Returns 0 on bad
 * data. */
static int unpack(const Section *s, uint32_t data, uint32_t palette, int w, int h, uint32_t *out)
{
    const uint8_t *end = s->data + s->size;
    const uint8_t *p = s->data + data;
    const uint8_t *pal = s->data + palette;
    int y;

    for (y = 0; y < h; y++) {
        uint32_t *row = out + y * w;
        int x = 0;

        while (x < w) {
            int skip, count;

            if (end - p < 2)
                return 0;
            skip = p[0];
            count = p[1];
            p += 2;
            /* The original would loop for ever on an empty pair. */
            if (skip + count == 0 || skip + count > w - x || end - p < count)
                return 0;
            x += skip;
            while (count-- > 0)
                row[x++] = rd32(pal + 4 * *p++) & 0x00ffffffu;
        }
    }
    return 1;
}

/* ICB 0x46b640: clips a destination rectangle (x0, y0, x1, y1) to the
 * screen, moving the source rectangle's edges by as much. Returns 0 when
 * nothing is left. */
static int clip(int32_t *dst, int32_t *src)
{
    int clipped = 0;

    if (dst[1] < 0) {
        src[1] -= dst[1];
        dst[1] = 0;
        clipped = 1;
    }
    if (dst[0] < 0) {
        src[0] -= dst[0];
        dst[0] = 0;
        clipped = 1;
    }
    if (dst[3] > BACKDROP_H) {
        src[3] += BACKDROP_H - dst[3];
        dst[3] = BACKDROP_H;
        clipped = 1;
    }
    if (dst[2] > BACKDROP_W) {
        src[2] += BACKDROP_W - dst[2];
        dst[2] = BACKDROP_W;
        clipped = 1;
    }
    return !clipped || (dst[2] - dst[0] > 0 && dst[3] - dst[1] > 0);
}

/* A colour-keyed blit, stretched when the rectangles differ in size (they
 * do only for the half-size pictures). */
static void blit(const uint32_t *pic, int w, int h, const int32_t *src, const int32_t *dst,
                 uint32_t *screen)
{
    int32_t sw = src[2] - src[0], sh = src[3] - src[1];
    int32_t dw = dst[2] - dst[0], dh = dst[3] - dst[1];
    int32_t x, y;

    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0)
        return;
    for (y = 0; y < dh; y++) {
        int32_t sy = src[1] + y * sh / dh;

        if (sy < 0 || sy >= h)
            continue;
        for (x = 0; x < dw; x++) {
            int32_t sx = src[0] + x * sw / dw;
            uint32_t c;

            if (sx < 0 || sx >= w)
                continue;
            c = pic[sy * w + sx];
            if (c != COLOUR_KEY)
                screen[(dst[1] + y) * BACKDROP_W + dst[0] + x] = 0xff000000u | c;
        }
    }
}

/* A colour made brighter, or darker below 128. */
static uint32_t lit(uint32_t c, uint32_t level)
{
    uint32_t out = 0;
    int k;

    for (k = 0; k < 24; k += 8) {
        uint32_t v = (c >> k & 0xff) * level >> 7;

        out |= (v > 255 ? 255 : v) << k;
    }
    return out;
}

/* ED 0x466180: a prop that is part of the background picture. Its points
 * are rows of pairs, how many to skip and how many are the prop's; each
 * row starts with how many pairs it has. */
static void glow_background(const PropGlow *g, uint32_t *screen)
{
    uint32_t n, i;

    if (g->tack == NULL || g->tack_size < 16 || memcmp(g->tack, "Tack", 4) != 0 || rd32(g->tack + 4) != 2)
        return;
    n = rd32(g->tack + 12);
    for (i = 0; i < n && 16 + 4 * (i + 1) <= g->tack_size; i++) {
        uint32_t at = rd32(g->tack + 16 + 4 * i) - rd32(g->tack + 8), high, row;
        const uint8_t *p, *end = g->tack + g->tack_size;
        int32_t x0, y;
        char name[33];

        if (at > g->tack_size || g->tack_size - at < 48)
            continue;
        p = g->tack + at;
        memcpy(name, p, 32);
        name[32] = '\0';
        if (hash_string(name) != g->name)
            continue;
        high = rd32(p + 36);
        x0 = (int32_t)rd32(p + 40);
        y = (int32_t)rd32(p + 44);
        for (p += 48, row = 0; row < high && p < end; row++, y++) {
            uint32_t pairs = *p++;
            int32_t x = x0;

            for (; pairs && end - p >= 2; pairs--, p += 2) {
                int count;

                x += p[0];
                for (count = p[1]; count > 0; count--, x++)
                    if (x >= 0 && x < BACKDROP_W && y >= 0 && y < BACKDROP_H)
                        screen[y * BACKDROP_W + x] = 0xff000000u | lit(screen[y * BACKDROP_W + x], g->level);
            }
        }
    }
}

/* Draws one part of a prop's state. */
static void draw_part(const Section *s, uint32_t state, int part, uint32_t level, uint32_t *screen)
{
    const uint8_t *st = s->data + state;
    uint32_t first = 0, count, palette, data, i;
    int w = rd16(st + ST_SIZES + 4 * part), h = rd16(st + ST_SIZES + 4 * part + 2);
    uint32_t *pic;
    int k;

    for (k = 0; k < part; k++)
        first += rd16(st + ST_RECTS + 2 * k);
    count = rd16(st + ST_RECTS + 2 * part);
    if (count == 0 || w == 0 || h == 0)
        return;
    if (!at(s, rd32(st + ST_PALETTE), 1024, &palette) || !at(s, rd32(st + ST_DATA + 4 * part), 0, &data) ||
        (ST_RECT0 + 32 * (first + count)) > s->size - state)
        return;
    pic = malloc((size_t)w * (size_t)h * sizeof(*pic));
    if (pic == NULL)
        return;
    for (i = 0; i < (uint32_t)(w * h); i++)
        pic[i] = COLOUR_KEY;
    if (unpack(s, data, palette, w, h, pic)) {
        for (i = 0; level != 128 && i < (uint32_t)(w * h); i++)
            if (pic[i] != COLOUR_KEY)
                pic[i] = lit(pic[i], level);
        for (i = first; i < first + count; i++) {
            const uint8_t *r = st + ST_RECT0 + 32 * i;
            int32_t src[4], dst[4];

            for (k = 0; k < 4; k++) {
                src[k] = (int32_t)rd32(r + 4 * k);
                dst[k] = (int32_t)rd32(r + 16 + 4 * k);
            }
            if (clip(dst, src))
                blit(pic, w, h, src, dst, screen);
        }
    }
    free(pic);
}

/* The state a prop is drawn in, or 0 if it has no such state. */
static int prop_state(const Section *s, uint32_t prop, PropStateFn state_of, void *ctx, uint32_t *state)
{
    char name[33];
    uint32_t n, k;

    memcpy(name, s->data + prop, 32);
    name[32] = 0;
    n = rd32(s->data + prop + 32);
    k = state_of(ctx, name);
    if (k >= n || 36 + 4 * (k + 1) > s->size - prop)
        return 0;
    return at(s, rd32(s->data + prop + 36 + 4 * k), ST_SIZE, state);
}

/* The part in front of the characters is what glows. */
static uint32_t level_of(const Section *s, uint32_t prop, int part, const PropGlow *glow)
{
    char name[33];

    if (glow == NULL || part != PART_HIGH_FG)
        return 128;
    memcpy(name, s->data + prop, 32);
    name[32] = '\0';
    return hash_string(name) == glow->name ? glow->level : 128;
}

/* ICB 0x46c760, ED 0x466380. */
void props_draw(const uint8_t *props, uint32_t props_size, PropStateFn state_of, void *ctx,
                const PropGlow *glow, uint32_t *screen)
{
    Section s;
    uint32_t n, i, prop, state;
    int pass;

    if (props == NULL || props_size < 16)
        return;
    s.data = props;
    s.size = props_size;
    s.base = rd32(props + 8);
    n = rd32(props + 12);
    if (n > (props_size - 16) / 4)
        return;
    for (pass = PART_HIGH_BG; pass <= PART_HIGH_FG; pass++)
        for (i = 0; i < n; i++)
            if (at(&s, rd32(props + 16 + 4 * i), 36, &prop) && prop_state(&s, prop, state_of, ctx, &state))
                draw_part(&s, state, pass, level_of(&s, prop, pass, glow), screen);
    if (glow)
        glow_background(glow, screen);
}
