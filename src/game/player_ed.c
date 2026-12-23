/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * player_ed.c
 *
 * El Dorado's player: the controls and the states they drive. See
 * docs/engine/player.md. Addresses are El Dorado's.
 */
#include "player.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../core/hash.h"
#include "motion.h"
#include "player_moves.h"
#include "session.h"

/* The animations used (anim.c). Walking and running are half strides. */
enum {
    A_WALK_LEFT = 0, A_RUN_LEFT = 1, A_WALK_RIGHT = 2, A_WALK_RIGHT_STOP = 3, A_WALK_LEFT_STOP = 4, A_STAND = 6,
    A_STAND_WALK = 7, A_CROUCH_STAND = 12, A_RUN_RIGHT = 14, A_RUN_STOP = 15, A_SIDESTEP = 22, A_STEP_BACK = 23,
    A_BUMP_STOP = 25, A_BUMP_STOP_LEFT = 26, A_TURN = 33,
    A_UP_LEFT = 34, A_UP_RIGHT = 35, A_DOWN_LEFT = 36, A_DOWN_RIGHT = 37,
    A_UP_LEFT_STOP = 38, A_UP_RIGHT_STOP = 39, A_DOWN_LEFT_STOP = 40, A_DOWN_RIGHT_STOP = 41,
    A_UP_LEFT_TURN = 42, A_UP_RIGHT_TURN = 43, A_DOWN_LEFT_TURN = 44, A_DOWN_RIGHT_TURN = 45,
    A_CLIMB_UP_LEFT = 50, A_CLIMB_UP_RIGHT = 51, A_CLIMB_DOWN_LEFT = 52, A_CLIMB_DOWN_RIGHT = 53,
    A_CLIMB_UP_END = 54, A_CLIMB_DOWN_END = 55, A_CLIMB_UP_START = 56, A_CLIMB_DOWN_START = 58
};

enum { W_NONE = 0, W_CROUCHED = 1 };

/* Pan a cycle, in turns (0x4570e0). */
#define TURN_STOOD   0.01f   /* +148 */
#define TURN_FAST    0.07f   /* +152 */
#define TURN_WALK    0.02f   /* +156, and running: +160 */
#define TURN_CROUCH  0.01f   /* +164 */

#define LADDER_PATIENCE 240   /* cycles the player hangs still on a ladder */

/* 0x45b360: as In Cold Blood's; the right foot's strides only count as
 * walking into reach. */
static int interact(Session *s)
{
    Player *p = &s->player;
    int32_t anim = pm_logic(s)->anim, i;
    int go = 0;

    if (p->has_target && (anim == A_WALK_RIGHT || anim == A_RUN_RIGHT))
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
        p->state = pm_mega(s)->weapon == W_CROUCHED ? ED_PLAYER_CROUCHED : ED_PLAYER_STOOD;
        p->previous = p->state;
    }
    session_run_interact(s, (uint32_t)p->target);
    return 0;
}

static int32_t object_flag(Session *s, const char *object, const char *var)
{
    int32_t id = linked_find_hash(&s->objects, hash_string(object)), v;

    if (id < 0 || (v = object_var_find(&s->obj[id], var)) < 0)
        return 0;
    return object_var_get(&s->obj[id], v);
}

/* 0x457170: opens the inventory of Tulio or Miguel, whoever is played. */
static void inventory_button(Session *s)
{
    Player *p = &s->player;

    if (!(p->buttons & PLAYER_BUTTON_INVENTORY)) {
        p->latch_inventory = 0;
    } else if (!p->latch_inventory) {
        icon_menu_open(s, object_flag(s, "tulio", "isplayer") == 1 ? "tulio" : "miguel", 1, 0);
        icon_menu_cycle(s);
        p->latch_inventory = 1;
        p->by_screen = 0;
        p->previous = p->state;
        p->state = ED_PLAYER_INVENTORY;
    }
}

