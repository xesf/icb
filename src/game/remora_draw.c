/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * remora_draw.c
 *
 * The Remora's screen (ICB 0x4606c0). See remora.h and
 * docs/engine/remora.md. The functions' names are ours.
 */
#include "remora.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../core/hash.h"
#include "session.h"

#define W BITMAP_SCREEN_W
#define H BITMAP_SCREEN_H

/* The colours (0x4a59e0): three sets, which the attack button goes
 * through on the scanner. */
enum {
    C_LINES = 0,      /* and main headings */
    C_WARNING = 1, C_OPTION = 2, C_PARAGRAPH = 3,
    C_BACK = 4, C_GRID = 5, C_BORDER = 6, C_FLOOR = 7, C_WALL = 8,
    C_SWEEP = 9, C_SWEEP_END = 10,
    C_ENEMY = 11, C_DEAD_ENEMY = 12, C_PERSON = 13, C_DEAD_PERSON = 14,
    C_MINE = 15, C_MINE_LIT = 16, C_PLAYER = 17,
    C_OPEN = 18,      /* and the walls of props */
    C_SHUT = 19, C_PROGRESS_END = 20, C_PROGRESS = 21, C_LOCKED = 22, C_UNLOCKED = 23, C_WALL_LOCATOR = 24,
    COLOURS = 25
};

static const uint32_t colours[3][COLOURS] = {
    { 0x00B4F1, 0xFFFFFF, 0x00DDA0, 0x008CC8, 0x000323, 0x1E3C78, 0x000323, 0x023780, 0x3250FF,
      0x0014B4, 0x000000, 0xE12205, 0xA00A00, 0x0218C8, 0x010A8C, 0x26FF00, 0xFF1414, 0xFFFFFF,
      0x26FF00, 0xFF7D00, 0xFFFFFF, 0x0F32C8, 0xFF1E1E, 0x078D17, 0x005ADC },
    { 0x00F1B4, 0xFFFFFF, 0x00A0DD, 0x00C88C, 0x00230A, 0x00DC50, 0x00230A, 0x004B0F, 0x00DC50,
      0x28FF64, 0x001400, 0xFF2205, 0xAA0A00, 0x05E122, 0x05A00A, 0xEE9C00, 0xFF1414, 0xFFFFFF,
      0xEE9C00, 0xEE0400, 0xFFFFFF, 0x05C832, 0xFF1E1E, 0x07EB17, 0x00E65A },
    { 0xF7EC17, 0xFC150A, 0xEBA521, 0xE9EE1E, 0x552D00, 0xD89701, 0x552D00, 0x855401, 0xD89701,
      0xE0C87B, 0x231400, 0xFA8C0F, 0xB05E02, 0x18AF03, 0x0F6802, 0xF7EC17, 0xFF1414, 0xFFFFFF,
      0xC52F14, 0xEB2F14, 0xFFFFFF, 0xD88908, 0xFF1E1E, 0xF7EC17, 0xF7EC17 },
};

/* The map's area on the screen. */
#define LEFT   20
#define RIGHT  620
#define TOP    20
#define BOTTOM 460

typedef struct {
    const Hud      *h;
    const Session  *s;
    const Remora   *r;
    const uint32_t *c;       /* the colours */
    uint32_t       *screen;
    Bitmap          font;
    int             has_font;
    /* World to screen (0x939950..0x939964). */
    float cos, sin, sx, sy, x, z;
} Draw;

static uint32_t half(uint32_t a, uint32_t b)
{
    return 0xFF000000u | (((a & 0xFEFEFE) >> 1) + ((b & 0xFEFEFE) >> 1) + (a & b & 0x010101));
}

/* --- lines ----------------------------------------------------------- */

/* 0x43a680: half there, and not its first point. */
static void thin_line(uint32_t *screen, int x1, int y1, int x2, int y2, uint32_t c)
{
    int dx = x2 - x1, dy = y2 - y1, steep, major, minor, d, i, sx, sy, x, y;

    steep = (dx < 0 ? -dx : dx) < (dy < 0 ? -dy : dy);
    if (steep ? dy < 0 : dx < 0) {
        x = x1; x1 = x2; x2 = x;
        y = y1; y1 = y2; y2 = y;
        dx = -dx;
        dy = -dy;
    }
    sx = dx < 0 ? -1 : 1;
    sy = dy < 0 ? -1 : 1;
    major = steep ? dy : dx;
    minor = steep ? dx * sx : dy * sy;
    d = 2 * minor - major;
    for (i = 0, x = x1, y = y1; i < major; i++) {
        if (steep)
            y++;
        else
            x++;
        if (d > 0) {
            if (steep)
                x += sx;
            else
                y += sy;
            d += 2 * (minor - major);
        } else {
            d += 2 * minor;
        }
        if (x >= 0 && x < W && y >= 0 && y < H)
            screen[y * W + x] = half(screen[y * W + x], c);
    }
}

