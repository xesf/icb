/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * world.h
 *
 * Where things are in a session: the floors (pxwgfloors), the start
 * positions of characters (markers) and of props (pxwgfeatures, the "nico"
 * file). See docs/formats/world.md.
 */
#ifndef ICB_GAME_WORLD_H
#define ICB_GAME_WORLD_H

#include <stdint.h>

#include "../core/linked.h"

#define FLOORS_VERSION   300
#define FLOOR_MAX         48
#define FLOOR_HEIGHT_MAX   9
#define FLOOR_HYSTERESIS 20.0f   /* how far a character may stray off its floor */

/* The start of a floor item: a rectangle at one height. After it come the
 * camera of the floor and other data, not read yet. */
typedef struct {
    float y;          /* the floor's height */
    float x1, z1;     /* corners, x1 <= x2 and z1 <= z2 */
    float x2, z2;
} FloorRect;

/* The original floor_world. */
typedef struct {
    Linked   file;
    uint32_t count;
    uint32_t height_count;                     /* distinct floor heights */
    float    height[FLOOR_HEIGHT_MAX + 2];     /* sorted, then 100000 */
    float    ceiling[FLOOR_MAX];               /* per floor: next height up - 1 */
    void   (*error)(void *user, const char *message);
    void    *user;
} FloorWorld;

int floors_init(FloorWorld *fw, const uint8_t *data, uint32_t size);
FloorRect floors_rect(const FloorWorld *fw, uint32_t floor);
int32_t floors_find(const FloorWorld *fw, float x, float z, float y, uint32_t margin);
/* ED 0x42d250: the first floor less than 5 above or below. */
int32_t floors_find_near(const FloorWorld *fw, float x, float z, float y);
int floors_is_height(const FloorWorld *fw, float y);
int floors_holds(const FloorWorld *fw, uint32_t floor, float x, float z, float y, uint32_t margin);
float floors_level_below(const FloorWorld *fw, float y);
/* ICB 0x421e40: the floor height y is, or is within 15 of; else y. */
float floors_height_level(const FloorWorld *fw, float y);
void floors_update(const FloorWorld *fw, int32_t *floor, float x, float y, float z);

/* A character's start position (52 bytes in the file). */
typedef struct {
    char  name[32];
    float x, y, z;
    float pan;
} Marker;

#define MARKER_MAX 32
#define MARKER_SIZE 52

typedef struct {
    uint32_t count;
    Marker   m[MARKER_MAX];
} Markers;

int markers_load(Markers *mk, const uint8_t *data, uint32_t size);
const Marker *markers_find(const Markers *mk, const char *name);

/* A prop's position (24 bytes, an item of pxwgfeatures named after the
 * object). */
typedef struct {
    float x, y, z;      /* y: top of the prop */
    float floor_y;      /* the height of the floor it stands on */
    uint32_t flag;      /* 0 or 1 in both games; not read by what is
                         * reversed so far */
    float pan;
} Nico;

int nico_find(const Linked *features, const char *name, Nico *out);

/* pxwgpropanims: an item per prop, a u16 count and u16 offsets of its
 * animations (docs/formats/world.md). */
/* The height a character stands at on frame i of a prop's animation (a
 * platform that goes up, say): 0 if the animation has none. */
int propanims_height(const uint8_t *item, uint32_t size, const uint8_t *anim, uint32_t i, int32_t *y);
#define PROPANIM_FRAMES(a)   ((a)[6])
#define PROPANIM_FRAME(a, i) ((a)[8 + (i)])

/* The animation at index i of a prop's item, or NULL. */
const uint8_t *propanims_anim(const uint8_t *item, uint32_t size, uint32_t i);
/* The index of the named animation, or -1. */
int32_t propanims_find(const uint8_t *item, uint32_t size, const char *name);

#endif
