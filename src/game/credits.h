/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * credits.h
 *
 * The text of the credits, which climbs over a movie (ICB 0x453d90 and
 * 0x4540a0). See docs/engine/missions.md.
 */
#ifndef ICB_GAME_CREDITS_H
#define ICB_GAME_CREDITS_H

#include "hud.h"

typedef struct {
    char    *text;       /* an item of <game>/g/g */
    int      from;       /* the movie's frame it starts at */
    int      climbed;    /* points; -175 at first */
    int      left;       /* frames to go once the last line is there */
    int      logo;       /* the height of Bink's sign; -1 not yet */
} Credits;

/* 0 if the game has no such text. */
int  credits_open(Credits *c, const char *root, const char *item, int from);
void credits_close(Credits *c);
/* Once for each frame of the movie, over it. 0 when it is all over. */
int  credits_step(Credits *c, const Hud *h, uint32_t frame, uint32_t *screen);

#endif
