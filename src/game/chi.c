/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Chi, In Cold Blood's partner who follows the player. See
 * docs/engine/chi.md.
 */
#include "chi.h"

#include <math.h>
#include <stdio.h>

#include "../core/hash.h"
#include "../core/random.h"
#include "../script/object.h"
#include "../script/vm.h"
#include "camera.h"
#include "motion.h"
#include "opcodes.h"
#include "raj.h"
#include "route.h"
#include "session.h"
#include "sight.h"

/* The step's states (session +23864). */
enum {
    ST_ROUTING = 0,     /* along a route to the next history entry */
    ST_THROUGH = 1,     /* back from using a door or lift */
    ST_STOPPING = 3,    /* into a stand */
    ST_FIGHT_ANIM = 4,  /* drawing the gun, or shooting */
    ST_LOOK_ABOUT = 5,  /* nobody to shoot: turning anywhere */
    ST_DRAW = 6,        /* about to draw the gun */
    ST_DECIDE = 7,
    ST_BUMBLE = 8,      /* a short walk to where the player was */
    ST_TO_PLAYER = 9,
    ST_WAIT = 10,       /* nothing sets it */
    ST_FIGHT = 11,      /* gun out: what now? */
    ST_HOLSTER = 12,    /* putting it away */
    ST_TURN = 13        /* to the target */
};

#define ANIM_WALK_TO_STAND 1
#define ANIM_STAND         4
#define ANIM_SHOOT         26   /* stand_and_shoot */
#define ANIM_DRAW          27   /* pull_out_weapon */
#define ANIM_TURN          31
#define ANIM_NONE          73   /* nothing queued */

static Mega *player_mega(Session *s)
{
    if (s->player_id < 0 || (uint32_t)s->player_id >= s->count)
        return NULL;
    return s->logic[s->player_id].mega;
}

/* ICB 0x4100e0: the player's squared distance on the ground. */
static float player_dist2(Session *s)
{
    const Mega *pm = player_mega(s), *m = s->logic[s->cur_id].mega;
    float dx, dz;

    if (pm == NULL)
        return 0.0f;
    dx = pm->x - m->x;
    dz = pm->z - m->z;
    return dx * dx + dz * dz;
}

static int armed(const Mega *m)
{
    return m->weapon == 1 || m->weapon == 3;   /* ICB 0x441780 */
}

static int32_t random_cycles(void)
{
    return msvc_rand() % 200 + 50;
}

static void stop(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    L->anim_step = 0;
    L->anim = ANIM_WALK_TO_STAND;
    L->mega->next_anim = ANIM_STAND;
    s->chi.state = ST_STOPPING;
}

/* ICB 0x442e50: chi uses object `id` by running its script `name` as
 * logic level 2, on that object's variables. */
static int chi_interacts(Session *s, uint32_t id, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    const ScriptObject *obj;
    int32_t i;

    if (id >= s->count) {
        fprintf(stderr, "chi_interacts - object [%u] dont exist\n", id);
        return 0;
    }
    L->mega->interact_target = id;
    L->mega->interacting = 1;
    obj = &s->obj[id];
    if ((i = object_script_find(obj, hash_string(name))) < 0)
        return 0;
    L->pc[2] = session_script(s, object_script_hash(obj, (uint32_t)i));
    L->level = 2;
    return 1;
}

/* Routes to (x, z) within a square of `half` about it (barriers 0), as
 * the bumbling and the walk to the player do. */
static int route_near(Session *s, int32_t *r, float x, float z, int32_t half, int run, int end_stand)
{
    RouteBuilder *b = &s->route_builder;
    int32_t ix = (int32_t)x, iz = (int32_t)z;
    int ok;

    b->limited = 1;
    b->limit[0] = ix - half;
    b->limit[1] = iz - half;
    b->limit[2] = ix + half;
    b->limit[3] = iz + half;
    ok = route_make(s, r, ix, iz, run, 0, end_stand);
    b->limited = 0;
    return ok;
}

/* --- fighting -------------------------------------------------------- */

/* 0x435070 and 0x435090 */
static void set_weapon(Session *s, uint32_t weapon)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;

    m->weapon = weapon;
    vox_init(&m->vox, 0, &s->outfits, s->root, m->character, m->outfit, weapon);
    L->anim = ANIM_STAND;
    L->anim_step = 0;
}

/* ICB 0x40eef0: the first evil character alive that is in view and that
 * she sees becomes her target. */
