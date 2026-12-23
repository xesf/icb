/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * bitmap.h
 *
 * The 256-colour pictures of the cluster a/2dart (".bitmap_pc": icons
 * and screens) and its fonts (".pcfont": the same, with a frame for each
 * character), and text drawn with them. See docs/formats/bitmap.md.
 */
#ifndef ICB_GFX_BITMAP_H
#define ICB_GFX_BITMAP_H

#include <stdint.h>

#define BITMAP_SCREEN_W 640
#define BITMAP_SCREEN_H 480

typedef struct {
    const uint8_t *data;   /* the whole file, not owned */
    uint32_t       size;
    uint32_t       frames;
} Bitmap;

/* A screen colour that a picture's pixels are compared with, before they
 * are drawn: those are not. No pixel is this one. */
#define BITMAP_OPAQUE 0xFFFFFFFFu

/* Returns 0 on bad data. */
int bitmap_open(Bitmap *b, const uint8_t *data, uint32_t size);
/* A palette entry, as 0x00RRGGBB. */
uint32_t bitmap_colour(const Bitmap *b, uint32_t i);
/* A frame's pixels and size; NULL if there is no such frame. */
const uint8_t *bitmap_frame(const Bitmap *b, uint32_t frame, uint32_t *w, uint32_t *h);
/* Where a frame goes in the whole picture. */
void bitmap_place(const Bitmap *b, uint32_t frame, int *x, int *y);
/* Draws at most w x h pixels of a frame at x, y of a 640 x 480 screen
 * (0xAARRGGBB), without those of the colour `clear`; at half the
 * brightness if `dim`. */
void bitmap_draw(const Bitmap *b, uint32_t frame, uint32_t *screen, int x, int y, int w, int h,
                 uint32_t clear, int dim);

/* --- text ------------------------------------------------------------ */

#define TEXT_LINES 48

typedef struct {
    struct { const char *at; int length, width; } line[TEXT_LINES];
    int lines;
    int width, height;
    int line_gap, letter_gap;
} TextBlock;

/* Which point of the text is at the given place. The names are ours. */
typedef enum {
    TEXT_TOP_MIDDLE   = 0,   /* the middle of its top: the original goes on into its case 1 */
    TEXT_LEFT_MIDDLE  = 3,   /* the middle of its left side */
    TEXT_MIDDLE_ABOVE = 2,   /* the text stands on the point */
    TEXT_CORNER       = 5    /* its top left corner; lines are not centred */
} TextAlign;

/* Breaks the text into lines of at most max_width pixels. The text must
 * outlive the block. */
void text_make(TextBlock *t, const Bitmap *font, const char *text, int max_width, int line_gap, int letter_gap);
/* Where the block's top left corner goes, `margin` or more from the
 * edges of the screen. */
void text_place(const TextBlock *t, TextAlign align, int margin, int *x, int *y);
/* Draws it; colour is 3 bytes (r, g, b), or NULL for the font's own.
 * `shadow`: as El Dorado does, with a black shadow 2 pixels down and to
 * the left. */
void text_draw(const TextBlock *t, const Bitmap *font, uint32_t *screen, int x, int y, TextAlign align,
               const uint8_t *colour, int shadow);

/* The same with the colours of palette entries 3 to 5 given (0x00RRGGBB)
 * and nothing left out: the text of the option screens (ICB 0x452c70). */
void text_draw_shades(const TextBlock *t, const Bitmap *font, uint32_t *screen, int x, int y, TextAlign align,
                      const uint32_t shade[3]);

#endif
