/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * opcodes.h
 *
 * Builds the opcode function table of a game from its name table
 * (src/script/opnames.c).
 */
#ifndef ICB_GAME_OPCODES_H
#define ICB_GAME_OPCODES_H

#include "../script/vm.h"

/* Fills table[0..count-1]; returns how many slots got a reversed function. */
int opcodes_build(ScriptFn *table, const char *const *names, int count);
int opcodes_is_reversed(ScriptFn fn);

#endif
