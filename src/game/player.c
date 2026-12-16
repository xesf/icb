/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * player.c
 *
 * The player's logic, as far as it goes without input. Addresses are In
 * Cold Blood's.
 */
#include "player.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../core/hash.h"
#include "../core/linked.h"
#include "session.h"

/* ICB 0x441780 and 0x441790 (ED 0x445dc0): by the character's weapon (+828). El
 * Dorado's sets are unarmed and crouched (ED 0x4a22f8). */
static int armed(const Mega *m)
{
    return !m->vox.ed && (m->weapon == 1 || m->weapon == 3);
}

static int crouching(const Mega *m)
{
    return m->vox.ed ? m->weapon == 1 : m->weapon == 2 || m->weapon == 3;
}

static Mega *player_mega(Session *s)
{
    return s->player_id >= 0 ? s->logic[s->player_id].mega : NULL;
}

void player_hold(Session *s)
{
    static const uint8_t ed_crouched[4] = { 0, 1, 0, 0 };   /* ED 0x4a22f8 */
    const Mega *m = player_mega(s);
    Player *p = &s->player;

    if (s->game->el_dorado) {
        if ((int32_t)s->cur_id != s->player_id)
            return;
        p->state = m && m->weapon < 4 && ed_crouched[m->weapon] ? 4 : PLAYER_STOOD;
    } else if (m && crouching(m)) {
        p->state = PLAYER_CROUCHED;
    } else if (m && armed(m)) {
        p->state = PLAYER_ARMED;
    } else {
        p->state = PLAYER_STOOD;
    }
    p->previous = p->state;   /* ICB 0x457700 */
}

void player_release(Session *s)
{
    if (s->game->el_dorado && (int32_t)s->cur_id != s->player_id)
        return;
    s->player.state = s->player.previous;   /* ICB 0x457710 */
}

void player_reset(Player *p)
{
    p->latch_590 = p->latch_591 = p->latch_interact = 0;
    p->state = PLAYER_STOOD;
}

void player_new_frame(Player *p)
{
    p->moved_before = p->moved;
    p->moved = 0;
}

/* ICB 0x421dd0: puts a character standing within 15 of a floor height
 * onto it. */
static void snap_to_height(const FloorWorld *fw, Mega *m)
{
    uint32_t i;

    for (i = 0; i < fw->height_count; i++)
        if (m->y == fw->height[i])
            return;
    for (i = 0; i < fw->height_count; i++)
        if (fabs(m->y - fw->height[i]) < 15.0) {
            m->y = fw->height[i];
            return;
        }
}

/* An angle as a fraction of a turn, between -0.5 and 0.5. */
static double wrap_turn(double a)
{
    if (a > 0.5)
        return a - 1.0;
    if (a < -0.5)
        return a + 1.0;
    return a;
}

/* ICB 0x4465a0: the direction of (dx, dz) as a fraction of a turn. Note
 * the argument order: atan2(dx, dz). */
double direction_of(float dz, float dx)
{
    if (fabs(dz) > (double)0.0001f)
        return atan2(dx, dz) * (double)0.15915494f;
    return dx <= 0.0f ? -0.25 : 0.25;
}

/* ED 0x45b6a0: a and b are linked, in either order. */
static int floors_linked(const Player *p, int32_t a, int32_t b)
{
    uint32_t i;

    for (i = 0; i < p->floor_links; i++)
        if ((p->floor_link[i][0] == a && p->floor_link[i][1] == b) ||
            (p->floor_link[i][1] == a && p->floor_link[i][0] == b))
            return 1;
    return 0;
}

/* ED 0x45b6f0: unknown floors and an eleventh pair are ignored. */
void player_link_floors(Session *s, const char *a, const char *b)
{
    Player *p = &s->player;
    int32_t fa, fb;

    if (p->floor_links == 10)
        return;
    fa = linked_find_hash(&s->floors.file, hash_string(a));   /* ED 0x42d080 */
    fb = linked_find_hash(&s->floors.file, hash_string(b));
    if (fa == -1 || fb == -1)
        return;
    p->floor_link[p->floor_links][0] = fa;
    p->floor_link[p->floor_links][1] = fb;
    p->floor_links++;
}