/* 0x4632c0: a glow of `wide` - 1 lines on both sides, each half as
 * bright as the one before. */
static void line(uint32_t *screen, int x1, int y1, int x2, int y2, uint32_t c, int wide)
{
    int i;

    thin_line(screen, x1, y1, x2, y2, c);
    for (i = 1; i < wide; i++) {
        c = (c >> 1) & 0x7F7F7F;
        thin_line(screen, x1 - i, y1 - i, x2 - i, y2 - i, c);
        thin_line(screen, x1 + i, y1 + i, x2 + i, y2 + i, c);
    }
}

/* 0x464440 */
static int outside(int x, int y)
{
    return (y < TOP ? 8 : y > BOTTOM ? 4 : 0) | (x > RIGHT ? 2 : x < LEFT ? 1 : 0);
}

/* 0x464170: cuts a line to the map's area; 0 if nothing is left. */
static int cut(int p[4])
{
    int a = outside(p[0], p[1]), b = outside(p[2], p[3]), tries;

    for (tries = 0; a | b; tries++) {
        int o = a ? a : b, x, y;
        double dx = p[2] - p[0], dy = p[3] - p[1];

        if ((a & b) || tries == 8)
            return 0;
        if (o & 12) {
            y = o & 8 ? TOP : BOTTOM;
            x = p[0] + (int)(dx * (y - p[1]) / dy);
        } else {
            x = o & 2 ? RIGHT : LEFT;
            y = p[1] + (int)(dy * (x - p[0]) / dx);
        }
        if (o == a) {
            p[0] = x;
            p[1] = y;
            a = outside(x, y);
        } else {
            p[2] = x;
            p[3] = y;
            b = outside(x, y);
        }
    }
    return 1;
}

/* --- triangles -------------------------------------------------------- */

typedef enum { SOLID, ADD, MIX } Fill;   /* the original's 255, below 0 and the rest */

typedef struct {
    int     x, y;
    uint32_t c;
} Corner;

typedef struct {
    int     used, x[2];
    uint8_t c[2][3];
} Span;

/* 0x463a60: a triangle shaded from its corners' colours. MIX is the
 * mean of the picture and the left edge's colour. */
static void triangle(uint32_t *screen, Corner a, Corner b, Corner c, Fill fill)
{
    static Span span[H];
    Corner p[3];
    int top = H, bottom = -1, i, k, y;

    p[0] = a;
    p[1] = b;
    p[2] = c;
    for (i = 0; i < 3; i++) {
        top = p[i].y < top ? p[i].y : top;
        bottom = p[i].y > bottom ? p[i].y : bottom;
    }
    top = top < 0 ? 0 : top;
    bottom = bottom >= H ? H - 1 : bottom;
    for (y = top; y <= bottom; y++)
        span[y].used = 0;
    for (i = 0; i < 3; i++) {
        const Corner *from = &p[i], *to = &p[(i + 1) % 3];
        int dy = to->y - from->y, down = dy > 0 ? 1 : -1, n = dy * down, part = n ? 0xFFFF / n : 0;
        int x = from->x * 256, dx = (part * (to->x - from->x)) >> 8, v[3], dv[3];

        for (k = 0; k < 3; k++) {
            int shift = 16 - 8 * k;

            v[k] = (int)((from->c >> shift & 0xFF) << 8);
            dv[k] = (part * ((int)(to->c >> shift & 0xFF) - (int)(from->c >> shift & 0xFF))) >> 8;
        }
        y = from->y;
        do {
            if (y > 0 && y < H) {   /* row 0 is never drawn */
                Span *q = &span[y];
                int at = x >> 8, side = 0;

                if (q->used) {
                    if (at <= q->x[0]) {   /* what was the left edge is the right one */
                        q->x[1] = q->x[0];
                        memcpy(q->c[1], q->c[0], 3);
                    } else {
                        side = 1;
                    }
                }
                q->x[side] = at;
                for (k = 0; k < 3; k++)
                    q->c[side][k] = (uint8_t)((v[k] < 0 ? 0 : v[k]) >> 8);
                if (!q->used) {
                    q->used = 1;
                    q->x[1] = at;
                }
            }
            x += dx;
            for (k = 0; k < 3; k++)
                v[k] = (v[k] < 0 ? 0 : v[k]) + dv[k];
            y += down;
        } while (--n > 0);
    }
    for (y = top; y <= bottom; y++) {
        const Span *q = &span[y];
        int wide = q->x[1] - q->x[0], v[3], dv[3], x;

        if (!q->used || wide <= 0)
            continue;
        for (k = 0; k < 3; k++) {
            v[k] = q->c[0][k] << 8;
            dv[k] = (0xFFFF / wide * (q->c[1][k] - q->c[0][k])) >> 8;
        }
        for (x = q->x[0]; x < q->x[1] && x < W; x++) {
            if (x >= 0) {
                uint32_t *to = &screen[y * W + x], out = 0;

                if (fill == MIX) {
                    out = half(*to, (uint32_t)q->c[0][0] << 16 | (uint32_t)q->c[0][1] << 8 | q->c[0][2]);
                } else {
                    for (k = 0; k < 3; k++) {
                        uint32_t one = (uint32_t)(v[k] < 0 ? 0 : v[k] >> 8 & 0xFF);

                        if (fill == ADD)
                            one += *to >> (16 - 8 * k) & 0xFF;
                        out = out << 8 | (one > 255 ? 255 : one);
                    }
                }
                *to = 0xFF000000u | out;
            }
            for (k = 0; k < 3; k++)
                v[k] += dv[k];
        }
    }
}

