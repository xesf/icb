/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * debug.c
 *
 * See debug.h.
 */
#include "debug.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "session.h"

#define W 640
#define H 480

#define WALL    0xFFFF5040u
#define MOVING  0xFFFFB020u   /* a prop's */
#define SPECIAL 0xFFC070FFu   /* for the player only, and those that push */
#define STAIRS  0xFF40D0FFu
#define FLOOR   0xFF50E070u
#define PLAYER  0xFFFFFF60u
#define PERSON  0xFF60C8FFu
#define THING   0xFFFFFFFFu
#define PANEL   0xFFD8E0E8u

/* Our own letters: 5 columns of 7 bits, the lowest at the top; space to _. */
static const uint8_t glyph[64][5] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x5F, 0x00, 0x00 }, { 0x00, 0x07, 0x00, 0x07, 0x00 },
    { 0x14, 0x7F, 0x14, 0x7F, 0x14 }, { 0x24, 0x2A, 0x7F, 0x2A, 0x12 }, { 0x23, 0x13, 0x08, 0x64, 0x62 },
    { 0x36, 0x49, 0x55, 0x22, 0x50 }, { 0x00, 0x05, 0x03, 0x00, 0x00 }, { 0x00, 0x1C, 0x22, 0x41, 0x00 },
    { 0x00, 0x41, 0x22, 0x1C, 0x00 }, { 0x14, 0x08, 0x3E, 0x08, 0x14 }, { 0x08, 0x08, 0x3E, 0x08, 0x08 },
    { 0x00, 0x50, 0x30, 0x00, 0x00 }, { 0x08, 0x08, 0x08, 0x08, 0x08 }, { 0x00, 0x60, 0x60, 0x00, 0x00 },
    { 0x20, 0x10, 0x08, 0x04, 0x02 }, { 0x3E, 0x51, 0x49, 0x45, 0x3E }, { 0x00, 0x42, 0x7F, 0x40, 0x00 },
    { 0x42, 0x61, 0x51, 0x49, 0x46 }, { 0x21, 0x41, 0x45, 0x4B, 0x31 }, { 0x18, 0x14, 0x12, 0x7F, 0x10 },
    { 0x27, 0x45, 0x45, 0x45, 0x39 }, { 0x3C, 0x4A, 0x49, 0x49, 0x30 }, { 0x01, 0x71, 0x09, 0x05, 0x03 },
    { 0x36, 0x49, 0x49, 0x49, 0x36 }, { 0x06, 0x49, 0x49, 0x29, 0x1E }, { 0x00, 0x36, 0x36, 0x00, 0x00 },
    { 0x00, 0x56, 0x36, 0x00, 0x00 }, { 0x08, 0x14, 0x22, 0x41, 0x00 }, { 0x14, 0x14, 0x14, 0x14, 0x14 },
    { 0x00, 0x41, 0x22, 0x14, 0x08 }, { 0x02, 0x01, 0x51, 0x09, 0x06 }, { 0x32, 0x49, 0x79, 0x41, 0x3E },
    { 0x7E, 0x11, 0x11, 0x11, 0x7E }, { 0x7F, 0x49, 0x49, 0x49, 0x36 }, { 0x3E, 0x41, 0x41, 0x41, 0x22 },
    { 0x7F, 0x41, 0x41, 0x22, 0x1C }, { 0x7F, 0x49, 0x49, 0x49, 0x41 }, { 0x7F, 0x09, 0x09, 0x09, 0x01 },
    { 0x3E, 0x41, 0x49, 0x49, 0x7A }, { 0x7F, 0x08, 0x08, 0x08, 0x7F }, { 0x00, 0x41, 0x7F, 0x41, 0x00 },
    { 0x20, 0x40, 0x41, 0x3F, 0x01 }, { 0x7F, 0x08, 0x14, 0x22, 0x41 }, { 0x7F, 0x40, 0x40, 0x40, 0x40 },
    { 0x7F, 0x02, 0x0C, 0x02, 0x7F }, { 0x7F, 0x04, 0x08, 0x10, 0x7F }, { 0x3E, 0x41, 0x41, 0x41, 0x3E },
    { 0x7F, 0x09, 0x09, 0x09, 0x06 }, { 0x3E, 0x41, 0x51, 0x21, 0x5E }, { 0x7F, 0x09, 0x19, 0x29, 0x46 },
    { 0x46, 0x49, 0x49, 0x49, 0x31 }, { 0x01, 0x01, 0x7F, 0x01, 0x01 }, { 0x3F, 0x40, 0x40, 0x40, 0x3F },
    { 0x1F, 0x20, 0x40, 0x20, 0x1F }, { 0x3F, 0x40, 0x38, 0x40, 0x3F }, { 0x63, 0x14, 0x08, 0x14, 0x63 },
    { 0x07, 0x08, 0x70, 0x08, 0x07 }, { 0x61, 0x51, 0x49, 0x45, 0x43 }, { 0x00, 0x7F, 0x41, 0x41, 0x00 },
    { 0x02, 0x04, 0x08, 0x10, 0x20 }, { 0x00, 0x41, 0x41, 0x7F, 0x00 }, { 0x04, 0x02, 0x01, 0x02, 0x04 },
    { 0x40, 0x40, 0x40, 0x40, 0x40 }
};

