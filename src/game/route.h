/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * route.h
 *
 * Characters walking or running to a point: the route builder, which
 * finds a way round the barriers (the original's _prim_route_builder,
 * kept in the session at +12), and a character's route (its _mega at
 * +928), followed one animation frame a cycle. See docs/engine/route.md.
 */
#ifndef ICB_GAME_ROUTE_H
#define ICB_GAME_ROUTE_H

#include <stdint.h>

struct Session;

#define ROUTE_POINTS 16     /* points of a character's route ("route too big") */
#define ROUTE_NODES  255    /* line ends, the start and the end, in the builder */

/* A character's route (mega +928). */
typedef struct {
    int32_t  state;          /* +928: 2 once asked for */
    float    from_x, from_z; /* +932, +936 */
    float    to_x, to_z;     /* +940, +944 */
    float    y;              /* +948: the height it is made at */
    int32_t  anim;           /* +960: 0 walk, 12 run */
    /* +964: 0 no way found, 2 already there (within 10), 3 made */
    int32_t  result;
    /* +968: at the end, step down into a stand (walk_to_stand) and keep
     * playing it; +969: the same, without moving (never set here). */
    uint8_t  end_stand;
    uint8_t  end_stand_still;
    float    point[ROUTE_POINTS][2];   /* +972: x, z */
    uint32_t count;          /* +1100 */
    uint32_t at;             /* +1104: the point walked to */
    float    left;           /* +1108: how far it still is */
    uint8_t  done;           /* +1120: the last point is reached */
} Route;

/* The route builder (session +12). Points: the ends of the barrier
 * lines, each pushed out along its line by the character's clearance,
 * then the start and the end. */
typedef struct {
    uint32_t count;          /* +12: points of the route found, less one */
    float    route[ROUTE_NODES + 1][2];   /* +16 (16 in the original) */
    float    best;           /* +144: the shortest length so far */
    int32_t  clearance;      /* +148: mega +1384 */
    float    p[ROUTE_NODES][2];           /* +152 */
    uint32_t n;              /* +2192 */
    /* +2196: bit j of row i: point j sees point i, i nearer the end. */
    uint8_t  sees[ROUTE_NODES][32];
    /* +10356: bit j of row k: point j was found at step k from the end. */
    uint8_t  layer[ROUTE_NODES][32];
    uint8_t  stack[ROUTE_NODES + 1];      /* +18516: the search's path */
    uint8_t  reached[ROUTE_NODES];        /* +18532 */
    uint8_t  fresh[ROUTE_NODES];          /* +18787 */
    /* +6588..+6604 of the barrier handler: while set, only barriers
     * that cross this square (x1, z1, x2, z2) count (op 170). */
    uint8_t  limited;
    int32_t  limit[4];
} RouteBuilder;

/* ICB 0x468de0: a new cycle may make a route again (only one is made
 * per cycle, by anybody). */
void route_new_cycle(struct Session *s);
/* ICB 0x468e00: has a route been made this cycle (never in the first)? */
int route_busy(const struct Session *s);
/* ICB 0x468540: makes the current character's route to (x, z). barriers:
 * 0 round the barriers between, 1 those of the routing box at the end
 * only, 3 none (a straight line). Returns 1 when made; else 0, with
 * *result 1 when it is already there (or is the armed player) and 0
 * when no way was found. */
int route_make(struct Session *s, int32_t *result, int32_t x, int32_t z, int run, int barriers,
               int end_stand);
/* ICB 0x428310 (part): the route up to a prop to use it, stepping
 * backwards (back) when too close; 0 when already there. */
int route_approach(struct Session *s, float x, float z, int back);
/* ICB 0x467370: one cycle along the route; 1 at its end. */
int route_follow(struct Session *s);
/* ICB 0x468150, ED 0x461e60: one cycle of going to within `near` of
 * (x, z), round the barriers of the square about it as wide as the way
 * is long, else straight. end_stand 0 stops there at once; 1 ends the
 * route there, stepping into a stand. A SCRIPT_FN_* code. */
void route_cut_short(Route *r);
int route_go_near(struct Session *s, int32_t *result, float x, float z, int run, int32_t near, int end_stand);
/* What a character needs to follow another one anywhere. */
typedef struct {
    int32_t id;         /* who to follow */
    int     run;
    int32_t near;       /* arrived this close */
    int32_t moved;      /* a new route once the other has gone this far */
    /* El Dorado's op 340: walks within walk_near, runs again from there
     * to `moved`; `run` is then not used. */
    int     own_pace;
    int32_t walk_near;
} RouteFollow;
/* ICB 0x467b90, ED 0x4618a0 and 0x461240: one cycle of following a
 * character, on to other floors by the player's floor history. */
int route_to_mega(struct Session *s, int32_t *result, const RouteFollow *f);
/* ICB 0x468b80: a character turning while it walks turns its drawn pan
 * a tenth of a turn a cycle. */
void route_turn(struct Session *s);

#endif
