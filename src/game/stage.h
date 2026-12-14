/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * stage.h
 *
 * The characters the current camera shows (ICB 0x474900, the "stage" of
 * the original's names: "stagedraw_pc_poly.cpp"): which they are, where,
 * and how they are lit, once a logic cycle; then drawing them.
 */
#ifndef ICB_GAME_STAGE_H
#define ICB_GAME_STAGE_H

#include <stdint.h>

#include "gfx/model.h"

struct Session;

#define STAGE_MAX 24   /* one for each character record (MEGA_MAX) */

/* A character to draw (one of the original's 448-byte records). */
typedef struct {
    uint32_t    id;      /* its object */
    uint32_t    anim;    /* the animation and frame shown */
    uint32_t    frame;
    ActorPlace  place;
    Lights      lights;
    int32_t     floor_y; /* its feet's height, where its shadow falls */
    uint8_t     shadow;  /* it casts one (fn_shadows_on) */
} StageActor;

typedef struct {
    uint32_t   count;
    StageActor actor[STAGE_MAX];
} Stage;

/* After each logic cycle: picks the characters in the camera's view and
 * lights them. As in the original, this changes the logic: each
 * character's "in shadow" flag, which sight reads, and its anim_pan. */
void stage_update(struct Session *s);

/* Draws the characters stage_update picked over pixels (640 x 480,
 * 0xAARRGGBB, the background and props), behind the scenery in front of
 * them. Returns how many were drawn. */
int stage_draw_actors(struct Session *s, uint32_t *pixels);

#endif
