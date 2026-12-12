/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * barriers.h
 *
 * Barriers: the vertical walls that block routing, sight and shots
 * (pxwgbarrierlist), the height slices of the routing data (pxwgrouting),
 * and the barriers that move with animating props such as doors. The
 * original's _barrier_handler (ICB 0x40a520). Formats:
 * docs/formats/barriers.md.
 */
#ifndef ICB_GAME_BARRIERS_H
#define ICB_GAME_BARRIERS_H

#include <stdint.h>

#include "../core/linked.h"

#define BARRIER_SIZE        68
#define ROUTE_SLICE_MAX     9
#define BARRIER_PROP_MAX    116
#define BARRIER_TABLE_MAX   1440

/* The part of a barrier that sight uses. */
typedef struct {
    float    x1, z1, x2, z2;  /* the wall's ends on the ground */
    float    bottom, top;     /* its height range */
    uint32_t type;            /* what it stops: see barrier_blocks */
} Barrier;

/* What a barrier type does to sight, shots and so on (ICB 0x4c5e68):
 * 1 stops, 2 lets through; 3 and 4 are not understood yet. */
enum { BARRIER_TEST_SIGHT = 1 };
int barrier_effect(uint32_t type, uint32_t test);

typedef struct {
    Linked          list_file;       /* pxwgbarrierlist */
    const uint8_t  *data;            /* its "Data" item: 68-byte barriers */
    uint32_t        count;           /* its "Count" item */
    uint32_t        data_count;      /* barriers that fit in "Data" */
    uint32_t        slice_count;     /* routing slices */
    float           slice_bottom[ROUTE_SLICE_MAX], slice_top[ROUTE_SLICE_MAX];
    /* Per routing slice: the props with barriers on it (slice +96). */
    uint8_t         slice_prop_count[ROUTE_SLICE_MAX];
    uint8_t         slice_prop[ROUTE_SLICE_MAX][119];
    /* Per prop: barriers per state and the number of states; its table
     * holds per_state barrier ids for each state in turn (+1944). */
    struct {
        uint8_t  per_state, states;
        uint32_t table;              /* index into table[] */
    } prop[BARRIER_PROP_MAX];
    uint16_t        table[BARRIER_TABLE_MAX];
    uint32_t        table_used;
} Barriers;

/* Loads pxwgbarrierlist and pxwgrouting and lists the barriers of props:
 * objects and prop_anims give the props' ids and animations. */
int barriers_init(Barriers *b, const uint8_t *list, uint32_t list_size, const uint8_t *routing,
                  uint32_t routing_size, const Linked *objects, const Linked *prop_anims);
int barriers_get(const Barriers *b, uint32_t i, Barrier *out);
/* ICB 0x40c6c0: appends the barriers that the props of a routing slice
 * have in their current states; returns the new count. */
uint32_t barriers_add_props(const Barriers *b, uint32_t slice, const uint32_t *prop_state,
                            uint32_t *ids, uint32_t n, uint32_t max);

#endif
