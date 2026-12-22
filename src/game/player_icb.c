/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * player_icb.c
 *
 * In Cold Blood's player: the controls and the states they drive. See
 * docs/engine/player.md. The names of the states are ours; addresses are
 * In Cold Blood's.
 */
#include "player.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/hash.h"
#include "../core/random.h"
#include "motion.h"
#include "opcodes.h"
#include "raj.h"
#include "session.h"

/* The animations used (anim.c). */
enum {
    A_WALK = 0, A_WALK_STOP = 1, A_WALK_STOP_LEFT = 2, A_WALK_DRAW = 3, A_STAND = 4, A_STAND_WALK = 5,
    A_CROUCH_STAND = 10, A_RUN = 12, A_RUN_STOP = 13, A_RUN_DRAW = 14, A_SIDESTEP = 20, A_STEP_BACK = 21,
    A_STEP_FORWARD = 22, A_BUMP_STOP = 23, A_BUMP_STOP_LEFT = 24, A_SHOOT = 26, A_DRAW = 27, A_STRIKE = 28,
    A_LOW_STRIKE = 29, A_TURN = 31,
    A_UP_LEFT = 32, A_UP_RIGHT = 33, A_DOWN_LEFT = 34, A_DOWN_RIGHT = 35,
    A_UP_LEFT_STOP = 36, A_UP_RIGHT_STOP = 37, A_DOWN_LEFT_STOP = 38, A_DOWN_RIGHT_STOP = 39,
    A_UP_LEFT_TURN = 40, A_UP_RIGHT_TURN = 41, A_DOWN_LEFT_TURN = 42, A_DOWN_RIGHT_TURN = 43,
    A_RUN_UP_LEFT = 44, A_RUN_UP_RIGHT = 45, A_RUN_DOWN_LEFT = 46, A_RUN_DOWN_RIGHT = 47,
    A_CLIMB_UP_LEFT = 48, A_CLIMB_UP_RIGHT = 49, A_CLIMB_DOWN_LEFT = 50, A_CLIMB_DOWN_RIGHT = 51,
    A_CLIMB_UP_END = 52, A_CLIMB_DOWN_END = 53, A_CLIMB_UP_START = 54, A_CLIMB_DOWN_START = 56,
    A_SLIDE = 58, A_SLIDE_END = 59, A_LOAD = 60
};

/* The weapon sets (mega +828). */
enum { W_NONE = 0, W_GUN = 1, W_CROUCHED = 2, W_CROUCHED_GUN = 3 };

/* Pan a cycle, in turns (0x456210). */
#define TURN_ARMED   0.02f   /* +64 */
#define TURN_STOOD   0.01f   /* +68: added to the turning animation's */
#define TURN_WALK    0.02f   /* +76 */
#define TURN_RUN     0.04f   /* +80 */
#define TURN_CROUCH  0.01f   /* +84 */

#define STEP_HEIGHT  18.0f
#define RUNG_HEIGHT  24.0f

static ObjectLogic *logic(Session *s) { return &s->logic[s->player_id]; }
static Mega *mega(Session *s) { return s->logic[s->player_id].mega; }

static int is_armed(const Mega *m) { return m->weapon == W_GUN || m->weapon == W_CROUCHED_GUN; }
static int is_crouching(const Mega *m) { return m->weapon == W_CROUCHED || m->weapon == W_CROUCHED_GUN; }

/* 0x435070 and 0x435090: the weapon set, and its animations. */
static void set_weapon(Session *s, uint32_t weapon)
{
    Mega *m = mega(s);

    m->weapon = weapon;
    vox_init(&m->vox, 0, &s->outfits, s->root, m->character, m->outfit, weapon);
    logic(s)->anim = A_STAND;
    logic(s)->anim_step = 0;
}

/* The animation's .raj and frame count; NULL if the outfit has none. */
static const uint8_t *anim_info(Session *s, uint32_t anim, uint32_t *frames)
{
    VoxImage *v = &mega(s)->vox;
    uint32_t size = 0;
    const uint8_t *raj = vox_has(v, anim) ? vox_raj(v, anim, &size) : NULL;

    *frames = raj_frames(raj, size);
    return *frames ? raj : NULL;
}

/* Is this the animation's last step? The last frame repeats the first. */
static int at_end(Session *s, uint32_t ahead)
{
    uint32_t frames;

    return anim_info(s, (uint32_t)logic(s)->anim, &frames) == NULL || logic(s)->anim_step + ahead >= frames - 1;
}

/* ------------------------------------------------------------------ */
/* Changing state. Each takes the state to be in once an animation has
 * played; without the animation, that state starts at once. */

static int missing(Session *s, int32_t state, uint32_t anim)
{
    uint32_t frames;

    if (anim_info(s, anim, &frames) != NULL)
        return 0;
    fprintf(stderr, "start_new_mode missing anim caps %s\n", anim_name(0, (int)anim));
    logic(s)->anim_step = 0;
    s->player.state = state;
    return 1;
}

static void play(Session *s, int32_t how, int32_t state, uint32_t anim, uint32_t step)
{
    s->player.state = how;
    s->player.after_anim = state;
    logic(s)->anim = (int32_t)anim;
    logic(s)->anim_step = step;
}

/* 0x4576e0 */
static void go_to(Session *s, int32_t state)
{
    logic(s)->anim_step = 0;
    s->player.state = state;
}

/* 0x457b30: from its first frame, moving with it. */
static void start(Session *s, int32_t state, uint32_t anim)
{
    if (!missing(s, state, anim))
        play(s, PLAYER_NEW_ANIM, state, anim, 0);
}

/* 0x457e50: backwards, from its last. */
static void start_reverse(Session *s, int32_t state, uint32_t anim)
{
    uint32_t frames;

    if (missing(s, state, anim))
        return;
    anim_info(s, anim, &frames);
    play(s, PLAYER_ANIM_REVERSE, state, anim, frames - 2);
}

/* 0x457dc0: on the spot. */
static void start_still(Session *s, int32_t state, uint32_t anim)
{
    if (!missing(s, state, anim))
        play(s, PLAYER_ANIM_STILL, state, anim, 0);
}

