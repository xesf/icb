/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stairs and ladders. See docs/engine/stairs.md.
 */
#ifndef ICB_GAME_STAIRS_H
#define ICB_GAME_STAIRS_H

#include <stdint.h>

#define STAIR_MAX 32

/* A stair or ladder end (92 bytes, session +121932, ED +146104). Each end
 * is its own object; the two ends of one flight are partners. */
typedef struct {
    /* +0: a line across the foot, `length` either side of the object's
     * nico, square to its pan, at the nico's floor height. The first
     * 28 bytes have the layout of a barrier (pxwgbarrierlist). */
    float    x1, z1, x2, z2;
    float    y;                 /* +16 */
    float    line_pan;          /* +28: the direction from end 2 to end 1 */
    /* +32..+48: the line's normal (nx, nz) and its distances: c = n.p1,
     * a = nx*z1 - nz*x1, b = nz*x2 - nx*z2. */
    float    c, a, b, nx, nz;
    float    pan;               /* +68: the nico's pan */
    float    walk_pan;          /* +72: the pan to walk it; a ladder that
                                 * goes down faces the other way */
    float    x, z;              /* +76, +80: the nico */
    uint8_t  units;             /* +84: steps or rungs */
    uint8_t  up;                /* +85 */
    uint8_t  owner;             /* +86: the object that registered it */
    uint8_t  is_stair;          /* +87: 0 = ladder */
    uint8_t  live;              /* +88 */
    uint8_t  partner;           /* +89: the other end; ED 0xff for none */
} Stair;

typedef struct {
    Stair    s[STAIR_MAX];
    uint32_t count;             /* +121928 */
} Stairs;

struct Session;

int stairs_register(struct Session *s, const char *other, int down, uint32_t length, int is_stair, uint32_t unit);
void stairs_set_state(struct Session *s, uint32_t index, int live);

#endif