static int pick_target(Session *s)
{
    Chi *c = &s->chi;
    uint32_t i;

    for (i = 0; i < s->mega_list_count; i++) {
        uint32_t id = s->mega_list[i];
        const ObjectLogic *o = &s->logic[id];

        if (o->mega && !o->mega->dead && o->status != OBJ_STATUS_HELD && o->mega->evil &&
            cameras_object_in_view(s, id) && sight_test(s, s->cur_id, id, 0, 0, 1)) {
            c->has_target = 1;
            c->target = (int32_t)id;
            return 1;
        }
    }
    c->has_target = 0;
    return 0;
}

/* ICB 0x40efd0: she puts the gun away: drawing it, backwards. */
static void holster(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    uint32_t size = 0, frames;

    L->anim = ANIM_DRAW;
    vox_has(&L->mega->vox, ANIM_DRAW);
    frames = raj_frames(vox_raj(&L->mega->vox, ANIM_DRAW, &size), size);
    L->anim_step = frames >= 2 ? frames - 2 : 0;
    L->mega->next_anim = ANIM_NONE;
    s->chi.state = ST_HOLSTER;
}

/* A turn set up by motion_face or by hand, `speed` times faster; 1 at its
 * end, standing. */
static int turned(Session *s, int32_t speed)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    L->looping = 1;
    if (L->mega->turn_left != 0.0f) {
        motion_turn(s, s->cur_id, ANIM_TURN, speed);
        return 0;
    }
    L->looping = 0;
    L->anim = ANIM_STAND;
    L->anim_step = 0;
    return 1;
}

/* ICB 0x4230a0: turns to face anywhere. */
static int turn_anywhere(Session *s, int32_t speed)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;

    if (!L->looping) {
        double to = (double)(msvc_rand() % 359) * 0.0027777778, d = to - L->pan;

        if (fabs(d) <= 0.1)
            return 1;
        if (d > 0.5)
            d -= 1.0;
        else if (d < -0.5)
            d += 1.0;
        m->turn_up = d >= 0.0;
        m->turn_left = (float)fabs(d);
        m->turn_to = (float)to;
        L->anim_step = 0;
    }
    return turned(s, speed);
}

/* ICB 0x422fc0: turns to face a character. */
static int turn_to_mega(Session *s, int32_t id, int32_t speed)
{
    const Mega *o = s->logic[id].mega;

    if (!s->logic[s->cur_id].looping && !motion_face(s, s->cur_id, o->x, o->z))
        return 1;
    return turned(s, speed);
}

/* She shoots at her target, who always feels it: its gun_shot script
 * runs. */
static void shoot(Session *s)
{
    Chi *c = &s->chi;
    ObjectLogic *L = &s->logic[s->cur_id];
    int32_t r;

    sound_from_object(s, (int32_t)s->cur_id, L->sfx[0], "gunshot", "gunshot", NULL, 0, 127);
    mega_lamp(s, L->mega, 1, 255, 255, 255, 0, 150, 100, 200);
    L->mega->shot = 1;
    L->anim = ANIM_SHOOT;
    L->anim_step = 0;
    L->mega->next_anim = ANIM_STAND;
    c->state = ST_FIGHT_ANIM;
    c->wait = (uint8_t)(msvc_rand() % 10 + 1);
    session_call_socket(s, (uint32_t)c->target, "gun_shot", &r);
}

/* ICB 0x40f0a0, state 11: the gun is out. She puts it away when the
 * player moves on, puts his gun away in her sight, goes out of view, or
 * stands unseen right in front of her. Otherwise she looks for someone to
 * shoot, turns to them and, while the player is in trouble (op 354),
 * shoots. */
static void fight(Session *s)
{
    Chi *c = &s->chi;
    ObjectLogic *L = &s->logic[s->cur_id];
    const Mega *m = L->mega, *pm = player_mega(s);
    uint32_t player = (uint32_t)s->player_id;

    if (c->at != s->player.history_at || pm == NULL) {
        holster(s);
        return;
    }
    if (c->wait) {
        c->wait--;
        return;
    }
    if (!c->fight && !armed(pm) && sight_test(s, s->cur_id, player, 0, 0, 1)) {
        holster(s);
        return;
    }
    if (!cameras_object_in_view(s, (uint32_t)s->chi_id) ||
        (!sight_test(s, s->cur_id, player, 0, 0, 1) &&
         fabs((double)L->pan - direction_of(pm->z - m->z, pm->x - m->x)) < 0.2)) {
        holster(s);
        return;
    }
    if (c->has_target &&
        (s->logic[c->target].mega->dead || !cameras_object_in_view(s, (uint32_t)c->target)))
        c->has_target = 0;
    if (c->has_target && c->fight) {
        const Mega *o = s->logic[c->target].mega;

        if (!motion_face(s, s->cur_id, o->x, o->z)) {   /* 0x422f50 */
            shoot(s);
            return;
        }
        c->state = ST_TURN;
    } else if (c->has_target || pick_target(s)) {
        c->state = ST_TURN;
    } else {
        if (!turn_anywhere(s, 2))
            c->state = ST_LOOK_ABOUT;
        c->fight = 0;
    }
    c->wait = (uint8_t)(msvc_rand() % 10 + 6);
}

