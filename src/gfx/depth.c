/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * depth.c
 *
 * ICB 0x476450, after the characters are drawn. The characters are
 * drawn into a buffer of their own with a depth for each pixel; the
 * scene behind them is already on the screen. The screen is cut into
 * 10 x 10 tiles of 64 x 48 pixels, and each tile with a character in it
 * goes through:
 *
 * 1. every prop, in its current state: its depth tile takes away the
 *    character's pixels the prop is in front of; its colour tile tints
 *    the character's pixels it is in front of (a shadow, haze, glass);
 * 2. the camera's depth layers ("Layr"): their colour tile tints the
 *    same way; their depth tile decides which of the character's pixels
 *    are laid over the screen: those nearer than the layer.
 *
 * A pixel is laid over the screen by the top two bits of the
 * character's pixel: 0 replaces, 1 adds, 2 takes away, 3 averages (each
 * byte, saturated).
 *
 * The original marks the tiles from each character's boxes on the
 * screen; we take the tiles with a character's pixel in them, which
 * gives the same picture. A run that goes past its tile's right edge
 * goes on into the next tile, as in the original.
 *
 * The screen shake offset (ICB 0x46f500, 0x46f510) moves the finished
 * frame instead (stage_shake).
 */
#include "gfx/depth.h"

#include <string.h>

#define W      640
#define H      480
#define TILE_W 64
#define TILE_H 48
#define TILES  10

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

/* A section whose addresses are from base. */
typedef struct {
    const uint8_t *data;
    uint32_t       size;
    uint32_t       base;
} Section;

/* An address as a span of the section, or NULL. */
static const uint8_t *span(const Section *s, uint32_t address, const uint8_t **end)
{
    uint32_t o = address - s->base;

    if (address == 0 || o >= s->size)
        return NULL;
    *end = s->data + s->size;
    return s->data + o;
}

static uint32_t sat_add(uint32_t a, uint32_t b)
{
    uint32_t out = 0;
    int k;

    for (k = 0; k < 32; k += 8) {
        uint32_t v = ((a >> k) & 0xff) + ((b >> k) & 0xff);

        out |= (v > 255 ? 255 : v) << k;
    }
    return out;
}

static uint32_t sat_sub(uint32_t a, uint32_t b)
{
    uint32_t out = 0;
    int k;

    for (k = 0; k < 32; k += 8) {
        uint32_t x = (a >> k) & 0xff, y = (b >> k) & 0xff;

        out |= (x > y ? x - y : 0) << k;
    }
    return out;
}

static uint32_t average(uint32_t a, uint32_t b)
{
    uint32_t out = 0;
    int k;

    for (k = 0; k < 32; k += 8)
        out |= ((((a >> k) & 0xff) + ((b >> k) & 0xff)) >> 1) << k;
    return out;
}

/* Lays a character's pixel over the screen's. */
static void lay(uint32_t *dst, uint32_t src)
{
    switch (src >> 30) {
    case 0: *dst = src; break;
    case 1: *dst = sat_add(*dst, src); break;
    case 2: *dst = sat_sub(*dst, src); break;
    default: *dst = average(*dst, src); break;
    }
    /* Ours: the window's pixels are 0xAARRGGBB. */
    *dst |= 0xff000000u;
}

/* A depth tile: 48 rows, each of (skip, count) runs, a u16 with skip in
 * its low byte, then count depths, until 64 pixels are covered. Calls
 * fn for each pixel, with the depth or DEPTH_NONE for a skipped one. */
typedef void (*DepthFn)(void *ctx, int at, uint32_t depth);

static void walk_depth(const uint8_t *p, const uint8_t *end, int x0, int y0, DepthFn fn, void *ctx)
{
    int row;

    for (row = 0; row < TILE_H; row++) {
        int col = 0, y = y0 + row;

        while (col < TILE_W) {
            uint32_t skip, count, k;

            if (end - p < 2)
                return;
            skip = p[0], count = p[1];
            p += 2;
            for (k = 0; k < skip; k++, col++)
                if (x0 + col < W)
                    fn(ctx, y * W + x0 + col, DEPTH_NONE);
            if ((uint32_t)(end - p) < 2 * count)
                return;
            for (k = 0; k < count; k++, col++, p += 2)
                if (x0 + col < W)
                    fn(ctx, y * W + x0 + col, rd16(p));
        }
    }
}

typedef struct {
    uint32_t *chars;
    uint16_t *z;
    uint32_t *screen;
} Buffers;

/* ICB 0x476450: a prop's depth tile hides the character behind it. */
static void hide(void *ctx, int at, uint32_t depth)
{
    Buffers *b = ctx;

    if (depth != DEPTH_NONE && b->z[at] > depth)
        b->z[at] = DEPTH_NONE;
}

/* The layers' depth tile: a character's pixel nearer than the layer, or
 * where the layer has none, is laid over the screen. */
