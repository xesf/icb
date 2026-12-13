/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * custom.c
 *
 * The engine's built-in logic for objects that do not run scripts each
 * cycle (logic modes 5..7, set by the fn_set_custom_* functions): simple
 * animators, button-operated doors and automatic doors. Addresses are
 * ICB's. Their parameters live in the logic record's shared area
 * (LOGIC_AREA). Door sounds (ICB 0x471300) are not played yet.
 */
#include "custom.h"

#include <math.h>
#include <string.h>

/* The animation with that index of the item with that index. */
static const uint8_t *anim_at(const Session *s, int32_t item, int32_t anim)
{
    uint32_t size = 0;
    const uint8_t *p;

    if (item < 0 || anim < 0)
        return NULL;
    p = linked_item(&s->prop_anims, (uint32_t)item, &size);
    return propanims_anim(p, size, (uint32_t)anim);
}

/* Shows step `step` of an animation; returns 1 on its last frame. */
static int show(Session *s, const uint8_t *a, uint32_t step)
{
    if (a == NULL || PROPANIM_FRAMES(a) == 0)
        return 1;
    if (step >= PROPANIM_FRAMES(a))
        step = PROPANIM_FRAMES(a) - 1u;
    s->prop_state[s->cur_id] = PROPANIM_FRAME(a, step);
    return step == PROPANIM_FRAMES(a) - 1u;
}

/* The door's own variable "state": 0 means it should be open. */
static int32_t *state_var(Session *s, int32_t *slot)
{
    ScriptObject *obj = &s->obj[s->cur_id];

    *slot = object_var_find(obj, "state");
    return *slot < 0 ? NULL : slot;
}

static int32_t get_state(Session *s)
{
    int32_t i;

    return state_var(s, &i) ? object_var_get(&s->obj[s->cur_id], i) : 0;
}

static void set_state(Session *s, int32_t v)
{
    int32_t i;

    if (state_var(s, &i))
        object_var_set(&s->obj[s->cur_id], i, v);
}

/* A door with nothing to do sleeps, unless it is in view. */
static void sleep_if_unseen(ObjectLogic *L)
{
    if (!L->on_camera) {
        L->asleep = 1;
        L->unknown_180 = 0;
    }
}

/* ICB 0x4129a0: loops the prop's first animation, a frame per cycle. */
static void simple_animator(Session *s, ObjectLogic *L)
{
    const uint8_t *a = anim_at(s, LOGIC_AREA(L, 36), 0);

    if (a == NULL)
        return;
    if ((uint8_t)L->anim_step == PROPANIM_FRAMES(a) - 1)
        L->anim_step = 0;
    else
        L->anim_step++;
    s->prop_state[s->cur_id] = PROPANIM_FRAME(a, L->anim_step % PROPANIM_FRAMES(a));
}

/* ICB 0x430180, the test of fn_near_list(distance): is a living character
 * of the object's near list within distance on the ground and less than
 * 200 in height? The one found goes to +76. */
int custom_near_list(Session *s, int32_t distance)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    float x, y, z;
    int32_t i, n = LOGIC_AREA(L, 32);

    if (L->image_type && L->mega) {
        x = L->mega->x;
        y = L->mega->y;
        z = L->mega->z;
    } else {
        x = L->prop_x;
        y = L->prop_y;
        z = L->prop_z;
    }
    for (i = 0; i < n && i < 10; i++) {
        int32_t id = LOGIC_AREA(L, 36 + 4 * i);
        const Mega *m = id >= 0 && (uint32_t)id < s->count ? s->logic[id].mega : NULL;
        double dx, dz;

        if (m == NULL || m->dead || fabs((double)m->y - y) >= 200.0)
            continue;
        dx = (double)m->x - x;
        dz = (double)m->z - z;
        if ((double)(distance * distance) > dx * dx + dz * dz) {
            LOGIC_AREA(L, 76) = id;
            return 1;
        }
    }
    return 0;
}

/* ICB 0x471300 as the doors call it: the door makes the sound "open" or
 * "close", with its own sfx (fn_set_sfx) or "door_test". */
static void door_sound(Session *s, ObjectLogic *L, int close)
{
    hearing_object_sound(s, (int32_t)s->cur_id, L->sfx[close], "door_test", close ? "close" : "open");
}

/* Button-operated door states (+60). */
enum { BD_CLOSED, BD_OPENING, BD_CLOSING, BD_OPEN };

/* ICB 0x412b00: a door that opens when its "state" variable says so (a
 * button's script sets it), stays open while someone on its near list is
 * within 300, and closes 36 cycles after they leave. It also opens for
 * Chi when she is close to it on another floor than the player, so she
 * can follow. El Dorado's (ED 0x4111a0) does not wait for the near list:
 * it closes once the 36 cycles are over. Fields: +52 wait counter, +56 "closed" flag, +60 state, +64
 * prop item, +68 opening and +72 closing animation. */
