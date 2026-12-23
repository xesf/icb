/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Script functions called through the opcode table: standing on a prop
 * that moves, ladders for characters, holding a door, the player's target
 * and controls, going up to someone and following. */
#include "../src/core/hash.h"
#include "../src/game/opcodes.h"
#include "../src/game/player_moves.h"
#include "../src/game/session.h"
#include "../src/script/opnames.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b) (fabs((double)(a) - (double)(b)) < 0.01)
#define COUNT 3

static Session s;
static GameState g;
static ObjectLogic logic[COUNT];
static ScriptObject obj[COUNT];
static Mega guard, player;
static ScriptFn table[ICB_OPCODE_COUNT];
static uint8_t objects[1024], anims[1024];
static uint8_t objdata[COUNT][64];
static int32_t G, P, D;

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xffff), put16(p + 2, v >> 16); }

/* A linked file of n items, the i-th with this name's hash. */
static void make_file(uint8_t *f, uint32_t size, const char *const *names, const uint8_t *item, uint32_t item_size)
{
    uint32_t h[COUNT], t, data = 0x3C + COUNT * 16;
    int i, j;

    for (i = 0; i < COUNT; i++)
        h[i] = hash_string(names[i]);
    for (i = 0; i < COUNT; i++)   /* the table is in hash order */
        for (j = i + 1; j < COUNT; j++)
            if (h[j] < h[i])
                t = h[i], h[i] = h[j], h[j] = t;
    put32(f + 0x34, COUNT);
    for (i = 0; i < COUNT; i++) {
        put32(f + 0x3C + 16 * i + 4, data);
        put32(f + 0x3C + 16 * i + 8, item_size);
        put32(f + 0x3C + 16 * i + 12, h[i]);
    }
    if (item && data + item_size <= size)
        memcpy(f + data, item, item_size);
}

/* Calls a function as object `id`. */
static int call(const char *name, int32_t id, ScriptValue *r, ScriptValue a, ScriptValue b, ScriptValue c, ScriptValue d)
{
    const char *const *names = g.el_dorado ? ed_opnames : icb_opnames;
    int i, n = g.el_dorado ? ED_OPCODE_COUNT : ICB_OPCODE_COUNT;
    ScriptValue p[6] = { a, b, c, d, 0, 0 };

    s.cur_id = (uint32_t)id;
    for (i = 0; i < n; i++)
        if (strcmp(names[i], name) == 0)
            return table[i](&s, r, p);
    printf("no function %s\n", name);
    failures++;
    return -1;
}

static void setup(void)
{
    static const char *const names[COUNT] = { "guard", "player", "lift" };
    /* One animation, "up", of 3 frames, at heights 100, 150, -20. */
    static const uint8_t item[] = { 1, 0, 4, 0, /* +4 */ 16, 0, 0, 0, 20, 0, 3, 0, 0, 1, 2, 0, /* +16 */ 'u', 'p', 0, 0,
                                    /* +20 */ 100, 0, 150, 0, 0xec, 0xff, 0, 0 };
    int i;

    make_file(objects, sizeof(objects), names, NULL, 4);
    make_file(anims, sizeof(anims), names, item, sizeof(item));
    CHECK(linked_parse(&s.objects, objects, sizeof(objects)) == LINKED_OK);
    CHECK(linked_parse(&s.prop_anims, anims, sizeof(anims)) == LINKED_OK);
    G = linked_find_hash(&s.objects, hash_string("guard"));
    P = linked_find_hash(&s.objects, hash_string("player"));
    D = linked_find_hash(&s.objects, hash_string("lift"));
    for (i = 0; i < COUNT; i++) {
        const char *n = i == G ? "guard" : i == P ? "player" : "lift";

        obj[i].data = objdata[i];
        obj[i].size = sizeof(objdata[i]);
        put32(objdata[i] + 20, 32);   /* its name */
        strcpy((char *)objdata[i] + 32, n);
    }
    s.game = &g;
    s.count = COUNT;
    s.logic = logic;
    s.obj = obj;
    s.player_id = P;
    s.player_live = 1;
    logic[G].mega = &guard;
    logic[P].mega = &player;
    logic[G].image_type = logic[P].image_type = 1;
    opcodes_build(table, icb_opnames, ICB_OPCODE_COUNT);
}

static void heights(void)
{
    ScriptValue r = 0;
    ScriptValue lift = (ScriptValue)"lift", up = (ScriptValue)"up";

    CHECK(strcmp(object_name(&obj[D]), "lift") == 0);
    CHECK(call("fn_inherit_prop_anim_height", G, &r, lift, up, 0, 0) == SCRIPT_FN_REPEAT);
    CHECK(guard.y == 100.0f && logic[G].speech_state == 1);
    CHECK(call("fn_inherit_prop_anim_height", G, &r, lift, up, 0, 0) == SCRIPT_FN_REPEAT && guard.y == 150.0f);
    CHECK(call("fn_inherit_prop_anim_height", G, &r, lift, up, 0, 0) == SCRIPT_FN_REPEAT && guard.y == -20.0f);
    CHECK(call("fn_inherit_prop_anim_height", G, &r, lift, up, 0, 0) == SCRIPT_FN_CONTINUE);
    CHECK(logic[G].speech_state == 0 && logic[G].looping == 0);
    CHECK(call("fn_inherit_prop_anim_height_id", G, &r, D, up, 0, 0) == SCRIPT_FN_REPEAT && guard.y == 100.0f);
    logic[G].looping = 0;
    CHECK(call("fn_inherit_prop_anim_height", G, &r, lift, (ScriptValue)"down", 0, 0) == SCRIPT_FN_PAUSE);
}

