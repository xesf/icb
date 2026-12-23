/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * menu.h
 *
 * The title screen, the pause menu, the lists of saved games, the options
 * and the extras (the
 * original's options manager, ICB 0x448350..0x44d8a0). See
 * docs/engine/menus.md.
 */
#ifndef ICB_GAME_MENU_H
#define ICB_GAME_MENU_H

#include "hud.h"
#include "save.h"

/* The original's numbers for them (options manager +380); In Cold Blood's
 * for both games. */
typedef enum {
    MENU_PAUSE = 0, MENU_OPTIONS = 1, MENU_AUDIO = 2, MENU_VIDEO = 3, MENU_SAVE = 4, MENU_OVERWRITE = 5, MENU_LOAD = 6,
    MENU_CONTROLS = 7, MENU_QUIT = 8, MENU_TITLE = 9, MENU_EXTRAS = 15, MENU_MOVIES = 16, MENU_PLAY = 17, MENU_PROFILES = 18, MENU_EXIT = 19,
    MENU_PROFILE = 20,
    MENU_SLIDES = 24   /* ours: the original has a flag for it (+9596) */
} MenuPage;

/* What the menu asks of whoever runs it. */
typedef enum {
    MENU_NOTHING,
    MENU_CONTINUE,     /* the game goes on */
    MENU_LOADED,       /* from a saved game */
    MENU_NEW_GAME,
    MENU_TO_TITLE,     /* the game is left */
    MENU_LEAVE,        /* the program ends; or, over the game over screen, back to it */
    MENU_BROKEN,       /* a saved game was read but its session is not there */
    MENU_MOVIE,        /* show Menu.wanted, then the menu goes on */
    MENU_CREDITS,      /* the same for the credits */
    MENU_MISSION       /* play from the bookmark Menu.wanted */
} MenuAnswer;

#define MENU_FILMS     12     /* pictures of movies at once */
#define MENU_FILM_BACK 12     /* the items after them */
#define MENU_FILM_LEFT 13
#define MENU_FILM_MORE 14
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
    char        name[SAVE_NAME];   /* +1200: what a new save is called at first */
    int         naming;        /* +1224: a name is typed */
    char        typed_name[SAVE_NAME];   /* +1176 */
    int         fresh;         /* +1225: the first letter replaces it all */
    int         enter;
    int         cursor;        /* 0x9354d4: 0..13 */
    uint32_t    seconds;
    SaveHeader  header[SAVE_SLOTS];
    uint8_t     has_thumb[MENU_ROWS];
    uint32_t    thumb[MENU_ROWS][THUMB_W * THUMB_H];
    uint32_t    now[THUMB_W * THUMB_H];    /* the picture the game was paused at */
    uint32_t    behind[640 * 480];         /* the same, darker */
    char        root[512];
    int         el_dorado;
    GameState  *g;
    const char *wanted;
    /* What was pressed since the last frame, for the controls page; set
     * by whoever runs the menu. 0, -1 and -1: nothing. */
    int         key, button, axis;
    int         digit;         /* 1 to 4 while that key is held: another outfit */
    uint32_t    clock;         /* in ms: the character of a page moves by it */
    uint32_t    moved;         /* when it did last */
    int         act;           /* +1156: which of a control's animations plays */
    int         who;           /* +808: whose profile */
    int         scrolled;      /* +9632, +9636: points its text is up */
    int         text_ends;     /* +9640 */
    int         waiting;       /* +1325: for a control's new key */
    int         blink;         /* +1328: 0..9 while it waits */
    int         arrows;        /* 0x9354d8: 0..13 */
    int         second;        /* +1155, the other way round: the other half of the controls */
    int         film;          /* +788: the movie of the first picture */
    const uint8_t *word;       /* the page's secret word */
    int         typed, idle;   /* 0x9354dc, 0x9354e0: letters of the page's secret word, and frames since */
    const char *notice;        /* a line at the foot, for some frames */
    int         notice_left;
    int         slide, slide_step;   /* +9600, +9604 */
    int         slide_shown;         /* which one is in `picture`, + 1 */
    uint32_t    picture[640 * 480];
    /* The box round the first page: it opens, goes to the title of the
     * next page, and comes back. since: the clock when it began; 15 ms a
     * step. Nothing moves while clock is 0. */
    enum { BOX_RESTS, BOX_OPENS, BOX_LEAVES, BOX_RETURNS } box;
    uint32_t    box_since;
    const char *box_title;     /* a text's name */
    /* A list's page that goes, while the next one comes. */
    int         turning;       /* 1 on, -1 back, 0 */
    uint32_t    turning_since;
    int         old_first;
    uint8_t     old_has[MENU_ROWS];
    uint32_t    old_thumb[MENU_ROWS][THUMB_W * THUMB_H];
    int         still;         /* El Dorado: which title picture is `behind`, + 1 */
    uint32_t    quiet_since;   /* 0x9354c4: the last thing done, for In Cold Blood's demo */
    uint32_t    quiet_most;    /* 0x4b79d4, in ms */
} Menu;

/* ICB 0x448350: over the picture on the screen. */
void menu_open_pause(Menu *m, const Hud *h, GameState *g, const Session *s, const GameScript *gs,
                     const uint32_t *screen);
void menu_open_title(Menu *m, GameState *g, const char *root);
/* The saved games, from the game over screen; Back returns to it. */
void menu_open_load(Menu *m, GameState *g, const char *root, const uint32_t *screen);
/* A frame of it. */
MenuAnswer menu_cycle(Menu *m, GameScript *gs, GameState *g, Session *s);
/* While Menu.naming: a character typed, 13 to save, 8 to rub one out. */
void menu_type(Menu *m, int c);
/* Frees what a page has open; before the menu goes for good. */
void menu_close(Menu *m);
/* Escape: as Back, or No. */
void menu_escape(Menu *m);
void menu_draw(Menu *m, const Hud *h, uint32_t *screen);
/* After "Continue": the box closes. 0 when it has; draw again until then. */
int  menu_draw_closing(Menu *m, const Hud *h, uint32_t *screen);

#endif