/* 0x457840, state 9: the inventory is open. Choosing the other friend
 * swaps the player: the script of the one played sees to it. Any other
 * icon is used on the target; the maps, with no target to use them on,
 * open the map screen, but not during a conversation. */
static int inventory(Session *s)
{
    Player *p = &s->player;
    IconMenu *m = &s->game->menu;

    icon_menu_cycle(s);
    if (m->active || !m->chosen)
        return SCRIPT_FN_REPEAT;
    if (icon_menu_chose(m, "tulio") || icon_menu_chose(m, "miguel")) {
        const char *who = object_flag(s, "tulio", "isplayer") == 1 ? "tulio" : "miguel";
        int32_t id = linked_find_hash(&s->objects, hash_string(who)), v;

        if (id >= 0 && (v = object_var_find(&s->obj[id], "run_swap_player")) >= 0)
            object_var_set(&s->obj[id], v, 1);
        pm_logic(s)->context_request = 1;
        p->state = p->previous;
        return SCRIPT_FN_REPEAT;
    }
    if (!interact(s))
        return SCRIPT_FN_TERMINATE;
    if ((icon_menu_chose(m, "map") || icon_menu_chose(m, "spainmap")) && !s->speech.active) {
        if (p->latch_remora) {
            if (!(p->buttons & PLAYER_BUTTON_REMORA))
                p->latch_remora = 0;
            return SCRIPT_FN_CONTINUE;
        }
        p->state = ED_PLAYER_MAP;   /* +100 keeps the state to go back to */
        p->latch_remora = 1;
        p->latch_interact = 1;
        p->by_screen = 0;
        s->map = MAP_OPENING;       /* 0x447290 */
        return SCRIPT_FN_CONTINUE;
    }
    p->state = p->previous;
    return SCRIPT_FN_CONTINUE;
}

/* 0x457840, state 10, with 0x446d30 and 0x446d40: the map is up until
 * interact or inventory. */
static int map(Session *s)
{
    Player *p = &s->player;

    if (!(p->buttons & (PLAYER_BUTTON_INTERACT | PLAYER_BUTTON_INVENTORY))) {
        p->latch_remora = 0;
    } else if (!p->latch_remora) {
        p->latch_remora = 1;
        s->map = MAP_OFF;
    }
    if (s->map == MAP_OPENING)
        s->map = MAP_UP;
    if (s->map != MAP_UP)
        p->state = p->previous;
    return SCRIPT_FN_REPEAT;
}

static int wants_crouch(Session *s)
{
    return !pm_mega(s)->no_crouch && (s->player.buttons & PLAYER_BUTTON_CROUCH);
}

static int turn_on_spot(Session *s, float more)
{
    ObjectLogic *L = pm_logic(s);
    Player *p = &s->player;
    int32_t state = p->state;
    uint32_t frames;
    int left = p->turn == PLAYER_TURN_LEFT || p->turn == PLAYER_TURN_FAST_LEFT;

    if (p->turn >= PLAYER_TURN_FAST_LEFT)
        more = TURN_FAST;

    if (p->turn == 0 || pm_anim_info(s, A_TURN, &frames) == NULL)
        return 0;
    L->anim = A_TURN;
    motion_player_turn(s, (uint32_t)s->player_id, A_TURN, left);
    if (p->state == state) {
        L->pan += left ? more : -more;
        p->latch_forward = 0;
    }
    return 1;
}