static void button_door(Session *s, ObjectLogic *L)
{
    for (;;) {
        if (LOGIC_AREA(L, 60) == BD_OPEN) {
            if (LOGIC_AREA(L, 52)) {
                LOGIC_AREA(L, 52)--;
                return;
            }
            if (!s->game->el_dorado && custom_near_list(s, 300)) {
                LOGIC_AREA(L, 52) = 36;
                return;
            }
            L->anim_step = 0;
            LOGIC_AREA(L, 60) = BD_CLOSING;
            LOGIC_AREA(L, 56) = 1;
            set_state(s, 1);
        }
        if (LOGIC_AREA(L, 60) == BD_OPENING)
            break;
        if (LOGIC_AREA(L, 60) == BD_CLOSING) {
            if (show(s, anim_at(s, LOGIC_AREA(L, 64), LOGIC_AREA(L, 72)), L->anim_step))
                LOGIC_AREA(L, 60) = BD_CLOSED;
            else
                L->anim_step++;
            return;
        }
        /* closed */
        if (LOGIC_AREA(L, 56)) {
            int open = 0;

            if (s->chi_registered && s->player_id >= 0 && s->chi_id >= 0 &&
                (uint32_t)s->chi_id < s->count && s->logic[s->chi_id].mega) {
                const ObjectLogic *chi = &s->logic[s->chi_id];
                double dx = (double)chi->mega->x - L->prop_x, dz = (double)chi->mega->z - L->prop_z;

                if (chi->floor != s->logic[s->player_id].floor && dx * dx + dz * dz < 40000.0)
                    open = 1;
            }
            if (get_state(s) == 0)
                open = 1;
            if (!open) {
                sleep_if_unseen(L);
                return;
            }
            L->anim_step = 0;
            LOGIC_AREA(L, 60) = BD_OPENING;
            LOGIC_AREA(L, 56) = 0;
            door_sound(s, L, 0);
        } else {
            if (get_state(s) == 0) {
                LOGIC_AREA(L, 60) = BD_OPEN;
                LOGIC_AREA(L, 52) = 36;
                return;
            }
            L->anim_step = 0;
            LOGIC_AREA(L, 60) = BD_CLOSING;
            LOGIC_AREA(L, 56) = 1;
            door_sound(s, L, 1);
        }
    }
    /* opening */
    if (show(s, anim_at(s, LOGIC_AREA(L, 64), LOGIC_AREA(L, 68)), L->anim_step)) {
        LOGIC_AREA(L, 60) = BD_OPEN;
        LOGIC_AREA(L, 52) = 36;
        LOGIC_AREA(L, 56) = 0;
        set_state(s, 0);
    } else {
        L->anim_step++;
    }
}

/* Automatic door states (+36). */
enum { AD_OPEN, AD_CLOSED, AD_OPENING, AD_CLOSING };

/* ICB 0x4131c0: a door that opens for any living character within a
 * square of +40 around it (and less than 200 in height), and closes 48
 * cycles after the last one leaves, unless +56 holds it. Closing plays the
 * opening animation backwards, and turns round if someone comes back.
 * El Dorado's (ED 0x410c80) differs: 206 in height, an opening door that
 * everyone has left closes again at once, and the door copies its state
 * (0 open, 1 closed) to its "state" variable when it gets there.
 * Fields: +36 state, +40 range, +44 prop item, +48 opening and +52
 * closing animation, +56 hold, +60 wait counter, +68 found count. */
static void auto_door(Session *s, ObjectLogic *L)
{
    int near = 0;
    uint32_t i;
    const uint8_t *opening = anim_at(s, LOGIC_AREA(L, 44), LOGIC_AREA(L, 48));

    LOGIC_AREA(L, 68) = 0;
    for (i = 0; i < s->mega_list_count && !near; i++) {
        const ObjectLogic *o = &s->logic[s->mega_list[i]];
        const Mega *m = o->mega;
        double range = (double)(uint32_t)LOGIC_AREA(L, 40);

        if (m == NULL || m->dead || o->status == OBJ_STATUS_HELD)
            continue;
        if (fabs((double)L->prop_y - m->y) < (s->game->el_dorado ? 206.0 : 200.0) && range > fabs((double)L->prop_x - m->x) &&
            range > fabs((double)L->prop_z - m->z)) {
            near = 1;
            LOGIC_AREA(L, 68)++;
        }
    }
    switch (LOGIC_AREA(L, 36)) {
    case AD_OPENING:
        if (s->game->el_dorado && !near) {
            LOGIC_AREA(L, 36) = AD_CLOSING;
            break;
        }
        if (show(s, opening, L->anim_step)) {
            LOGIC_AREA(L, 36) = AD_OPEN;
            LOGIC_AREA(L, 60) = 48;
            if (s->game->el_dorado)
                set_state(s, AD_OPEN);
        } else {
            L->anim_step++;
        }
        break;
    case AD_OPEN:
        if (!LOGIC_AREA(L, 56) && !near) {
            if (LOGIC_AREA(L, 60)) {
                LOGIC_AREA(L, 60)--;
                return;
            }
            LOGIC_AREA(L, 36) = AD_CLOSING;
            door_sound(s, L, 1);
        }
        LOGIC_AREA(L, 60) = 48;
        break;
    case AD_CLOSING:
        if (near) {
            LOGIC_AREA(L, 36) = AD_OPENING;
            break;
        }
        show(s, opening, L->anim_step);
        if (L->anim_step) {
            L->anim_step--;
        } else {
            const uint8_t *closing = anim_at(s, LOGIC_AREA(L, 44), LOGIC_AREA(L, 52));

            LOGIC_AREA(L, 36) = AD_CLOSED;
            if (closing && PROPANIM_FRAMES(closing))
                s->prop_state[s->cur_id] = PROPANIM_FRAME(closing, PROPANIM_FRAMES(closing) - 1);
            if (s->game->el_dorado)
                set_state(s, AD_CLOSED);
        }
        break;
    case AD_CLOSED:
        if (!LOGIC_AREA(L, 56) && near) {
            LOGIC_AREA(L, 36) = AD_OPENING;
            L->anim_step = 0;
            door_sound(s, L, 0);
        }
        sleep_if_unseen(L);
        break;
    }
}

void custom_logic(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    switch (L->mode) {
    case LOGIC_MODE_SIMPLE_ANIMATOR:
        simple_animator(s, L);
        break;
    case LOGIC_MODE_BUTTON_DOOR:
        button_door(s, L);
        break;
    case LOGIC_MODE_AUTO_DOOR:
        auto_door(s, L);
        break;
    }
}