static void objects_used(void)
{
    ScriptValue r = 0;
    ScriptValue lift = (ScriptValue)"lift";

    CHECK(call("fn_set_interacting", G, &r, lift, 0, 0, 0) == SCRIPT_FN_CONTINUE);
    CHECK(guard.interact_target == (uint32_t)D && guard.interacting);
    /* A ladder at (10, 20) that faces along x: the character stands on
     * the other side of the pan. */
    s.stairs.count = 1;
    s.stairs.s[0].owner = (uint8_t)D;
    s.stairs.s[0].pan = 0.25f;
    s.stairs.s[0].x = 10.0f;
    s.stairs.s[0].z = 20.0f;
    call("fn_snap_to_ladder_top", G, &r, 0, 0, 0, 0);
    CHECK(NEAR(guard.x, 10 - 85) && NEAR(guard.z, 20));
    call("fn_snap_to_ladder_foot", G, &r, 0, 0, 0, 0);
    CHECK(NEAR(guard.x, 10 - 40) && NEAR(guard.z, 20));
    logic[G].pan = 0.25f;
    call("fn_turn_round", G, &r, 0, 0, 0, 0);
    CHECK(logic[G].pan == 0.75f);
    CHECK(call("fn_clear_interacting", G, &r, 0, 0, 0, 0) == SCRIPT_FN_PAUSE && !guard.interacting);

    call("fn_hold_auto_door", G, &r, lift, 1, 0, 0);
    CHECK(LOGIC_AREA(&logic[D], 56) == 1);

    /* Told to use it, it runs that object's script; there is none here. */
    CHECK(call("fn_mega_generic_interact", G, &r, lift, 0, 0, 0) == SCRIPT_FN_PAUSE);

    guard.floor_y_set = 1;
    call("fn_unlock_y", G, &r, 0, 0, 0, 0);
    CHECK(!guard.floor_y_set);
}

static void the_player(void)
{
    ScriptValue r = 0;

    s.player.target = D;
    s.player.has_target = 1;
    call("fn_is_object_interact_object", G, &r, (ScriptValue)"lift", 0, 0, 0);
    CHECK(r == 1);
    call("fn_is_object_interact_object", G, &r, (ScriptValue)"guard", 0, 0, 0);
    CHECK(r == 0);
    call("fn_player_has_target", G, &r, 0, 0, 0, 0);
    CHECK(r == 1);
    call("fn_is_player_id", G, &r, P, 0, 0, 0);
    CHECK(r == 1);
    call("fn_is_player_id", G, &r, G, 0, 0, 0);
    CHECK(r == 0);
    s.player.state = PLAYER_RUNNING;
    call("fn_is_player_running", G, &r, 0, 0, 0, 0);
    CHECK(r == 1);

    CHECK(call("fn_wait_for_control", P, &r, 1, 0, 0, 0) == SCRIPT_FN_REPEAT);
    g.controls[PCTRL_ATTACK] = 1;
    CHECK(call("fn_wait_for_control", P, &r, 1, 0, 0, 0) == SCRIPT_FN_CONTINUE);
    g.controls[PCTRL_ATTACK] = 0;

    s.player.moved_before = 0;
    CHECK(call("fn_wait_for_player", G, &r, 0, 0, 0, 0) == SCRIPT_FN_REPEAT);
    s.player.moved_before = 1;
    CHECK(call("fn_wait_for_player", G, &r, 0, 0, 0, 0) == SCRIPT_FN_CONTINUE);

    s.player.latch_interact = 1;
    logic[P].anim_step = 5;
    call("fn_reset_player", G, &r, 0, 0, 0, 0);
    CHECK(s.player.state == PLAYER_STOOD && !s.player.latch_interact && logic[P].anim_step == 0);
}

static void following(void)
{
    ScriptValue r = 0;

    guard.x = guard.z = 0.0f;
    player.x = 100.0f;
    player.z = 0.0f;
    logic[G].looping = 0;
    /* Close enough already. */
    CHECK(call("fn_route_near", G, &r, (ScriptValue)"player", 0, 0, 150) == SCRIPT_FN_CONTINUE && r == 1);
    CHECK(logic[G].looping == 0);
    r = 5;
    CHECK(call("fn_spectre_route_to_mega", G, &r, (ScriptValue)"player", 0, 0, 150) == SCRIPT_FN_CONTINUE && r == 0);
    /* Another character made a route in this cycle: wait. */
    s.route_made = 1;
    CHECK(call("fn_route_near", G, &r, (ScriptValue)"player", 0, 0, 50) == SCRIPT_FN_REPEAT);
    CHECK(logic[G].looping == 1);
    /* Nobody of that name. */
    CHECK(call("fn_route_near", G, &r, (ScriptValue)"nobody", 0, 0, 50) == SCRIPT_FN_CONTINUE);
    logic[G].looping = 0;

    logic[G].status = OBJ_STATUS_RUNNING;
    s.prop_state = (uint32_t[COUNT]){ 3, 3, 3 };
    call("fn_kill_object", P, &r, (ScriptValue)"guard", 0, 0, 0);
    CHECK(logic[G].status == OBJ_STATUS_HELD && s.prop_state[G] == 0 && s.prop_state[P] == 3);
}