/* 0x459900 */
static int stood(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = pm_logic(s);

    p->step_count = 0;              /* +668 */
    L->anim = A_STAND;
    L->mega->motion = 0;            /* 0x43df40 */
    p->moved = 1;
    L->mega->right_stride = 1;
    if (!p->latch_forward && p->momentum == PLAYER_FORWARD) {
        pm_start(s, ED_PLAYER_WALKING, A_STAND_WALK);
        return 0;
    }
    if (p->momentum == PLAYER_STOP)
        p->latch_forward = 0;
    if (p->momentum == PLAYER_BACK && !p->latch_back) {
        pm_start(s, ED_PLAYER_STOOD, A_STEP_BACK);
        p->latch_forward = 0;
        return 0;
    }
    if ((p->buttons & PLAYER_BUTTON_SIDESTEP) && p->turn != 0) {
        if (p->turn == PLAYER_TURN_LEFT)
            pm_start_reverse(s, ED_PLAYER_STOOD, A_SIDESTEP);
        else
            pm_start(s, ED_PLAYER_STOOD, A_SIDESTEP);
        p->latch_forward = p->latch_back = 0;
        return 0;
    }
    if (turn_on_spot(s, TURN_STOOD))
        return 0;
    if (wants_crouch(s)) {
        pm_set_weapon(s, W_CROUCHED);
        pm_start_reverse(s, ED_PLAYER_CROUCHED, A_CROUCH_STAND);
        return 0;
    }
    L->anim_step = 0;
    inventory_button(s);
    return 0;
}

/* A frame of the half stride, and the other foot's after its last; 0
 * when something is in the way. */
static int stride(Session *s, int32_t right, int32_t left)
{
    ObjectLogic *L = pm_logic(s);
    Mega *m = L->mega;
    int ok;

    L->anim = m->right_stride ? right : left;
    ok = motion_frame_retry(s, (uint32_t)s->player_id, (uint32_t)L->anim, 1, 1);
    motion_wrap_frame(s, (uint32_t)s->player_id);
    if (L->anim_step == 0) {
        m->right_stride = !m->right_stride;
        L->anim = m->right_stride ? right : left;
    }
    return ok;
}

static void bumped(Session *s)
{
    s->player.latch_forward = 1;
    pm_start_nearer(s, ED_PLAYER_STOOD, A_BUMP_STOP, A_BUMP_STOP_LEFT);
}

/* 0x459d60 */
static int walking(Session *s)
{
    Player *p = &s->player;
    Mega *m = pm_mega(s);

    p->step_count++;
    pm_logic(s)->anim = A_WALK_RIGHT;
    m->motion = 0;
    p->moved = 1;
    if (wants_crouch(s)) {
        p->step_count = 0;
        pm_set_weapon(s, W_CROUCHED);
        pm_start_reverse(s, ED_PLAYER_CREEPING, A_CROUCH_STAND);
        return 0;
    }
    if (p->momentum == PLAYER_FORWARD) {
        pm_steer(s, TURN_WALK);
        if (!stride(s, A_WALK_RIGHT, A_WALK_LEFT))
            bumped(s);
        return 0;
    }
    if (p->momentum == PLAYER_RUN)
        pm_go_to(s, ED_PLAYER_RUNNING);
    else
        pm_start_in_step(s, ED_PLAYER_STOOD, m->right_stride ? A_WALK_LEFT_STOP : A_WALK_RIGHT_STOP);
    return 0;
}

/* 0x459f70 */
static int running(Session *s)
{
    Player *p = &s->player;

    pm_logic(s)->anim = A_RUN_RIGHT;
    pm_mega(s)->motion = 1;
    p->moved = 1;
    if (p->momentum == PLAYER_RUN) {
        pm_steer(s, TURN_WALK);
        if (!stride(s, A_RUN_RIGHT, A_RUN_LEFT))
            bumped(s);
    } else if (p->momentum == PLAYER_FORWARD) {
        pm_join(s, ED_PLAYER_WALKING, A_WALK_RIGHT);
    } else {
        pm_start(s, ED_PLAYER_STOOD, A_RUN_STOP);
    }
    return 0;
}