static void dot(uint32_t *px, int x, int y, uint32_t c)
{
    if (x >= 0 && x < W && y >= 0 && y < H)
        px[y * W + x] = c;
}

static void dim(uint32_t *px, int x0, int y0, int x1, int y1)
{
    int x, y;

    for (y = y0 < 0 ? 0 : y0; y < y1 && y < H; y++)
        for (x = x0 < 0 ? 0 : x0; x < x1 && x < W; x++)
            px[y * W + x] = 0xFF000000u | (px[y * W + x] >> 2 & 0x3F3F3F);
}

/* On a darker ground, whole on the screen where it can be. */
static void text(uint32_t *px, int x, int y, uint32_t colour, const char *t)
{
    int w = 6 * (int)strlen(t), i, k;

    x = x + w > W - 2 ? W - 2 - w : x;
    x = x < 2 ? 2 : x;
    y = y > H - 10 ? H - 10 : y < 2 ? 2 : y;
    dim(px, x - 2, y - 2, x + w + 1, y + 9);
    for (; *t; t++, x += 6) {
        int c = *t >= 'a' && *t <= 'z' ? *t - 32 : *t;

        if (c < 32 || c > 95)
            c = '?';
        for (i = 0; i < 5; i++)
            for (k = 0; k < 7; k++)
                if (glyph[c - 32][i] >> k & 1)
                    dot(px, x + i, y + k, colour);
    }
}

/* A place on the screen; 0 when it is behind the camera or far off. */
static int spot(const Session *s, float x, float y, float z, int *sx, int *sy)
{
    float at[3], film[3];

    at[0] = x, at[1] = y, at[2] = z;
    camera_world_to_film(&s->cameras.set, at, film);
    if (film[2] > -20.0f || fabsf(film[0]) > 2000.0f || fabsf(film[1]) > 2000.0f)
        return 0;
    *sx = (int)film[0] + W / 2;
    *sy = H / 2 - (int)film[1];
    return 1;
}

static void stroke(uint32_t *px, int x0, int y0, int x1, int y1, uint32_t c)
{
    int n = abs(x1 - x0) > abs(y1 - y0) ? abs(x1 - x0) : abs(y1 - y0), i;

    for (i = 0; i <= n; i++) {
        int x = n ? x0 + (x1 - x0) * i / n : x0, y = n ? y0 + (y1 - y0) * i / n : y0;

        dot(px, x, y, c);
        dot(px, x, y + 1, c);
    }
}

/* In pieces, so that one that passes the camera shows as far as it can. */
static void line(const Session *s, uint32_t *px, float x0, float y0, float z0, float x1, float y1, float z1,
                 uint32_t c)
{
    int n = (int)(hypotf(x1 - x0, z1 - z0) / 40.0f) + 1, i, ax = 0, ay = 0, bx, by, was = 0, is;

    for (i = 0; i <= n; i++, ax = bx, ay = by, was = is) {
        float t = (float)i / (float)n;

        bx = by = 0;
        is = spot(s, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, z0 + (z1 - z0) * t, &bx, &by);
        if (was && is)
            stroke(px, ax, ay, bx, by, c);
    }
}

