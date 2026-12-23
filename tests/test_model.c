/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Characters: a hand-made .rab of three frames (all bones, only some
 * bones, then differences of 5 bits an angle), the filler on a small
 * triangle, a camera's lamps with a shade, and the depth layers. */
#include "../src/gfx/depth.h"
#include "../src/gfx/lights.h"
#include "../src/gfx/model.h"
#include "../src/gfx/raster.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static uint8_t rab[256];

static void w16(uint8_t *b, uint32_t at, uint32_t v) { b[at] = (uint8_t)v, b[at + 1] = (uint8_t)(v >> 8); }
static void w32(uint8_t *b, uint32_t at, uint32_t v) { w16(b, at, v & 0xffff), w16(b, at + 2, v >> 16); }

static uint32_t pack(uint32_t x, uint32_t y, uint32_t z) { return x << 20 | y << 10 | z; }

static void test_rab(void)
{
    RabFrame f;
    uint32_t at = 28;

    memcpy(rab, "RAB", 4);
    w32(rab, 4, 7);
    w16(rab, 8, 3);
    rab[10] = 2;
    /* Frame 0: both bones. */
    w32(rab, 16, at);
    w16(rab, at, 10), w16(rab, at + 2, (uint16_t)-20), w16(rab, at + 4, 30), w16(rab, at + 6, 2);
    rab[at + 8] = 68, rab[at + 9] = 2;
    w32(rab, at + 10, pack(1, 2, 3));
    w32(rab, at + 14, pack(1023, 0, 512));
    at += 18;
    /* Frame 1: bone 1 only; bone 0 becomes 0. */
    w32(rab, 20, at);
    rab[at + 8] = 4, rab[at + 9] = 1;
    rab[at + 10] = 1;
    w32(rab, at + 11, pack(5, 6, 7));
    at += 15;
    /* Frame 2: bone 1 moves by (+1, -16, +15) from frame 1, 5 bits an
     * angle with a bias of 16, the bone's number before each. */
    w32(rab, 24, at);
    rab[at + 8] = 0x82, rab[at + 9] = 1;
    rab[at + 10] = 1;
    w16(rab, at + 11, 17u << 10 | 0u << 5 | 31u);

    CHECK(rab_frames(rab, sizeof(rab)) == 3);
    CHECK(rab_frame(rab, sizeof(rab), 0, &f));
    CHECK(f.x == 10 && f.y == -20 && f.z == 30 && f.parent == 2);
    CHECK(f.rot[0] == pack(1, 2, 3) && f.rot[1] == pack(1023, 0, 512));
    CHECK(rab_frame(rab, sizeof(rab), 1, &f));
    CHECK(f.rot[0] == 0 && f.rot[1] == pack(5, 6, 7));
    CHECK(rab_frame(rab, sizeof(rab), 2, &f));
    CHECK(f.rot[0] == 0 && f.rot[1] == pack(6, 1014, 22));
    CHECK(!rab_frame(rab, sizeof(rab), 3, &f));
}

/* El Dorado's schema 8: eight bytes more at the start of a frame. */
static void test_rab_ed(void)
{
    static uint8_t b[64];
    RabFrame f;

    memcpy(b, "RAB", 4);
    w32(b, 4, 8);
    w16(b, 8, 1);
    b[10] = 1;
    w32(b, 16, 20);
    w16(b, 24, 100), w16(b, 26, (uint16_t)-3);
    w16(b, 28, 7), w16(b, 34, 1);
    b[36] = 68, b[37] = 1;
    w32(b, 38, pack(4, 5, 6));
    CHECK(rab_frames(b, sizeof(b)) == 1);
    CHECK(rab_frame(b, sizeof(b), 0, &f));
    CHECK(f.middle == 100 && f.squash == -3 && f.x == 7 && f.parent == 1 && f.rot[0] == pack(4, 5, 6));
}

/* A schema 11 mesh of one lit triangle, seen from the front, then from
 * behind: only the type for both sides is drawn then. */