/* 0x459bd0: walking crouched. */
static int creeping(Session *s)
{
    Player *p = &s->player;

    if (!(p->buttons & PLAYER_BUTTON_CROUCH)) {
        pm_start(s, ED_PLAYER_RISE, A_CROUCH_STAND);
        return 0;
    }
    pm_logic(s)->anim = A_WALK_RIGHT;
    pm_mega(s)->motion = 0;
    p->moved = 0;
    if (p->momentum == PLAYER_FORWARD) {
        pm_steer(s, TURN_WALK);
        if (stride(s, A_WALK_RIGHT, A_WALK_LEFT))
            return 0;
        p->latch_forward = 1;
    }
    pm_go_to(s, ED_PLAYER_CROUCHED);
    return 0;
}

/* 0x4597a0 */
static int crouched(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = pm_logic(s);

    L->anim = A_STAND;
    p->moved = 0;
    if (!(p->buttons & PLAYER_BUTTON_CROUCH)) {
        pm_start_still(s, ED_PLAYER_RISE, A_CROUCH_STAND);
        return 0;
    }
    if (!p->latch_forward && p->momentum == PLAYER_FORWARD) {
        pm_go_to(s, ED_PLAYER_CREEPING);
        return 0;
    }
    if (p->momentum == PLAYER_STOP)
        p->latch_forward = 0;
    if (p->momentum == PLAYER_BACK && !p->latch_back) {
        pm_start(s, ED_PLAYER_CROUCHED, A_STEP_BACK);
        p->latch_forward = 0;
        return 0;
    }
    if (p->turn != 0) {
        turn_on_spot(s, TURN_CROUCH);
        return 0;
    }
    L->anim_step = 0;
    inventory_button(s);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Stairs are always climbed two steps at a time. */

/* 0x4592d0: off the stairs, 30 on, walking. */
static void leave_stairs(Session *s)
{
    ObjectLogic *L = pm_logic(s);
    double a = (double)L->pan * 6.2831855;

    player_snap_to_height(s);
    if (!pm_stair(s)->is_stair) {
        s->player.state = ED_PLAYER_STOOD;
        return;
    }
    L->mega->x = (float)(sin(a) * 30.0 + L->mega->x);
    L->mega->z = (float)(cos(a) * 30.0 + L->mega->z);
    s->player.state = ED_PLAYER_WALKING;
}

static void next_steps(Session *s)
{
    Player *p = &s->player;

    if (p->stair_up)
        pm_start_easy(s, ED_PLAYER_STAIRS, p->stair_left ? A_UP_LEFT : A_UP_RIGHT);
    else
        pm_start_easy(s, ED_PLAYER_STAIRS, p->stair_left ? A_DOWN_LEFT : A_DOWN_RIGHT);
    p->stair_left = !p->stair_left;
    p->stair_step = (uint8_t)(p->stair_step + 2);
}

/* 0x458e70 */
static int on_stairs(Session *s)
{
    Player *p = &s->player;
    Mega *m = pm_mega(s);
    int up = p->stair_up, left = pm_stair(s)->units - p->stair_step;

    if (p->stair_climbed)
        m->y += up ? 2 * STEP_HEIGHT : -2 * STEP_HEIGHT;
    if (left == 1) {
        pm_start_still(s, ED_PLAYER_STAIR_STOOD, up ? A_UP_RIGHT_STOP : A_DOWN_RIGHT_STOP);
        return 1;
    }
    if (left <= 0) {
        if (up ? p->stair_began_up : !p->stair_began_up)
            pm_stair_history(s);
        leave_stairs(s);
        return 0;
    }
    if (up) {
        /* The place of each step is kept, as in In Cold Blood; past the
         * last one the original only warns. */
        p->stair_place = p->stair_place + 2 < PLAYER_STAIR_PLACES ? p->stair_place + 2 : PLAYER_STAIR_PLACES - 1;
        if (p->stair_at[p->stair_place].used) {
            m->x = p->stair_at[p->stair_place].x;
            m->z = p->stair_at[p->stair_place].z;
        } else {
            p->stair_at[p->stair_place].used = 1;
            p->stair_at[p->stair_place].x = m->x;
            p->stair_at[p->stair_place].z = m->z;
        }
    } else {
        p->stair_place = p->stair_place >= 2 ? p->stair_place - 2 : 0;
    }
    if (p->stair_step && (up ? pm_stops(p) : p->momentum == PLAYER_STOP)) {
        if (up)
            pm_start_still(s, ED_PLAYER_STAIR_STOOD, p->stair_left ? A_UP_RIGHT_STOP : A_UP_LEFT_STOP);
        else
            pm_start_still(s, ED_PLAYER_STAIR_STOOD, p->stair_left ? A_DOWN_RIGHT_STOP : A_DOWN_LEFT_STOP);
        return 1;
    }
    next_steps(s);
    p->stair_climbed = 1;
    return 1;
}

/* 0x459150: standing on the stairs; turning turns round. */
static int stood_on_stairs(Session *s)
{
    Player *p = &s->player;
    uint32_t left, right;

    if (!pm_stops(p)) {
        next_steps(s);
        return 1;
    }
    if (p->turn == 0 || (!p->stair_up && p->stair_step + 1 == pm_stair(s)->units))
        return 0;
    left = p->stair_up ? A_UP_RIGHT_TURN : A_DOWN_RIGHT_TURN;
    right = p->stair_up ? A_UP_LEFT_TURN : A_DOWN_LEFT_TURN;
    pm_start(s, ED_PLAYER_STAIR_TURNED, p->stair_left ? left : right);
    p->state = ED_PLAYER_ANIM_EASY;
    p->stair_up = !p->stair_up;
    p->stair_step = (uint8_t)(pm_stair(s)->units - p->stair_step + 2);
    return 1;
}

/* 0x4594a0: on a ladder, whose rungs count from the foot. Hanging still
 * for 240 cycles, the player gives up and goes the other way. */
static int on_ladder(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = pm_logic(s);
    Mega *m = L->mega;

    L->pan = pm_stair(s)->walk_pan;
    if (p->stair_up) {
        if (p->stair_climbed)
            m->y += RUNG_HEIGHT;
        if (p->stair_wait < LADDER_PATIENCE && p->momentum == PLAYER_STOP) {
            p->stair_climbed = 0;
            p->stair_wait++;
            pm_show_first(s, p->stair_left ? A_CLIMB_UP_LEFT : A_CLIMB_UP_RIGHT);
            return 0;
        }
        if (p->stair_wait == LADDER_PATIENCE || p->momentum == PLAYER_BACK) {
            p->stair_climbed = 0;
            p->stair_up = 0;
            p->stair_left = !p->stair_left;
            return 1;
        }
        if (p->stair_step == pm_stair(s)->units - 7) {
            if (p->stair_began_up)
                pm_stair_history(s);
            s->ladder_top = 1;
            pm_start_easy(s, ED_PLAYER_LADDER_OFF_TOP, A_CLIMB_UP_END);
            return 1;
        }
        pm_start_easy(s, ED_PLAYER_LADDER, p->stair_left ? A_CLIMB_UP_LEFT : A_CLIMB_UP_RIGHT);
        p->stair_wait = 0;
        p->stair_step++;
    } else {
        L->pan += 0.5f;
        if (p->stair_climbed)
            m->y -= RUNG_HEIGHT;
        if (p->stair_wait < LADDER_PATIENCE && p->momentum == PLAYER_STOP) {
            p->stair_climbed = 0;
            p->stair_wait++;
            pm_show_first(s, p->stair_left ? A_CLIMB_DOWN_LEFT : A_CLIMB_DOWN_RIGHT);
            return 0;
        }
        if (p->momentum == PLAYER_FORWARD) {
            p->stair_wait = 0;
            p->stair_climbed = 0;
            p->stair_up = 1;
            p->stair_left = !p->stair_left;
            return 1;
        }
        if (p->stair_step == 0) {
            if (!p->stair_began_up)
                pm_stair_history(s);
            m->y -= RUNG_HEIGHT;
            m->shadows = p->stair_shadows;
            pm_start_easy(s, ED_PLAYER_LADDER_OFF_FOOT, A_CLIMB_DOWN_END);
            return 1;
        }
        pm_start_easy(s, ED_PLAYER_LADDER, p->stair_left ? A_CLIMB_DOWN_LEFT : A_CLIMB_DOWN_RIGHT);
        p->stair_step--;
    }
    p->stair_left = !p->stair_left;
    p->stair_climbed = 1;
    m->shadows = 0;
    s->ladder_top = 0;
    return 1;
}

/* 0x408ba0 (part): the player steps onto stairs or a ladder. */
int player_take_stairs_ed(Session *s, uint32_t index)
{
    Player *p = &s->player;
    const Stair *t = &s->stairs.s[index];
    Mega *m = pm_mega(s);
    uint32_t i;

    pm_logic(s)->pan = t->pan;
    p->stair_wait = 0;
    p->stair = (uint8_t)index;
    p->stair_step = 0;
    p->stair_up = p->stair_began_up = t->up;
    p->stair_climbed = 0;
    if (t->is_stair) {
        p->state = ED_PLAYER_STAIRS;
        p->stair_place = t->up ? 0 : PLAYER_STAIR_PLACES - 1;
        for (i = 0; i < PLAYER_STAIR_PLACES; i++)
            p->stair_at[i].used = 0;
        return MOTION_OK;
    }
    p->stair_left = 0;
    p->stair_shadows = m->shadows;   /* the original keeps the script's wish at +1288 */
    m->shadows = 0;
    if (t->up) {
        pm_snap_to_ladder(m, t, 25.0f);
        p->stair_climbed = 1;
        pm_start_easy(s, ED_PLAYER_LADDER, A_CLIMB_UP_START);
    } else {
        /* Miguel stands farther from it. */
        pm_snap_to_ladder(m, t, strcmp(object_name(&s->obj[s->player_id]), "miguel") == 0 ? 55.0f : 45.0f);
        s->ladder_top = 1;
        pm_start_easy(s, ED_PLAYER_LADDER_ON_TOP, A_CLIMB_DOWN_START);
    }
    return MOTION_STAIRS;
}

/* ------------------------------------------------------------------ */

/* 0x45b750, the buttons; stick.c has the ways. */
void player_read_controls_ed(Session *s)
{
    Player *p = &s->player;
    const uint8_t *held = s->game->controls;
    int32_t st = p->state, next = p->after_anim;
    StickWhere w = STICK_FLOOR;

    p->turn = 0;
    p->buttons = 0;
    if (held[PCTRL_INTERACT])
        p->buttons |= PLAYER_BUTTON_INTERACT;
    if (held[PCTRL_INVENTORY] && pm_mega(s)->inventory_active && st != ED_PLAYER_CROUCHED)
        p->buttons |= PLAYER_BUTTON_INVENTORY;
    /* Bibo, the armadillo, cannot crouch. */
    if (held[PCTRL_CROUCH] && strcmp(object_name(&s->obj[s->player_id]), "bibo") != 0)
        p->buttons |= PLAYER_BUTTON_CROUCH;
    if (held[PCTRL_SIDESTEP])
        p->buttons |= PLAYER_BUTTON_SIDESTEP;
    if (held[PCTRL_RUN])
        p->buttons |= PLAYER_BUTTON_RUN;
    if (st == ED_PLAYER_ANIM_EASY && next == ED_PLAYER_LADDER_ON_TOP) {
        p->momentum = PLAYER_STOP;
        return;
    }
    if ((st == ED_PLAYER_ANIM_EASY && next >= ED_PLAYER_LADDER && next <= ED_PLAYER_LADDER_OFF_FOOT) ||
        (st >= ED_PLAYER_LADDER && st <= ED_PLAYER_LADDER_OFF_FOOT))
        w = STICK_LADDER;
    else if ((st >= ED_PLAYER_STAIRS && st <= ED_PLAYER_STAIR_TURNED) ||
             (next >= ED_PLAYER_STAIRS && next <= ED_PLAYER_STAIR_TURNED))
        w = st == ED_PLAYER_STAIR_STOOD ? STICK_STAIR_STOOD : STICK_STAIRS;
    pm_read_ways(s, w, st == ED_PLAYER_INVENTORY || st == ED_PLAYER_MAP);
}

/* 0x457840: one cycle of the player's state machine. */
int player_gateway_ed(Session *s)
{
    Player *p = &s->player;
    int again;

    if (p->state < ED_PLAYER_INVENTORY || p->state > ED_PLAYER_DICE)
        p->by_screen = s->game->options.screen_relative;
    player_read_controls_ed(s);
    for (;;) {
        switch (p->state) {
        case ED_PLAYER_STOOD:
            if (!interact(s))
                return SCRIPT_FN_TERMINATE;
            again = stood(s);
            break;
        case ED_PLAYER_WALKING:
            if (!interact(s))
                return SCRIPT_FN_TERMINATE;
            again = walking(s);
            break;
        case ED_PLAYER_CREEPING:
            again = creeping(s);
            break;
        case ED_PLAYER_RUNNING:
            again = running(s);
            break;
        case ED_PLAYER_CROUCHED:
            if (!interact(s))
                return SCRIPT_FN_TERMINATE;
            again = crouched(s);
            break;
        case ED_PLAYER_NEW_ANIM:
            again = pm_play_anim(s);
            break;
        case ED_PLAYER_ANIM_EASY:
            again = pm_play_easy(s);
            break;
        case ED_PLAYER_ANIM_REVERSE:
            again = pm_play_reverse(s);
            break;
        case ED_PLAYER_ANIM_STILL:
            again = pm_play_still(s);
            break;
        case ED_PLAYER_INVENTORY:
            again = inventory(s);
            if (again == SCRIPT_FN_TERMINATE)
                return again;
            break;
        case ED_PLAYER_MAP:
            return map(s);
        case ED_PLAYER_STAIRS:
            again = on_stairs(s);
            break;
        case ED_PLAYER_STAIR_STOOD:
            again = stood_on_stairs(s);
            break;
        case ED_PLAYER_STAIR_TURNED:
            pm_logic(s)->pan = pm_stair(s)->pan;
            if (p->stair_up != pm_stair(s)->up)
                pm_logic(s)->pan += 0.5f;
            p->state = ED_PLAYER_STAIRS;
            again = 1;
            break;
        case ED_PLAYER_LADDER:
            again = on_ladder(s);
            break;
        case ED_PLAYER_LADDER_ON_TOP:
            pm_mega(s)->y -= 6 * RUNG_HEIGHT;
            p->stair_step = (uint8_t)(pm_stair(s)->units - 7);
            p->state = ED_PLAYER_LADDER;
            again = 1;
            break;
        case ED_PLAYER_LADDER_OFF_TOP:
            pm_mega(s)->y += 6 * RUNG_HEIGHT;
            leave_stairs(s);
            s->ladder_top = 0;
            pm_mega(s)->shadows = p->stair_shadows;
            pm_go_to(s, ED_PLAYER_STOOD);
            again = 1;
            break;
        case ED_PLAYER_LADDER_OFF_FOOT:
            pm_logic(s)->pan += 0.5f;
            player_snap_to_height(s);
            pm_go_to(s, ED_PLAYER_STOOD);
            again = 1;
            break;
        case ED_PLAYER_RISE:
            pm_set_weapon(s, W_NONE);
            pm_start(s, ED_PLAYER_STOOD, A_STAND);
            return SCRIPT_FN_PAUSE;
        default:
            fprintf(stderr, "player: state %d is not reversed\n", p->state);
            return SCRIPT_FN_REPEAT;
        }
        if (again != 1)
            return SCRIPT_FN_REPEAT;
    }
}
