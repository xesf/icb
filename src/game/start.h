/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * start.h
 *
 * Opening a session ready to run: which game it belongs to, the game's
 * opcode table and the global variables. Shared by icbtool and the game.
 */
#ifndef ICB_GAME_START_H
#define ICB_GAME_START_H

#include "session.h"

/* Opens the session at path (<game>/m/<mission>/<session>.sex) and loads
 * <game>/g/g's globals. table must hold ICB_OPCODE_COUNT entries. Returns
 * 0, or session_open's error. `real` gets the number of reversed opcode
 * functions; *no_globals is set when the globals file is missing. */
int game_start_session(GameState *g, Session *s, ScriptFn *table, const char *path, int *real, int *no_globals);

/* The game without a session yet: mission_load opens the first. 0 if the
 * globals file is missing. */
int game_start(GameState *g, ScriptFn *table, const char *root);
/* Which game it is, from a session's files, and its opcode table; returns
 * the number of reversed opcode functions. */
int game_identify(GameState *g, const Session *s);
/* ICB 0x439010: the globals as they are at the start. 0 if there are none. */
int game_load_globals(GameState *g, const char *root);
/* An item of <game>/g/g with a 0 after it, to be freed; or NULL. */
char *game_global_item(const char *root, const char *name, uint32_t *size);

/* ICB 0x4433b0's start: after fn_change_session, closes the session,
 * opens the one named in the same mission and runs its init scripts,
 * during which the arrival door can be asked about. The visited
 * sessions' saved variables and positions ("micro sessions", ICB
 * 0x443bc0 and 0x443dd0) are not restored yet. Returns 0 without a
 * change, 1 after one, or -1 when the new session cannot be opened (s
 * is then closed). */
int game_change_session(GameState *g, Session *s);

#endif