/* 0x4639a0: corners in the order of a Z. */
static void quad(uint32_t *screen, Corner a, Corner b, Corner c, Corner d, Fill fill)
{
    triangle(screen, a, b, c, fill);
    triangle(screen, b, c, d, fill);
}

static Corner corner(int x, int y, uint32_t c)
{
    Corner p;

    p.x = x;
    p.y = y;
    p.c = c;
    return p;
}

static void box(uint32_t *screen, int x0, int y0, int x1, int y1, uint32_t c, Fill fill)
{
    quad(screen, corner(x0, y0, c), corner(x1, y0, c), corner(x0, y1, c), corner(x1, y1, c), fill);
}

static void fill_rows(uint32_t *screen, int y0, int y1, uint32_t c)
{
    int i;

    for (i = y0 * W; i < y1 * W; i++)
        screen[i] = 0xFF000000u | c;
}

/* --- text and pictures ------------------------------------------------- */

static void text(const Draw *d, const char *s, int x, int y, TextAlign align, int width, const uint32_t *c)
{
    uint8_t rgb[3];
    TextBlock t;

    if (!d->has_font || *s == '\0')
        return;
    if (c) {
        rgb[0] = (uint8_t)(*c >> 16);
        rgb[1] = (uint8_t)(*c >> 8);
        rgb[2] = (uint8_t)*c;
    }
    text_make(&t, &d->font, s, width, 0, 0);
    text_place(&t, align, 0, &x, &y);
    text_draw(&t, &d->font, d->screen, x, y, align, c ? rgb : NULL, 0);
}

/* The colour that is not drawn: that of the icons. */
static uint32_t clear_colour(const Hud *h)
{
    Bitmap b;

    return hud_open_art(h, "inventory_icon\\pc\\transparent_ref.bitmap_pc", &b) ? bitmap_colour(&b, 0)
                                                                                : BITMAP_OPAQUE;
}

int remora_open_picture(const Hud *h, const char *name, Bitmap *b)
{
    char path[96];

    snprintf(path, sizeof(path), "remora\\pc\\%s.bitmap_pc", name);
    return hud_open_art(h, path, b);
}

static void picture(const Draw *d, const char *name, int x, int y)
{
    Bitmap b;

    if (remora_open_picture(d->h, name, &b))
        bitmap_draw(&b, 0, d->screen, x, y, W, H, clear_colour(d->h), 0);
}

/* --- the screen's furniture -------------------------------------------- */

/* 0x462150 */
static void grid(const Draw *d, int y0, int y1)
{
    int i;

    for (i = 36; i < H; i += 40)
        if (i >= y0 && i < y1)
            line(d->screen, 0, i, W, i, d->c[C_GRID], 1);
    for (i = 39; i < W; i += 40)
        line(d->screen, i, y0, i, y1, d->c[C_GRID], 1);
}

/* 0x461fc0: over what the scrolling text shows above and below. */
static void borders(const Draw *d)
{
    fill_rows(d->screen, 0, 116, d->c[C_BORDER]);
    fill_rows(d->screen, 357, H, d->c[C_BORDER]);
    grid(d, 0, 116);
    /* The original has rows from 356 here. */
    line(d->screen, 0, 356, W, 356, d->c[C_GRID], 1);
    grid(d, 357, H);
}