/* 0x457e20: on the spot, backwards. */
static void start_still_reverse(Session *s, int32_t state, uint32_t anim)
{
    uint32_t frames;

    if (missing(s, state, anim))
        return;
    anim_info(s, anim, &frames);
    play(s, PLAYER_ANIM_STILL_REVERSE, state, anim, frames - 2);
}

/* 0x457bc0: through barriers; the last frame's move is made now, so that
 * the animations of stairs and ladders join. */
static void start_easy(Session *s, int32_t state, uint32_t anim)
{
    uint32_t frames;

    if (missing(s, state, anim))
        return;
    anim_info(s, anim, &frames);
    play(s, PLAYER_ANIM_EASY, state, anim, frames - 2);
    motion_easy_frame(s, (uint32_t)s->player_id, anim, 1);
    logic(s)->anim_step = 0;
}

/* The frame of anim whose legs are nearest to those shown. */
static uint32_t nearest_leg(Session *s, uint32_t anim, int32_t leg, int32_t *best)
{
    uint32_t frames, f, at = 0;
    const uint8_t *raj = anim_info(s, anim, &frames);

    *best = 1000000;
    for (f = 0; raj != NULL && f + 1 < frames; f++) {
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
    const uint8_t *raj = anim_info(s, (uint32_t)logic(s)->anim, &frames);

    return raj != NULL && logic(s)->anim_step < frames ? raj_frame_leg(raj, logic(s)->anim_step) : 0;
}

/* 0x457720: straight into a state, its animation in step. */
static void join(Session *s, int32_t state, uint32_t anim)
{
    int32_t d;
    uint32_t f = nearest_leg(s, anim, leg_now(s), &d);

    logic(s)->anim = (int32_t)anim;
    logic(s)->anim_step = f;
    s->player.state = state;
}

/* 0x457910: in step, two frames a cycle. */
static void start_in_step(Session *s, int32_t state, uint32_t anim)
{
    int32_t d;

    if (!missing(s, state, anim))
        play(s, PLAYER_ANIM_FAST, state, anim, nearest_leg(s, anim, leg_now(s), &d));
}

/* 0x457f20: the one of two that is nearer in step. */
static void start_nearer(Session *s, int32_t state, uint32_t a, uint32_t b)
{
    int32_t leg = leg_now(s), da, db;
    uint32_t fa, fb;

    if (missing(s, state, a) || missing(s, state, b))
        return;
    fa = nearest_leg(s, a, leg, &da);
    fb = nearest_leg(s, b, leg, &db);
    play(s, PLAYER_ANIM_FAST, state, db < da ? b : a, db < da ? fb : fa);
}

/* ------------------------------------------------------------------ */
/* Playing an animation (states 12 to 18 and 34). */

static int done(Session *s)
{
    logic(s)->anim_step = 0;
    s->player.state = s->player.after_anim;
    return 1;
}

/* 0x4587f0 */
static int play_anim(Session *s)
{
    ObjectLogic *L = logic(s);
    int ok;

    if (at_end(s, 1))
        return done(s);
    ok = motion_frame_retry(s, (uint32_t)s->player_id, (uint32_t)L->anim, 1, 1);
    /* (On frame 6 of the loading ones the original plays "add_clip".) */
    return ok ? 0 : done(s);
}

/* 0x458740 */
static int play_fast(Session *s)
{
    if (at_end(s, 2))
        return done(s);
    return motion_frame_retry(s, (uint32_t)s->player_id, (uint32_t)logic(s)->anim, 1, 2) ? 0 : done(s);
}

/* 0x4588e0 */
static int play_easy(Session *s)
{
    if (at_end(s, 1))
        return done(s);
    motion_easy_frame(s, (uint32_t)s->player_id, (uint32_t)logic(s)->anim, 1);
    return 0;
}

/* 0x458a20 */
static int play_reverse(Session *s)
{
    if (logic(s)->anim_step == 0)
        return done(s);
    return motion_reverse_retry(s, (uint32_t)s->player_id, (uint32_t)logic(s)->anim, 1, 1) ? 0 : done(s);
}

/* 0x458970 */
static int play_still(Session *s)
{
    if (at_end(s, 1)) {
        s->player.state = s->player.after_anim;   /* on the last frame */
        return 1;
    }
    logic(s)->anim_step++;
    return 0;
}

/* 0x4589f0 */
static int play_still_reverse(Session *s)
{
    if (logic(s)->anim_step == 0) {
        s->player.state = s->player.after_anim;
        return 1;
    }
    logic(s)->anim_step--;
    return 0;
}

/* ------------------------------------------------------------------ */

/* The characters that see the player and are evil run their scripts
 * again: 0x45b570, or 0x45b4a0 for all but the target. */
static void alert(Session *s, int spare_target)
{
    uint32_t i;

    for (i = 0; i < s->mega_list_count; i++) {
        uint32_t id = s->mega_list[i];
        ObjectLogic *L = &s->logic[id];

        if (L->mega == NULL || !L->mega->evil || !sight_bit(s->sight.sees, id, (uint32_t)s->player_id))
            continue;
        if (spare_target && s->player.has_target && (uint32_t)s->player.target == id)
            continue;
        L->context_request = 1;
    }
}

/* 0x45b240 */
static void feet_quiet(Session *s)
{
    memset(s->player.feet, 0, sizeof(s->player.feet));
}

static ObjectLogic *target(Session *s)
{
    return s->player.has_target ? &s->logic[s->player.target] : NULL;
}

/* The still state for the way the player stands, kept to go back to. */
static void stand_by(Session *s)
{
    Player *p = &s->player;

    p->state = is_crouching(mega(s)) ? PLAYER_CROUCHED : is_armed(mega(s)) ? PLAYER_ARMED : PLAYER_STOOD;
    p->previous = p->state;
}

/* 0x45bfe0: the interact button runs the target's interaction script,
 * not at a lift, whose own script takes the button. Objects registered
 * for it are used by walking into reach. Returns 0 when one started. */
static int interact(Session *s)
{
    Player *p = &s->player;
    int32_t anim = logic(s)->anim, i;
    int go = 0;

    if (p->has_target && (anim == A_WALK || anim == A_RUN))
        for (i = 0; i < AUTO_INTERACT_MAX; i++)
            if (s->auto_interact[i] == p->target + 1)
                go = 1;
    if (!go) {
        if (!(p->buttons & PLAYER_BUTTON_INTERACT)) {
            p->latch_interact = 0;
            return 1;
        }
        if (!p->has_target || p->latch_interact || p->at_lift)
            return 1;
        p->latch_interact = 1;
        stand_by(s);
    }
    session_run_interact(s, (uint32_t)p->target);
    return 0;
}

/* 0x456760: the attack button, with no gun out. Strikes, or runs the
 * target's "strike" script if it has one of its own
 * (fn_set_strike_overide). A friend close by is not struck. */
static int attack(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = logic(s), *it = target(s);
    int32_t r;

    if (!(p->buttons & PLAYER_BUTTON_ATTACK)) {
        p->latch_attack = 0;
        return 1;
    }
    if (p->latch_attack)
        return 1;
    p->latch_attack = 1;
    if (it && it->image_type == 1 && it->mega && !it->mega->evil) {
        float dx = it->mega->x - L->mega->x, dz = it->mega->z - L->mega->z;

        if ((double)dx * dx + (double)dz * dz < 40000.0)
            return 0;
    }
    if (it && it->mega && it->mega->strike_override) {
        if (is_crouching(it->mega))
            return 1;
        if (!session_call_socket(s, (uint32_t)p->target, "strike", &r))
            fprintf(stderr, "strike script missing\n");
        return 0;
    }
    if (p->state == PLAYER_CROUCHED) {
        start(s, PLAYER_CROUCHED_STRIKE, A_CROUCH_STAND);
        return 0;
    }
    L->anim_step = 0;
    L->anim = A_STRIKE;
    p->state = PLAYER_STRIKE;
    if (it && it->image_type == 1 && msvc_rand() % 10 == 0)
        L->anim = A_LOW_STRIKE;
    return 0;
}

static int32_t bullets_per_clip(Session *s)
{
    return globals_get(&s->game->globals, hash_string("bullets_per_clip"), "bullets_per_clip", 1);
}

/* 0x45b1e0, 0x45b190 */
static void reload(Session *s)
{
    s->game->clips--;
    s->game->bullets = bullets_per_clip(s);
}

/* An object's own sound for it, or the default. */
static void gun_sound(Session *s, int which, const char *name)
{
    hearing_object_sound(s, s->player_id, logic(s)->sfx[which], name, name);
}

/* 0x456390: the attack button with the gun out. Returns 0 when it did
 * something. */
static int shoot(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *it = target(s);
    int32_t state = 0;

    if (!(p->buttons & PLAYER_BUTTON_ATTACK)) {
        p->latch_attack = 0;
        return 1;
    }
    if (p->latch_attack)
        return 1;
    if (s->game->bullets == 0) {
        if (s->game->clips == 0)
            return 1;
        reload(s);
        start(s, p->state == PLAYER_ARMED ? PLAYER_ARMED : PLAYER_ARMED_CROUCHED, A_LOAD);
        return 0;
    }
    if (it && it->mega && !it->mega->evil) {
        /* Not shot: spoken to, if it has a script for that. */
        if (!session_start_interaction(s, "non_evil_interact", (uint32_t)p->target))
            return 1;
        p->latch_attack = 1;
        p->state = is_armed(mega(s)) ? PLAYER_ARMED : PLAYER_STOOD;
        p->previous = p->state;
        return 0;
    }
    p->latch_attack = 1;
    if (it && it->mega && it->mega->shoot_override) {
        if (!session_call_socket(s, (uint32_t)p->target, "shoot", &state))
            fprintf(stderr, "shoot script missing\n");
        p->state = is_armed(mega(s)) ? PLAYER_ARMED : PLAYER_STOOD;
        p->previous = p->state;
        return 0;
    }
    gun_sound(s, 0, "gunshot");
    mega_lamp(s, mega(s), 1, 255, 255, 255, 0, 150, 100, 200);
    mega(s)->shot = 1;
    s->game->bullets--;
    if (it && session_call_socket(s, (uint32_t)p->target, "give_state", &state)) {
        if (state == 0) {
            int32_t r;

            if (!session_call_socket(s, (uint32_t)p->target, "gun_shot", &r))
                fprintf(stderr, "no gun_shot for object %s\n", object_name(&s->obj[p->target]));
            s->chi.fight = 1;
        }
    } else {
        gun_sound(s, 1, "ricochet");
        if (s->chi_id >= 0 && !sight_bit(s->sight.sees, (uint32_t)s->chi_id, (uint32_t)s->player_id))
            s->chi.fight = 1;
    }
    start(s, p->state == PLAYER_ARMED ? PLAYER_ARMED : PLAYER_ARMED_CROUCHED, A_SHOOT);
    return 0;
}

/* 0x456290 and 0x456310: the inventory and the Remora do not open yet;
 * the latches are kept. */
static void menu_buttons(Session *s)
{
    Player *p = &s->player;

    if (!(p->buttons & PLAYER_BUTTON_INVENTORY))
        p->latch_inventory = 0;
    else
        p->latch_inventory = 1;
    if (!(p->buttons & PLAYER_BUTTON_REMORA))
        p->latch_remora = 0;
    else
        p->latch_remora = 1;
}

/* Turns while walking; the pan stays in -0.5..0.5. */
static void steer(Session *s, float by)
{
    ObjectLogic *L = logic(s);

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

/* Turning on the spot: the turning animation, and more. */
static int turn_stood(Session *s, float more)
{
    ObjectLogic *L = logic(s);
    Player *p = &s->player;
    int32_t state = p->state;
    uint32_t frames;
    int left = p->turn == PLAYER_TURN_LEFT;

    if (p->turn == 0 || anim_info(s, A_TURN, &frames) == NULL)
        return 0;
    L->anim = A_TURN;
    motion_player_turn(s, (uint32_t)s->player_id, A_TURN, left);
    if (p->state == state) {   /* not onto stairs */
        L->pan += left ? more : -more;
        p->latch_forward = 0;
    }
    return 1;
}

/* The steps back and aside, the same standing, crouching and armed. */
static int small_steps(Session *s, int32_t state, int aside)
{
    Player *p = &s->player;

    if (p->momentum == PLAYER_STOP)
        p->latch_forward = 0;
    if (p->momentum == PLAYER_BACK && !p->latch_back) {
        start(s, state, A_STEP_BACK);
    } else if (aside && (p->buttons & PLAYER_BUTTON_SIDESTEP) && p->turn == PLAYER_TURN_LEFT) {
        start(s, state, A_SIDESTEP);
        p->latch_back = 0;
    } else if (aside && (p->buttons & PLAYER_BUTTON_SIDESTEP) && p->turn == PLAYER_TURN_RIGHT) {
        start_reverse(s, state, A_SIDESTEP);
        p->latch_back = 0;
    } else {
        return 0;
    }
    p->latch_forward = 0;
    return 1;
}

static int draws_gun(const Player *p)
{
    return p->has_gun && (p->buttons & PLAYER_BUTTON_ARM);
}

/* 0x459f50 */
static int stood(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = logic(s);
    Mega *m = L->mega;

    p->step_count = 0;
    L->anim = A_STAND;
    m->motion = 0;          /* 0x435040 */
    p->moved = 1;
    player_snap_to_height(s);
    player_footsteps(s, 0, 0);
    if (is_armed(m))
        set_weapon(s, W_NONE);   /* "just caught player in armed set" */
    if (!p->latch_forward && p->momentum == PLAYER_FORWARD) {
        start(s, PLAYER_WALKING, A_STAND_WALK);
        return 0;
    }
    if (small_steps(s, PLAYER_STOOD, 1) || turn_stood(s, TURN_STOOD))
        return 0;
    if (draws_gun(p)) {
        set_weapon(s, W_GUN);
        start(s, PLAYER_ARMED, A_DRAW);
        return 0;
    }
    if (p->buttons & PLAYER_BUTTON_CROUCH) {
        set_weapon(s, W_CROUCHED);
        start_still_reverse(s, PLAYER_CROUCHED, A_CROUCH_STAND);
        return 0;
    }
    L->anim_step = 0;
    menu_buttons(s);
    return 0;
}

/* A step of walking or running; 0 when something is in the way. */
static int stride(Session *s, uint32_t anim)
{
    int ok = motion_frame_retry(s, (uint32_t)s->player_id, anim, 1, 1);

    motion_wrap_frame(s, (uint32_t)s->player_id);
    return ok;
}

/* 0x45a430 */
static int walking(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = logic(s);

    if (is_armed(L->mega))
        set_weapon(s, W_NONE);
    p->step_count++;
    player_footsteps(s, 2, 0);
    L->anim = A_WALK;
    L->mega->motion = 0;
    p->moved = 1;
    if (draws_gun(p)) {
        feet_quiet(s);
        p->latch_forward = 1;
        set_weapon(s, W_GUN);
        start_in_step(s, PLAYER_ARMED, A_WALK_DRAW);
        return 0;
    }
    if (p->buttons & PLAYER_BUTTON_CROUCH) {
        feet_quiet(s);
        p->step_count = 0;
        set_weapon(s, W_CROUCHED);
        start_reverse(s, PLAYER_CREEPING, A_CROUCH_STAND);
        return 0;
    }
    if (p->momentum == PLAYER_RUN) {
        go_to(s, PLAYER_RUNNING);
        return 1;
    }
    if (p->momentum != PLAYER_FORWARD) {
        feet_quiet(s);
        start_nearer(s, PLAYER_STOOD, A_WALK_STOP, A_WALK_STOP_LEFT);
        return 0;
    }
    steer(s, TURN_WALK);
    if (!stride(s, A_WALK)) {
        p->latch_forward = 1;
        start_nearer(s, PLAYER_STOOD, A_BUMP_STOP, A_BUMP_STOP_LEFT);
    }
    return 0;
}

/* 0x45a650 */
static int running(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = logic(s);

    if (is_armed(L->mega))
        set_weapon(s, W_NONE);
    player_footsteps(s, 1, 0);
    L->anim = A_RUN;
    L->mega->motion = 1;
    p->moved = 1;
    if (draws_gun(p)) {
        feet_quiet(s);
        p->latch_forward = 1;
        set_weapon(s, W_GUN);
        start_in_step(s, PLAYER_ARMED, A_RUN_DRAW);
        return 0;
    }
    if (p->momentum == PLAYER_FORWARD) {
        join(s, PLAYER_WALKING, A_WALK);
        return 0;
    }
    if (p->momentum != PLAYER_RUN) {
        feet_quiet(s);
        start(s, PLAYER_STOOD, A_RUN_STOP);
        L->anim_step = 4;
        return 0;
    }
    steer(s, TURN_RUN);
    if (!stride(s, A_RUN)) {
        p->latch_forward = 1;
        start_nearer(s, PLAYER_STOOD, A_BUMP_STOP, A_BUMP_STOP_LEFT);
    }
    return 0;
}

/* 0x45a2c0: walking crouched. */
static int creeping(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = logic(s);

    if (!(p->buttons & PLAYER_BUTTON_CROUCH)) {
        start(s, PLAYER_RISE, A_CROUCH_STAND);
        return 0;
    }
    L->anim = A_WALK;
    L->mega->motion = 0;
    p->moved = 1;
    player_footsteps(s, 0, 0);
    if (p->momentum != PLAYER_FORWARD) {
        go_to(s, PLAYER_CROUCHED);
        return 0;
    }
    steer(s, TURN_WALK);
    if (!stride(s, A_WALK)) {
        p->latch_forward = 1;
        go_to(s, PLAYER_CROUCHED);
        return 0;
    }
    /* Unlike the others, this does not ask whether there is a gun. */
    if (p->buttons & PLAYER_BUTTON_ARM) {
        p->latch_forward = 1;
        set_weapon(s, W_CROUCHED_GUN);
        start(s, PLAYER_ARMED_CROUCHED, A_WALK_DRAW);
    }
    return 0;
}

/* 0x459d60 */
static int crouched(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = logic(s);

    L->anim = A_STAND;
    p->moved = 1;
    player_footsteps(s, 0, 0);
    if (is_armed(L->mega))
        set_weapon(s, W_CROUCHED);   /* "just caught crouching player in armed set!" */
    if (!(p->buttons & PLAYER_BUTTON_CROUCH)) {
        start_still(s, PLAYER_RISE, A_CROUCH_STAND);
        return 0;
    }
    if (!p->latch_forward && p->momentum == PLAYER_FORWARD) {
        go_to(s, PLAYER_CREEPING);
        return 0;
    }
    if (small_steps(s, PLAYER_CROUCHED, 0))
        return 0;
    if (p->turn != 0) {
        turn_stood(s, TURN_CROUCH);
        return 0;
    }
    if (draws_gun(p)) {
        set_weapon(s, W_CROUCHED_GUN);
        start(s, PLAYER_ARMED_CROUCHED, A_DRAW);
        return 0;
    }
    L->anim_step = 0;
    menu_buttons(s);
    return 0;
}

/* 0x4598d0, and 0x459b30 crouched: the gun is out while the arm button
 * is held. The inventory button loads it. */
static int aiming(Session *s, int down)
{
    Player *p = &s->player;
    ObjectLogic *L = logic(s);
    int32_t state = down ? PLAYER_ARMED_CROUCHED : PLAYER_ARMED;

    if (!(p->buttons & PLAYER_BUTTON_ARM)) {
        start_reverse(s, down ? PLAYER_HOLSTER_CROUCHED : PLAYER_HOLSTER, A_DRAW);
        return 0;
    }
    if (!down && L->anim != A_STAND)
        alert(s, 0);
    L->anim = A_STAND;
    p->moved = 1;
    if (!(p->buttons & PLAYER_BUTTON_INVENTORY)) {
        p->latch_inventory = 0;
    } else if (!p->latch_inventory && s->game->clips && s->game->bullets < bullets_per_clip(s)) {
        p->latch_inventory = 1;
        reload(s);
        start(s, state, A_LOAD);
        return 0;
    }
    if (p->momentum == PLAYER_FORWARD && !p->latch_forward) {
        start(s, state, A_STEP_FORWARD);
        p->state = PLAYER_ARMED_STEP;
        return 0;
    }
    if (small_steps(s, state, 1))
        return 0;
    if (p->turn != 0) {
        turn_stood(s, TURN_ARMED);
        return 0;
    }
    if (!down && (p->buttons & PLAYER_BUTTON_CROUCH)) {
        set_weapon(s, W_CROUCHED_GUN);
        start_reverse(s, PLAYER_ARMED_CROUCHED, A_CROUCH_STAND);
        return 0;
    }
    if (down && !(p->buttons & PLAYER_BUTTON_CROUCH)) {
        start(s, PLAYER_ARMED_RISE, A_CROUCH_STAND);
        return 0;
    }
    L->anim_step = 0;
    return 0;
}

/* 0x458280: the blow lands on the animation's frame with the hand
 * marker: an evil character within 150 of the hand gets its "see_ko"
 * script if it saw the player, else "ko"; a prop its "ko". */
static int striking(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = logic(s), *it = target(s);
    uint32_t frames;
    const uint8_t *raj;
    RajMarker hand, org;
    double a, dx, dz;
    int32_t r;
    int sees;

    if (draws_gun(p)) {
        set_weapon(s, W_GUN);
        start(s, PLAYER_ARMED, A_DRAW);
        return 0;
    }
    if (at_end(s, 1) || !motion_frame_retry(s, (uint32_t)s->player_id, (uint32_t)L->anim, 1, 1)) {
        go_to(s, PLAYER_STOOD);
        return 1;
    }
    raj = anim_info(s, (uint32_t)L->anim, &frames);
    if (raj == NULL || L->anim_step >= frames || raj_marker_count(raj, L->anim_step) <= 1)
        return 0;
    hand = raj_marker(raj, L->anim_step, 1);
    if (hand.type != RAJ_MARKER_INT) {
        alert(s, 0);
        return 0;
    }
    if (it && it->image_type == 0) {
        session_call_socket(s, (uint32_t)p->target, "ko", &r);
        alert(s, 0);
        return 0;
    }
    if (it == NULL || it->mega == NULL || it->status == OBJ_STATUS_HELD || !it->mega->evil) {
        alert(s, 0);
        return 0;
    }
    if (it->mega->dead || is_crouching(it->mega))
        return 0;
    org = raj_marker(raj, 0, 0);
    a = (double)L->pan * 6.2831855;
    dx = (double)hand.x - org.x;
    dz = (double)hand.z - org.z;
    if (!(fabs(sin(a) * dz + cos(a) * dx + L->mega->x - it->mega->x) < 150.0) ||
        !(fabs(cos(a) * dz - sin(a) * dx + L->mega->z - it->mega->z) < 150.0)) {
        alert(s, 0);
        return 0;
    }
    sees = sight_bit(s->sight.sees, (uint32_t)p->target, (uint32_t)s->player_id);
    if (!session_call_socket(s, (uint32_t)p->target, sees ? "see_ko" : "ko", &r))
        fprintf(stderr, "no %s script for object %s\n", sees ? "see_ko" : "ko", object_name(&s->obj[p->target]));
    alert(s, 1);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Stairs and ladders. The player climbs a step (or on a run two) with
 * each animation; the height changes when the next one starts. */

static const Stair *stair(const Session *s) { return &s->stairs.s[s->player.stair]; }

/* 0x4593a0: the stairs go into the floor history. */
static void stair_history(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = logic(s);
    PlayerHistory *h;

    p->history_at = (p->history_at + 1) % PLAYER_HISTORY;
    h = &p->history[p->history_at];
    h->used = 1;
    h->floor = stair(s)->owner;
    floors_update(&s->floors, &L->floor, L->mega->x, L->mega->floor_y_set ? L->mega->floor_y : L->mega->y, L->mega->z);
}

/* 0x459310: off the stairs, walking or running on. */
static void leave_stairs(Session *s)
{
    player_snap_to_height(s);
    if (!stair(s)->is_stair)
        s->player.state = PLAYER_STOOD;
    else if (s->player.momentum == PLAYER_RUN)
        start_in_step(s, PLAYER_RUNNING, A_RUN);
    else
        start_in_step(s, PLAYER_WALKING, A_WALK);
}

/* "stair correction system ran out of space": back to the last crumb. */
static int stairs_lost(Session *s)
{
    Mega *m = mega(s);

    fprintf(stderr, "stair correction system ran out of space\n");
    m->x = s->player.crumb_last[0];
    m->y = s->player.crumb_last[1];
    m->z = s->player.crumb_last[2];
    s->player.state = PLAYER_STOOD;
    return 0;
}

static void next_step(Session *s, int32_t state, uint32_t left, uint32_t right, int steps)
{
    Player *p = &s->player;

    start_easy(s, state, p->stair_left ? left : right);
    p->stair_left = !p->stair_left;
    p->stair_climbed = 1;
    p->stair_step = (uint8_t)(p->stair_step + steps);
}

static int stops(const Player *p) { return p->momentum == PLAYER_STOP || p->momentum == PLAYER_BACK; }

/* Turns round on the stairs: the steps already climbed are those left. */
static int turn_on_stairs(Session *s)
{
    Player *p = &s->player;
    uint32_t left = p->stair_up ? A_UP_RIGHT_TURN : A_DOWN_RIGHT_TURN;
    uint32_t right = p->stair_up ? A_UP_LEFT_TURN : A_DOWN_LEFT_TURN;

    start(s, PLAYER_STAIR_TURNED, p->stair_left ? left : right);
    p->state = PLAYER_ANIM_EASY;
    p->stair_up = !p->stair_up;
    p->stair_step = (uint8_t)(stair(s)->units - p->stair_step + 1);
    return 1;
}

/* 0x458ce0. So that going up and down again ends where it began, the
 * place of every step is kept going up, and used the next time. */
static int on_stairs(Session *s)
{
    Player *p = &s->player;
    Mega *m = mega(s);
    int units = stair(s)->units, up = p->stair_up;

    if (p->stair_climbed)
        m->y += up ? STEP_HEIGHT : -STEP_HEIGHT;
    if (p->stair_step == units) {
        if (up ? p->stair_began_up : !p->stair_began_up)
            stair_history(s);
        leave_stairs(s);
        return 0;
    }
    if (up) {
        if (p->stair_place + 1 >= PLAYER_STAIR_PLACES)
            return stairs_lost(s);
        p->stair_place++;
        if (p->stair_at[p->stair_place].used) {
            m->x = p->stair_at[p->stair_place].x;
            m->z = p->stair_at[p->stair_place].z;
        } else {
            p->stair_at[p->stair_place].used = 1;
            p->stair_at[p->stair_place].x = m->x;
            p->stair_at[p->stair_place].z = m->z;
        }
    } else {
        if (p->stair_place == 0)
            return stairs_lost(s);
        p->stair_place--;
    }
    if (p->stair_step > 1 && p->stair_step < units - 1) {
        if (stops(p)) {
            if (up)
                start_still(s, PLAYER_STAIR_STOOD, p->stair_left ? A_UP_RIGHT_STOP : A_UP_LEFT_STOP);
            else
                start_still(s, PLAYER_STAIR_STOOD, p->stair_left ? A_DOWN_RIGHT_STOP : A_DOWN_LEFT_STOP);
            return 1;
        }
        if (p->turn != 0 && (up || p->stair_step + 1 != units))
            return turn_on_stairs(s);
    }
    if (up)
        next_step(s, PLAYER_STAIRS, A_UP_LEFT, A_UP_RIGHT, 1);
    else
        next_step(s, PLAYER_STAIRS, A_DOWN_LEFT, A_DOWN_RIGHT, 1);
    return 1;
}

/* 0x458a80: running, two steps at a time. */
static int on_stairs_running(Session *s)
{
    Player *p = &s->player;
    int left = stair(s)->units - p->stair_step, up = p->stair_up;

    if (p->stair_climbed)
        mega(s)->y += up ? 2 * STEP_HEIGHT : -2 * STEP_HEIGHT;
    if (left == 1) {
        start_still(s, PLAYER_STAIR_STOOD, up ? A_UP_RIGHT_STOP : A_DOWN_RIGHT_STOP);
        return 1;
    }
    if (left <= 0) {
        if (up ? p->stair_began_up : !p->stair_began_up)
            stair_history(s);
        leave_stairs(s);
        return 0;
    }
    if (up)
        p->stair_place = p->stair_place + 2 < PLAYER_STAIR_PLACES ? p->stair_place + 2 : PLAYER_STAIR_PLACES - 1;
    else
        p->stair_place = p->stair_place >= 2 ? p->stair_place - 2 : 0;
    if (p->stair_step > 2 && (up ? stops(p) : p->momentum == PLAYER_STOP)) {
        if (up)
            start_still(s, PLAYER_STAIR_STOOD, p->stair_left ? A_UP_RIGHT_STOP : A_UP_LEFT_STOP);
        else
            start_still(s, PLAYER_STAIR_STOOD, p->stair_left ? A_DOWN_RIGHT_STOP : A_DOWN_LEFT_STOP);
        return 1;
    }
    if (up)
        next_step(s, PLAYER_STAIRS_RUN, A_RUN_UP_LEFT, A_RUN_UP_RIGHT, 2);
    else
        next_step(s, PLAYER_STAIRS_RUN, A_RUN_DOWN_LEFT, A_RUN_DOWN_RIGHT, 2);
    return 1;
}

/* 0x4591a0: standing on the stairs. */
static int stood_on_stairs(Session *s)
{
    Player *p = &s->player;

    if (!stops(p)) {
        int climbed = p->stair_climbed;

        if (p->stair_up)
            next_step(s, PLAYER_STAIRS, A_UP_LEFT, A_UP_RIGHT, 1);
        else
            next_step(s, PLAYER_STAIRS, A_DOWN_LEFT, A_DOWN_RIGHT, 1);
        p->stair_climbed = (uint8_t)climbed;
        return 1;
    }
    if (p->turn != 0 && (p->stair_up || p->stair_step + 1 != stair(s)->units))
        return turn_on_stairs(s);
    return 0;
}

/* 0x456e90, state 25 */
static int turned_on_stairs(Session *s)
{
    Player *p = &s->player;

    logic(s)->pan = stair(s)->pan;
    if (p->stair_up != stair(s)->up)
        logic(s)->pan += 0.5f;
    p->state = PLAYER_STAIRS;
    return 1;
}

static void show_first(Session *s, uint32_t anim)
{
    logic(s)->anim = (int32_t)anim;
    logic(s)->anim_step = 0;
}

/* 0x4594a0: on a ladder; forward is up, back down, run slides. */
static int on_ladder(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = logic(s);
    Mega *m = L->mega;
    int units = stair(s)->units;

    L->pan = stair(s)->walk_pan;
    if (p->stair_up) {
        if (p->stair_climbed)
            m->y += RUNG_HEIGHT;
        if (p->stair_step == units - 5) {
            if (p->stair_began_up)
                stair_history(s);
            s->ladder_top = 1;
            start_easy(s, PLAYER_LADDER_OFF_TOP, A_CLIMB_UP_END);
            return 1;
        }
        if (p->momentum == PLAYER_STOP) {
            p->stair_climbed = 0;
            show_first(s, p->stair_left ? A_CLIMB_UP_LEFT : A_CLIMB_UP_RIGHT);
            return 0;
        }
        if (p->momentum == PLAYER_BACK) {
            p->stair_climbed = 0;
            p->stair_up = 0;
            p->stair_step = (uint8_t)(units - p->stair_step);
            p->stair_left = !p->stair_left;
            return 1;
        }
        if (p->momentum == PLAYER_RUN) {
            p->stair_step = (uint8_t)(units - p->stair_step);
            if (!p->stair_began_up)
                stair_history(s);
            show_first(s, A_SLIDE);
            p->state = PLAYER_LADDER_SLIDE;
            return 1;
        }
        next_step(s, PLAYER_LADDER, A_CLIMB_UP_LEFT, A_CLIMB_UP_RIGHT, 1);
    } else {
        L->pan += 0.5f;
        if (p->stair_climbed)
            m->y -= RUNG_HEIGHT;
        if (p->stair_step == units) {
            if (!p->stair_began_up)
                stair_history(s);
            m->y -= RUNG_HEIGHT;
            m->shadows = 1;
            start_easy(s, PLAYER_LADDER_OFF_FOOT, A_CLIMB_DOWN_END);
            return 1;
        }
        if (p->momentum == PLAYER_STOP) {
            p->stair_climbed = 0;
            show_first(s, p->stair_left ? A_CLIMB_DOWN_LEFT : A_CLIMB_DOWN_RIGHT);
            return 0;
        }
        if (p->momentum == PLAYER_FORWARD) {
            p->stair_climbed = 0;
            p->stair_up = 1;
            p->stair_step = (uint8_t)(units - p->stair_step);
            p->stair_left = !p->stair_left;
            return 1;
        }
        if (p->buttons & PLAYER_BUTTON_RUN) {
            if (!p->stair_began_up)
                stair_history(s);
            L->pan = stair(s)->walk_pan;
            show_first(s, A_SLIDE);
            p->state = PLAYER_LADDER_SLIDE;
            return 1;
        }
        next_step(s, PLAYER_LADDER, A_CLIMB_DOWN_LEFT, A_CLIMB_DOWN_RIGHT, 1);
    }
    m->shadows = 0;
    s->ladder_top = 0;
    return 1;
}

/* 0x459810 */
static int sliding(Session *s)
{
    Player *p = &s->player;
    Mega *m = mega(s);

    if (p->stair_step == stair(s)->units + 1) {
        player_snap_to_height(s);
        m->shadows = 1;
        start_easy(s, PLAYER_STOOD, A_SLIDE_END);
        return 1;
    }
    m->shadows = 0;
    m->y -= RUNG_HEIGHT;
    s->ladder_top = 0;
    p->stair_step++;
    return 0;
}

/* 0x4334a0: in front of a ladder, `out` from it. */
static void snap_to_ladder(Mega *m, const Stair *t, float out)
{
    double a = ((double)t->pan + 0.5) * 6.2831855;

    m->x = (float)(sin(a) * out + t->x);
    m->z = (float)(cos(a) * out + t->z);
}

/* 0x409880 (part): the player steps onto stairs or a ladder. */
int player_take_stairs(Session *s, uint32_t index)
{
    Player *p = &s->player;
    const Stair *t = &s->stairs.s[index];
    Mega *m = mega(s);

    logic(s)->pan = t->pan;
    p->stair = (uint8_t)index;
    p->stair_step = 0;
    p->stair_up = p->stair_began_up = t->up;
    p->stair_climbed = 0;
    if (t->is_stair) {
        uint32_t i;

        p->state = m->motion == 1 ? PLAYER_STAIRS_RUN : PLAYER_STAIRS;
        p->stair_place = t->up ? 0 : PLAYER_STAIR_PLACES - 1;
        for (i = 0; i < PLAYER_STAIR_PLACES; i++)
            p->stair_at[i].used = 0;
        return MOTION_OK;
    }
    p->stair_left = 0;
    if (t->up) {
        snap_to_ladder(m, t, 25.0f);
        p->stair_climbed = 1;
        start_easy(s, PLAYER_LADDER, A_CLIMB_UP_START);
    } else {
        m->shadows = 0;
        snap_to_ladder(m, t, 70.0f);
        s->ladder_top = 1;
        start_easy(s, PLAYER_LADDER_ON_TOP, A_CLIMB_DOWN_START);
    }
    return MOTION_STAIRS;
}

/* ------------------------------------------------------------------ */

/* 0x45c390, the part for the keyboard. The controls can be held: what
 * is new is up to the states. */
static void read_controls(Session *s)
{
    static const uint8_t bits[8][2] = {
        { PCTRL_ATTACK, PLAYER_BUTTON_ATTACK },       { PCTRL_INTERACT, PLAYER_BUTTON_INTERACT },
        { PCTRL_INVENTORY, PLAYER_BUTTON_INVENTORY }, { PCTRL_ARM, PLAYER_BUTTON_ARM },
        { PCTRL_REMORA, PLAYER_BUTTON_REMORA },       { PCTRL_CROUCH, PLAYER_BUTTON_CROUCH },
        { PCTRL_SIDESTEP, PLAYER_BUTTON_SIDESTEP },   { PCTRL_RUN, PLAYER_BUTTON_RUN },
    };
    Player *p = &s->player;
    const uint8_t *held = s->game->controls;
    int32_t st = p->state, next = p->after_anim;
    int climbing, i;

    p->turn = 0;
    p->buttons = 0;
    for (i = 0; i < 8; i++)
        if (held[bits[i][0]])
            p->buttons |= bits[i][1];
    if (st == PLAYER_LADDER_SLIDE)
        return;
    if (st == PLAYER_ANIM_EASY && next == PLAYER_LADDER_ON_TOP) {
        p->momentum = PLAYER_STOP;
        return;
    }
    climbing = (st >= PLAYER_STAIRS && st <= PLAYER_LADDER_OFF_FOOT) ||
               (next >= PLAYER_STAIRS && next <= PLAYER_STAIR_TURNED) ||
               (st == PLAYER_ANIM_EASY && next >= PLAYER_LADDER && next <= PLAYER_LADDER_SLIDE);
    if (p->buttons & PLAYER_BUTTON_RUN)
        p->momentum = st != PLAYER_STOOD ? PLAYER_RUN : PLAYER_FORWARD;
    else if (held[PCTRL_UP])
        p->momentum = !(p->buttons & PLAYER_BUTTON_SIDESTEP) || climbing ? PLAYER_FORWARD : PLAYER_STOP;
    else
        p->momentum = held[PCTRL_DOWN] ? PLAYER_BACK : PLAYER_STOP;
    p->turn = held[PCTRL_LEFT] ? PLAYER_TURN_LEFT : held[PCTRL_RIGHT] ? PLAYER_TURN_RIGHT : 0;
}

/* 0x456e90: one cycle of the player's state machine. */
int player_gateway_icb(Session *s)
{
    Player *p = &s->player;
    int again;

    if (p->state != PLAYER_INVENTORY && p->state != PLAYER_REMORA)
        p->held_44 = p->held_48;
    read_controls(s);
    for (;;) {
        switch (p->state) {
        case PLAYER_STOOD:
            if (!interact(s) || !attack(s))
                return SCRIPT_FN_TERMINATE;
            again = stood(s);
            break;
        case PLAYER_WALKING:
            if (!interact(s) || !attack(s))
                return SCRIPT_FN_TERMINATE;
            again = walking(s);
            break;
        case PLAYER_CREEPING:
            again = creeping(s);
            break;
        case PLAYER_RUNNING:
            if (!attack(s))
                return SCRIPT_FN_TERMINATE;
            again = running(s);
            break;
        case PLAYER_CROUCHED_STRIKE:
            set_weapon(s, W_NONE);
            p->state = PLAYER_STRIKE;
            logic(s)->anim = A_STRIKE;
            return SCRIPT_FN_PAUSE;
        case PLAYER_RISE:
        case PLAYER_HOLSTER:
            set_weapon(s, W_NONE);
            start(s, PLAYER_STOOD, A_STAND);
            return SCRIPT_FN_PAUSE;
        case PLAYER_ARMED_RISE:
            set_weapon(s, W_GUN);
            start(s, PLAYER_ARMED, A_STAND);
            return SCRIPT_FN_REPEAT;
        case PLAYER_CROUCHED:
            if (!interact(s) || !attack(s))
                return SCRIPT_FN_TERMINATE;
            again = crouched(s);
            break;
        case PLAYER_ARMED:
            if (!interact(s))
                return SCRIPT_FN_TERMINATE;
            if (!shoot(s))
                return SCRIPT_FN_REPEAT;
            again = aiming(s, 0);
            break;
        case PLAYER_ARMED_CROUCHED:
            if (!shoot(s))
                return SCRIPT_FN_REPEAT;
            again = aiming(s, 1);
            break;
        case PLAYER_HOLSTER_CROUCHED:
            set_weapon(s, W_CROUCHED);
            start(s, PLAYER_CROUCHED, A_STAND);
            return SCRIPT_FN_REPEAT;
        case PLAYER_ARMED_STEP:
            if (!shoot(s))
                return SCRIPT_FN_REPEAT;
            again = play_anim(s);
            break;
        case PLAYER_NEW_ANIM:
            again = play_anim(s);
            break;
        case PLAYER_ANIM_FAST:
            again = play_fast(s);
            break;
        case PLAYER_ANIM_EASY:
            again = play_easy(s);
            break;
        case PLAYER_ANIM_REVERSE:
            again = play_reverse(s);
            break;
        case PLAYER_ANIM_STILL:
            again = play_still(s);
            break;
        case PLAYER_ANIM_STILL_REVERSE:
            again = play_still_reverse(s);
            break;
        case PLAYER_STRIKE:
            again = striking(s);
            break;
        case PLAYER_STAIRS:
            again = on_stairs(s);
            break;
        case PLAYER_STAIRS_RUN:
            again = on_stairs_running(s);
            break;
        case PLAYER_STAIR_STOOD:
            again = stood_on_stairs(s);
            break;
        case PLAYER_STAIR_TURNED:
            again = turned_on_stairs(s);
            break;
        case PLAYER_LADDER:
            again = on_ladder(s);
            break;
        case PLAYER_LADDER_ON_TOP:
            mega(s)->y -= 4 * RUNG_HEIGHT;
            p->stair_step = (uint8_t)(p->stair_step + 5);
            p->state = PLAYER_LADDER;
            again = 1;
            break;
        case PLAYER_LADDER_OFF_TOP:
            mega(s)->y += 4 * RUNG_HEIGHT;
            leave_stairs(s);
            s->ladder_top = 0;
            mega(s)->shadows = 1;
            go_to(s, PLAYER_STOOD);
            again = 1;
            break;
        case PLAYER_LADDER_OFF_FOOT:
            logic(s)->pan += 0.5f;
            player_snap_to_height(s);
            go_to(s, PLAYER_STOOD);
            again = 1;
            break;
        case PLAYER_LADDER_SLIDE:
            again = sliding(s);
            break;
        default:
            fprintf(stderr, "player: state %d is not reversed\n", p->state);
            return SCRIPT_FN_REPEAT;
        }
        if (again != 1)
            return SCRIPT_FN_REPEAT;
    }
}
