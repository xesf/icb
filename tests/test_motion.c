/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Character animation: reading .raj markers, the animation set in an
 * outfit cluster, moving with the ORG marker, a wall met head on and at
 * a shallow angle, and turning on the spot. */
#include "../src/game/session.h"
#include "../src/game/motion.h"
#include "../src/game/raj.h"
#include "../src/core/hash.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b) (fabs((double)(a) - (double)(b)) < 0.001)

static Session s;
static GameState g;
static ObjectLogic logic[1];
static ScriptObject obj[1];
static Mega me;

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xffff), put16(p + 2, v >> 16); }
static void putf(uint8_t *p, float f) { uint32_t v; memcpy(&v, &f, 4); put32(p, v); }

/* A marker: type, then x, y, z (15 bits each) and pan (11 bits). */
static void marker(uint8_t *p, uint8_t type, int32_t x, int32_t y, int32_t z, uint32_t pan)
{
    uint32_t ux = (uint32_t)x & 0x7fff, uy = (uint32_t)y & 0x7fff, uz = (uint32_t)z & 0x7fff;

    p[0] = type;
    p[1] = (uint8_t)(ux >> 7);
    put16(p + 2, (ux & 0x7f) << 9 | uy >> 6);
    put32(p + 4, (uy & 0x3f) << 26 | uz << 11 | (pan & 0x7ff));
}

/* A .raj of n frames; frame f's ORG at (x[f], 100, z[f]) with pan[f].
 * Frame 0 also has an INT0 marker at (x[0] + 7, 150, z[0] - 40). */
static uint32_t make_raj(uint8_t *b, uint32_t n, const int32_t *x, const int32_t *z, const uint32_t *pan)
{
    uint32_t at = 10 + 2 * n, f;

    at = (at + 3) & ~3u;
    memcpy(b, "Peas", 4);
    put32(b + 4, RAJ_SCHEMA);
    b[8] = (uint8_t)n;
    b[9] = 1;
    for (f = 0; f < n; f++) {
        uint32_t markers = f == 0 ? 2 : 1;

        put16(b + 10 + 2 * f, at);
        memset(b + at, 0, 8);
        b[at + 4] = (uint8_t)markers;
        marker(b + at + 8, RAJ_MARKER_ORG, x[f], 100, z[f], pan[f]);
        if (f == 0)
            marker(b + at + 16, RAJ_MARKER_INT0, x[0] + 7, 150, z[0] - 40, 77);
        at += 8 + 8 * markers;
    }
    return at;
}

static uint8_t outfit[4096];
static uint32_t outfit_size;

/* An outfit cluster with "unarmed\<name>.raj" and an empty .rab for
 * each animation. */
static void add_file(uint32_t *n, uint32_t *data_at, const char *name, const uint8_t *data, uint32_t size)
{
    uint8_t *e = outfit + CLU_FIXED_SIZE + CLU_ENTRY_SIZE * *n;

    put32(e, 0);
    put32(e + 4, size);
    put32(e + 8, *data_at);
    put32(e + 12, hash_string(name));
    memcpy(outfit + *data_at, data, size);
    *data_at += (size + 3) & ~3u;
    (*n)++;
}

static uint8_t routing[0x3C + 16 + 60];
static uint8_t barrier[68];

/* A wall from (-100, 25) to (100, 25), facing -z: pan 0.25. */
static void make_world(void)
{
    uint8_t *slice = routing + 0x3C + 16, *box = slice + 16;

    putf(barrier, -100), putf(barrier + 4, 25), putf(barrier + 8, 100), putf(barrier + 12, 25);
    putf(barrier + 16, -50), putf(barrier + 20, 200);
    put32(barrier + 24, 0);
    putf(barrier + 28, 0.25f);   /* pan */
    putf(barrier + 32, -25);     /* c: nx x + nz z = c */
    putf(barrier + 36, -100);    /* along the wall (x here) from -100 */
    putf(barrier + 40, -100);    /* to 100, negated */
    putf(barrier + 44, 0);       /* nx */
    putf(barrier + 48, -1);      /* nz */
    s.barriers.data = barrier;
    s.barriers.count = s.barriers.data_count = 1;

    /* pxwgrouting: one slice, one box around the origin with the wall. */
    put32(routing + 0x34, 1);
    put32(routing + 0x3C + 4, 0x3C + 16);
    put32(routing + 0x3C + 8, 60);
    put32(routing + 0x3C + 12, 0x1234);
    putf(slice, -50), putf(slice + 4, 1000);
    put32(slice + 8, 1);
    put32(slice + 12, 16);
    putf(box, -500), putf(box + 4, -500), putf(box + 8, 500), putf(box + 12, 500);
    put32(box + 16, 1);
    put32(box + 20, 40);
    put32(box + 24, 0);
    put32(box + 32, 0);
    put32(box + 40, 0);   /* barrier 0 */
    CHECK(linked_parse(&s.barriers.route, routing, sizeof(routing)) == LINKED_OK);
    s.barriers.slice_count = 1;
    s.barriers.slice_bottom[0] = -50;
    s.barriers.slice_top[0] = 1000;
}

