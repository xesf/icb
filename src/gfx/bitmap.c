/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * bitmap.c
 *
 * The pictures and fonts of a/2dart, and text. See bitmap.h. Addresses
 * are In Cold Blood's.
 */
#include "bitmap.h"

#include <string.h>

#define PALETTE     8
#define FRAME_COUNT 1032
#define FRAME_TABLE 1036

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int bitmap_open(Bitmap *b, const uint8_t *data, uint32_t size)
{
    memset(b, 0, sizeof(*b));
    if (data == NULL || size < FRAME_TABLE || memcmp(data, "PCB", 4) != 0 || get32(data + 4) != 1)
        return 0;
    if (get32(data + FRAME_COUNT) > (size - FRAME_TABLE) / 4)
        return 0;
    b->data = data;
    b->size = size;
    b->frames = get32(data + FRAME_COUNT);
    return 1;
}

uint32_t bitmap_colour(const Bitmap *b, uint32_t i)
{
    return b->data && i < 256 ? get32(b->data + PALETTE + 4 * i) & 0xFFFFFF : 0;
}

const uint8_t *bitmap_frame(const Bitmap *b, uint32_t frame, uint32_t *w, uint32_t *h)
{
    uint32_t at;

    *w = *h = 0;
    if (frame >= b->frames)
        return NULL;
    at = get32(b->data + FRAME_TABLE + 4 * frame);
    if (at > b->size || b->size - at < 16)
        return NULL;
    *w = get32(b->data + at + 8);
    *h = get32(b->data + at + 12);
    if (*w > 4096 || *h > 4096 || *w * *h > b->size - at - 16) {
        *w = *h = 0;
        return NULL;
    }
    return b->data + at + 16;
}

void bitmap_place(const Bitmap *b, uint32_t frame, int *x, int *y)
{
    uint32_t w, h;
    const uint8_t *px = bitmap_frame(b, frame, &w, &h);

    *x = px ? (int)(int32_t)get32(px - 16) : 0;
    *y = px ? (int)(int32_t)get32(px - 12) : 0;
}

/* ICB 0x43ab60, with the colour key that the blit to the screen takes
 * out (0x47bd10). The menu's dark icons have every byte halved (part of
 * 0x43c5b0). */
