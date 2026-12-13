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

#endif
