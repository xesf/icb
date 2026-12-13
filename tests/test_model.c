/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Characters: a hand-made .rab of three frames (all bones, only some
 * bones, then differences of 5 bits an angle), and the fillers on a
 * small plain and textured triangle. */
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

int main(void)
{
    test_rab();
    test_raster();
    if (failures)
        printf("%d failures\n", failures);
    return failures != 0;
}