/* 0x461e90: the line under the heading. */
static void rule(const Draw *d)
{
    static const int16_t l[10][4] = {
        { 0, 111, 402, 111 },   { 402, 111, 452, 81 }, { 452, 81, 630, 81 },   { 0, 110, 402, 110 },
        { 402, 110, 452, 80 },  { 452, 80, 630, 80 },  { 401, 110, 451, 80 },  { 403, 110, 451, 80 },
        { 401, 110, 450, 80 },  { 452, 81, 401, 110 },
    };
    int i;

    for (i = 0; i < 10; i++)
        line(d->screen, l[i][0], l[i][1], l[i][2], l[i][3], d->c[C_LINES], 1);
}

/* 0x462ad0 */
static const uint32_t *style_colour(const Draw *d, uint8_t style)
{
    switch (style & 15) {
    case REMORA_HEADING: return &d->c[C_LINES];
    case REMORA_WARNING: return &d->c[C_WARNING];
    case REMORA_OPTION:  return &d->c[C_OPTION];
    default:             return &d->c[C_PARAGRAPH];
    }
}

/* 0x461b80 */
static void heading(const Draw *d)
{
    if (d->r->has_heading && d->r->rows)
        text(d, d->r->row[0].text, 130, 90, TEXT_LEFT_MIDDLE, REMORA_ROW_WIDTH, style_colour(d, d->r->row[0].style));
}

/* 0x45f7a0: the rows, and two more while they scroll. */
static void rows(const Draw *d)
{
    const Remora *r = d->r;
    int at = r->first - (r->scrolling == 2), n = REMORA_SHOWN + (r->scrolling ? 2 : 0), i;
    int top = REMORA_ROW_TOP - (r->scrolling == 2 ? r->row_height : 0) + r->scroll / 256;

    for (i = 0; i < n && at + i < r->rows; i++) {
        const RemoraRow *w = &r->row[at + i];
        int y = top + r->row_height * i;

        if (w->style & REMORA_PICTURE) {
            picture(d, r->picture, w->x + REMORA_ROW_LEFT, y - r->row_height * w->tab);
            while (i + 1 < n && at + i + 1 < r->rows && (r->row[at + i + 1].style & REMORA_PICTURE))
                i++;
        } else if (w->style && w->x) {
            text(d, w->text, REMORA_ROW_LEFT + 20 * w->tab, y, TEXT_CORNER, REMORA_ROW_WIDTH - 20 * w->tab,
                 style_colour(d, w->style));
        } else if (w->style) {
            text(d, w->text, 302, y, TEXT_TOP_MIDDLE, REMORA_ROW_WIDTH, style_colour(d, w->style));
        }
    }
}

/* 0x462a40: arrows while there is more, flashing. */
static void arrows(const Draw *d)
{
    if (!d->r->blink)
        return;
    if (d->r->first > 1)
        picture(d, "remora_more_up", 0, 0);
    if (d->r->rows > d->r->first + REMORA_SHOWN)
        picture(d, "remora_more_down", 0, 0);
}

/* A piece of the pulse or the signal, `glow` brighter than the screen. */
static uint32_t brighter(const Draw *d, float glow)
{
    int add = (int)(glow * 255.0f), k;
    uint32_t c = 0;

    for (k = 16; k >= 0; k -= 8) {
        int v = (int)(d->c[C_BACK] >> k & 0xFF) + add;

        c = c << 8 | (uint32_t)(v > 255 ? 255 : v);
    }
    return c;
}

/* 0x4621e0: the player's pulse, a beat for each three hits or so. */
static void pulse(const Draw *d)
{
    static const int8_t beat[13][2] = { { 0, 0 },   { 3, 0 },  { 6, 0 },   { 9, -5 }, { 12, -10 }, { 15, -5 }, { 18, 0 },
                                        { 21, 5 },  { 24, 10 }, { 27, 5 }, { 30, 0 }, { 33, 0 },   { 36, 0 } };
    int beats = (int)remora_beats(d->s), n = 13 * beats, left = 430 + (120 - 40 * beats) / 2, i;
    int phase = (int)(d->r->shown_phase % (uint32_t)n), at = phase;
    float glow[39], g = 0.7f;
    int x[39], y[39];

    memset(glow, 0, sizeof(glow));
    for (i = 0; i < n; i++) {
        x[i] = left + 40 * (i / 13) + beat[i % 13][0];
        y[i] = 105 + beat[i % 13][1];
        /* Fading behind the brightest; the original loses a step at the
         * wrap, so the piece ahead stays dark. */
        if (at >= 0)
            glow[at] = g;
        at = at < 0 ? n - 1 : at - 1;
        g -= 0.7f / (float)n;
    }
    for (i = 0; i < n - 2; i++)
        line(d->screen, x[i], y[i], x[i + 1], y[i + 1], i == phase ? 0xFFFFFF : brighter(d, glow[i]), i == phase ? 5 : 1);
}

