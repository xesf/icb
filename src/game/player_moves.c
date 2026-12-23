/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * player_moves.c
 *
 * What the player's states of both games share. See player_moves.h.
 */
#include "player_moves.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "motion.h"
#include "raj.h"

/* The states that play an animation, by game: In Cold Blood's 12, 14, 15,
 * 16, 18 and 34. El Dorado has no fast one and no still reverse. */
enum { HOW_NORMAL, HOW_FAST, HOW_EASY, HOW_REVERSE, HOW_STILL, HOW_STILL_REVERSE };
static const int32_t how_states[2][6] = {
    { PLAYER_NEW_ANIM, PLAYER_ANIM_FAST, PLAYER_ANIM_EASY, PLAYER_ANIM_REVERSE, PLAYER_ANIM_STILL,
      PLAYER_ANIM_STILL_REVERSE },
    { ED_PLAYER_NEW_ANIM, ED_PLAYER_NEW_ANIM, ED_PLAYER_ANIM_EASY, ED_PLAYER_ANIM_REVERSE, ED_PLAYER_ANIM_STILL,
      ED_PLAYER_ANIM_STILL },
};

ObjectLogic *pm_logic(Session *s) { return &s->logic[s->player_id]; }
Mega *pm_mega(Session *s) { return s->logic[s->player_id].mega; }

/* 0x435070 and 0x435090: the weapon set, and its animations. */
void pm_set_weapon(Session *s, uint32_t weapon)
{
    Mega *m = pm_mega(s);

    m->weapon = weapon;
    vox_init(&m->vox, s->game->el_dorado, &s->outfits, s->root, m->character, m->outfit, weapon);
    pm_logic(s)->anim = anim_slots(s->game->el_dorado)->stand;
    pm_logic(s)->anim_step = 0;
}

/* The animation's .raj and frame count; NULL if the outfit has none. */
const uint8_t *pm_anim_info(Session *s, uint32_t anim, uint32_t *frames)
{
    VoxImage *v = &pm_mega(s)->vox;
    uint32_t size = 0;
    const uint8_t *raj = vox_has(v, anim) ? vox_raj(v, anim, &size) : NULL;

    *frames = raj_frames(raj, size);
    return *frames ? raj : NULL;
}

/* Is this the animation's last step? The last frame repeats the first. */
int pm_at_end(Session *s, uint32_t ahead)
{
    uint32_t frames;

    return pm_anim_info(s, (uint32_t)pm_logic(s)->anim, &frames) == NULL || pm_logic(s)->anim_step + ahead >= frames - 1;
}

/* ------------------------------------------------------------------ */
/* Changing state. Each takes the state to be in once an animation has
 * played; without the animation, that state starts at once. */

static int missing(Session *s, int32_t state, uint32_t anim)
{
    uint32_t frames;

    if (pm_anim_info(s, anim, &frames) != NULL)
        return 0;
    fprintf(stderr, "start_new_mode missing anim caps %s\n", anim_name(s->game->el_dorado, (int)anim));
    pm_logic(s)->anim_step = 0;
    s->player.state = state;
    return 1;
}

static void play(Session *s, int how, int32_t state, uint32_t anim, uint32_t step)
{
    s->player.state = how_states[s->game->el_dorado != 0][how];
    s->player.after_anim = state;
    pm_logic(s)->anim = (int32_t)anim;
    pm_logic(s)->anim_step = step;
}

/* 0x4576e0 */
void pm_go_to(Session *s, int32_t state)
{
    pm_logic(s)->anim_step = 0;
    s->player.state = state;
}

/* 0x457b30: from its first frame, moving with it. */
void pm_start(Session *s, int32_t state, uint32_t anim)
{
    if (!missing(s, state, anim))
        play(s, HOW_NORMAL, state, anim, 0);
}

