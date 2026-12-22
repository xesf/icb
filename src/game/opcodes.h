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
#include "session.h"

/* Fills table[0..count-1]; returns how many slots got a reversed function. */
int opcodes_build(ScriptFn *table, const char *const *names, int count);
int opcodes_is_reversed(ScriptFn fn);

/* ICB 0x442060: a character's own lamp, for so many cycles (ctx is the
 * session): its colour, its offset from the feet and its reach. */
void mega_lamp(void *ctx, Mega *m, int32_t cycles, int32_t r, int32_t g, int32_t b, int32_t ox, int32_t oy, int32_t oz,
               int32_t reach);

#endif