static void test_both_sides(void)
{
    static uint8_t m[400];
    static PrimList l;
    static const float pos[3] = { 0, 0, 0 };
    BoneTurn turn[MODEL_TURNS] = { { 0, 0, { 0 }, { 0 } } };
    Projection p = { { 4096, 0, 0, 0, 4096, 0, 0, 0, 4096 }, { 0, 0, 1000 }, 500 };
    Lights lights;
    ActorPlace a;
    RabFrame f;
    Rap r;
    int type, back;

    memset(&lights, 0, sizeof(lights));
    memset(&f, 0, sizeof(f));
    memcpy(m, "RAP", 4);
    w32(m, 4, 11);
    w32(m, 24, 3);
    w32(m, 116, 200), w32(m, 120, 200), w32(m, 192, 300), w32(m, 196, 320);
    w16(m, 200, 0), w16(m, 202, 0), w16(m, 206, 0);
    w16(m, 208, 100), w16(m, 210, 0), w16(m, 214, 1);
    w16(m, 216, 0), w16(m, 218, 100), w16(m, 222, 2);
    w32(m, 240 + 4, 0u << 16), w32(m, 240 + 8, 1u << 16), w32(m, 240 + 12, 2u << 16);
    model_place(&a, pos, 0, 0, 0);
    for (type = 5; type <= 13; type += 8) {
        memset(m + 36, 0, 64);
        w32(m, 36 + 4 * (uint32_t)type, 1);
        w32(m, 124 + 4 * (uint32_t)type, 240);
        for (back = 0; back < 2; back++) {
            w32(m, 240 + 8, (back ? 2u : 1u) << 16), w32(m, 240 + 12, (back ? 1u : 2u) << 16);
            l.count = 0;
            CHECK(rap_read(&r, m, sizeof(m)));
            model_draw(&l, &r, NULL, &f, turn, &a, &p, &lights, NULL, 0);
            CHECK(l.count == (uint32_t)(type == 13 || !back));
        }
    }
}

static uint32_t px[16 * 16];
static uint16_t depth[16 * 16];

static void test_raster(void)
{
    RasterTarget t = { px, depth, 16, 16 };
    RasterVertex v[3] = {
        { 2 << 16, 2 << 16, 0, 0, 0x804020 },
        { 12 << 16, 2 << 16, 0, 0, 0x804020 },
        { 2 << 16, 12 << 16, 0, 0, 0x804020 },
    };
    int x, y, inside = 0;

    raster_gouraud(&t, v, 3, 77);
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++)
            if (px[16 * y + x] != 0) {
                inside++;
                CHECK((px[16 * y + x] & 0xffffff) == 0x804020);
                CHECK(depth[16 * y + x] == 77);
            }
    /* The top-left rule: 10 + 9 + ... + 1 pixels. */
    CHECK(inside == 55);
    CHECK(px[16 * 2 + 2] != 0 && px[16 * 12 + 2] == 0 && px[16 * 2 + 12] == 0);
}

/* One point lamp of one state at (0, 100, 0), white (2048 = half), with
 * no fade: a point under it at the origin is lit from straight above
 * (the light travels down -y), and a shade, a square of side 20 at y =
 * 50, blocks it. */
static uint8_t rlp[512];

/* The flat filler: one colour with its top byte, drawn one way round
 * only (the shadow's emitter turns its triangles that way). */
static void test_flat(void)
{
    RasterTarget t = { px, depth, 16, 16 };
    RasterVertex v[3] = {
        { 2 << 16, 2 << 16, 0, 0, 0x80808080u },
        { 12 << 16, 2 << 16, 0, 0, 0 },
        { 2 << 16, 12 << 16, 0, 0, 0 },
    };
    RasterVertex w[3];
    int k, inside = 0;

    memset(px, 0, sizeof(px));
    raster_flat(&t, v, 3, 9);
    for (k = 0; k < 16 * 16; k++)
        if (px[k] != 0) {
            inside++;
            CHECK(px[k] == 0x80808080u && depth[k] == 9);
        }
    CHECK(inside == 55);
    /* The other way round: nothing. */
    w[0] = v[0], w[1] = v[2], w[2] = v[1];
    memset(px, 0, sizeof(px));
    raster_flat(&t, w, 3, 9);
    for (k = 0, inside = 0; k < 16 * 16; k++)
        inside += px[k] != 0;
    CHECK(inside == 0);
    /* The Gouraud filler keeps the first corner's top byte. */
    v[0].colour = 0x40202020u, v[1].colour = v[2].colour = 0x00202020u;
    memset(px, 0, sizeof(px));
    raster_gouraud(&t, v, 3, 9);
    for (k = 0, inside = 0; k < 16 * 16; k++)
        if (px[k] != 0) {
            inside++;
            CHECK(px[k] >> 24 == 0x40);
        }
    CHECK(inside > 0);
}

