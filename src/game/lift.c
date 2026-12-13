/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * lift.c
 *
 * Lifts. Addresses are In Cold Blood's.
 */
#include "lift.h"

#include <math.h>
#include <stdio.h>

#include "session.h"

void lift_register(Session *s, int32_t x1, int32_t z1, int32_t x2, int32_t z2)
{
    Lifts *l = &s->lifts;
    LiftPlatform *p;

    if (l->count == LIFT_MAX) {
        fprintf(stderr, "too many lifts - max = %d\n", LIFT_MAX);
        return;   /* the original writes past its table */
    }
    p = &l->platform[l->count++];
    p->id = (int32_t)s->cur_id;
    p->x1 = (float)x1;
    p->z1 = (float)z1;
    p->x2 = (float)x2;
    p->z2 = (float)z2;
}

/* The current object's platform; -1 if it registered none. */
static int32_t platform_of(const Session *s)
{
    uint32_t i;

    for (i = 0; i < s->lifts.count; i++)
        if (s->lifts.platform[i].id == (int32_t)s->cur_id)
            return (int32_t)i;
    return -1;
}

static int on_platform(const LiftPlatform *p, const Mega *m)
{
    return m->x >= p->x1 && m->x <= p->x2 && m->z >= p->z1 && m->z <= p->z2;
}

/* The squared distance across, with dx rounded to a float first as the
 * original does. */
static double across(const Mega *m, const Nico *n)
{
    float dx = m->x - n->x;
    double dz = (double)m->z - n->z;

    return (double)dx * dx + dz * dz;
}

static int feature(Session *s, const char *name, Nico *n)
{
    if (!nico_find(&s->features, name, n)) {
        fprintf(stderr, "fn_lift_process_list: no feature [%s]\n", name);
        return 0;
    }
    return 1;
}

/* The player presses interact, once, while standing. */
static int player_presses(Session *s)
{
    Player *p = &s->player;

    if (!(p->buttons & PLAYER_BUTTON_INTERACT) || p->latch_interact || p->state != PLAYER_STOOD)
        return 0;
    p->latch_interact = 1;
    return 1;
}

int lift_player(Session *s, const char *name, int32_t radius, int32_t up)
{
    Lifts *l = &s->lifts;
    const Mega *pm;
    Nico n;
    int32_t at;
    int in;

    if (!s->player.moved_before || !feature(s, name, &n))
        return 0;
    at = platform_of(s);
    if (at < 0 && !l->warned_register) {
        l->warned_register = 1;
        fprintf(stderr, "Lift %s says please register\n", object_name(&s->obj[s->cur_id]));
    }
    if (s->player_id < 0 || (pm = s->logic[s->player_id].mega) == NULL)
        return 0;   /* "no live player - must stop" */
    if (!(fabs(pm->y - n.y) < 200.0))
        return 0;
    if (at >= 0)
        in = on_platform(&l->platform[at], pm);
    else
        in = (double)(int32_t)((uint32_t)radius * (uint32_t)radius) > across(pm, &n);
    if (!in)
        return 0;
    s->player.at_lift = 1;
    if (!player_presses(s))
        return 0;
    events_post_to_object(&s->game->events, up ? "lift_ascend" : "lift_descend", s->player_id,
                          (int32_t)s->cur_id);
    return 1;
}

int lift_list(Session *s, const char *name, int32_t radius, int32_t up)
{
    const ObjectLogic *L = &s->logic[s->cur_id];
    int32_t i, count = LOGIC_AREA(L, 32);
    Nico n;

    if (count == 0 || !feature(s, name, &n))
        return 0;
    for (i = 0; i < count && i < 10; i++) {
        int32_t id = LOGIC_AREA(L, 36 + 4 * i);
        const Mega *m = s->logic[id].mega;

        if (m == NULL) {
            fprintf(stderr, "fn_lift_process_list: %s is not a character\n", object_name(&s->obj[id]));
            continue;
        }
        if (fabs(m->y - n.y) < 200.0 && (double)(int32_t)((uint32_t)radius * (uint32_t)radius) > across(m, &n)) {
            events_post_to_object(&s->game->events, up ? "lift_ascend" : "lift_descend", id, (int32_t)s->cur_id);
            return 1;
        }
    }
    return 0;
}

int lift_list_on(Session *s, const char *name, int32_t radius, int32_t radius_unused, int32_t too_near,
                 int32_t *result)
{
    Lifts *l = &s->lifts;
    ObjectLogic *L = &s->logic[s->cur_id];
    int32_t i, count = LOGIC_AREA(L, 32), at, platform;
    int repeat = 0;
    Nico n;

    (void)radius_unused;
    if (count == 0) {
        if (!l->warned_list) {
            fprintf(stderr, "Lift %s says no items\n", object_name(&s->obj[s->cur_id]));
            l->warned_list = 1;
        }
        *result = 0;
        return SCRIPT_FN_CONTINUE;
    }
    if (!feature(s, name, &n))
        return SCRIPT_FN_CONTINUE;
    at = platform_of(s);
    if (at < 0 && !l->warned_list) {
        l->warned_list = 1;
        fprintf(stderr, "Lift %s says please register\n", object_name(&s->obj[s->cur_id]));
    }
    platform = at < 0 ? 0 : at;   /* the original then tests the first one */
    for (i = 0; i < count && i < 10; i++) {
        int32_t id = LOGIC_AREA(L, 36 + 4 * i);
        const Mega *m = s->logic[id].mega;
        double d;

        if (m == NULL || m->dead || !(fabs(m->y - n.y) < 200.0))
            continue;
        d = across(m, &n);
        if (d < (double)(int32_t)((uint32_t)too_near * (uint32_t)too_near))
            repeat = 1;
        if ((at >= 0 || d >= (double)(int32_t)((uint32_t)radius * (uint32_t)radius)) &&
            !on_platform(&l->platform[platform], m))
            continue;
        if (id != s->player_id) {
            LOGIC_AREA(L, 76) = id;   /* "mega %s hits lift" */
            *result = 1;
            return SCRIPT_FN_CONTINUE;
        }
        s->player.at_lift = 1;
        if (player_presses(s)) {
            LOGIC_AREA(L, 76) = id;   /* "%s hits lift" */
            *result = 1;
            return SCRIPT_FN_CONTINUE;
        }
    }
    if (repeat)
        return SCRIPT_FN_REPEAT;   /* "repeating" */
    LOGIC_AREA(L, 76) = 999;
    return SCRIPT_FN_CONTINUE;
}