int main(void)
{
    static const int32_t wx[3] = { 0, 0, 0 }, wz[3] = { 0, 10, 20 };
    static const uint32_t wpan[3] = { 0, 0, 0 };
    static const int32_t tx[9] = { 0 }, tz[9] = { 0 };
    static uint32_t tpan[9];
    uint8_t walk[256], turn[256];
    uint32_t walk_size, turn_size, n = 0, data_at = 1024, i;
    static const uint8_t empty[4];
    char c[8], o[8];
    VoxOutfit *f;
    float ix, iz;
    RajMarker m;
    static uint32_t prop_state[1];

    /* The .raj files: a walk 10 forward a frame, a turn of -64/2048 of a
     * turn a frame. */
    walk_size = make_raj(walk, 3, wx, wz, wpan);
    for (i = 0; i < 9; i++)
        tpan[i] = (2048 - 64 * i) & 0x7ff;
    turn_size = make_raj(turn, 9, tx, tz, tpan);
    CHECK(raj_frames(walk, walk_size) == 3);
    CHECK(raj_frames(walk, 12) == 0);
    /* A foot comes down on frame 1: byte +5 or +6. */
    CHECK(!raj_foot(walk, 1, 0) && !raj_foot(walk, 1, 1));
    walk[(walk[12] | walk[13] << 8) + 6] = 21;
    CHECK(!raj_foot(walk, 1, 0) && raj_foot(walk, 1, 1) && !raj_foot(walk, 0, 1));
    m = raj_marker(walk, 0, 1);
    CHECK(m.type == RAJ_MARKER_INT0 && m.x == 7 && m.y == 150 && m.z == -40 && m.pan == 77);
    m = raj_marker(walk, 2, 0);
    CHECK(m.type == RAJ_MARKER_ORG && m.x == 0 && m.y == 100 && m.z == 20);
    CHECK(raj_interact_offset(walk, 3, &ix, &iz) && ix == 7.0f && iz == -40.0f);
    CHECK(NEAR(raj_org_pan(turn, 1), (2048 - 64) / 2048.0));

    /* The outfit cluster, as read from c/<character>/<outfit>.oft. */
    memcpy(outfit, "CLU", 4);
    put32(outfit + 4, CLU_SCHEMA);
    put32(outfit + 8, 1024);
    add_file(&n, &data_at, "unarmed\\walk.raj", walk, walk_size);
    add_file(&n, &data_at, "unarmed\\walk.rab", empty, 4);
    add_file(&n, &data_at, "unarmed\\turn_on_the_spot_cw.raj", turn, turn_size);
    add_file(&n, &data_at, "unarmed\\turn_on_the_spot_cw.rab", empty, 4);
    put32(outfit + 12, n);
    outfit_size = data_at;
    f = &s.outfits.outfit[s.outfits.count++];
    hash_name("tester", c);
    hash_name("suit", o);
    snprintf(f->path, sizeof(f->path), "r/c/%s/%s.oft", c, o);
    f->data = outfit;
    f->size = outfit_size;
    CHECK(clu_parse(&f->clu, outfit, outfit_size) == CLU_OK);

    s.game = &g;
    s.count = 1;
    s.logic = logic;
    s.obj = obj;
    s.prop_state = prop_state;
    logic[0].mega = &me;
    logic[0].image_type = 1;
    me.anim_speed = 1;
    me.next_anim = anim_slots(0)->none;
    vox_init(&me.vox, 0, &s.outfits, "r", "tester", "suit", 0);
    CHECK(me.vox.file == f);
    CHECK(vox_has(&me.vox, 0) && !vox_has(&me.vox, (uint32_t)anim_slots(0)->stand));
    CHECK(strcmp(me.vox.name[0], "unarmed\\walk.raj") == 0);
    make_world();

    /* Walking: 10 forward along the pan; pan 0 is +z, 0.25 is +x. The
     * first move finds the routing box and its wall. */
    logic[0].anim = 0;
    CHECK(motion_frame(&s, 0, 0, 0, 1) == MOTION_OK);
    CHECK(NEAR(me.x, 0) && NEAR(me.z, 10) && logic[0].anim_step == 1);
    CHECK(me.route.parent != NULL && me.route.count == 1 && me.route.ids[0] == 0);
    logic[0].anim_step = 0;
    logic[0].pan = 0.25f;
    me.z = -300;
    CHECK(motion_frame(&s, 0, 0, 0, 1) == MOTION_OK);
    CHECK(NEAR(me.x, 10) && fabs(me.z + 300) < 0.0001);

    /* Head on into the wall: blocked; the frame still moves on. */
    me.x = 0, me.z = 0;
    logic[0].pan = 0;
    logic[0].anim_step = 0;
    CHECK(motion_frame(&s, 0, 0, 0, 1) == MOTION_BLOCKED);
    CHECK(NEAR(me.z, 0) && logic[0].anim_step == 1);
    logic[0].anim_step = 0;
    CHECK(motion_frame_retry(&s, 0, 0, 0, 1) == 0);

    /* At a shallow angle (0.2 against the wall's 0.25): turned along the
     * wall, a sixtieth of a turn past it, and pushed 15 away from it. */
    logic[0].pan = 0.2f;
    logic[0].anim_step = 0;
    me.z = 10;
    CHECK(motion_frame(&s, 0, 0, 0, 1) == MOTION_BUMPED);
    CHECK(NEAR(logic[0].pan, 0.25f + 0.016666668f));
    CHECK(NEAR(me.x, 0) && NEAR(me.z, -5));
    CHECK(s.bump && NEAR(s.bump_push, 0.5f));

    /* Turning: already facing (within 0.1) does nothing. */
    me.x = 0, me.z = 0;
    logic[0].pan = 0;
    CHECK(motion_face(&s, 0, 5, 100) == 0);
    /* A fifth of a turn the other way: the animation runs forwards and
     * takes 1/32 of a turn a frame, the last frame what is left. */
    CHECK(motion_face(&s, 0, -(float)sin(0.2 * 6.2831853), (float)cos(0.2 * 6.2831853)) == 1);
    CHECK(me.turn_up == 0 && NEAR(me.turn_left, 0.2) && NEAR(me.face_pan, -0.2));
    motion_turn(&s, 0, (uint32_t)anim_slots(0)->turn, 1);
    CHECK(NEAR(logic[0].pan, -1.0 / 32) && logic[0].anim_step == 1 && logic[0].anim == anim_slots(0)->turn);
    for (i = 0; i < 20 && me.turn_left != 0.0f; i++)
        motion_turn(&s, 0, (uint32_t)anim_slots(0)->turn, 1);
    CHECK(i == 6 && NEAR(logic[0].pan, -0.2) && me.turn_left == 0.0f);

    /* The player: forward starts it walking (at once, this outfit has no
     * stand_to_walk), 10 a cycle and turning left 0.02; at the wall it
     * stops, and forward does nothing until let go. */
    s.player_id = 0;
    me.x = 0, me.z = -300;
    logic[0].pan = 0;
    logic[0].anim_step = 0;
    g.controls[PCTRL_UP] = 1;
    CHECK(player_gateway_icb(&s) == SCRIPT_FN_REPEAT && s.player.state == PLAYER_WALKING);
    player_gateway_icb(&s);
    CHECK(NEAR(me.z, -290));
    g.controls[PCTRL_LEFT] = 1;
    player_gateway_icb(&s);
    CHECK(NEAR(logic[0].pan, 0.02));
    g.controls[PCTRL_LEFT] = 0;
    logic[0].pan = 0;
    me.x = 0;
    for (i = 0; i < 60 && s.player.state == PLAYER_WALKING; i++)
        player_gateway_icb(&s);
    CHECK(i < 60 && s.player.state == PLAYER_STOOD && me.z < 25 && me.z > -10 && s.player.latch_forward);
    player_gateway_icb(&s);
    CHECK(s.player.state == PLAYER_STOOD);
    g.controls[PCTRL_UP] = 0;
    player_gateway_icb(&s);
    CHECK(!s.player.latch_forward);

    clu_free(&f->clu);
    if (failures == 0)
        printf("motion: all tests passed\n");
    return failures != 0;
}