/* The gun's effects in front of a camera looking down z, 1000 away. */
static void test_effects(void)
{
    static PrimList l;
    ActorPlace a;
    Projection p;
    const int16_t at[3] = { 0, 0, 0 };
    int k;

    memset(&a, 0, sizeof(a));
    memset(&p, 0, sizeof(p));
    a.m[0] = a.m[4] = a.m[8] = 4096;
    p.m[0] = p.m[4] = p.m[8] = 4096;
    p.t[2] = 1000;
    p.focal = 100;
    l.count = 0;
    model_flash(&l, &a, &p, at);
    CHECK(l.count == 6);
    for (k = 0; k < 6; k++)
        CHECK(l.prim[k].v[0].colour == 0x40c08020u && l.prim[k].v[1].colour == 0x40201008u &&
              l.prim[k].bucket == 1000 / 4 + 5 && l.prim[k].z == 250 >> 2 && !l.prim[k].cull);
    l.count = 0;
    model_case(&l, &a, &p, at, 200);
    CHECK(l.count == 12);
    /* The near end (z 0) at 199, the far end (z 4) at 78; the bucket
     * is the last corner's, 1004 / 4 + 5. */
    CHECK(l.prim[0].v[0].colour == 0xc7c7c7u && l.prim[0].cull && l.prim[0].part == 0 && l.prim[1].part == 1);
    CHECK(l.prim[10].v[0].colour == 0x4e4e4eu && l.prim[0].bucket == 1004 / 4 + 5);
    l.count = 0;
}

static void test_lights(void)
{
    CameraLights c;
    Lights l;
    int32_t at[3] = { 0, 0, 0 }, aside[3] = { 1000, 0, 0 }, lamp[3] = { 0, 100, 0 };
    uint16_t amb[3] = { 10, 20, 30 };
    uint8_t *L = rlp + 32, *s = L + 68, *sh = rlp + 160, *st = sh + 44;

    memcpy(rlp, "RLP", 4);
    w32(rlp, 4, 10);
    rlp[8] = 1, rlp[9] = 0;
    w16(rlp, 10, 28);
    w16(rlp, 12, 1), w16(rlp, 14, 2), w16(rlp, 16, 3);
    w32(rlp, 20, 32);
    w32(rlp, 28, 160);
    L[0] = 1, L[1] = 0;
    memcpy(L + 36, "not_a_prop", 11);
    w16(s, 0, 2048), w16(s, 2, 2048), w16(s, 4, 2048), w16(s, 6, 2048);
    w32(s, 12, 100);
    w16(s, 30, 128);
    w32(s, 40, 0x40000000), w32(s, 44, 0x40000000);

    CHECK(lights_read(&c, rlp, sizeof(rlp), NULL, NULL));
    CHECK(c.lamps == 1 && c.ambient[2] == 3);
    CHECK(lights_pick(&c, at, amb, &l) == (16 * (10 + 40) + 3 * 2048) / 2);
    CHECK(l.dir[0] == 0 && l.dir[1] == -4096 && l.dir[2] == 0);
    CHECK(l.colour[0] == 2048 && l.colour[3] == 2048 && l.colour[6] == 2048 && l.colour[1] == 0);
    CHECK(l.ambient[0] == 10 && l.ambient[2] == 30);

    /* The shade: plane y = 50 (normal up, d = 50 * 4096), edges at
     * x and z = +-10 (outside when n . p > d). */
    memcpy(sh, "shade_0", 8);
    w32(sh, 40, 1);
    w32(st, 0, 15);
    w16(st, 36, 4096), w32(st, 80, 10);
    w16(st, 44, (uint16_t)-4096), w32(st, 84, 10);
    w16(st, 52 + 4, 4096), w32(st, 88, 10);
    w16(st, 60 + 4, (uint16_t)-4096), w32(st, 92, 10);
    w16(st, 70, 4096), w32(st, 76, 50 * 4096);
    CHECK(lights_shade(st, at, lamp, 128) == 0);
    CHECK(lights_shade(st, aside, lamp, 128) == 128);
    rlp[9] = 1;
    CHECK(lights_read(&c, rlp, sizeof(rlp), NULL, NULL) && c.shades == 1);
    lights_pick(&c, at, amb, &l);
    /* Blocked, it still comes in, with no strength: as the third, as
     * only a stronger lamp moves up. */
    CHECK(l.dir[1] == 0 && l.dir[7] == -4096 && l.colour[2] == 0 && l.colour[0] == 0);
}

