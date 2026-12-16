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

/* ICB 0x4433b0's start: after fn_change_session, closes the session,
 * opens the one named in the same mission and runs its init scripts,
 * during which the arrival door can be asked about. The visited
 * sessions' saved variables and positions ("micro sessions", ICB
 * 0x443bc0 and 0x443dd0) are not restored yet. Returns 0 without a
 * change, 1 after one, or -1 when the new session cannot be opened (s
 * is then closed). */
int game_change_session(GameState *g, Session *s);

#endif
