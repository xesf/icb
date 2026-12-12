/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * sight.h
 *
 * Line of sight: who can see whom. Objects "watch" others (the original's
 * subscriptions); each cycle the engine tests the player's pairs and a
 * few others', and posts "line_of_sight" to a watcher when it starts to
 * see one. The test is distance, height, field of view, then a ray
 * through the barriers (pxwglineofsight). The original's _line_of_sight,
 * a global at ICB 0x8d8e80. See docs/engine/sight.md.
 */
#ifndef ICB_GAME_SIGHT_H
#define ICB_GAME_SIGHT_H

#include <stdint.h>

#include "../core/linked.h"

#define SIGHT_OBJECT_MAX 116
#define SIGHT_ROW        14      /* bytes per object in the bit tables */
#define LOS_SLICE_MAX    10

/* pxwglineofsight: per height slice, a grid of 1000-unit cells, each
 * listing the barriers in it. ICB 0x432e70 reads it. */
typedef struct {
    Linked   file;
    int      loaded;
    float    top, bottom;                 /* of all slices */
    float    xmin, xmax, zmin, zmax;      /* of the grid */
    uint32_t row;                         /* cells per row (x) */
    int32_t  x0, z0;                      /* the first cell's index */
    uint32_t slices;
    float    slice_top[LOS_SLICE_MAX], slice_bottom[LOS_SLICE_MAX];
} LosMap;

struct Session;

typedef struct {
    uint32_t per_cycle;                       /* +4: watchers tested per cycle, 3 */
    uint32_t next;                            /* +8: the next watcher to test */
    uint32_t count;                           /* +12: objects */
    uint32_t watches;                         /* +16: all watches */
    uint32_t fov[SIGHT_OBJECT_MAX];           /* +20: degrees, 180 */
    uint32_t range[SIGHT_OBJECT_MAX];         /* +484: 2000 */
    float    height[SIGHT_OBJECT_MAX];        /* +948: 100 */
    int32_t  watching[SIGHT_OBJECT_MAX];      /* +1412: how many it watches */
    /* Bit tables, SIGHT_ROW bytes per watcher, a bit per object. 14 bytes
     * are 112 bits: the original's ids 112..115 spill into the next row. */
    uint8_t  sees[SIGHT_OBJECT_MAX * SIGHT_ROW];      /* +1876 */
    uint8_t  watches_bits[SIGHT_OBJECT_MAX * SIGHT_ROW]; /* +3500 */
    uint8_t  suspended[SIGHT_OBJECT_MAX];     /* +5124: sees nothing */
    uint8_t  sees_in_dark[SIGHT_OBJECT_MAX];  /* +5240 */
    uint8_t  never_in_shadow[SIGHT_OBJECT_MAX]; /* +5356 */
    uint8_t  enabled;                         /* +5488 */
    uint8_t  shadows;                         /* +5490: the dark hides megas */
} Sight;

int  los_map_load(LosMap *m, const uint8_t *data, uint32_t size);

void sight_init(Sight *si, uint32_t count);
int  sight_bit(const uint8_t *table, uint32_t watcher, uint32_t object);
void sight_watch(Sight *si, uint32_t watcher, uint32_t object);
void sight_unwatch(Sight *si, uint32_t watcher, uint32_t object);
void sight_suspend(Sight *si, uint32_t watcher);
/* ICB 0x4403b0: can the watcher see the object now? stance: 0 as it
 * stands, 1 standing, 2 crouching. */
int  sight_test(struct Session *s, uint32_t watcher, uint32_t object, int skip_trace, int stance, int ignore_height);
/* ICB 0x440250: one cycle of watching. */
void sight_cycle(struct Session *s);

#endif
