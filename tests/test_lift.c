/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Lifts: the player at a lift by radius or by its platform, the press
 * that sends the lift, and characters on a lift's list. */
#include "../src/game/session.h"
#include "../src/core/hash.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static Session s;
static GameState g;
static ObjectLogic logic[3];
static uint8_t features[0x3C + 16 + 24];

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

int main(void)
{
    static const char *const names[3] = { "player", "lift", "guard" };
    static const uint8_t running[3] = { 1, 1, 1 };
    Mega *me = &s.megas[0], *guard = &s.megas[1];
    ObjectLogic *lift = &logic[1];
    int32_t r;

    /* A feature "lift_point" at (1000, 0, 1000). */
    put32(features + 0x34, 1);
    put32(features + 0x3C + 4, 0x3C + 16);
    put32(features + 0x3C + 8, 24);
    put32(features + 0x3C + 12, hash_string("lift_point"));
    putf(features + 0x3C + 16, 1000.0f);
    putf(features + 0x3C + 24, 1000.0f);
    CHECK(linked_parse(&s.features, features, sizeof(features)) == LINKED_OK);

    s.game = &g;
    s.count = 3;
    s.logic = logic;
    events_init(&g.events, 3, names, running);
    events_register(&g.events, 0, "lift_ascend");
    s.player_id = 0;
    logic[0].mega = me;
    logic[2].mega = guard;
    me->x = 1030.0f, me->z = 1000.0f;
    s.cur_id = 1;
    s.lifts.warned_register = s.lifts.warned_list = 1;   /* they name the lift */

    /* Not before the player has run a frame. */
    CHECK(lift_player(&s, "lift_point", 50, 1) == 0 && !s.player.at_lift);
    s.player.moved_before = 1;
    /* Within the radius: at the lift; nothing pressed. */
    CHECK(lift_player(&s, "lift_point", 50, 1) == 0 && s.player.at_lift);
    s.player.at_lift = 0;
    CHECK(lift_player(&s, "lift_point", 20, 1) == 0 && !s.player.at_lift);
    /* Too far up. */
    me->y = 200.0f;
    CHECK(lift_player(&s, "lift_point", 50, 1) == 0 && !s.player.at_lift);
    me->y = 0.0f;
    /* Pressing interact, standing: the lift goes, once per press. */
    s.player.buttons = PLAYER_BUTTON_INTERACT;
    CHECK(lift_player(&s, "lift_point", 50, 1) == 1 && s.player.latch_interact);
    CHECK(events_check_waiting(&g.events, 0, "lift_ascend"));
    CHECK(lift_player(&s, "lift_point", 50, 1) == 0);
    s.player.latch_interact = 0;
    s.player.buttons = 0;

    /* A registered platform replaces the radius. */
    lift_register(&s, 900, 900, 1010, 1100);
    CHECK(s.lifts.count == 1 && s.lifts.platform[0].id == 1 && s.lifts.platform[0].x2 == 1010.0f);
    s.player.at_lift = 0;
    CHECK(lift_player(&s, "lift_point", 50, 1) == 0 && !s.player.at_lift);   /* x 1030: off it */
    me->x = 1000.0f;
    CHECK(lift_player(&s, "lift_point", 50, 1) == 0 && s.player.at_lift);

    /* The lift's list: the guard, then the player. */
    LOGIC_AREA(lift, 32) = 2;
    LOGIC_AREA(lift, 36) = 2;
    LOGIC_AREA(lift, 40) = 0;
    guard->x = 1000.0f, guard->z = 1040.0f;
    CHECK(lift_list(&s, "lift_point", 50, 1) == 1);
    /* On the platform: the guard is found. */
    r = 0;
    CHECK(lift_list_on(&s, "lift_point", 50, 0, 10, &r) == SCRIPT_FN_CONTINUE && r == 1 && LOGIC_AREA(lift, 76) == 2);
    /* Guard off it; the player on it but not pressing, and within the
     * near distance: the script waits. */
    guard->z = 5000.0f;
    r = 0;
    CHECK(lift_list_on(&s, "lift_point", 50, 0, 10, &r) == SCRIPT_FN_REPEAT && r == 0);
    /* Not that near: nobody, 999. */
    me->z = 1050.0f;
    CHECK(lift_list_on(&s, "lift_point", 50, 0, 10, &r) == SCRIPT_FN_CONTINUE && LOGIC_AREA(lift, 76) == 999);

    if (failures == 0)
        printf("lift: all passed\n");
    return failures != 0;
}
