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

#include "camera.h"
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
    BoneTurn    turn[MODEL_TURNS];   /* bones the engine turns (look.c) */
    int32_t     strip;   /* the frame of its polygons that change, or MODEL_STRIP_STILL */
    uint8_t     shadow;  /* it casts one (fn_shadows_on) */
    uint8_t     flash;   /* its gun flashes, at flash_at (its space) */
    int16_t     flash_at[3];
    uint8_t     case_flying;   /* its spent case, as it was then */
    uint8_t     case_bright;
    int16_t     case_pos[3];
    Smoke       smoke;         /* its smoke, as it was then */
    int32_t     smoke_jitter[8];
} StageActor;

typedef struct {
    uint32_t   count;
    StageActor actor[STAGE_MAX];
} Stage;

/* After each logic cycle: picks the characters in the camera's view and
 * lights them. As in the original, this changes the logic: each
 * character's "in shadow" flag, which sight reads, and its anim_pan. */
void stage_update(struct Session *s);

/* The camera's props over its background, the one the player can use
 * glowing (El Dorado). */
void stage_draw_props(struct Session *s, const CameraSet *c, uint32_t *pixels);

/* Draws the characters stage_update picked over pixels (640 x 480,
 * 0xAARRGGBB, the background and props), behind the scenery in front of
 * them. Returns how many were drawn. */
int stage_draw_actors(struct Session *s, uint32_t *pixels);

/* The screen's shake (fn_shake_screen): moves the finished frame
 * (640 x 480) by the offset, x and 2 * y pixels, as the original draws
 * the background (ICB 0x46c6e0 with 0x46b5e0), the props (0x46b640) and
 * the characters (0x476450) moved by it. The strip left uncovered is not
 * drawn there; here it is black. */
void stage_shake(const struct Session *s, uint32_t *pixels);

#endif
