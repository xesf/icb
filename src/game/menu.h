/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * menu.h
 *
 * The title screen, the pause menu, and the lists of saved games (the
 * original's options manager, ICB 0x448350..0x44d8a0). See
 * docs/engine/menus.md.
 */
#ifndef ICB_GAME_MENU_H
#define ICB_GAME_MENU_H

#include "hud.h"
#include "save.h"

/* The original's numbers for them (options manager +380). */
typedef enum {
    MENU_PAUSE = 0, MENU_SAVE = 4, MENU_OVERWRITE = 5, MENU_LOAD = 6, MENU_QUIT = 8, MENU_TITLE = 9, MENU_EXIT = 19
} MenuPage;

/* What the menu asks of whoever runs it. */
typedef enum {
    MENU_NOTHING,
    MENU_CONTINUE,     /* the game goes on */
    MENU_LOADED,       /* from a saved game */
    MENU_NEW_GAME,
    MENU_TO_TITLE,     /* the game is left */
    MENU_LEAVE,        /* the program ends; or, over the game over screen, back to it */
    MENU_BROKEN        /* a saved game was read but its session is not there */
} MenuAnswer;

#define MENU_ROWS 4    /* saved games shown at once */
#define MENU_BACK 4    /* the item under them */

typedef struct {
    int         up;
    MenuPage    page, home;    /* home: where Back goes to in the end */
    int         over;          /* opened from the game over screen */
    int         item;
    int         escape;        /* the item under Escape is taken at the next frame */
    int         held;          /* a key is down since before */
    int         can_save;
    int         first;         /* the saved game in the first row */
    int         latest;
    int         slot;          /* to be written over */
    char        name[SAVE_NAME];   /* a new save's */
    uint32_t    seconds;
    SaveHeader  header[SAVE_SLOTS];
    uint8_t     has_thumb[MENU_ROWS];
    uint32_t    thumb[MENU_ROWS][THUMB_W * THUMB_H];
    uint32_t    now[THUMB_W * THUMB_H];    /* the picture the game was paused at */
    uint32_t    behind[640 * 480];         /* the same, darker */
    char        root[512];
    int         el_dorado;
} Menu;

/* ICB 0x448350: over the picture on the screen. */
void menu_open_pause(Menu *m, const Hud *h, GameState *g, const Session *s, const GameScript *gs,
                     const uint32_t *screen);
void menu_open_title(Menu *m, const GameState *g, const char *root);
/* The saved games, from the game over screen; Back returns to it. */
void menu_open_load(Menu *m, const GameState *g, const char *root, const uint32_t *screen);
/* A frame of it. */
MenuAnswer menu_cycle(Menu *m, GameScript *gs, GameState *g, Session *s);
/* Escape: as Back, or No. */
void menu_escape(Menu *m);
void menu_draw(const Menu *m, const Hud *h, uint32_t *screen);

#endif
