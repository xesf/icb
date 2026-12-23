/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * walk.h
 *
 * Plays a mission from a list of steps (docs/engine/walk.md).
 */
#ifndef ICB_TOOLS_WALK_H
#define ICB_TOOLS_WALK_H

#include "../game/hud.h"
#include "../game/session.h"

/* Writes what is on the screen now; 0 if it cannot. */
typedef int (*WalkPicture)(Session *s, Hud *hud, const char *out);

/* Prints one call of a script, without a line's end. */
typedef void (*WalkCall)(Session *s, int fn, int argc, const ScriptValue *params);

/* root: the game's folder; bookmark: a mission of its game script; steps:
 * a file, or "-". Returns 0 when every step was done. */
int walk_run(const char *root, const char *bookmark, const char *steps, WalkPicture picture, WalkCall call);

#endif
