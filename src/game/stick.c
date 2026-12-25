/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * stick.c
 *
 * The joystick's part of the player's controls, the same in both games
 * but for two numbers: ICB 0x45c390, ED 0x45b750. Angles here are 4096 a
 * turn. See docs/engine/player.md.
 */
#include "player_moves.h"

#include <math.h>
#include <stdlib.h>

#define TURN   4096
#define ACROSS 80      /* pushed this far to a side, a standing player turns fast */

static int32_t rounded(double v)
{
    return (int32_t)(v <= 0.0 ? v - 0.5 : v + 0.5);
}

/* The way the stick points, as the pan of who faces it with the camera at
 * pan 0: down the screen 0, right 1024, up 2048, left 3072. */
static int32_t stick_angle(int32_t x, int32_t y)
{
    int32_t a = y ? rounded(atan2((double)x / (double)y, 1.0) * 0.1591549386630057 * TURN) : TURN / 4;

    if (y < 0 && x > 0)
        a += TURN / 2;
    if (y <= 0 && x <= 0)
        a += TURN / 2;
    return a ? a : 1;
}

/* From one angle to another the short way: above 0 is to the left. */
static int32_t way(int32_t from, int32_t to)
{
    int32_t d = to - from, far = abs(d) & (TURN - 1);

    d = d < 0 ? -far : far;
    return d > TURN / 2 ? d - TURN : d < -TURN / 2 ? d + TURN : d;
}

/* Which way the camera is taken to look. Ours when hold_view is set: a cut to
 * another camera does not turn a player who is on the way, until the stick
 * moves a twelfth of a turn or is let go. */
static int32_t view(Session *s, int32_t angle)
{
    int32_t facing = s->cameras.set.facing;
    GameState *g = s->game;

    if (!g->stick.hold_view)
        return facing;
    if (!g->stick.held || facing == g->stick.held_facing || abs(way(g->stick.held_angle, angle)) > TURN / 12) {
        g->stick.held = 1;
        g->stick.held_angle = angle;
        g->stick.held_facing = facing;
    }
    return g->stick.held_facing;
}

/* Towards where the stick points on the screen. */
static void by_screen(Session *s, StickWhere w)
{
    Player *p = &s->player;
    int32_t x = s->game->stick.x, y = s->game->stick.y, pan, d, far;
    int pushed = x * x + y * y > 0, run = (p->buttons & PLAYER_BUTTON_RUN) != 0;
    int ed = s->game->el_dorado, state = p->state;

    if (!pushed)
        p->turn = p->momentum = PLAYER_STOP;
    if (run)
        p->momentum = state ? PLAYER_RUN : PLAYER_FORWARD;
    else if ((p->buttons & PLAYER_BUTTON_SIDESTEP) && state)
        p->momentum = PLAYER_STOP;
    if (!pushed) {
        s->game->stick.held = 0;
        if (w == STICK_LADDER && run)
            p->momentum = PLAYER_RUN;
        return;
    }
    pan = rounded((double)(w == STICK_LADDER ? pm_stair(s)->pan : pm_logic(s)->pan) * TURN);
    if (pan < 0)
        pan += TURN;
    d = way(pan, (stick_angle(x, y) - view(s, stick_angle(x, y))) & (TURN - 1));
    far = abs(d);
    if (run && !state && w == STICK_FLOOR && far > 341 && s->game->stick.hold_view) {
        /* Ours: who stands turns first, and does not run into the wall. */
        run = 0;
        p->momentum = PLAYER_STOP;
    }
    if (run || (p->buttons & PLAYER_BUTTON_SIDESTEP)) {
        if (w == STICK_LADDER)
            p->momentum = PLAYER_RUN;
        else if (w != STICK_FLOOR) {
            if (far < 796)
                p->momentum = w == STICK_STAIR_STOOD ? PLAYER_FORWARD : PLAYER_RUN;
        } else if (run) {
            if (far > (s->game->stick.hold_view ? 113 : 341))   /* ours: as close as walking */
                p->turn = d > 0 ? PLAYER_TURN_LEFT : PLAYER_TURN_RIGHT;
        } else if (far <= 1536) {
            p->turn = d > 0 ? PLAYER_TURN_LEFT : PLAYER_TURN_RIGHT;
        } else {
            p->momentum = PLAYER_BACK;
        }
    } else {
        int32_t near = w == STICK_LADDER ? 8192 : w != STICK_FLOOR ? 1479 : ed || state == 1 ? 227 : 113;

        if (p->momentum == PLAYER_RUN)
            p->momentum = PLAYER_FORWARD;
        if (w == STICK_LADDER) {
            if (far > 1536)
                p->momentum = PLAYER_BACK;
            else if (far < 796)
                p->momentum = PLAYER_FORWARD;
        }
        if (w != STICK_LADDER || ed) {
            if (far > 682)
                p->turn = d > 0 ? PLAYER_TURN_FAST_LEFT : PLAYER_TURN_FAST_RIGHT;
            else if (far > near)
                p->turn = d > 0 ? PLAYER_TURN_LEFT : PLAYER_TURN_RIGHT;
            else if (w == STICK_FLOOR || (w != STICK_LADDER && far < 796))
                p->momentum = PLAYER_FORWARD;
        }
    }
    if (state) {
        if (p->turn == PLAYER_TURN_FAST_LEFT)
            p->turn = PLAYER_TURN_LEFT;
        else if (p->turn == PLAYER_TURN_FAST_RIGHT)
            p->turn = PLAYER_TURN_RIGHT;
    }
}