static void show(void *ctx, int at, uint32_t depth)
{
    Buffers *b = ctx;

    if (depth == DEPTH_NONE ? b->z[at] != DEPTH_NONE : b->z[at] < depth)
        lay(&b->screen[at], b->chars[at]);
}

/* A colour tile: (skip, count) byte pairs over the 64 x 48 pixels, then
 * count pixels of 8 bytes: a u16 depth, three multipliers and three
 * additions (blue, green, red). A character's pixel behind it becomes
 * pixel * multiplier / 256 + addition, saturated, keeping its top byte
 * and the lowest bit of its blue. */
static void tint(const uint8_t *p, const uint8_t *end, int x0, int y0, Buffers *b)
{
    int left = TILE_W * TILE_H, row = 0, col = 0;

    while (left > 0) {
        uint32_t skip, count, k;

        if (end - p < 2)
            return;
        skip = p[0], count = p[1];
        p += 2;
        col += (int)skip;
        if ((uint32_t)(end - p) < 8 * count)
            return;
        for (k = 0; k < count; k++, col++, p += 8) {
            int x = x0 + col, y = y0 + row, at, ch;
            uint32_t px, out = 0;

            if (x >= W || y >= H)
                continue;
            at = y * W + x;
            if (b->z[at] <= rd16(p))
                continue;
            px = b->chars[at];
            for (ch = 0; ch < 3; ch++) {
                uint32_t v = (((px >> (8 * ch)) & 0xff) * p[2 + ch] >> 8) + p[5 + ch];

                out |= (v > 255 ? 255 : v) << (8 * ch);
            }
            b->chars[at] = out | (px & 0xff000001u);
        }
        left -= (int)(skip + count);
        if ((left & 63) == 0) {
            row++;
            col = 0;
        }
    }
}

static int prop_state(const Section *s, uint32_t i, PropStateFn state_of, void *ctx, const uint8_t **st,
                      const uint8_t **end)
{
    const uint8_t *prop, *e;
    char name[33];
    uint32_t n, k;

    if (16 + 4 * (i + 1) > s->size || (prop = span(s, rd32(s->data + 16 + 4 * i), &e)) == NULL ||
        e - prop < 36)
        return 0;
    memcpy(name, prop, 32);
    name[32] = 0;
    n = rd32(prop + 32);
    k = state_of(ctx, name);
    if (k >= n || (uint32_t)(e - prop) < 36 + 4 * (k + 1))
        return 0;
    *st = span(s, rd32(prop + 36 + 4 * k), end);
    return *st != NULL && *end - *st >= 800;
}

void depth_composite(const uint8_t *props, uint32_t props_size, PropStateFn state_of, void *ctx,
                     const uint8_t *layr, uint32_t layr_size, uint32_t *chars, uint16_t *z, uint32_t *screen,
                     int tints)
{
    Buffers b = { chars, z, screen };
    Section ps = { props, props_size, 0 }, ls = { layr, layr_size, 0 };
    uint32_t nprops = 0;
    int t;

    if (props != NULL && props_size >= 16) {
        ps.base = rd32(props + 8);
        nprops = rd32(props + 12);
    }
    if (layr != NULL && layr_size >= 812)
        ls.base = rd32(layr + 8);
    else
        ls.size = 0;

    for (t = 0; t < TILES * TILES; t++) {
        int x0 = (t % TILES) * TILE_W, y0 = (t / TILES) * TILE_H, x, y, used = 0;
        const uint8_t *p, *end;
        uint32_t i;

        for (y = y0; y < y0 + TILE_H && !used; y++)
            for (x = x0; x < x0 + TILE_W; x++)
                if (z[y * W + x] != DEPTH_NONE) {
                    used = 1;
                    break;
                }
        if (!used)
            continue;

        for (i = 0; i < nprops; i++) {
            const uint8_t *st, *se;

            if (!prop_state(&ps, i, state_of, ctx, &st, &se))
                continue;
            if ((p = span(&ps, rd32(st + 4 * t), &end)) != NULL)
                walk_depth(p, end, x0, y0, hide, &b);
            if (tints && (p = span(&ps, rd32(st + 400 + 4 * t), &end)) != NULL)
                tint(p, end, x0, y0, &b);
        }
        if (tints && ls.size && (p = span(&ls, rd32(layr + 412 + 4 * t), &end)) != NULL)
            tint(p, end, x0, y0, &b);
        if (ls.size && (p = span(&ls, rd32(layr + 12 + 4 * t), &end)) != NULL) {
            walk_depth(p, end, x0, y0, show, &b);
        } else {
            for (y = y0; y < y0 + TILE_H; y++)
                for (x = x0; x < x0 + TILE_W; x++)
                    if (z[y * W + x] != DEPTH_NONE)
                        lay(&screen[y * W + x], chars[y * W + x]);
        }
        /* The tile's depths are cleared for the next frame. */
        for (y = y0; y < y0 + TILE_H; y++)
            for (x = x0; x < x0 + TILE_W; x++)
                z[y * W + x] = DEPTH_NONE;
    }
}