/* 0x462510: the signal between two boxes, one way along each line. */
static void signal_lines(const Draw *d)
{
    static const int8_t to[9][2] = { { 0, 0 }, { 5, 0 }, { 10, 0 }, { 15, 0 }, { 20, 0 }, { 25, 0 }, { 25, 10 },
                                     { 30, 10 }, { 35, 10 } };
    static const int8_t back[9][2] = { { 0, 10 }, { 5, 10 }, { 10, 10 }, { 10, 20 }, { 15, 20 }, { 20, 20 },
                                       { 25, 20 }, { 30, 20 }, { 35, 20 } };
    static const int16_t boxes[14][4] = {
        { 435, 95, 455, 95 },   { 455, 95, 455, 110 },  { 435, 110, 455, 110 }, { 435, 110, 435, 95 },
        { 440, 95, 440, 93 },   { 440, 93, 450, 93 },   { 450, 93, 450, 95 },   { 440, 110, 440, 112 },
        { 440, 112, 450, 112 }, { 450, 112, 450, 110 }, { 491, 106, 531, 106 }, { 531, 106, 531, 121 },
        { 491, 121, 531, 121 }, { 491, 121, 491, 106 },
    };
    int phase = (int)(d->r->shown_phase % 9), a = phase, b = 8 - phase, i, next = (phase + 1) % 9;
    float glow_to[9], glow_back[9], g = 0.7f;
    uint32_t c = d->c[C_WARNING];

    for (i = 0; i < 9; i++) {
        glow_to[a] = g;
        glow_back[b] = g;
        g -= 0.077777773f;
        a = a ? a - 1 : 8;
        b = (b + 1) % 9;
    }
    for (i = 0; i < 8; i++) {
        int lit = i == phase;

        line(d->screen, to[i][0] + 455, to[i][1] + 98, to[i + 1][0] + 455, to[i + 1][1] + 98,
             lit ? c : brighter(d, glow_to[i]), lit ? 5 : 1);
        lit = i == 8 - phase;
        line(d->screen, back[i][0] + 455, back[i][1] + 98, back[i + 1][0] + 455, back[i + 1][1] + 98,
             lit ? c : brighter(d, glow_back[i]), lit ? 5 : 1);
    }
    for (i = 0; i < 14; i++)
        line(d->screen, boxes[i][0], boxes[i][1], boxes[i][2], boxes[i][3], c, 1);
    if (next == 8) {
        line(d->screen, 495, 110, 499, 114, c, 1);
        line(d->screen, 495, 118, 499, 114, c, 1);
    } else if (next == 2 || next == 3) {
        line(d->screen, 495, 114, 500, 110, c, 1);
        line(d->screen, 495, 114, 500, 118, c, 1);
    }
}

/* On the scanner whichever comes first, the line spoken or that a mail
 * waits, is yellow (0x4c2dc4). */
static const uint32_t yellow = 0xFFF564;

static int is_speaking(const Remora *r)
{
    return r->speech_cycles && r->speech[0];
}

/* 0x45fab0. The original draws the line before the case, which then
 * hides it; here it is drawn after. */
static void spoken_line(const Draw *d)
{
    if (is_speaking(d->r) && d->s->game->options.subtitles)
        text(d, d->r->speech, 320, 10, TEXT_TOP_MIDDLE, 340, d->r->shown_mode == REMORA_MOTION_SCAN ? &yellow : NULL);
}

/* 0x45f9e0 */
static void mail_waits(const Draw *d)
{
    const uint32_t *c = d->r->shown_mode == REMORA_MOTION_SCAN && !is_speaking(d->r) ? &yellow : NULL;
    const char *mail;

    if (d->s->game->mail[0] && d->r->blink && (mail = remora_text(d->s, hash_string("email_waiting"))) != NULL)
        text(d, mail, 400, 380, TEXT_CORNER, 340, c);
}

/* 0x461c30 */
static void progress(const Draw *d)
{
    const Remora *r = d->r;
    uint32_t from = d->c[C_PROGRESS], to = d->c[C_PROGRESS_END], end = 0;
    int x, k;

    if (r->progress == -1 || r->progress_end <= 0)
        return;
    x = 220 + 200 * r->progress / r->progress_end;
    for (k = 16; k >= 0; k -= 8) {
        int f = (int)(from >> k & 0xFF), t = (int)(to >> k & 0xFF);

        end = end << 8 | (uint32_t)((f + r->progress * (t - f) / r->progress_end) & 0xFF);
    }
    quad(d->screen, corner(220, 231, from), corner(x, 231, end), corner(220, 241, from), corner(x, 241, end), SOLID);
    for (k = 0; k < 2; k++) {
        int x0 = k ? 219 : 214, x1 = k ? 421 : 426, y0 = k ? 230 : 225, y1 = k ? 242 : 247;

        line(d->screen, x0, y0, x1, y0, d->c[C_LINES], 1);
        line(d->screen, x1, y0, x1, y1, d->c[C_LINES], 1);
        line(d->screen, x0, y1, x1, y1, d->c[C_LINES], 1);
        line(d->screen, x0, y0, x0, y1, d->c[C_LINES], 1);
    }
}