/* ICB 0x40f0a0: one go of chi's step. 0: go again this cycle. */
static int step(Session *s)
{
    Chi *c = &s->chi;
    Player *p = &s->player;
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega, *pm = player_mega(s);
    int32_t r = 0, player_floor = pm ? s->logic[s->player_id].floor : -1;
    float d;

    switch (c->state) {
    case ST_ROUTING:
        /* On the player's floor and caught up with the history: stop. */
        if (p->history[c->at].floor == L->floor && L->floor == player_floor) {
            c->state = ST_STOPPING;
            c->at = p->history_at;
            L->anim_step = 0;
            L->anim = ANIM_WALK_TO_STAND;
            m->next_anim = ANIM_STAND;
            return 1;
        }
        if (!route_follow(s))
            return 1;
        c->state = ST_DECIDE;
        c->timer = random_cycles();
        c->at = (c->at + 1) % PLAYER_HISTORY;
        L->looping = 0;
        return 1;

    case ST_THROUGH:
        c->state = ST_DECIDE;
        c->at = (c->at + 2) % PLAYER_HISTORY;
        c->timer = 12;
        return 1;

    case ST_STOPPING:
        if (motion_frame_or_next(s, s->cur_id))
            c->state = ST_DECIDE;
        return 1;

    case ST_DECIDE:
        break;

    case ST_BUMBLE:
        d = player_dist2(s);
        if (!route_follow(s) && c->at == p->history_at && d >= c->near2 * 0.5)
            return 1;
        c->state = ST_DECIDE;
        c->timer = random_cycles();
        L->looping = 0;
        if (c->at != p->history_at || d >= c->near2)
            return 1;
        stop(s);
        return 1;

    case ST_TO_PLAYER:
        d = player_dist2(s);
        if (!route_follow(s) && c->at == p->history_at && d >= c->near2)
            return 1;
        L->looping = 0;
        if (c->at != p->history_at || d >= c->far2) {
            c->state = ST_DECIDE;
            c->timer = 1;
            return 0;
        }
        stop(s);
        c->timer = random_cycles();
        return 1;

    case ST_WAIT:
        if (pm && c->at == p->history_at) {
            float dx = pm->x - m->x, dz = pm->z - m->z;

            if (dx * dx + dz * dz <= 10000.0f)
                return 1;
        }
        c->timer = 1;
        c->state = ST_DECIDE;
        return 1;

    case ST_DRAW:
        if (c->wait) {
            c->wait--;
            return 1;
        }
        set_weapon(s, 1);
        L->anim = ANIM_DRAW;
        m->next_anim = ANIM_STAND;
        pick_target(s);
        c->state = ST_FIGHT_ANIM;
        return 1;

    case ST_FIGHT_ANIM:
        if (motion_frame_or_next(s, s->cur_id))
            c->state = ST_FIGHT;
        return 1;

    case ST_LOOK_ABOUT:
        if (turn_anywhere(s, 2))
            c->state = ST_FIGHT;
        return 1;

    case ST_TURN:
        if (turn_to_mega(s, c->target, 3))
            c->state = ST_FIGHT;
        return 1;

    case ST_FIGHT:
        fight(s);
        return 1;

    case ST_HOLSTER:   /* 0x434ee0 */
        if (L->anim_step) {
            motion_reverse_retry(s, s->cur_id, (uint32_t)L->anim, 0, 1);
            return 1;
        }
        if (m->next_anim != ANIM_NONE) {
            L->anim = m->next_anim;
            m->next_anim = ANIM_NONE;
            return 1;
        }
        c->state = ST_DECIDE;
        set_weapon(s, 0);
        return 1;

    default:
        return 1;
    }

    /* ST_DECIDE */
    switch (c->mode) {
    case CHI_FOLLOWING:
        if (c->at != p->history_at) {
            /* The player has gone on: to the next entry of the history. */
            int32_t next = (c->at + 1) % PLAYER_HISTORY;
            const PlayerHistory *h = &p->history[next];

            if (h->used == 1) {
                /* Through a door or lift the player used. */
                L->looping = 0;
                m->motion = 1;   /* ICB 0x435040 */
                if (chi_interacts(s, (uint32_t)h->floor, "chi") || chi_interacts(s, (uint32_t)h->floor, "interact")) {
                    c->state = ST_THROUGH;
                    return 4;
                }
                /* The original leaves her "interacting"; she would then
                 * run her own script on the object's variables. */
                m->interacting = 0;
                m->interact_target = 0;
                c->mode = CHI_LOST;
                fprintf(stderr, "chi can't follow player via %d\n", h->floor);
                return 1;
            }
            if (!route_make(s, &r, (int32_t)h->x, (int32_t)h->z, !(player_dist2(s) < 160000.0f), 1, 1))
                route_make(s, &r, (int32_t)h->x, (int32_t)h->z, 1, 3, 1);
            c->state = ST_ROUTING;
            return 1;
        }
        if (c->timer == 0) {
            /* Bumble to where the player was a while ago. */
            if (p->crumb_count) {
                int32_t i = msvc_rand() % (int32_t)p->crumb_count;

                if (route_near(s, &r, p->crumb[i][0], p->crumb[i][1], 300, 0, 1)) {
                    c->state = ST_BUMBLE;
                    return 1;
                }
            }
            c->timer = 36;
            return 1;
        }
        c->timer--;
        d = player_dist2(s);
        if (pm && cameras_object_in_view(s, (uint32_t)s->chi_id) && c->far2 > d && pm->y == m->y &&
            (c->fight || (sight_bit(s->sight.sees, s->cur_id, (uint32_t)s->player_id) && armed(pm)))) {
            /* The player is in trouble: to the fight. */
            c->state = ST_DRAW;
            c->wait = c->fight ? 0 : 3;
            c->fight = 0;
            return 1;
        }
        if (c->far2 >= d) {
            c->fight = 0;
            return 1;
        }
        /* Too far: to the player, running if 400 or more away. */
        if (pm && pm->y == m->y && p->moved_before) {
            int run = !(d < 160000.0f);

            if (route_near(s, &r, pm->x, pm->z, 450, run, !run)) {
                c->state = ST_TO_PLAYER;
                return 0;
            }
            if (!r) {
                route_make(s, &r, (int32_t)pm->x, (int32_t)pm->z, run, 3, !run);
                c->fight = 0;
            }
            return 1;
        }
        c->fight = 0;
        return 1;
    case CHI_LOST:
        if (L->floor == player_floor) {
            c->mode = CHI_FOLLOWING;
            c->at = p->history_at;
        }
        break;
    case CHI_STOPPED:
        break;
    default:
        fprintf(stderr, "ilegal chi mode\n");
        return 1;
    }
    L->anim = ANIM_STAND;
    L->anim_step = 0;
    return 1;
}

