/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Chi, the partner who follows the player. See docs/engine/chi.md.
 */
#ifndef ICB_GAME_CHI_H
#define ICB_GAME_CHI_H

#include <stdint.h>

/* What chi is told to do (session +23860). */
enum { CHI_FOLLOWING = 1, CHI_LOST = 2, CHI_STOPPED = 3 };

/* Chi's state (session +23852..+23936; "our names"). */
typedef struct {
    int32_t at;           /* +23852: the history entry she has reached */
    int32_t mode;         /* +23860: CHI_* */
    int32_t state;        /* +23864: the step's state, see chi.c */
    int32_t timer;        /* +23872: cycles before she bumbles */
    int32_t target;       /* +23924: who she aims at */
    uint8_t has_target;   /* +23928 */
    uint8_t wait;         /* +23929: cycles to wait */
    uint8_t fight;        /* +23930: the player is in trouble */
    float   near2, far2;  /* +23932, +23936: squared distances (op 376) */
    uint8_t following;    /* mission +132 */
} Chi;

struct Session;

/* ICB 0x40f080: op 141, one cycle of chi. */
int chi_cycle(struct Session *s);

#endif
