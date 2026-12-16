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
#define ROUTE_PARENT_MAX    54    /* routing boxes per slice */
#define PARENT_PROP_MAX     16
#define MEGA_BARRIER_MAX    96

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
    /* pxwgrouting: one item per slice (see barriers.md). */
    Linked          route;
    /* Per slice and routing box: the props with barriers in the box
     * (the original's table at handler +0, 54 per slice). */
    uint8_t         parent_prop_count[ROUTE_SLICE_MAX][ROUTE_PARENT_MAX];
    uint8_t         parent_prop[ROUTE_SLICE_MAX][ROUTE_PARENT_MAX][PARENT_PROP_MAX];
} Barriers;

/* The barriers near a character, kept in its _mega (+0..+788) and
 * remade when it moves to another routing box. */
typedef struct {
    const uint8_t *parent;        /* +0: the routing box it is in, or NULL */
    uint32_t       parent_index;  /* +4 */
    uint32_t       slice;         /* +8 */
    /* +12: the box's barriers (count +780), then those of the props in
     * the box in their current states (count +788). */
    uint32_t       ids[MEGA_BARRIER_MAX];
    /* +396: for the player, barriers that push it aside (type 7, 8). */
    uint32_t       nudge[MEGA_BARRIER_MAX];
    uint32_t       count;         /* +780 */
    uint32_t       nudge_count;   /* +784 */
    uint32_t       anim_count;    /* +788 */
} MegaBarriers;

/* The part of a barrier that routing and motion use (+28..+51). */
typedef struct {
    float x1, z1, x2, z2, bottom, top;
    uint32_t type;
    float pan;       /* +28: the wall's facing, in turns */
    float c;         /* +32: the line: nx * x + nz * z = c */
    float lstart;    /* +36, +40: its ends along the line */
    float lend;
    float nx, nz;    /* +44, +48 */
} BarrierLine;
int barriers_get_line(const Barriers *b, uint32_t i, BarrierLine *out);

/* Loads pxwgbarrierlist and pxwgrouting and lists the barriers of props:
 * objects and prop_anims give the props' ids and animations. */
int barriers_init(Barriers *b, const uint8_t *list, uint32_t list_size, const uint8_t *routing,
                  uint32_t routing_size, const Linked *objects, const Linked *prop_anims);
int barriers_get(const Barriers *b, uint32_t i, Barrier *out);
/* ICB 0x40c6c0: appends the barriers that the props of a routing slice
 * have in their current states; returns the new count. */
uint32_t barriers_add_props(const Barriers *b, uint32_t slice, const uint32_t *prop_state,
                            uint32_t *ids, uint32_t n, uint32_t max);

/* ICB 0x40b680, ED 0x40ab80: _game_session::Prepare_megas_route_barriers. Finds the
 * routing box at (x, z) on the slice of height h (the character's height
 * level) and lists its barriers. If the character is still in the same
 * box, only the props' barriers are remade. player: also the nudge
 * barriers. Returns 0 when no box holds it (the lists are then empty). */
int barriers_prepare_mega(const Barriers *b, MegaBarriers *m, float x, float h, float z, int player,
                          const uint32_t *prop_state, const char *who);
/* ICB 0x40c790, ED 0x40bc90: the barriers of the props in a routing box. */
void barriers_mega_props(const Barriers *b, MegaBarriers *m, uint32_t slice, uint32_t parent,
                         const uint32_t *prop_state);

/* ICB 0x40b540, Fetch_parent_box_for_xyz: the routing box (parent box)
 * that holds (x, z) on the slice of height h, or NULL. *size is what is
 * left of the slice's item from the box on, for reading its lists. */
const uint8_t *barriers_route_box(const Barriers *b, float x, float h, float z, uint32_t *size);

#endif