/* ED 0x45ad00: El Dorado's. None while crouching. Props: on our floor or
 * a linked one, at most 190 above our feet, within their interact
 * distance, facing them as In Cold Blood's, or (fn_radial_interact) from
 * any side within their radius. Characters: at our height, seen and in
 * the camera's view. The nearer wins, a character on a tie. */
static void find_target_ed(Session *s)
{
    Player *p = &s->player;
    const ObjectLogic *me = &s->logic[s->player_id];
    const Mega *pm = me->mega;
    float best_prop = 1.0e10f, best_mega = 1.0e10f;
    int32_t prop = 0, mega = 0;   /* id + 1; 0: none */
    uint32_t i;

    p->has_target = p->target_low = 0;
    if (crouching(pm))
        return;
    for (i = 0; i < s->count; i++) {
        const ObjectLogic *L = &s->logic[i];
        float dx, dz, d;

        if (L->status == OBJ_STATUS_HELD || !L->interact)
            continue;
        if (L->image_type == 1) {
            const Mega *m = L->mega;

            if (m == NULL || m->y != pm->y ||
                !sight_bit(s->sight.sees, (uint32_t)s->player_id, i) || !cameras_object_in_view(s, i))
                continue;
            dx = m->x - pm->x;
            dz = m->z - pm->z;
            d = dx * dx + dz * dz;
            if (d < best_mega) {
                best_mega = d;
                mega = (int32_t)i + 1;
            }
            continue;
        }
        if (L->image_type != 0 || !(L->prop_y >= pm->y && L->prop_y - pm->y < 190.0))
            continue;
        dx = L->prop_x - pm->x;
        dz = L->prop_z - pm->z;
        d = dx * dx + dz * dz;
        if (d >= best_prop || (me->floor != L->floor && !floors_linked(p, me->floor, L->floor)))
            continue;
        if (L->interact_flags & 4) {
            if ((float)(L->interact_radius * L->interact_radius) <= d)
                continue;
        } else if (!(d > 25.0f && d < L->interact_dist2)) {
            continue;
        } else if (L->interact_flags & 2) {
            if (fabs(wrap_turn(direction_of(dz, dx) - me->pan)) >= 0.1)
                continue;
        } else {
            double a = wrap_turn(me->pan - L->prop_pan), t;

            if (!((d < 4900.0f && fabs(a) < 0.25) || fabs(a) < 0.125))
                continue;
            t = (me->pan + 0.25) * (double)6.2831855f;
            if (!(sin(t) * (L->prop_z - pm->z) >= cos(t) * (L->prop_x - pm->x)))
                continue;
        }
        best_prop = d;
        p->target_dist = d;
        prop = (int32_t)i + 1;
    }
    if (prop && best_prop < best_mega) {
        p->has_target = 1;
        p->target = prop - 1;
    } else if (mega) {
        p->has_target = 1;
        p->target = mega - 1;
    } else if (prop) {
        p->has_target = 1;
        p->target = prop - 1;
    }
}

