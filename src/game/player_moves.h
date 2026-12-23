/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * player_moves.h
 *
 * What the player's states of both games share (player_icb.c,
 * player_ed.c): changing state through an animation, playing it, and the
 * stairs. Addresses are In Cold Blood's; El Dorado's functions do the
 * same (docs/engine/player.md).
 */
#ifndef ICB_GAME_PLAYER_MOVES_H
#define ICB_GAME_PLAYER_MOVES_H

#include "session.h"

#define STEP_HEIGHT  18.0f
#define RUNG_HEIGHT  24.0f

/* El Dorado's player states (+92); our names. 5 to 8 play an animation,
 * then go to the state at +96. */
enum {
    ED_PLAYER_STOOD, ED_PLAYER_WALKING, ED_PLAYER_CREEPING, ED_PLAYER_RUNNING, ED_PLAYER_CROUCHED,
    ED_PLAYER_NEW_ANIM, ED_PLAYER_ANIM_EASY, ED_PLAYER_ANIM_REVERSE, ED_PLAYER_ANIM_STILL,
    ED_PLAYER_INVENTORY, ED_PLAYER_MAP,
    ED_PLAYER_DICE,   /* nothing puts the player in it: the game is a script call */
    ED_PLAYER_STAIRS, ED_PLAYER_STAIR_STOOD, ED_PLAYER_STAIR_TURNED,
    ED_PLAYER_LADDER, ED_PLAYER_LADDER_ON_TOP, ED_PLAYER_LADDER_OFF_TOP, ED_PLAYER_LADDER_OFF_FOOT,
    ED_PLAYER_RISE   /* has got up */
};

ObjectLogic *pm_logic(Session *s);
Mega *pm_mega(Session *s);
/* The weapon set, and its animations. */
void pm_set_weapon(Session *s, uint32_t weapon);
/* The animation's .raj and frame count; NULL if the outfit has none. */
const uint8_t *pm_anim_info(Session *s, uint32_t anim, uint32_t *frames);
/* Is it on the last step, or will it be `ahead` frames on? */
int pm_at_end(Session *s, uint32_t ahead);

/* A state at once. */
void pm_go_to(Session *s, int32_t state);
/* An animation, then a state: from the first frame, moving; backwards;
 * on the spot; on the spot backwards (ICB); through barriers. */
void pm_start(Session *s, int32_t state, uint32_t anim);
void pm_start_reverse(Session *s, int32_t state, uint32_t anim);
void pm_start_still(Session *s, int32_t state, uint32_t anim);
void pm_start_still_reverse(Session *s, int32_t state, uint32_t anim);
void pm_start_easy(Session *s, int32_t state, uint32_t anim);
/* From the frame whose legs are nearest to those shown: a state's own
 * animation; one before a state; the nearer of two. */
void pm_join(Session *s, int32_t state, uint32_t anim);
void pm_start_in_step(Session *s, int32_t state, uint32_t anim);
void pm_start_nearer(Session *s, int32_t state, uint32_t a, uint32_t b);

/* The states that play those: 1 to run the gateway again. */
int pm_play_anim(Session *s);
int pm_play_fast(Session *s);
int pm_play_easy(Session *s);
int pm_play_reverse(Session *s);
int pm_play_still(Session *s);
int pm_play_still_reverse(Session *s);

/* Turns while walking; the pan stays in -0.5..0.5. */
void pm_steer(Session *s, float by);

const Stair *pm_stair(const Session *s);
void pm_stair_history(Session *s);
int pm_stops(const Player *p);
void pm_show_first(Session *s, uint32_t anim);
void pm_snap_to_ladder(Mega *m, const Stair *t, float out);

/* stick.c: momentum and turn, from the keys or the joystick. The buttons
 * are read already. `listing`: the inventory or the Remora is up. */
typedef enum { STICK_FLOOR, STICK_STAIRS, STICK_STAIR_STOOD, STICK_LADDER } StickWhere;
void pm_read_ways(Session *s, StickWhere w, int listing);

#endif
