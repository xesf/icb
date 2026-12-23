/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * save.h
 *
 * Saved games: files of the original's own layout, in the folder "saves"
 * of the game. See docs/formats/save.md.
 */
#ifndef ICB_GAME_SAVE_H
#define ICB_GAME_SAVE_H

#include "mission.h"

#define SAVE_SLOTS   100
#define SAVE_VERSION 17
#define SAVE_NAME    24
#define THUMB_W      64
#define THUMB_H      48

/* What the list of saved games shows. */
typedef struct {
    int      used;
    char     name[SAVE_NAME + 1];
    uint32_t seconds;           /* played so far */
} SaveHeader;

/* Makes <root>/saves if it is not there. */
void save_folder(const char *root);
/* The slot's file, and its small picture's. */
void save_path(char *out, size_t size, const char *root, int el_dorado, int slot, int thumb);
/* ICB 0x44cca0: every slot's header; returns the slot saved last, or 0. */
int  save_list(const char *root, int el_dorado, SaveHeader header[SAVE_SLOTS]);

/* ICB 0x444000: writes the game as it is now. 0 if it cannot. */
int  save_write(const char *path, const char *name, uint32_t seconds, const GameScript *gs, GameState *g, Session *s);
typedef enum { LOAD_NO_FILE, LOAD_OLD_VERSION, LOAD_WRONG_GAME, LOAD_DONE, LOAD_NO_SESSION } LoadResult;
/* ICB 0x444d70: the game goes on from there. Only LOAD_DONE and
 * LOAD_NO_SESSION touch the game that runs; the last leaves none. */
LoadResult save_read(const char *path, GameScript *gs, GameState *g, Session *s);

/* ICB 0x448630: a 640 x 480 picture made small, each point the mean of
 * 10 x 10. ICB 0x447260 and 0x447330: its file, 4 bytes a point, blue
 * first. */
void thumb_make(const uint32_t *screen, uint32_t thumb[THUMB_W * THUMB_H]);
int  thumb_write(const char *path, const uint32_t thumb[THUMB_W * THUMB_H]);
int  thumb_read(const char *path, uint32_t thumb[THUMB_W * THUMB_H]);

#endif