/* --- the map ------------------------------------------------------------ */

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void look_from(Draw *d, float x, float z, float turns, float sx, float sy)
{
    float a = 3.1415927f + 6.2831855f * turns;

    d->x = x;
    d->z = z;
    d->cos = (float)cos(a);
    d->sin = (float)sin(a);
    d->sx = sx;
    d->sy = sy;
}

static void to_screen(const Draw *d, float x, float z, int *px, int *py)
{
    float dx = x - d->x, dz = z - d->z;

    *px = (int)((dx * d->cos - dz * d->sin) * d->sx + 320.0f);
    *py = (int)((dx * d->sin + dz * d->cos) * d->sy + 240.0f);
}

static void wall(const Draw *d, uint32_t id, uint32_t c)
{
    Barrier b;
    int p[4];

    if (!barriers_get(&d->s->barriers, id, &b))
        return;
    to_screen(d, b.x1, b.z1, &p[0], &p[1]);
    to_screen(d, b.x2, b.z2, &p[2], &p[3]);
    if (cut(p))
        line(d->screen, p[0], p[1], p[2], p[3], c, 3);
}

/* 0x460ef0: the walls, from the line of sight map. One in several of its
 * squares is drawn in each, and is the brighter for it. */
static void walls(const Draw *d, uint32_t c)
{
    int i;

    for (i = 0; i < d->r->slices; i++) {
        uint32_t size = 0, cells, k, j;
        const uint8_t *p = linked_item(&d->s->los.file, (uint32_t)d->r->slice[i], &size);

        if (p == NULL || size < 32)
            continue;
        cells = rd32(p + 24);
        for (k = 0; k < cells && 36 + 4 * k <= size; k++) {
            uint32_t at = rd32(p + 32 + 4 * k), n, list;

            if (size < 8 || at > size - 8)
                continue;
            n = rd32(p + at);
            list = rd32(p + at + 4);
            for (j = 0; j < n && list <= size && 4 * j + 4 <= size - list; j++)
                wall(d, rd32(p + list + 4 * j), c);
        }
    }
}

/* 0x461170: the walls of props such as doors, as they stand now. The
 * original looks in the first 24 routing boxes of a slice only. */
static void prop_walls(const Draw *d, uint32_t c)
{
    const Barriers *b = &d->s->barriers;
    int i, j, k, n;

    for (i = 0; i < d->r->slices; i++) {
        int32_t slice = d->r->slice[i];

        if (slice >= ROUTE_SLICE_MAX || d->s->prop_state == NULL)
            continue;
        for (j = 0; j < 24; j++)
            for (k = 0; k < b->parent_prop_count[slice][j]; k++) {
                uint32_t id = b->parent_prop[slice][j][k], at;

                if (id >= BARRIER_PROP_MAX || id >= d->s->count)
                    continue;
                at = b->prop[id].table + b->prop[id].per_state * d->s->prop_state[id];
                for (n = 0; n < b->prop[id].per_state && at + (uint32_t)n < b->table_used; n++)
                    wall(d, b->table[at + (uint32_t)n], c);
            }
    }
}

/* 0x460b90 */
static void floors(const Draw *d)
{
    uint32_t i, c = d->c[C_FLOOR];

    for (i = 0; i < d->s->floors.count; i++) {
        FloorRect f = floors_rect(&d->s->floors, i);
        Corner p[4];
        int k;

        if (f.y < (float)d->r->bottom || f.y > (float)d->r->top)
            continue;
        for (k = 0; k < 4; k++) {
            to_screen(d, k & 1 ? f.x2 : f.x1, k & 2 ? f.z2 : f.z1, &p[k].x, &p[k].y);
            p[k].c = c;
        }
        quad(d->screen, p[0], p[1], p[2], p[3], MIX);
    }
}

static int on_map(int x0, int y0, int x1, int y1)
{
    return x0 >= LEFT && x1 <= RIGHT && y0 >= TOP && y1 <= BOTTOM;
}