/* A talker of El Dorado gestures while it listens, and stops when told. */
static void gestures(void)
{
    ScriptValue r = 0;
    int i;

    g.el_dorado = 1;
    opcodes_build(table, ed_opnames, ED_OPCODE_COUNT);
    logic[G].status = OBJ_STATUS_RUNNING;
    logic[G].conversation = 0;
    call("fn_speak_start_gestures", P, &r, (ScriptValue)"guard", 0, 0, 0);
    CHECK(guard.idle && guard.idle_step == 0);
    s.cur_id = (uint32_t)G;
    CHECK(speech_converse(&s) == SCRIPT_FN_REPEAT);
    CHECK(guard.idle_step == 1 && guard.idle_wait >= 12 && guard.idle_wait < 72);
    for (i = guard.idle_wait; i > 0; i--)
        speech_converse(&s);
    CHECK(guard.idle_wait == 0);
    /* Standing: it can stop at once. */
    CHECK(call("fn_speak_stop_gestures", P, &r, (ScriptValue)"guard", 0, 0, 0) == SCRIPT_FN_CONTINUE && !guard.idle);
    /* In a gesture: it must finish, without waiting any longer. */
    guard.idle = 1;
    guard.idle_step = 3;
    guard.idle_wait = 40;
    CHECK(call("fn_speak_stop_gestures", P, &r, (ScriptValue)"guard", 0, 0, 0) == SCRIPT_FN_REPEAT);
    CHECK(guard.idle && guard.idle_wait == 0);
    CHECK(call("fn_speak_set_mood", P, &r, (ScriptValue)"guard", (ScriptValue)"angry", 0, 0) == SCRIPT_FN_REPEAT);
    guard.idle_step = 1;
    CHECK(call("fn_speak_set_mood", P, &r, (ScriptValue)"guard", (ScriptValue)"angry", 0, 0) == SCRIPT_FN_CONTINUE);
    CHECK(guard.mood == 5 && guard.idle_step == 0);

    call("fn_set_held_object", G, &r, (ScriptValue)"creeper", 0, 0, 0);
    CHECK(strcmp(guard.held_set, "creeper") == 0);
    call("fn_reset_held_object", G, &r, 0, 0, 0, 0);
    CHECK(guard.held_set[0] == '\0');
}

/* What playing El Dorado's first mission found (walks/ed_m01_spain.walk). */
static void el_dorados_town(void)
{
    ScriptValue r = 0;

    g.el_dorado = 1;
    opcodes_build(table, ed_opnames, ED_OPCODE_COUNT);
    /* A change of player: both choose their logic again. */
    logic[G].context_request = logic[P].context_request = 0;
    s.player.latch_interact = 1;
    s.player_id = P;
    call("fn_set_as_player", P, &r, (ScriptValue)"guard", 0, 0, 0);
    CHECK(s.player_id == G && logic[G].context_request && logic[P].context_request);
    CHECK(s.player.latch_interact == 0 && s.player.state == PLAYER_STOOD);
    s.player_id = P;
    /* Who creeps is seen to be crouching. */
    guard.vox.ed = 1;
    guard.weapon = 1;
    call("fn_is_an_object_crouching", P, &r, (ScriptValue)"guard", 0, 0, 0);
    CHECK(r == 1);
    guard.weapon = 0;
    call("fn_is_an_object_crouching", P, &r, (ScriptValue)"guard", 0, 0, 0);
    CHECK(r == 0);
    /* Another session, without a door to arrive by. */
    CHECK(call("fn_change_session", P, &r, (ScriptValue)"Docks", 0, 0, 0) == SCRIPT_FN_PAUSE);
    CHECK(g.change_session && strcmp(g.next_session, "docks") == 0 && !g.arrived);
    g.change_session = 0;
    /* A conveyor is stopped by the corner it starts at. */
    s.conveyor[0].used = 1, s.conveyor[0].x0 = 1844, s.conveyor[0].y = 240, s.conveyor[0].z0 = 2646;
    call("fn_stop_conveyor", P, &r, 1844, 240, 0, 0);
    CHECK(s.conveyor[0].used);
    call("fn_stop_conveyor", P, &r, 1844, 2646, 0, 0);
    CHECK(!s.conveyor[0].used);
}

int main(void)
{
    setup();
    heights();
    objects_used();
    the_player();
    following();
    gestures();
    el_dorados_town();
    return failures != 0;
}