/* El Dorado's states (session +25004). */
enum {
    ED_ROUTING = 0, ED_THROUGH = 1, ED_STOPPING = 2, ED_DECIDE = 3, ED_BUMBLE = 4, ED_TO_PLAYER = 5
};

#define ED_ANIM_WALK_RIGHT_TO_STAND 3
#define ED_ANIM_STAND               6

static void stop_ed(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    L->anim_step = 0;
    L->anim = ED_ANIM_WALK_RIGHT_TO_STAND;
    L->mega->next_anim = ED_ANIM_STAND;
    s->chi.state = ED_STOPPING;
}

/* ED 0x40d8b0: El Dorado's sidekick. As In Cold Blood's chi, without the
 * fighting; she catches up at once on the player's floor and height,
 * waits where the player is near the next history point, and uses an
 * object's "sidekick" script. */
static int step_ed(Session *s)
{
    Chi *c = &s->chi;
    Player *p = &s->player;
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega, *pm = player_mega(s);
    int32_t r = 0, player_floor = pm ? s->logic[s->player_id].floor : -1;
    float d;

    switch (c->state) {
    case ED_ROUTING:
        if (p->history[c->at].floor == L->floor && L->floor == player_floor) {
            c->at = p->history_at;
            stop_ed(s);
            return 1;
        }
        if (!route_follow(s))
            return 1;
        c->state = ED_DECIDE;
        c->timer = random_cycles();
        c->at = (c->at + 1) % PLAYER_HISTORY;
        L->looping = 0;
        return 1;
    case ED_THROUGH:
        c->state = ED_DECIDE;
        c->at = (c->at + 2) % PLAYER_HISTORY;
        c->timer = 12;
        return 1;
    case ED_STOPPING:
        if (motion_frame_or_next(s, s->cur_id))
            c->state = ED_DECIDE;
        return 1;
    case ED_BUMBLE:
        d = player_dist2(s);
        if (!route_follow(s) && c->at == p->history_at && d >= c->near2 * 0.5)
            return 1;
        c->state = ED_DECIDE;
        c->timer = random_cycles();
        L->looping = 0;
        if (c->at != p->history_at || d >= c->near2)
            return 1;
        stop_ed(s);
        return 1;
    case ED_TO_PLAYER:
        d = player_dist2(s);
        if (!route_follow(s) && c->at == p->history_at && d >= c->near2)
            return 1;
        L->looping = 0;
        if (c->at != p->history_at || d >= c->far2) {
            c->state = ED_DECIDE;
            c->timer = 1;
            return 0;
        }
        stop_ed(s);
        c->timer = random_cycles();
        return 1;
    case ED_DECIDE:
        break;
    default:
        return 1;
    }

    switch (c->mode) {
    case CHI_FOLLOWING:
        if (c->at == p->history_at) {
            if (c->timer) {
                c->timer--;
                d = player_dist2(s);
                if (c->far2 >= d || !pm || pm->y != m->y || !p->moved_before)
                    return 1;
                {
                    int run = !(d < 160000.0f);

                    if (route_near(s, &r, pm->x, pm->z, 450, run, !run)) {
                        c->state = ED_TO_PLAYER;
                        return 0;
                    }
                    if (!r)
                        route_make(s, &r, (int32_t)pm->x, (int32_t)pm->z, run, 3, !run);
                }
                return 1;
            }
            if (p->crumb_count) {
                int32_t i = msvc_rand() % (int32_t)p->crumb_count;

                if (route_near(s, &r, p->crumb[i][0], p->crumb[i][1], 300, 0, 1)) {
                    c->state = ED_BUMBLE;
                    return 1;
                }
            }
            c->timer = 36;
            return 1;
        }
        /* On the player's floor at the player's height: caught up. */
        if (pm && L->floor == player_floor && pm->y == m->y) {
            c->mode = CHI_FOLLOWING;
            c->at = p->history_at;
            return 1;
        }
        {
            int32_t next = (c->at + 1) % PLAYER_HISTORY;
            const PlayerHistory *h = &p->history[next];

            if (h->used == 1) {
                L->looping = 0;
                m->motion = 1;   /* ED 0x43df40 */
                if (chi_interacts(s, (uint32_t)h->floor, "sidekick") ||
                    chi_interacts(s, (uint32_t)h->floor, "interact")) {
                    c->state = ED_THROUGH;
                    return 4;
                }
                m->interacting = 0;
                m->interact_target = 0;
                c->mode = CHI_LOST;
                fprintf(stderr, "chi can't follow player via %d\n", h->floor);
                return 1;
            }
            if (pm) {
                float dx = pm->x - h->x, dz = pm->z - h->z;

                if (dx * dx + dz * dz < 10000.0f) {
                    /* The player is by that point: wait in a stand. */
                    L->anim_step = 0;
                    L->anim = ED_ANIM_STAND;
                    return 1;
                }
            }
            if (!route_make(s, &r, (int32_t)h->x, (int32_t)h->z, !(player_dist2(s) < 160000.0f), 1, 1)) {
                if (r) {
                    c->at = p->history_at;
                    return 1;
                }
                route_make(s, &r, (int32_t)h->x, (int32_t)h->z, 1, 3, 1);
            }
            c->state = ED_ROUTING;
            return 1;
        }
    case CHI_LOST:
        if (L->floor == player_floor) {
            c->mode = CHI_FOLLOWING;
            c->at = p->history_at;
        }
        break;
    case CHI_STOPPED:
        break;
    default:
        fprintf(stderr, "ilegal chi mode\n");
        return 1;
    }
    L->anim = ED_ANIM_STAND;
    L->anim_step = 0;
    return 1;
}

int chi_cycle(Session *s)
{
    int n = 0;
    int (*go)(Session *) = s->game->el_dorado ? step_ed : step;

    if (s->logic[s->cur_id].mega == NULL)
        return SCRIPT_FN_CONTINUE;
    while (!go(s))
        if (++n == 100)
            break;
    return SCRIPT_FN_REPEAT;
}
