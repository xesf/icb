/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The player standing: what it would interact with, who hears its feet,
 * and the floor history. */
#include "../src/game/session.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static Session s;
static GameState g;
static ObjectLogic logic[4];
static uint8_t floors[0x3C + 2 * 16 + 2 * 20];

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}

static void putf(uint8_t *p, float f)
{
    uint32_t u;

    memcpy(&u, &f, 4);
    put32(p, u);
}

/* Two floors at height 0: x -1000..0 and 0..1000, z -1000..1000. */
static void make_floors(void)
{
    int i;

    put32(floors, FLOORS_VERSION);
    put32(floors + 0x34, 2);
    for (i = 0; i < 2; i++) {
        uint8_t *e = floors + 0x3C + 16 * i, *f = floors + 0x3C + 32 + 20 * i;

        put32(e + 4, (uint32_t)(f - floors));
        put32(e + 8, 20);
        put32(e + 12, (uint32_t)i);
        putf(f + 4, i ? 0.0f : -1000.0f);
        putf(f + 8, -1000.0f);
        putf(f + 12, i ? 1000.0f : 0.0f);
        putf(f + 16, 1000.0f);
    }
}

static void sees(uint32_t watcher, uint32_t object, int on)
{
    uint8_t *b = &s.sight.sees[watcher * SIGHT_ROW + object / 8];

    *b = (uint8_t)(on ? *b | 1 << (object % 8) : *b & ~(1 << (object % 8)));
}

int main(void)
{
    Player *p = &s.player;
    Mega *me = &s.megas[0], *guard = &s.megas[1], *guard2 = &s.megas[2];
    int i;

    make_floors();
    s.game = &g;
    s.count = 4;
    s.logic = logic;
    {
        /* Records with no name, script or variable. */
        static ScriptObject obj[sizeof(logic) / sizeof(logic[0])];
        static uint8_t record[64];
        uint32_t k;

        for (k = 0; k < sizeof(obj) / sizeof(obj[0]); k++) {
            obj[k].data = record;
            obj[k].size = sizeof(record);
        }
        s.obj = obj;
    }
    CHECK(floors_init(&s.floors, floors, sizeof(floors)) == 0 && s.floors.count == 2);
    s.cameras.current = 0;
    s.cameras.of_floor[0] = s.cameras.of_floor[1] = 0;
    s.player_id = 0;
    s.cur_id = 0;
    player_reset(p);
    /* 0: the player at x -100, facing +z (pan 0); 1: a prop; 2 and 3:
     * characters. */
    logic[0].image_type = logic[2].image_type = logic[3].image_type = 1;
    logic[0].mega = me;
    logic[2].mega = guard;
    logic[3].mega = guard2;
    me->x = -100.0f;
    me->visible = guard->visible = guard2->visible = 1;
    guard->x = 5000.0f;    /* far away until needed */
    guard2->x = 6000.0f;
    s.mega_list[0] = 0, s.mega_list[1] = 2, s.mega_list[2] = 3;
    s.mega_list_count = 3;
    for (i = 0; i < 4; i++)
        logic[i].floor = 0;

    /* A prop 300 ahead, facing the way we face: the target. Behind us:
     * not. */
    logic[1].interact = 1;
    logic[1].interact_dist2 = 250000.0f;   /* as the session sets it */
    logic[1].prop_x = -100.0f, logic[1].prop_y = 50.0f, logic[1].prop_z = 300.0f;
    player_find_target(&s);
    CHECK(p->has_target && p->target == 1 && p->target_dist == 90000.0f);
    logic[1].prop_z = -300.0f;
    player_find_target(&s);
    CHECK(!p->has_target);

    /* fn_three_sixty_interact: any side, but we must face it. */
    logic[1].interact_flags = 2;
    logic[1].prop_x = 200.0f, logic[1].prop_z = 0.0f;   /* to our right: a quarter turn */
    player_find_target(&s);
    CHECK(!p->has_target);
    logic[0].pan = 0.25f;
    player_find_target(&s);
    CHECK(p->has_target && p->target == 1);

    /* A character we see in the camera's view, nearer than the prop. */
    guard->x = -100.0f, guard->z = 100.0f;
    logic[2].interact = 1;
    player_find_target(&s);
    CHECK(p->has_target && p->target == 1);   /* not seen yet */
    sees(0, 2, 1);
    player_find_target(&s);
    CHECK(p->has_target && p->target == 2);

    /* Armed: props do not count, and an evil character comes first. */
    me->weapon = 1;
    guard2->x = 400.0f, guard2->evil = 1;
    logic[3].interact = 1;
    sees(0, 3, 1);
    player_find_target(&s);
    CHECK(p->has_target && p->target == 3);
    me->weapon = 0;

    /* Feet: the guard 100 away does not hear us standing; within 70 it
     * does, unless it sees us. */
    sees(0, 2, 0);
    player_footsteps(&s, 0, 0);
    CHECK(!player_feet_heard(&s, 2));
    guard->z = 60.0f;
    sees(2, 0, 1);
    player_footsteps(&s, 0, 0);
    CHECK(!player_feet_heard(&s, 2) && !logic[2].context_request);
    sees(2, 0, 0);
    player_footsteps(&s, 0, 0);
    CHECK(player_feet_heard(&s, 2) && logic[2].context_request);
    /* Running carries 400, walking 200 after 8 steps. */
    guard->z = 300.0f;
    p->feet[1] = 0;
    player_footsteps(&s, 2, 0);
    CHECK(!player_feet_heard(&s, 2));
    player_footsteps(&s, 1, 0);
    CHECK(player_feet_heard(&s, 2));
    player_footsteps(&s, 1, 0);
    guard->z = 500.0f;
    player_footsteps(&s, 1, 0);
    CHECK(!player_feet_heard(&s, 2));

    /* History: primed on floor 0; stepping onto floor 1 adds it, and
     * floor 0 remembers where we left it. Not in the first frame. */
    me->x = -100.0f, me->z = 10.0f;
    player_prime_history(&s);
    CHECK(p->last_floor == 0 && logic[0].floor == 0 && p->crumb_timer == 12);
    player_new_frame(p);
    CHECK(player_logic(&s) == SCRIPT_FN_REPEAT && p->moved && logic[0].anim == 4);
    me->x = 100.0f;
    player_new_frame(p);
    player_logic(&s);
    CHECK(logic[0].floor == 1 && p->last_floor == 1 && p->history[p->history_at].floor == 1);
    CHECK(p->history_at == 1 && p->floor_exit[0][0] == -100.0f && p->floor_exit[0][1] == 10.0f);
    CHECK(p->crumb_last[0] == 100.0f && p->crumb_timer == 12);

    if (failures == 0)
        printf("player: all passed\n");
    return failures != 0;
}