/* 0x463640: a character is a disc of eight sides. */
static void disc(const Draw *d, int x, int y, uint32_t c)
{
    static const int8_t rim[9][2] = { { -3, -1 }, { -1, -3 }, { 1, -3 }, { 3, -1 }, { 3, 1 },
                                      { 1, 3 },   { -1, 3 },  { -3, 1 }, { -3, -1 } };
    int i;

    for (i = 0; i < 8; i++)
        triangle(d->screen, corner(x + rim[i][0], y + rim[i][1], c), corner(x + rim[i + 1][0], y + rim[i + 1][1], c),
                 corner(x, y, c), SOLID);
}

/* 0x461440 and, for the locator, 0x462f20: what moves, by its kind. */
static void marks(const Draw *d, int locator)
{
    const Session *s = d->s;
    const uint32_t *c = d->c;
    int lit = d->r->mine_lit;
    uint32_t i;

    for (i = 0; i < s->count; i++) {
        RemoraMark mark = remora_mark(s, i);
        float at[3];
        int x, y, in;

        if (mark == MARK_NONE || !remora_position(s, i, at))
            continue;
        if (locator ? (int32_t)at[1] != d->r->y : (int32_t)at[1] < d->r->bottom || (int32_t)at[1] > d->r->top)
            continue;
        to_screen(d, at[0], at[2], &x, &y);
        in = on_map(x - 3, y - 3, x + 3, y + 3);
        switch (mark) {
        case MARK_PLAYER:
            if (locator)
                triangle(d->screen, corner(x + 1, y - 3, c[C_PLAYER]), corner(x + 6, y + 3, c[C_PLAYER]),
                         corner(x - 1, y + 3, c[C_PLAYER]), SOLID);
            else if (on_map(x, y - 12, x - 6, y + 6) && x >= LEFT)
                triangle(d->screen, corner(x, y - 12, c[C_PLAYER]), corner(x - 6, y + 6, c[C_PLAYER]),
                         corner(x + 6, y + 6, c[C_PLAYER]), SOLID);
            break;
        case MARK_ENEMY:
        case MARK_DEAD_ENEMY:
            if (in)
                box(d->screen, x - 3, y - 3, x + 3, y + 3, c[mark == MARK_ENEMY ? C_ENEMY : C_DEAD_ENEMY], SOLID);
            break;
        case MARK_PERSON:
        case MARK_DEAD_PERSON:
            if (in)
                disc(d, x, y, c[mark == MARK_PERSON ? C_PERSON : C_DEAD_PERSON]);
            break;
        case MARK_MINE_SET:
            if (in)
                box(d->screen, x - 3, y - 3, x + 3, y + 3, c[lit ? C_MINE : C_MINE_LIT], SOLID);
            lit = !lit;
            break;
        case MARK_MINE:
            if (in)
                box(d->screen, x - 3, y - 3, x + 3, y + 3, c[C_MINE], SOLID);
            break;
        case MARK_DOOR_OPEN:
        case MARK_DOOR_SHUT:
            if (!locator)
                text(d, mark == MARK_DOOR_OPEN ? "O" : "X", x, y, TEXT_TOP_MIDDLE, 340,
                     &c[mark == MARK_DOOR_OPEN ? C_OPEN : C_SHUT]);
            break;
        default:
            break;
        }
    }
}

/* 0x4618b0: the scanner's hand, an eighth of a turn wide. */
static void sweep(const Draw *d)
{
    const double degree = 6.2831855 / 360.0;
    double a = d->r->sweep * degree, b = (d->r->sweep + 45) % 360 * degree;
    uint32_t c0 = d->c[C_SWEEP], c1 = d->c[C_SWEEP_END];

    quad(d->screen, corner(320, 240, c0), corner(320 + (int)(cos(b) * 480.0), 240 + (int)(sin(b) * 480.0), c0),
         corner(320 + (int)(cos(b) * 3.0), 240 + (int)(sin(b) * 3.0), c1),
         corner(320 + (int)(cos(a) * 480.0), 240 + (int)(sin(a) * 480.0), c1), ADD);
}

/* 0x461a90 */
static void axes(const Draw *d)
{
    uint32_t c = d->c[C_PLAYER];
    int i;

    line(d->screen, 320, 0, 320, 480, c, 1);
    line(d->screen, 0, 236, 640, 236, c, 1);
    for (i = 36; i <= 396; i += 40)
        line(d->screen, 320, i, 324, i, c, 1);
    for (i = -1; i <= 559; i += 40)
        line(d->screen, i, 236, i, 240, c, 1);
}

