/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * footstep.c
 *
 * Characters' footsteps. See footstep.h and docs/engine/footsteps.md.
 */
#include "footstep.h"

#include "anim.h"
#include "hearing.h"
#include "raj.h"
#include "session.h"
#include "vox.h"

#include <math.h>
#include <string.h>

/* How the animations count, by type (names in anim.c). */
enum { STEP_OTHER, STEP_WALK, STEP_RUN, STEP_LADDER };

static int step_kind(int ed, int anim)
{
    if (ed) {
        if (anim == 0 || anim == 2)     /* walk_left, walk_right */
            return STEP_WALK;
        if (anim == 1 || anim == 14)    /* run_left, run_right */
            return STEP_RUN;
        return anim >= 50 && anim <= 53 ? STEP_LADDER : STEP_OTHER;
    }
    if (anim == 0)
        return STEP_WALK;
    if (anim == 12)
        return STEP_RUN;
    return anim >= 48 && anim <= 51 ? STEP_LADDER : STEP_OTHER;
}

static void place(const ObjectLogic *L, float *x, float *y, float *z)
{
    int mega = L->image_type == 1 && L->mega != NULL;

    *x = mega ? L->mega->x : L->prop_x;
    *y = mega ? L->mega->y : L->prop_y;
    *z = mega ? L->mega->z : L->prop_z;
}

/* Within 2000 of the player across the ground and 200 in height. */
static int near_player(const Session *s, const ObjectLogic *L)
{
    float x, y, z, px, py, pz, dx, dy, dz;

    if (s->player_id < 0)
        return 0;
    place(L, &x, &y, &z);
    place(&s->logic[s->player_id], &px, &py, &pz);
    dx = px - x;
    dy = py - y;
    dz = pz - z;
    return fabs(dx) < 2000.0 && fabs(dy) < 200.0 && fabs(dz) < 2000.0 &&
           (double)dx * dx + (double)dz * dz < 4000000.0;
}

/* 63 is full: the character's weight, then a quarter crouching, half
 * unless running, and half as much again walking. */
static int volume(const Mega *m, int kind)
{
    int crouched = m->vox.ed ? m->weapon == 1 : m->weapon == 2 || m->weapon == 3;
    int v = 63 * m->foot_weight / 100;

    if (crouched)
        v /= 4;
    else if (kind != STEP_RUN)
        v /= 2;
    if (kind == STEP_WALK)
        v += v / 2;
    return v;
}

void footstep_cycle(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;
    int ed = s->game->el_dorado, kind, down;
    const uint8_t *raj;
    uint32_t size = 0, sfx = 0, i;

    if (m == NULL || !near_player(s, L))
        return;
    vox_has(&m->vox, (uint32_t)L->anim);
    raj = vox_raj(&m->vox, (uint32_t)L->anim, &size);
    if (L->anim_step >= raj_frames(raj, size))
        return;   /* the original exits: "Illegal frame" */
    down = raj_foot(raj, L->anim_step, 0) || raj_foot(raj, L->anim_step, 1);
    kind = step_kind(ed, L->anim);
    /* El Dorado's two heroes walk and run by half strides, which step on
     * frame 2 whatever the file says. */
    if (ed && (kind == STEP_WALK || kind == STEP_RUN)) {
        const char *name = object_name(&s->obj[s->cur_id]);

        if (name && (strcmp(name, "tulio") == 0 || strcmp(name, "miguel") == 0))
            down = L->anim_step == 2;
    }
    /* A foot that stays down for several frames sounds on the first. */
    if (m->foot_down && down)
        return;
    m->foot_down = (uint8_t)down;
    if (!down)
        return;
    m->foot_volume = (uint8_t)volume(m, kind);
    if (m->special_footsteps) {
        sfx = s->footstep_special;
        if (sfx == 0)
            return;   /* the original starts a sound that has no record */
    } else {
        for (i = 0; i < s->footstep_floor_count && sfx == 0; i++)
            if (s->footstep_floor[i].floor == L->floor)
                sfx = s->footstep_floor[i].sfx;
        if (kind == STEP_LADDER)
            sfx = s->footstep_ladder;
        if (sfx == 0)
            sfx = s->footstep_sfx;
        if (sfx == 0)
            return;
    }
    sound_from_object(s, (int32_t)s->cur_id, sfx, "", "foot", NULL, 0, m->foot_volume);
}