void player_find_target(Session *s)
{
    Player *p = &s->player;
    const ObjectLogic *me = &s->logic[s->player_id];
    const Mega *pm = me->mega;
    int is_armed = armed(pm), is_crouching = crouching(pm), evil_found = 0;
    float best_prop = 1.0e10f, best_mega = 1.0e10f;
    int32_t prop = 0, mega = 0;   /* id + 1; 0: none */
    uint32_t i;

    if (s->game->el_dorado) {
        find_target_ed(s);
        return;
    }
    p->has_target = p->target_low = p->target_body = 0;
    for (i = 0; i < s->count; i++) {
        const ObjectLogic *L = &s->logic[i];

        if (L->status == OBJ_STATUS_HELD || !L->interact)
            continue;
        if (L->image_type == 0 && !is_armed && is_crouching == (L->interact_flags & 1)) {
            /* A prop: on our floor, its point at most 190 above our feet,
             * between 5 and 500 away (El Dorado: its interact distance)
             * and nearer than the best so far. */
            float dx, dz, d;

            if (!(L->prop_y >= pm->y && L->floor == me->floor && L->prop_y - pm->y < 190.0))
                continue;
            dx = L->prop_x - pm->x;
            dz = L->prop_z - pm->z;
            d = dx * dx + dz * dz;
            if (!(d > 25.0f && d < L->interact_dist2 && d < best_prop))
                continue;
            if (L->interact_flags & 2) {
                /* fn_three_sixty_interact: we must face it, within a
                 * tenth of a turn. */
                if (fabs(wrap_turn(direction_of(dz, dx) - me->pan)) < 0.1) {
                    best_prop = d;
                    p->target_dist = d;
                    prop = (int32_t)i + 1;
                }
            } else {
                /* Otherwise we must face the way the prop faces (a
                 * quarter turn either way when near, an eighth when not),
                 * from its front. */
                double a = wrap_turn(me->pan - L->prop_pan), t;

                if ((d < 4900.0f && fabs(a) < 0.25) || fabs(a) < 0.125) {
                    t = (me->pan + 0.25) * (double)6.2831855f;
                    if (sin(t) * (L->prop_z - pm->z) >= cos(t) * (L->prop_x - pm->x)) {
                        p->target_dist = d;
                        best_prop = d;
                        prop = (int32_t)i + 1;
                    }
                }
            }
        } else if (L->image_type == 1 && L->mega != NULL) {
            /* A character at our height whom we see, in the camera's
             * view. Once an evil one is found only evil ones count; when
             * armed, our partner (fn_register_chi) does not. */
            const Mega *m = L->mega;
            float dx, dz, d;

            if (m->y != pm->y || (evil_found && !m->evil) ||
                (s->chi_registered && (int32_t)i == s->chi_id && is_armed) ||
                !sight_bit(s->sight.sees, (uint32_t)s->player_id, i) || !cameras_object_in_view(s, i))
                continue;
            dx = m->x - pm->x;
            dz = m->z - pm->z;
            d = dx * dx + dz * dz;
            if (!((is_armed && !evil_found && m->evil) || p->target_body || d < best_mega))
                continue;
            if (!m->dead) {
                evil_found = m->evil;
                best_mega = d;
                mega = (int32_t)i + 1;
                p->target_body = 0;
            } else if (is_crouching && !mega && d < 52900.0f) {
                /* A body within 230, to search crouching. */
                best_mega = d;
                mega = (int32_t)i + 1;
                p->target_body = 1;
            }
        }
    }
    if (!is_crouching || !mega) {
        if (!prop || best_prop >= best_mega) {
            if (mega && !p->target_body) {
                p->has_target = 1;
                p->target = mega - 1;
                return;
            }
            if (!prop)
                return;
        }
        p->has_target = 1;
        p->target = prop - 1;
        return;
    }
    if (p->target_body ? !is_armed : is_armed) {
        p->has_target = 1;
        p->target = mega - 1;
    }
}

void player_footsteps(Session *s, int kind, int32_t noise)
{
    Player *p = &s->player;
    const Mega *pm = s->logic[s->cur_id].mega;
    uint32_t i;

    if (!p->feet_cleared)
        memset(p->feet, 0, sizeof(p->feet));
    p->feet_cleared = 1;
    if (kind == 2 && p->step_count < 8)
        return;
    for (i = 0; i < s->mega_list_count && i < 24; i++) {
        uint32_t id = s->mega_list[i];
        ObjectLogic *L = &s->logic[id];
        float dx, dz;
        double d;

        if (id == s->cur_id || L->mega == NULL)
            continue;
        /* Whoever sees the player does not need to hear it. */
        if (s->player_id >= 0 && sight_bit(s->sight.sees, id, (uint32_t)s->player_id)) {
            p->feet[i] = 0;
            continue;
        }
        if (!(fabs(L->mega->y - pm->y) < 200.0))
            continue;
        dx = L->mega->x - pm->x;
        dz = L->mega->z - pm->z;
        d = (double)dx * dx + (double)dz * dz;
        if (d < 4900.0) {
            /* Within 70: always, and the search stops here. */
            p->feet[i] = 1;
            L->context_request = 1;
            return;
        }
        /* Farther: running carries 400, walking (after 8 steps) and kind
         * 3 200, unless other sounds drown the steps. Once heard, the
         * feet stay heard until the player is out of that range. */
        if (kind == 1 || kind == 2 || kind == 3) {
            double range = kind == 1 ? 160000.0 : 40000.0;
            int drowned = (kind == 1 && noise >= 75) || (kind == 2 && noise >= 50);

            if (!p->feet[i] && d < range && !drowned) {
                p->feet[i] = 1;
                L->context_request = 1;
            } else if (!(d < range)) {
                p->feet[i] = 0;
            }
        }
    }
}

