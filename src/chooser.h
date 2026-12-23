/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * chooser.h
 *
 * Which game to play when none is named: the ones found next to the program
 * or in the current folder, and a small menu when both are there. Ours; the
 * originals are two programs.
 */
#ifndef ICB_CHOOSER_H
#define ICB_CHOOSER_H

#include <stddef.h>

#include "platform.h"

typedef struct {
    char root[2][1024];   /* In Cold Blood, El Dorado; "" when not there */
} Games;

/* Looks in the program's folder and the current one: the folder itself, then
 * data/icb and data/eldorado in it, then icb and eldorado. How many games
 * there are. */
int games_find(Games *g, const char *program);
/* The menu: up and down, then Return, Control or the pad's first button.
 * NULL when the player leaves. */
const char *games_choose(const Games *g, platform_t *p);

#endif