/* A "Layr" section with tile 0's depth tile (row 0: skip 2, then depths
 * 100 and 100, then skip 60; the other rows skip 64) and colour tile
 * (pixel 4 of row 0 at depth 100: halve, then add 1 to blue). */
static uint8_t layr[2048];
static uint32_t chars[640 * 480], scr[640 * 480];
static uint16_t zb[640 * 480];

static uint32_t no_state(void *ctx, const char *name)
{
    (void)ctx, (void)name;
    return 0;
}

static void test_depth(void)
{
    uint32_t at = 812, i;

    memcpy(layr, "Layr", 4);
    w32(layr, 12, at);
    layr[at] = 2, layr[at + 1] = 2;
    w16(layr, at + 2, 100), w16(layr, at + 4, 100);
    layr[at + 6] = 60, layr[at + 7] = 0;
    at += 8;
    for (i = 1; i < 48; i++, at += 2)
        layr[at] = 64, layr[at + 1] = 0;
    w32(layr, 412, at);
    layr[at] = 4, layr[at + 1] = 1;
    w16(layr, at + 2, 100);
    layr[at + 4] = 128, layr[at + 5] = 128, layr[at + 6] = 128;
    layr[at + 7] = 1, layr[at + 8] = 0, layr[at + 9] = 0;
    at += 10;
    layr[at] = 59, layr[at + 1] = 0;
    for (at += 2, i = 1; i < 48; i++, at += 2)
        layr[at] = 64, layr[at + 1] = 0;

    memset(zb, 0xff, sizeof(zb));
    for (i = 0; i < 640 * 480; i++)
        scr[i] = 0xff101010;
    zb[2] = 50, chars[2] = 0x00a0a0a0;             /* in front of the layer */
    zb[3] = 150, chars[3] = 0x00a0a0a0;            /* behind it */
    zb[4] = 150, chars[4] = 0x00808080;            /* behind the tint */
    zb[10] = 5000, chars[10] = 0x40010203;         /* no layer: added */
    zb[640 * 100 + 100] = 9, chars[640 * 100 + 100] = 0xc0303030;   /* no layer tile: averaged */
    depth_composite(NULL, 0, no_state, NULL, layr, sizeof(layr), chars, zb, scr, 1);
    CHECK(scr[2] == 0xffa0a0a0);
    CHECK(scr[3] == 0xff101010);
    CHECK(chars[4] == 0x00404041);
    CHECK(scr[10] == 0xff111213);
    CHECK(scr[640 * 100 + 100] == 0xff202020);
    CHECK(zb[2] == DEPTH_NONE && zb[640 * 100 + 100] == DEPTH_NONE);
}

/* A line, both ways, across the edge of the picture. */
static void lines(void)
{
    static uint32_t px[8 * 8];
    static uint16_t z[8 * 8];
    RasterTarget dst = { px, z, 8, 8 };
    RasterVertex a, b;
    int i, n = 0;

    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    a.x = 1 * 65536, a.y = 2 * 65536, a.colour = 0x800000;
    b.x = 5 * 65536, b.y = 4 * 65536, b.colour = 0x0000ff;
    raster_line(&dst, &a, &b, 7);
    CHECK(px[2 * 8 + 1] == 0x800000 && z[2 * 8 + 1] == 7);
    CHECK((px[4 * 8 + 5] & 0xff) >= 0xfc && (px[4 * 8 + 5] >> 16) <= 1);
    for (i = 0; i < 64; i++)
        n += z[i] == 7;
    CHECK(n == 5);
    a.x = -3 * 65536, a.y = 7 * 65536;
    b.x = 20 * 65536, b.y = -9 * 65536;
    raster_line(&dst, &a, &b, 9);   /* only what is inside */
    raster_line(&dst, &a, &a, 9);
}