/* To the player's own left and right, forward and back. */
static void by_actor(Session *s, StickWhere w)
{
    Player *p = &s->player;
    int32_t x = s->game->stick.x, y = s->game->stick.y, r = x * x + y * y;

    if (p->buttons & PLAYER_BUTTON_RUN) {
        p->momentum = p->state ? PLAYER_RUN : PLAYER_FORWARD;
        /* As the original: straight on is to the right too. */
        if (r > 80)
            p->turn = x >= 0 ? PLAYER_TURN_RIGHT : PLAYER_TURN_LEFT;
        return;
    }
    if (r == 0) {
        p->momentum = PLAYER_STOP;
        p->turn = 0;
        return;
    }
    if (x == 0)
        p->turn = 0;
    else if (abs(x) <= ACROSS || p->momentum ||
             (p->buttons & (PLAYER_BUTTON_SIDESTEP | PLAYER_BUTTON_ARM | PLAYER_BUTTON_CROUCH)))
        p->turn = x < 0 ? PLAYER_TURN_LEFT : PLAYER_TURN_RIGHT;
    else
        p->turn = x < 0 ? PLAYER_TURN_FAST_LEFT : PLAYER_TURN_FAST_RIGHT;
    if (y >= 0)
        p->momentum = y > 0 ? PLAYER_BACK : PLAYER_STOP;
    else
        p->momentum = !(p->buttons & PLAYER_BUTTON_SIDESTEP) || w != STICK_FLOOR ? PLAYER_FORWARD : PLAYER_STOP;
}

void pm_read_ways(Session *s, StickWhere w, int listing)
{
    Player *p = &s->player;
    const GameState *g = s->game;
    int up = g->controls[PCTRL_UP], down = g->controls[PCTRL_DOWN];
    int left = g->controls[PCTRL_LEFT], right = g->controls[PCTRL_RIGHT];

    if (g->stick.on && !listing && !g->stick.keys) {
        if (!p->by_screen)
            by_actor(s, w);
        else if (s->cameras.set.loaded)
            by_screen(s, w);
        return;
    }
    if (g->stick.on) {   /* as if it were four keys */
        up |= g->stick.y < 0;
        down |= g->stick.y > 0;
        left |= g->stick.x < 0;
        right |= g->stick.x > 0;
    }
    if (p->buttons & PLAYER_BUTTON_RUN)
        p->momentum = p->state ? PLAYER_RUN : PLAYER_FORWARD;
    else if (up)
        p->momentum = !(p->buttons & PLAYER_BUTTON_SIDESTEP) || w != STICK_FLOOR ? PLAYER_FORWARD : PLAYER_STOP;
    else
        p->momentum = down ? PLAYER_BACK : PLAYER_STOP;
    p->turn = left ? PLAYER_TURN_LEFT : right ? PLAYER_TURN_RIGHT : 0;
}
