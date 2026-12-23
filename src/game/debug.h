/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * debug.h
 *
 * What the engine knows of a scene, drawn over it: walls, floors, characters
 * and objects, and the state of the player. Ours; see docs/engine/debug.md.
 */
#ifndef ICB_GAME_DEBUG_H
#define ICB_GAME_DEBUG_H

#include <stdint.h>

struct Session;

#define DEBUG_WALLS   1   /* barriers, those of props as the props are now, and stairs */
#define DEBUG_FLOORS  2   /* each floor's rectangle and name */
#define DEBUG_OBJECTS 4   /* names, the way characters face, what can be used */
#define DEBUG_STATE   8   /* a panel: session, camera, the player */
#define DEBUG_VIEWS   4

/* Over a finished frame, 640 x 480, 0xAARRGGBB. */
void debug_draw(const struct Session *s, uint32_t *screen, unsigned views);

#endif