/* What is off the screen is cut away before a triangle is filled. */
static void clipping(void)
{
    RasterVertex v[3], out[RASTER_CLIPPED];
    int k;

    memset(v, 0, sizeof(v));
    v[0].x = 10 * 65536, v[0].y = 10 * 65536;
    v[1].x = 30 * 65536, v[1].y = 10 * 65536;
    v[2].x = 10 * 65536, v[2].y = 30 * 65536;
    CHECK(raster_clip(v, 100, 100, 0, out) == 3 && memcmp(out, v, sizeof(v)) == 0);
    v[1] = out[2], v[2] = out[1];
    CHECK(raster_clip(v, 100, 100, 0, out) == 0);   /* faces away */
    v[0].x = -10 * 65536, v[0].y = 10 * 65536, v[0].colour = 0x000040, v[0].u = 0;
    v[1].x = 10 * 65536, v[1].y = 10 * 65536, v[1].colour = 0x0000c0, v[1].u = 65536;
    v[2].x = 10 * 65536, v[2].y = 30 * 65536, v[2].colour = 0x0000c0, v[2].u = 65536;
    CHECK(raster_clip(v, 100, 100, 0, out) == 4);
    CHECK(out[0].x == 0 && out[0].y == 10 * 65536 && out[0].u == 32768 && out[0].colour == 0x40);
    CHECK(out[3].x == 0 && out[3].y == 20 * 65536 && out[3].colour == 0xc0);
    CHECK(raster_clip(v, 100, 100, 1, out) == 4 && out[0].colour == 0x80 && out[3].colour == 0x80);
    /* Over all four sides. */
    v[0].x = -50 * 65536, v[0].y = -50 * 65536;
    v[1].x = 200 * 65536, v[1].y = -20 * 65536;
    v[2].x = 40 * 65536, v[2].y = 300 * 65536;
    k = raster_clip(v, 100, 100, 1, out);
    CHECK(k >= 3 && k <= RASTER_CLIPPED);
    while (k--)
        CHECK(out[k].x >= 0 && out[k].x <= 99 * 65536 && out[k].y >= 0 && out[k].y <= 99 * 65536);
    v[0].x = -90 * 65536, v[1].x = -10 * 65536, v[2].x = -40 * 65536;
    CHECK(raster_clip(v, 100, 100, 0, out) == 0);   /* all of it is off */
}

/* The buckets of a frame depend on the depths of the one before. */
static void coarse_buckets(void)
{
    static PrimList l;

    l.nearest = 500, l.farthest = 1399;
    prims_begin(&l, 1);
    CHECK(l.coarse == 0 && l.nearest == 20000 && l.farthest == 0);   /* 999 with the margin */
    prims_begin(&l, 1);
    CHECK(l.coarse == 0);   /* nothing was drawn */
    l.nearest = 500, l.farthest = 1400;
    prims_begin(&l, 1);
    CHECK(l.coarse == 1);
    l.nearest = 100, l.farthest = 8000;
    prims_begin(&l, 1);
    CHECK(l.coarse == 4);
    l.nearest = 100, l.farthest = 8000;
    prims_begin(&l, 0);
    CHECK(l.coarse == 0);
}

/* Altivo's texture has holes (gfxlib 0x10003b70). */
static void holes(void)
{
    static const uint8_t texel[4] = { 0, 1, 2, 1 };
    RasterTexture t;
    RasterVertex v[4];
    uint32_t px[4];
    uint16_t z[4];
    RasterTarget dst = { px, z, 4, 1 };
    int k;

    memset(&t, 0, sizeof(t));
    t.palette[0] = t.palette[2] = 0xfebabe;   /* 2 looks like the first */
    t.palette[1] = 0x808080;
    t.width = 4, t.height = 1, t.levels = 1, t.level[0] = texel, t.holes = 1;
    memset(v, 0, sizeof(v));
    v[1].x = v[2].x = v[1].u = v[2].u = 4 * 65536;
    v[2].y = v[3].y = v[2].v = v[3].v = 65536;
    for (k = 0; k < 4; k++)
        v[k].colour = 0x808080, px[k] = 7, z[k] = 9;
    raster_gouraud_textured(&dst, v, 4, &t, 5);
    CHECK(px[0] == 7 && z[0] == 9);                /* neither colour nor depth */
    CHECK(px[1] != 7 && z[1] == 5 && px[3] != 7);
    CHECK(px[2] == 7 && z[2] == 5);                /* the depth alone */
    t.holes = 0;
    raster_gouraud_textured(&dst, v, 4, &t, 5);
    CHECK(px[0] != 7 && z[0] == 5 && px[2] != 7);
}

int main(void)
{
    test_rab();
    test_rab_ed();
    test_both_sides();
    test_raster();
    test_flat();
    test_effects();
    test_lights();
    test_depth();
    lines();
    clipping();
    holes();
    coarse_buckets();
    if (failures)
        printf("%d failures\n", failures);
    return failures != 0;
}