/* 0x457e50: backwards, from its last. */
void pm_start_reverse(Session *s, int32_t state, uint32_t anim)
{
    uint32_t frames;

    if (missing(s, state, anim))
        return;
    pm_anim_info(s, anim, &frames);
    play(s, HOW_REVERSE, state, anim, frames - 2);
}

/* 0x457dc0: on the spot. */
void pm_start_still(Session *s, int32_t state, uint32_t anim)
{
    if (!missing(s, state, anim))
        play(s, HOW_STILL, state, anim, 0);
}

/* 0x457e20: on the spot, backwards. */
void pm_start_still_reverse(Session *s, int32_t state, uint32_t anim)
{
    uint32_t frames;

    if (missing(s, state, anim))
        return;
    pm_anim_info(s, anim, &frames);
    play(s, HOW_STILL_REVERSE, state, anim, frames - 2);
}

/* 0x457bc0: through barriers; the last frame's move is made now, so that
 * the animations of stairs and ladders join. */
void pm_start_easy(Session *s, int32_t state, uint32_t anim)
{
    uint32_t frames;

    if (missing(s, state, anim))
        return;
    pm_anim_info(s, anim, &frames);
    play(s, HOW_EASY, state, anim, frames - 2);
    motion_easy_frame(s, (uint32_t)s->player_id, anim, 1);
    pm_logic(s)->anim_step = 0;
}

/* The frame of anim whose legs are nearest to those shown, from first,
 * without the last few. */
static uint32_t nearest_leg(Session *s, uint32_t anim, int32_t leg, uint32_t first, uint32_t last, int32_t *best)
{
    uint32_t frames, f, at = first;
    const uint8_t *raj = pm_anim_info(s, anim, &frames);

    *best = 1000000;
    for (f = first; raj != NULL && f + last < frames; f++) {
        int32_t d = abs(raj_frame_leg(raj, f) - leg);

        if (d < *best) {
            *best = d;
            at = f;
        }
    }
    return at;
}

static int32_t leg_now(Session *s)
{
    uint32_t frames;
    const uint8_t *raj = pm_anim_info(s, (uint32_t)pm_logic(s)->anim, &frames);

    return raj != NULL && pm_logic(s)->anim_step < frames ? raj_frame_leg(raj, pm_logic(s)->anim_step) : 0;
}

/* 0x457720: straight into a state, its animation in step. */
void pm_join(Session *s, int32_t state, uint32_t anim)
{
    int32_t d;
    uint32_t f = nearest_leg(s, anim, leg_now(s), 0, 1, &d);

    pm_logic(s)->anim = (int32_t)anim;
    pm_logic(s)->anim_step = f;
    s->player.state = state;
}

/* 0x457910: in step, two frames a cycle. ED 0x4582b0: at the usual
 * speed, from the frame after the nearest, which is not the first or
 * the last two. */
void pm_start_in_step(Session *s, int32_t state, uint32_t anim)
{
    int32_t d;
    uint32_t frames, f;

    if (missing(s, state, anim))
        return;
    if (s->game->el_dorado) {
        pm_anim_info(s, anim, &frames);
        f = nearest_leg(s, anim, leg_now(s), 1, 2, &d) + 1;
        if (f >= frames)
            f = 0;
    } else {
        f = nearest_leg(s, anim, leg_now(s), 0, 1, &d);
    }
    play(s, HOW_FAST, state, anim, f);
}

/* 0x457f20: the one of two that is nearer in step. */
void pm_start_nearer(Session *s, int32_t state, uint32_t a, uint32_t b)
{
    int32_t leg = leg_now(s), da, db;
    uint32_t fa, fb;

    if (missing(s, state, a) || missing(s, state, b))
        return;
    fa = nearest_leg(s, a, leg, 0, 1, &da);
    fb = nearest_leg(s, b, leg, 0, 1, &db);
    play(s, HOW_FAST, state, db < da ? b : a, db < da ? fb : fa);
}

