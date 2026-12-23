/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * hud.h
 *
 * What is drawn over the scene: the fades and bars, the spoken lines, the icon menu, and In
 * Cold Blood's health bar, bullet counts and pickups. The logic keeps
 * their state (hud_move); a Hud holds the art. See docs/engine/hud.md.
 */
#ifndef ICB_GAME_HUD_H
#define ICB_GAME_HUD_H

#include <stdint.h>

#include "../core/clu.h"
#include "../core/linked.h"
#include "../gfx/bitmap.h"

struct Session;

/* The health bar (globals ICB 0x4b5ad4, 0x922380..0x922388): 10 pixels a
 * hit, and it slides to a new length. */
typedef struct {
    uint8_t started;
    uint8_t visible;      /* drawn this cycle */
    int32_t hits;         /* 0x4b5ad4 */
    int32_t length;       /* 0x922380 */
    int32_t target;       /* 0x922384 */
    int32_t step;         /* 0x922388: a cycle */
    int32_t drawn;        /* the length this cycle */
} HealthBar;

/* The art and texts, read once per game. */
typedef struct Hud {
    uint8_t *art;         /* <game>/a/2dart */
    uint32_t art_size;
    Clu      clu;
    uint8_t *text_data;   /* <game>/g/g, english.ttpc: the labels of icons */
    Linked   text;
    /* El Dorado fades a still of the picture (its "Screen Fade"). */
    uint32_t *still;      /* 640 x 480 */
    uint8_t  is_still;
    uint8_t *sparkles;    /* their pictures (sparkle.c), or NULL */
} Hud;

/* `root` is the game's folder (Session.root). Missing files are said on
 * stderr; what needs them is then not drawn. */
void hud_open(Hud *h, const char *root);
void hud_close(Hud *h);
/* A picture or font of a/2dart by its path there; 0 if it is not there. */
int  hud_open_art(const Hud *h, const char *name, Bitmap *b);
/* Any item of a2dart, NULL if it is not there; *at: where in the file. */
const uint8_t *hud_art_item(const Hud *h, const char *name, uint32_t *size, uint32_t *at);
/* The menus: a text of the game (NULL if there is none of that name);
 * how high a letter and how wide a text is; a text at x, or in the middle
 * (-1); a box; and a page's title in its box. */
typedef enum { HUD_WHITE, HUD_RED, HUD_GREY } HudShade;
const char *hud_text(const Hud *h, const char *name);
const char *hud_text_of(const Hud *h, uint32_t hash);
int  hud_menu_height(const Hud *h);
int  hud_menu_width(const Hud *h, const char *text);
void hud_menu_text(const Hud *h, uint32_t *screen, const char *text, int x, int y, HudShade shade);
void hud_menu_box(uint32_t *screen, int x, int y, int w, int high, int red);
void hud_menu_title(const Hud *h, uint32_t *screen, const char *name, int y);
/* sparkle.c: reads the pictures; and draws the sparkles over the props,
 * before the characters. */
uint8_t *sparkles_load(const char *root);
void sparkles_draw(const Hud *h, struct Session *s, uint32_t *screen);
/* After each logic cycle. */
void hud_move(struct Session *s);
/* Over the finished frame, 640 x 480, 0xAARRGGBB. */
void hud_draw(Hud *h, const struct Session *s, uint32_t *screen);

#endif