/* The height that is looked at: the player's floor. */
static float level(const Session *s)
{
    const Mega *m = s->player_id >= 0 ? s->logic[s->player_id].mega : NULL;

    return m ? floors_height_level(&s->floors, m->y) : 0.0f;
}

static void wall(const Session *s, uint32_t *px, uint32_t id, float y, uint32_t colour)
{
    BarrierLine b;

    if (!barriers_get_line(&s->barriers, id, &b) || fabsf(b.bottom - y) > 100.0f)
        return;
    if (b.type >= 6 && colour == WALL)
        colour = SPECIAL;
    line(s, px, b.x1, b.bottom, b.z1, b.x2, b.bottom, b.z2, colour);
}

static void draw_walls(const Session *s, uint32_t *px)
{
    static uint8_t moves[BARRIER_TABLE_MAX * 8];
    const Barriers *b = &s->barriers;
    float y = level(s);
    uint32_t ids[512], i, n;

    memset(moves, 0, sizeof(moves));
    for (i = 0; i < b->table_used; i++)
        if (b->table[i] < sizeof(moves))
            moves[b->table[i]] = 1;
    for (i = 0; i < b->data_count; i++)
        if (i >= sizeof(moves) || !moves[i])
            wall(s, px, i, y, WALL);
    for (i = 0; i < b->slice_count; i++)
        if (y + 1.0f >= b->slice_bottom[i] && y <= b->slice_top[i])
            for (n = barriers_add_props(b, i, s->prop_state, ids, 0, 512); n > 0; n--)
                wall(s, px, ids[n - 1], y, MOVING);
    for (i = 0; i < s->stairs.count; i++) {
        const Stair *t = &s->stairs.s[i];
        int x, z;

        if (!t->live || t->y != y)
            continue;
        line(s, px, t->x1, t->y, t->z1, t->x2, t->y, t->z2, STAIRS);
        if (spot(s, t->x, t->y, t->z, &x, &z))
            text(px, x + 4, z - 4, STAIRS, t->is_stair ? "stairs" : "ladder");
    }
}

static void draw_floors(const Session *s, uint32_t *px)
{
    float y = level(s);
    uint32_t i;

    for (i = 0; i < s->floors.count; i++) {
        FloorRect f = floors_rect(&s->floors, i);
        const char *name = linked_name(&s->floors.file, i);
        int x, z;

        if (fabsf(f.y - y) > 1.0f)
            continue;
        line(s, px, f.x1, f.y, f.z1, f.x2, f.y, f.z1, FLOOR);
        line(s, px, f.x2, f.y, f.z1, f.x2, f.y, f.z2, FLOOR);
        line(s, px, f.x2, f.y, f.z2, f.x1, f.y, f.z2, FLOOR);
        line(s, px, f.x1, f.y, f.z2, f.x1, f.y, f.z1, FLOOR);
        if (name != NULL && spot(s, (f.x1 + f.x2) / 2, f.y, (f.z1 + f.z2) / 2, &x, &z) && x > 0 && x < W && z > 0 &&
            z < H)
            text(px, x - 3 * (int)strlen(name), z, FLOOR, name);
    }
}

static void ring(const Session *s, uint32_t *px, float x, float y, float z, float r, uint32_t c)
{
    int i;

    for (i = 0; i < 24; i++) {
        float a = (float)i * 0.2617994f, b = a + 0.2617994f;

        line(s, px, x + r * sinf(a), y, z + r * cosf(a), x + r * sinf(b), y, z + r * cosf(b), c);
    }
}

/* Names of what is far away would only cover those near. */
static int is_near(const Session *s, float x, float y, float z)
{
    const Mega *m = s->player_id >= 0 ? s->logic[s->player_id].mega : NULL;

    return m == NULL || (fabsf(y - m->y) < 300.0f && hypotf(x - m->x, z - m->z) < 1200.0f);
}