void bitmap_draw(const Bitmap *b, uint32_t frame, uint32_t *screen, int x, int y, int w, int h,
                 uint32_t clear, int dim)
{
    uint32_t fw, fh;
    const uint8_t *px = bitmap_frame(b, frame, &fw, &fh);
    int i, j;

    if (px == NULL)
        return;
    if (w > (int)fw)
        w = (int)fw;
    if (h > (int)fh)
        h = (int)fh;
    for (j = 0; j < h; j++) {
        if (y + j < 0 || y + j >= BITMAP_SCREEN_H)
            continue;
        for (i = 0; i < w; i++) {
            uint32_t c = bitmap_colour(b, px[(uint32_t)j * fw + (uint32_t)i]);

            if (c == clear || x + i < 0 || x + i >= BITMAP_SCREEN_W)
                continue;
            screen[(y + j) * BITMAP_SCREEN_W + x + i] = 0xFF000000u | (dim ? (c >> 1) & 0x7F7F7F : c);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Text. A font's frame 0 is the space, character 32. */

/* ICB 0x47dca0 */
static int letter_width(const Bitmap *font, char c)
{
    uint32_t w, h;

    bitmap_frame(font, (uint32_t)(uint8_t)c - 32, &w, &h);
    return (int)w;
}

/* A text can start with "&" (0x473d30: always show its number, in the
 * developers' builds) and its line number, "{1234}"; neither is shown
 * (0x47d990). */
static const char *skip_number(const char *s)
{
    if (*s == '&')
        s++;
    if (*s == '{') {
        const char *e = strchr(s, '}');

        if (e != NULL)
            for (s = e + 1; *s == ' '; s++)
                ;
    }
    return s;
}

/* ICB 0x47db10, AnalyseSentence. The original does not show a text with
 * two spaces together (it is an error there); here the second makes an
 * empty word. */
void text_make(TextBlock *t, const Bitmap *font, const char *text, int max_width, int line_gap, int letter_gap)
{
    const char *p = skip_number(text);
    int space = letter_width(font, ' ') + 2 * letter_gap;
    uint32_t w, h;
    int i;

    memset(t, 0, sizeof(*t));
    t->line_gap = line_gap;
    t->letter_gap = letter_gap;
    for (;;) {
        const char *word = p;
        int width = 0;

        for (; *p && *p != ' '; p++)
            width += letter_width(font, *p) + letter_gap;
        width = width > letter_gap ? width - letter_gap : 0;
        if (t->lines && t->line[t->lines - 1].width + space + width <= max_width) {
            t->line[t->lines - 1].width += space + width;
            t->line[t->lines - 1].length += (int)(p - word) + 1;
        } else {
            if (t->lines == TEXT_LINES)
                break;
            t->line[t->lines].at = word;
            t->line[t->lines].length = (int)(p - word);
            t->line[t->lines].width = width;
            t->lines++;
        }
        if (*p == '\0')
            break;
        p++;
    }
    for (i = 0; i < t->lines; i++)
        if (t->line[i].width > t->width)
            t->width = t->line[i].width;
    bitmap_frame(font, 0, &w, &h);
    t->height = t->lines * (int)h + (t->lines - 1) * line_gap;
}

/* ICB 0x47d7c0 (alignments 1, 4 and 6 to 8 are not used yet). */
void text_place(const TextBlock *t, TextAlign align, int margin, int *x, int *y)
{
    if (align == TEXT_MIDDLE_ABOVE) {
        *x -= t->width >> 1;
        *y -= t->height;
    } else if (align == TEXT_TOP_MIDDLE) {
        *x -= t->width >> 1;
    } else if (align == TEXT_LEFT_MIDDLE) {
        *y -= t->height >> 1;
    }
    if (*x < margin)
        *x = margin;
    else if (*x > BITMAP_SCREEN_W - margin - t->width)
        *x = BITMAP_SCREEN_W - margin - t->width;
    if (*y < margin)
        *y = margin;
    else if (*y > BITMAP_SCREEN_H - margin - t->height)
        *y = BITMAP_SCREEN_H - margin - t->height;
}

/* The whole text at x, y; all black if `black`. */
static void draw_letters(const TextBlock *t, const Bitmap *font, uint32_t *screen, int x, int y, TextAlign align,
                         const uint32_t palette[256], int black)
{
    uint32_t fw, fh, line_h;
    int i, k;

    bitmap_frame(font, 0, &fw, &line_h);
    for (i = 0; i < t->lines; i++) {
        int left = align == TEXT_CORNER ? x : x + ((t->width - t->line[i].width) >> 1);

        for (k = 0; k < t->line[i].length; k++) {
            const uint8_t *px = bitmap_frame(font, (uint32_t)(uint8_t)t->line[i].at[k] - 32, &fw, &fh);
            uint32_t u, v;

            for (v = 0; px != NULL && v < fh; v++)
                for (u = 0; u < fw; u++) {
                    int sx = left + (int)u, sy = y + (int)v;
                    uint8_t c = px[v * fw + u];

                    if (c && palette[c] && sx >= 0 && sx < BITMAP_SCREEN_W && sy >= 0 && sy < BITMAP_SCREEN_H)
                        screen[sy * BITMAP_SCREEN_W + sx] = 0xFF000000u | (black ? 0 : palette[c]);
                }
            left += (int)fw + t->letter_gap;
        }
        y += (int)line_h + t->line_gap;
    }
}

/* ICB 0x47dde0 (BuildTextSprite), 0x47dd10 and 0x4747f0; ED 0x477b30 and
 * 0x46ea10. The colour goes into the font's palette: entry 3 has it, 4
 * has 65% of it and, in In Cold Blood, 5 has 30%. El Dorado sets entry 1
 * to black and 2, the outline, to nearly black. What comes out black is
 * not drawn. */
void text_draw(const TextBlock *t, const Bitmap *font, uint32_t *screen, int x, int y, TextAlign align,
               const uint8_t *colour, int shadow)
{
    static const double part[3] = { 1.0, 0.65, 0.3 };
    uint32_t palette[256];
    int i;

    for (i = 0; i < 256; i++)
        palette[i] = bitmap_colour(font, (uint32_t)i);
    if (colour) {
        for (i = 0; i < (shadow ? 2 : 3); i++)
            palette[3 + i] = (uint32_t)(colour[0] * part[i]) << 16 | (uint32_t)(colour[1] * part[i]) << 8 |
                             (uint32_t)(colour[2] * part[i]);
        if (shadow) {
            palette[1] = 0;
            palette[2] = 0x010101;
        }
    }
    if (shadow)
        draw_letters(t, font, screen, x - 2, y + 2, align, palette, 1);
    draw_letters(t, font, screen, x, y, align, palette, 0);
}

void text_draw_shades(const TextBlock *t, const Bitmap *font, uint32_t *screen, int x, int y, TextAlign align,
                      const uint32_t shade[3])
{
    uint32_t palette[256];
    int i;

    for (i = 0; i < 256; i++)
        palette[i] = 0xFF000000u | bitmap_colour(font, (uint32_t)i);
    for (i = 0; i < 3; i++)
        palette[3 + i] = 0xFF000000u | shade[i];
    draw_letters(t, font, screen, x, y, align, palette, 0);
}