/* 0x461b60 and 0x461a20: 5000 short green lines. */
static void noise(const Draw *d)
{
    uint32_t seed = d->r->noise_seed;
    int i, k, v[3];

    for (i = 0; i < 5000; i++) {
        for (k = 0; k < 3; k++) {
            seed = seed * 214013u + 2531011u;   /* msvc_rand */
            v[k] = (int)(seed >> 16 & 0x7FFF);
        }
        v[0] %= 480;
        v[1] %= 640;
        v[2] = v[1] + v[2] % 40;
        for (; v[0] > 0 && v[1] < v[2] && v[1] < W; v[1]++)
            d->screen[v[0] * W + v[1]] = half(d->screen[v[0] * W + v[1]], 0x1EFF1E);
    }
}

/* 0x460a50: the map around the player. */
static void scanner(Draw *d)
{
    float scale = (float)d->r->zoom / 2048.0f;

    look_from(d, (float)d->r->x, (float)d->r->z, d->r->pan, scale, scale);
    walls(d, d->c[C_WALL]);
    prop_walls(d, d->c[C_OPEN]);
    floors(d);
    marks(d, 0);
    sweep(d);
    axes(d);
    if (d->r->shown_noise)
        noise(d);
}

/* 0x462c40: the twelve doors' numbers, by whether they are locked. */
static void door_numbers(const Draw *d)
{
    const Session *s = d->s;
    int i;

    for (i = 0; i < REMORA_DOORS; i++) {
        int32_t id = d->r->door[i], v;
        const ObjectLogic *L;
        char n[8];
        int x, y;

        if (id < 0 || (uint32_t)id >= s->count)
            continue;
        L = &s->logic[id];
        if (L->status == OBJ_STATUS_HELD || !L->position_set)
            continue;
        to_screen(d, L->prop_x, L->prop_z, &x, &y);
        if (x <= LEFT || x >= RIGHT || y <= TOP || y >= BOTTOM)
            continue;
        v = object_var_find(&s->obj[id], "locked_in_place");
        snprintf(n, sizeof(n), "%d", i + 1);
        text(d, n, x, y - 7, TEXT_TOP_MIDDLE, 340,
             &d->c[v >= 0 && object_var_get(&s->obj[id], v) == 1 ? C_LOCKED : C_UNLOCKED]);
    }
}

/* 0x462b90: a map that stays where it is. */
static void locator(Draw *d)
{
    look_from(d, -800.0f, 2680.0f, 0.0f, 0.05859375f, 0.048828125f);
    walls(d, d->c[C_WALL_LOCATOR]);
    prop_walls(d, d->c[C_WALL_LOCATOR]);
    floors(d);
    marks(d, 1);
    door_numbers(d);
}

/* ------------------------------------------------------------------ */

/* Shades at the left and top, then the case around it all. */
static void frame(const Draw *d)
{
    uint32_t c = d->c[C_BACK];

    quad(d->screen, corner(75, 60, 0), corner(110, 60, 0), corner(75, 240, 0), corner(95, 240, c), MIX);
    quad(d->screen, corner(75, 241, 0), corner(95, 241, c), corner(75, 410, 0), corner(110, 410, c), MIX);
    quad(d->screen, corner(110, 60, 0), corner(580, 60, 0), corner(107, 75, c), corner(580, 75, c), MIX);
    picture(d, "remora", 0, 0);
}

void remora_draw(const Hud *h, const Session *s, uint32_t *screen)
{
    const Remora *r = &s->remora;
    Draw d;

    if (!r->shown)
        return;
    memset(&d, 0, sizeof(d));
    d.h = h;
    d.s = s;
    d.r = r;
    d.c = colours[s->game->remora_colours % 3];
    d.screen = screen;
    d.has_font = hud_open_art(h, REMORA_FONT, &d.font);
    fill_rows(screen, 0, H, d.c[C_BACK]);
    grid(&d, 0, H);
    switch (r->shown_mode) {
    case REMORA_MOTION_SCAN:
        scanner(&d);
        heading(&d);
        rule(&d);
        pulse(&d);
        mail_waits(&d);
        break;
    case REMORA_INFRARED:
    case REMORA_DATABASE:
    case REMORA_COMMS:
        rows(&d);
        borders(&d);
        heading(&d);
        arrows(&d);
        rule(&d);
        if (r->shown_mode == REMORA_DATABASE)
            pulse(&d);
        else
            signal_lines(&d);
        mail_waits(&d);
        progress(&d);
        break;
    case REMORA_LOCATOR:
        locator(&d);
        heading(&d);
        pulse(&d);
        rule(&d);
        mail_waits(&d);
        break;
    default:
        fprintf(stderr, "Invalid Remora mode %d\n", r->shown_mode);
        break;
    }
    frame(&d);
    spoken_line(&d);
}