static void draw_objects(const Session *s, uint32_t *px)
{
    uint32_t i;
    int x, y;

    for (i = 0; i < s->count; i++) {
        const ObjectLogic *L = &s->logic[i];
        const Mega *m = L->mega;
        const char *name = object_name(&s->obj[i]);

        if (m != NULL) {
            uint32_t c = (int32_t)i == s->player_id ? PLAYER : PERSON;
            float a = L->pan * 6.2831853f;

            if (!m->visible || !is_near(s, m->x, m->y, m->z) || !spot(s, m->x, m->y, m->z, &x, &y) || x < 0 || x >= W || y < 0 || y >= H + 60)
                continue;
            ring(s, px, m->x, m->y, m->z, 20.0f, c);
            line(s, px, m->x, m->y, m->z, m->x + 60.0f * sinf(a), m->y, m->z + 60.0f * cosf(a), c);
            if (m->path.at < m->path.count && m->path.count <= ROUTE_POINTS && !m->path.done && m->path.state) {
                float px0 = m->x, pz0 = m->z;
                uint32_t k;

                for (k = m->path.at; k < m->path.count; k++) {
                    line(s, px, px0, m->y, pz0, m->path.point[k][0], m->y, m->path.point[k][1], c);
                    px0 = m->path.point[k][0], pz0 = m->path.point[k][1];
                }
            }
            text(px, x + 8, y + 6, c, name);
        } else if (L->interact && L->position_set && is_near(s, L->prop_x, L->prop_y, L->prop_z) &&
                   spot(s, L->prop_x, L->prop_y, L->prop_z, &x, &y) && x >= 0 &&
                   x < W && y >= 0 && y < H) {
            uint32_t c = s->player.has_target && s->player.target == (int32_t)i ? PLAYER : THING;

            stroke(px, x - 4, y, x + 4, y, c);
            stroke(px, x, y - 4, x, y + 4, c);
            text(px, x + 8, y - 3, c, name);
        }
    }
}

static void row(uint32_t *px, int *y, const char *form, ...)
{
    char line_[100];
    va_list v;

    va_start(v, form);
    vsnprintf(line_, sizeof(line_), form, v);
    va_end(v);
    text(px, 6, *y, PANEL, line_);
    *y += 11;
}

/* The last two parts of a path. */
static const char *tail(const char *path)
{
    const char *p = path + strlen(path);
    int parts = 0;

    while (p > path && (p[-1] != '/' || ++parts < 2))
        p--;
    return p;
}

static void draw_state(const Session *s, uint32_t *px)
{
    const ObjectLogic *L = s->player_id >= 0 ? &s->logic[s->player_id] : NULL;
    const Mega *m = L ? L->mega : NULL;
    int y = 6;
    int32_t floor;

    row(px, &y, "session %s  %u objects", tail(s->dir), (unsigned)s->count);
    row(px, &y, "camera  %s", s->cameras.set.loaded ? tail(s->cameras.set.path) : "none");
    if (m == NULL)
        return;
    floor = floors_find(&s->floors, m->x, m->z, m->y, 0);
    row(px, &y, "player  %s  %.0f %.0f %.0f  pan %.3f", object_name(&s->obj[s->player_id]), m->x, m->y, m->z, L->pan);
    row(px, &y, "floor   %s", floor >= 0 ? linked_name(&s->floors.file, (uint32_t)floor) : "none");
    row(px, &y, "state   %d  frame %u", (int)s->player.state, (unsigned)L->anim_step);
    row(px, &y, "target  %s", s->player.has_target ? object_name(&s->obj[s->player.target]) : "none");
    row(px, &y, "walls   %u near, %u of props", (unsigned)m->route.count, (unsigned)m->route.anim_count);
}

void debug_draw(const Session *s, uint32_t *screen, unsigned views)
{
    if (s->game == NULL || !s->cameras.set.loaded)
        return;
    if (views & DEBUG_FLOORS)
        draw_floors(s, screen);
    if (views & DEBUG_WALLS)
        draw_walls(s, screen);
    if (views & DEBUG_OBJECTS)
        draw_objects(s, screen);
    if (views & DEBUG_STATE)
        draw_state(s, screen);
}