/* ------------------------------------------------------------------ */
/* Playing an animation (states 12 to 18 and 34). */

static int done(Session *s)
{
    pm_logic(s)->anim_step = 0;
    s->player.state = s->player.after_anim;
    return 1;
}

/* 0x4587f0 */
int pm_play_anim(Session *s)
{
    ObjectLogic *L = pm_logic(s);
    int ok;

    if (pm_at_end(s, 1))
        return done(s);
    ok = motion_frame_retry(s, (uint32_t)s->player_id, (uint32_t)L->anim, 1, 1);
    if (!s->game->el_dorado && L->anim >= 60 && L->anim <= 62 && L->anim_step == 6)   /* loading */
        sound_flat(s, "add_clip", "adding clip", 127, 0);
    return ok ? 0 : done(s);
}

/* 0x458740 */
int pm_play_fast(Session *s)
{
    if (pm_at_end(s, 2))
        return done(s);
    return motion_frame_retry(s, (uint32_t)s->player_id, (uint32_t)pm_logic(s)->anim, 1, 2) ? 0 : done(s);
}

/* 0x4588e0 */
int pm_play_easy(Session *s)
{
    if (pm_at_end(s, 1))
        return done(s);
    motion_easy_frame(s, (uint32_t)s->player_id, (uint32_t)pm_logic(s)->anim, 1);
    return 0;
}

/* 0x458a20 */
int pm_play_reverse(Session *s)
{
    if (pm_logic(s)->anim_step == 0)
        return done(s);
    return motion_reverse_retry(s, (uint32_t)s->player_id, (uint32_t)pm_logic(s)->anim, 1, 1) ? 0 : done(s);
}

/* 0x458970 */
int pm_play_still(Session *s)
{
    if (pm_at_end(s, 1)) {
        s->player.state = s->player.after_anim;   /* on the last frame */
        return 1;
    }
    pm_logic(s)->anim_step++;
    return 0;
}

/* 0x4589f0 */
int pm_play_still_reverse(Session *s)
{
    if (pm_logic(s)->anim_step == 0) {
        s->player.state = s->player.after_anim;
        return 1;
    }
    pm_logic(s)->anim_step--;
    return 0;
}

/* Turns while walking; the pan stays in -0.5..0.5. */
void pm_steer(Session *s, float by)
{
    ObjectLogic *L = pm_logic(s);

    if (s->player.turn == PLAYER_TURN_LEFT) {
        L->pan += by;
        if (!(L->pan < 0.5f))
            L->pan -= 1.0f;
    } else if (s->player.turn == PLAYER_TURN_RIGHT) {
        L->pan -= by;
        if (L->pan <= -0.5f)
            L->pan += 1.0f;
    }
}

const Stair *pm_stair(const Session *s) { return &s->stairs.s[s->player.stair]; }

/* 0x4593a0: the stairs go into the floor history. */
void pm_stair_history(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = pm_logic(s);
    PlayerHistory *h;

    p->history_at = (p->history_at + 1) % PLAYER_HISTORY;
    h = &p->history[p->history_at];
    h->used = 1;
    h->floor = pm_stair(s)->owner;
    floors_update(&s->floors, &L->floor, L->mega->x, L->mega->floor_y_set ? L->mega->floor_y : L->mega->y, L->mega->z);
}

int pm_stops(const Player *p) { return p->momentum == PLAYER_STOP || p->momentum == PLAYER_BACK; }

void pm_show_first(Session *s, uint32_t anim)
{
    pm_logic(s)->anim = (int32_t)anim;
    pm_logic(s)->anim_step = 0;
}

/* 0x4334a0: in front of a ladder, `out` from it. */
void pm_snap_to_ladder(Mega *m, const Stair *t, float out)
{
    double a = ((double)t->pan + 0.5) * 6.2831855;

    m->x = (float)(sin(a) * out + t->x);
    m->z = (float)(cos(a) * out + t->z);
}

