/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Characters: a hand-made .rab of three frames (all bones, only some
 * bones, then differences of 5 bits an angle), the filler on a small
 * triangle, and a camera's lamps with a shade. */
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

int main(void)
{
    test_rab();
    test_raster();
    test_lights();
    if (failures)
        printf("%d failures\n", failures);
    return failures != 0;
}
