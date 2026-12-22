/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * footstep.h
 *
 * The sound "foot" when a character near the player puts a foot down.
 * See docs/engine/footsteps.md. (The original's file is footstep.cpp.)
 */
#ifndef ICB_GAME_FOOTSTEP_H
#define ICB_GAME_FOOTSTEP_H

struct Session;

/* ICB 0x42b210, ED 0x435590: the current character's step this cycle. */
void footstep_cycle(struct Session *s);

#endif
