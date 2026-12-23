/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The fades and bars over the picture, and the weather in it. */
#include "../src/game/session.h"
#include "../src/game/weather.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static uint32_t px[640 * 480];
static Session s;
static GameState g;

static uint32_t faded(int mode, int alpha, uint32_t from)
{
    static const uint8_t c[3] = { 200, 100, 0 }, c2[3] = { 0, 0, 0 };
    Fade f;

    memset(&f, 0, sizeof(f));
    f.mode = mode;
    f.alpha = (uint8_t)alpha;
    memcpy(f.colour, c, 3);
    memcpy(f.colour2, c2, 3);
    px[0] = px[640 * 480 - 1] = 0xFF000000u | from;
    fade_draw(&f, px);
    CHECK(px[0] == px[640 * 480 - 1]);
    return px[0] & 0xFFFFFF;
}

int main(void)
{
    CameraSet *c = &s.cameras.set;
    Weather *w = &c->weather;
    Bars b;
    int i, n, lit = 0, flashes = 0;

    CHECK(faded(0, 255, 0x123456) == 0x123456);
    CHECK(faded(FADE_ADD, 0, 0x123456) == 0x123456);
    CHECK(faded(FADE_ADD, 128, 0x643264) == 0xC86464);        /* 100, 50 more */
    CHECK(faded(FADE_ADD, 128, 0xF0F0F0) == 0xFFFFF0);
    CHECK(faded(FADE_SUBTRACT, 128, 0x643264) == 0x000064);
    CHECK(faded(FADE_MIX, 255, 0xFFFFFF) == 0xC76300);        /* 255/256 of it */
    CHECK(faded(FADE_SOLID, 255, 0xFFFFFF) == 0xC86400);
    CHECK(faded(FADE_SOLID, 0, 0xFFFFFF) == 0x000000);

    /* A mission starts without what the last one left. */
    g.fade.mode = FADE_SUBTRACT;
    g.fade.alpha = 255;
    memset(&b, 0x7F, sizeof(b));
    overlay_clear(&g.fade, &b);
    CHECK(g.fade.mode == 0 && g.fade.alpha == 0 && b.top == 0 && b.bottom == 480 && b.alpha == 0);

    memset(&b, 0, sizeof(b));
    b.bottom = 480;
    memset(px, 0x55, sizeof(px));
    bars_draw(&b, px);
    CHECK(px[0] == 0x55555555u);
    b.top = 64;
    b.bottom = 416;
    bars_draw(&b, px);
    CHECK(px[64 * 640 - 1] == 0xFF000000u && px[64 * 640] == 0x55555555u);
    CHECK(px[416 * 640 - 1] == 0x55555555u && px[416 * 640] == 0xFF000000u && px[640 * 480 - 1] == 0xFF000000u);

    /* Snow stays in its box, and lightning comes and goes. */
    s.game = &g;
    c->loaded = 1;
    c->m[4] = -4096;
    c->focal = 2048;
    w->type = 2;
    w->count = 256;
    w->lightning = 1;
    for (n = 0; n < 2000; n++) {
        int was = g.fade.mode;

        weather_move(&s);
        flashes += !was && g.fade.mode == FADE_ADD;
        for (i = 0; i < 256; i++)
            if (w->x[i] < -320 || w->x[i] > 320 || w->y[i] < -240 || w->y[i] > 240 || w->z[i] < -256 || w->z[i] > 256)
                lit = -1;
    }
    CHECK(lit == 0 && flashes > 5 && flashes < 60);
    memset(px, 0, sizeof(px));
    weather_draw(c, px);
    for (i = 0; i < 640 * 480; i++)
        lit += px[i] != 0;
    CHECK(lit > 50 && lit <= 4 * 256);
    /* A camera change in a flash ends it. */
    g.fade.mode = FADE_ADD;
    g.fade.lightning = 1;
    w->flash = 0;
    w->lightning = 0;
    weather_move(&s);
    CHECK(g.fade.mode == 0);

    if (failures)
        return 1;
    printf("overlay: ok\n");
    return 0;
}
