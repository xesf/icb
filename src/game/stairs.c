/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stairs and ladders: what the scripts register. See docs/engine/stairs.md.
 */
#include "stairs.h"

#include <math.h>
#include <stdio.h>

#include "../core/hash.h"
#include "../core/linked.h"
#include "../script/object.h"
#include "player.h"
#include "session.h"
#include "world.h"

/* ICB 0x4316f0, ED 0x43a0d0: the current object registers the stair or
 * ladder end at its nico; `other` names the object at the other end.
 * `unit`: the height of a step (18) or rung (24). Returns the number of
 * steps and leaves the new index in the logic's +76 (fn_get_found_object). */
int stairs_register(Session *s, const char *other, int down, uint32_t length, int is_stair, uint32_t unit)
{
    int ed = s->game->el_dorado;
    Stairs *st = &s->stairs;
    const char *me = object_name(&s->obj[s->cur_id]);
    Nico n, o;
    int32_t other_id = linked_find_hash(&s->objects, hash_string(other));
    Stair *t;
    double c, sn, len, nz, nx;
    float c_f, sn_f, dx, dz;
    uint32_t i;

    if (length == 0)
        fprintf(stderr, "%s has 0 length\n", me);
    if (length > 1000)
        fprintf(stderr, "%s has illegal length %u\n", me, length);
    if (!nico_find(&s->features, me, &n)) {
        fprintf(stderr, "fn_register_stairway - cant find nico %s\n", me);
        return 0;
    }
    if (!nico_find(&s->features, other, &o)) {
        fprintf(stderr, "fn_register_stairway - cant find nico %s\n", other);
        return 0;
    }
    if (st->count == STAIR_MAX) {
        fprintf(stderr, "too many stairs - max = %d\n", STAIR_MAX);
        return 0;
    }
    t = &st->s[st->count];
    t->pan = n.pan;
    t->walk_pan = n.pan;
    t->x = n.x;
    t->z = n.z;
    /* El Dorado marks "no partner"; In Cold Blood leaves 0. */
    t->partner = ed ? 0xff : 0;
    for (i = 0; i < st->count; i++)
        if ((int32_t)st->s[i].owner == other_id) {
            st->s[i].partner = (uint8_t)st->count;
            t->partner = (uint8_t)i;
            break;
        }

    /* The ends, as the x87 code rounds them. */
    c = cos(n.pan * (double)6.2831855f) * (double)(float)length;
    sn = sin(n.pan * (double)6.2831855f) * (double)(float)length;
    c_f = (float)c;
    sn_f = (float)sn;
    t->x1 = n.x - c_f;
    t->z1 = (float)(sn + n.z);
    t->x2 = (float)(c + n.x);
    t->z2 = n.z - sn_f;
    t->y = n.floor_y;

    dx = t->x1 - t->x2;
    dz = t->z1 - t->z2;
    len = (double)(int32_t)(int64_t)sqrt((double)(dx * dx + dz * dz));
    nz = dx / len;
    nx = -(dz / len);
    t->nx = (float)nx;
    t->nz = (float)nz;
    t->c = t->nx * t->x1 + t->nz * t->z1;
    t->a = t->nx * t->z1 - t->nz * t->x1;
    t->b = t->nz * t->x2 - t->nx * t->z2;
    t->line_pan = (float)direction_of(t->z1 - t->z2, t->x1 - t->x2);

    t->units = (uint8_t)(int32_t)((fabs(o.floor_y - n.floor_y) + (double)(unit >> 1)) / (double)unit);
    if (down) {
        t->up = 0;
        if (!is_stair)
            t->walk_pan = (float)(n.pan + 0.5);
    } else {
        t->up = 1;
    }
    t->owner = (uint8_t)s->cur_id;
    t->is_stair = (uint8_t)(is_stair != 0);
    t->live = 1;
    LOGIC_AREA(&s->logic[s->cur_id], 76) = (int32_t)st->count;
    st->count++;
    return t->units;
}

/* ICB 0x431690, ED 0x43a070: _game_session::Set_state_of_stair_or_ladder.
 * Sets both ends. In Cold Blood also sets stair 0 for an end without a
 * partner. */
void stairs_set_state(Session *s, uint32_t index, int live)
{
    Stairs *st = &s->stairs;
    Stair *t;

    if (index >= STAIR_MAX || index > st->count) {
        fprintf(stderr, "Index %u out or range 0-%d in _game_session::Set_state_of_stair_or_ladder()\n", index,
                (int)st->count - 1);
        return;
    }
    t = &st->s[index];
    t->live = (uint8_t)live;
    if (t->partner < STAIR_MAX)
        st->s[t->partner].live = (uint8_t)live;
}