int player_feet_heard(const Session *s, uint32_t id)
{
    uint32_t i;

    for (i = 0; i < s->mega_list_count && i < 24; i++)
        if (s->mega_list[i] == id)
            return s->player.feet[i];
    return 0;   /* "fn_can_hear_players_feet says you should never see this" */
}

/* ICB 0x45bfe0: with a target and the interact button, the target's
 * interaction script runs; not at a lift, whose own script takes the
 * button. Without input: nothing. */
static int interact(Session *s)
{
    Player *p = &s->player;

    if (!(p->buttons & PLAYER_BUTTON_INTERACT))
        p->latch_interact = 0;
    return 1;
}

/* ICB 0x456760: the attack button. Without input: nothing. */
static int attack(Session *s)
{
    Player *p = &s->player;

    if (!(p->buttons & PLAYER_BUTTON_ATTACK))
        p->latch_attack = 0;
    return 1;
}

/* ICB 0x459f50: standing. Returns 1 to run the gateway again. */
static int stood(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = &s->logic[s->player_id];
    Mega *m = L->mega;

    p->step_count = 0;
    L->anim = anim_slots(s->game->el_dorado)->stand;
    m->motion = 0;          /* ICB 0x435040 */
    p->moved = 1;
    snap_to_height(&s->floors, m);
    player_footsteps(s, 0, 0);
    if (armed(m))
        m->weapon = 0;      /* "just caught player in armed set" */
    if (!p->latch_591 && p->menu == 2) {
        fprintf(stderr, "player: the icon menu is not reversed\n");
        return 0;
    }
    if (p->menu == 0)
        p->latch_591 = 0;
    if (p->turn != 0 || p->buttons != 0) {
        fprintf(stderr, "player: input is not reversed\n");
        return 0;
    }
    L->anim_step = 0;
    p->latch_inventory = 0;     /* ICB 0x456290 */
    p->latch_remora = 0;        /* ICB 0x456310 */
    return 0;
}

/* ICB 0x456e90: one cycle of the player's state machine. */
static int gateway(Session *s)
{
    Player *p = &s->player;
    int again;

    if (p->state != PLAYER_INVENTORY && p->state != PLAYER_REMORA)
        p->held_44 = p->held_48;
    /* ICB 0x45c390 reads the controls here: none. */
    p->turn = 0;
    p->buttons = 0;
    for (;;) {
        switch (p->state) {
        case PLAYER_STOOD:
            if (!interact(s) || !attack(s))
                return SCRIPT_FN_TERMINATE;
            again = stood(s);
            break;
        default:
            fprintf(stderr, "player: state %d is not reversed\n", p->state);
            return SCRIPT_FN_REPEAT;
        }
        if (again != 1)
            return SCRIPT_FN_REPEAT;
    }
}

/* ED 0x459900: standing, as ICB's without the height snap, footsteps
 * and weapon check; the next stride starts with the right foot. */
static int stood_ed(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = &s->logic[s->player_id];
    Mega *m = L->mega;

    p->step_count = 0;              /* ED player +668 */
    L->anim = anim_slots(1)->stand;
    m->motion = 0;                  /* ED 0x43df40 */
    p->moved = 1;
    m->right_stride = 1;
    if (!p->latch_591 && p->menu == 2) {
        fprintf(stderr, "player: the icon menu is not reversed\n");
        return 0;
    }
    if (p->menu == 0)
        p->latch_591 = 0;
    if (p->turn != 0 || p->buttons != 0) {
        fprintf(stderr, "player: input is not reversed\n");
        return 0;
    }
    L->anim_step = 0;
    p->latch_inventory = 0;         /* ED 0x457170, player +654 */
    return 0;
}

/* ED 0x457840: ICB's gateway; standing runs after the interact check
 * only (no attack). */
