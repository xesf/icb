/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * mission.h
 *
 * Whole missions: starting one, the game script that puts them in order
 * with the movies between them, and what follows the player's death.
 * See docs/engine/missions.md.
 */
#ifndef ICB_GAME_MISSION_H
#define ICB_GAME_MISSION_H

#include "session.h"

/* The game script: <game>/g/g's "gamescript", a text with a command a
 * line (ICB 0x8d8c68). */
typedef struct {
    char    *text;             /* ends with a 0 */
    uint32_t at;               /* +528: the next command */
    char     root[512];        /* the game's folder */
    /* The mission loaded last, and its first session: for a restart. */
    char     mission[64], session[64];
} GameScript;

/* Shows a movie, to its end. fade: the last picture goes to black first.
 * credits: a text of g/g to climb over it from that frame on, or NULL.
 * No player: they are skipped. */
typedef void (*MoviePlayer)(void *user, const char *name, int fade, const char *credits, int from);

typedef enum {
    MISSION_ERROR = -1,   /* a session cannot be opened */
    MISSION_PLAY,         /* the session runs from here */
    MISSION_TITLE,        /* the title screen comes now; "new game" goes on */
    MISSION_END           /* the script has ended */
} MissionNext;

/* Reads the game script; 0 if there is none. */
int  gamescript_open(GameScript *gs, const char *root);
void gamescript_close(GameScript *gs);
/* ICB 0x4328d0, ED 0x43b5a0, over and over: carries commands out until
 * the game is to be played. s holds the session, if one is open. */
MissionNext gamescript_run(GameScript *gs, GameState *g, Session *s, MoviePlayer movie, void *user);
/* The mission menu: to the line after "B <name>", with new globals. 0 if
 * there is none. */
int  gamescript_bookmark(GameScript *gs, GameState *g, const char *name);
/* For a start in the middle: the script goes on after the command that
 * plays this mission (by its folder's name; a line with this session is
 * better than the first), with the globals set up to there. 0 if it is
 * not there. */
int  gamescript_seek(GameScript *gs, GameState *g, const char *mission_key, const char *session_key);

/* ICB 0x443000, ED 0x447dc0: a new mission, from one of its sessions. 0
 * if it cannot be opened (then no session is). */
int  mission_load(GameState *g, Session *s, const char *root, const char *mission, const char *session);
/* The first part of it, without the init scripts: for a saved game. */
int  mission_open(GameState *g, Session *s, const char *root, const char *mission, const char *session);
/* ICB 0x443320, ED 0x4480a0 */
void mission_close(GameState *g, Session *s);
/* ICB 0x445960: from the game over screen. The globals start again. */
int  mission_restart(GameScript *gs, GameState *g, Session *s);
/* What the player's "state" says at the end of a mission: 0 it was done;
 * 1 the player is dead; 2 it failed otherwise, and the picture goes. */
int32_t mission_player_state(const Session *s);

/* The game over screen, over the last picture. In Cold Blood only: in El
 * Dorado "you can't die", its stub says. */
enum { GAME_OVER_LOAD, GAME_OVER_RESTART, GAME_OVER_QUIT, GAME_OVER_ITEMS, GAME_OVER_NOTHING = -1 };

/* ICB 0x447af0 */
void game_over_open(GameState *g, Session *s);
/* A frame of it; the item chosen, or GAME_OVER_NOTHING. */
int  game_over_cycle(GameState *g);

#endif
