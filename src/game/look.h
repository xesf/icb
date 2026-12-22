/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * look.h
 *
 * The bones the engine turns on top of the animation: a speaker's jaw
 * and head, where a character looks, and the player's aim. See
 * docs/engine/look.md.
 */
#ifndef ICB_GAME_LOOK_H
#define ICB_GAME_LOOK_H

#include <stdint.h>

struct Session;

/* Directions of the simple look ops (0 ahead, then around by eighths). */
#define LOOK_DIRECTIONS 9

/* ICB 0x442280 (part), ED 0x446790 (part): the current character's turns
 * move a cycle, and the player's head follows its target. */
void look_cycle(struct Session *s);
/* ICB 0x40d3e0, ED 0x40c720: object id looks in one of the directions. */
void look_simple(struct Session *s, int32_t id, int32_t direction);
/* ICB 0x40d670, ED 0x40c980: object id turns its head by (x, y, z), at
 * most speed a cycle (4096 a turn). */
void look_vector(struct Session *s, int32_t id, int32_t x, int32_t y, int32_t z, int32_t speed);

#endif