static int gateway_ed(Session *s)
{
    Player *p = &s->player;
    int again;

    /* States 9 to 11 are the inventory and the menus. */
    if (p->state < 9 || p->state > 11)
        p->held_44 = p->held_48;
    /* ED 0x45b750 reads the controls here: none. */
    p->turn = 0;
    p->buttons = 0;
    for (;;) {
        switch (p->state) {
        case PLAYER_STOOD:
            if (!interact(s))
                return SCRIPT_FN_TERMINATE;
            again = stood_ed(s);
            break;
        default:
            fprintf(stderr, "player: state %d is not reversed\n", p->state);
            return SCRIPT_FN_REPEAT;
        }
        if (again != 1)
            return SCRIPT_FN_REPEAT;
    }
}

/* ICB 0x456b60, ED 0x457530. */
int player_logic(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L;
    Mega *m;
    int rc;

    if (s->player_id < 0 || (uint32_t)s->player_id != s->cur_id || player_mega(s) == NULL) {
        fprintf(stderr, "fn_player: no live player\n");
        return SCRIPT_FN_REPEAT;
    }
    L = &s->logic[s->cur_id];
    m = L->mega;
    if (!L->looping) {
        L->anim_step = 0;
        L->looping = 1;
        if (s->game->el_dorado) {
            p->crumb_last[0] = m->x;
            p->crumb_last[2] = m->z;
        }
    }
    rc = s->game->el_dorado ? gateway_ed(s) : gateway(s);
    player_find_target(s);
    floors_update(&s->floors, &L->floor, m->x, m->floor_y_set ? m->floor_y : m->y, m->z);
    /* Onto another floor (at a floor height): remember it, and where the
     * last floor was left. Not the first frame the player runs; El
     * Dorado has no such check. */
    if (L->floor != p->last_floor && floors_is_height(&s->floors, m->y) &&
        (p->moved_before || s->game->el_dorado)) {
        PlayerHistory *h;

        p->history_at = (p->history_at + 1) % PLAYER_HISTORY;
        h = &p->history[p->history_at];
        h->used = 0;
        h->floor = L->floor;
        h->x = m->x;
        h->z = m->z;
        if (p->last_floor >= 0 && p->last_floor < PLAYER_FLOOR_MAX) {
            p->floor_exit[p->last_floor][0] = p->crumb_last[0];
            p->floor_exit[p->last_floor][1] = p->crumb_last[2];
        }
        p->crumb_last[0] = m->x;
        p->crumb_last[1] = m->y;
        p->crumb_last[2] = m->z;
        p->crumb_count = 0;
        p->last_floor = L->floor;
        p->crumb_next = 0;
        p->crumb_timer = 12;
    }
    /* Every 12 cycles of walking or running, a crumb where the player
     * is, if 30 or more from the last. */
    if (p->crumb_timer || !p->moved_before) {
        if (p->state == PLAYER_WALKING)
            p->crumb_timer--;
        if (p->state == PLAYER_RUNNING && p->crumb_timer)
            p->crumb_timer--;
    } else {
        float dx = m->x - p->crumb_last[0], dz = m->z - p->crumb_last[2];

        if (floors_is_height(&s->floors, m->y) && dx * dx + dz * dz > 900.0f) {
            p->crumb[p->crumb_next][0] = m->x;
            p->crumb[p->crumb_next][1] = m->z;
            p->crumb_last[0] = m->x;
            p->crumb_last[1] = m->y;
            p->crumb_last[2] = m->z;
            p->crumb_next = (p->crumb_next + 1) % PLAYER_CRUMBS;
            if (p->crumb_count < PLAYER_CRUMBS)
                p->crumb_count++;
        }
        p->crumb_timer = 12;
    }
    p->at_lift = 0;
    return rc;
}

void player_prime_history(Session *s)
{
    Player *p = &s->player;
    ObjectLogic *L = &s->logic[s->cur_id];
    const Mega *m = L->mega;
    int32_t f;

    if (m == NULL)
        return;
    p->history[p->history_at].used = 0;
    f = floors_find(&s->floors, m->x, m->z, m->y, 0);
    if (f == -1)
        fprintf(stderr, "fn_prime_player_history hasnt got a legal coordinate from player?\n");
    p->history[p->history_at].floor = f;
    L->floor = f;
    p->last_floor = f;
    p->crumb_last[0] = m->x;
    p->crumb_last[2] = m->z;
    p->crumb_count = 0;
    p->crumb_next = 0;
    p->crumb_timer = 12;
}
