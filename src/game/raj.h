/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * raj.h
 *
 * Character animation info files (.raj, "Peas" schema 5): per frame, the
 * position and facing of the character's origin, and on one frame the
 * point where it touches what it interacts with. The logic moves and
 * turns characters from these; the bones (.rab) are only for drawing.
 * Format: docs/formats/raj.md.
 */
#ifndef ICB_GAME_RAJ_H
#define ICB_GAME_RAJ_H

#include <stdint.h>

#define RAJ_SCHEMA 5

/* Marker types. */
#define RAJ_MARKER_ORG    0   /* the origin: every frame has it first */
#define RAJ_MARKER_INT    1   /* where the hand meets what it uses */
#define RAJ_MARKER_INT0   2   /* the same, on frame 0 of other animations */

typedef struct {
    uint8_t type;
    int32_t x, y, z;   /* signed 15-bit values */
    uint32_t pan;      /* 11 bits: pan / 2048 of a turn */
} RajMarker;

/* Checks the header and the frame table; returns the frame count, or 0. */
uint32_t raj_frames(const uint8_t *raj, uint32_t size);
/* The header byte after the frame count: 1 or 2. Not read by the logic
 * reversed so far. */
uint32_t raj_speed(const uint8_t *raj);
/* Frame f: its marker count, and marker m of it (0 is ORG). The caller
 * has checked the file with raj_frames. */
uint32_t raj_marker_count(const uint8_t *raj, uint32_t f);
RajMarker raj_marker(const uint8_t *raj, uint32_t f, uint32_t m);
/* The origin's x and z, as the engine reads them. */
void raj_org_xz(const uint8_t *raj, uint32_t f, int32_t *x, int32_t *z);
/* The origin's height. */
int32_t raj_org_y(const uint8_t *raj, uint32_t f);
/* The signed 16-bit value at +0 of frame f. Routing (ICB 0x434b60)
 * starts a new animation on the frame whose value is nearest the one
 * shown: by its use, where the legs are in the stride (our guess). */
int32_t raj_frame_leg(const uint8_t *raj, uint32_t f);
/* The byte at +5 (foot 0) or +6 (foot 1) of frame f: not 0 on the frame
 * where that foot comes down. The engine only asks whether it is 0. */
int raj_foot(const uint8_t *raj, uint32_t f, int foot);
/* The origin's facing in turns, 0..1. */
float raj_org_pan(const uint8_t *raj, uint32_t f);
/* ICB 0x4330e0, the part that reads the file: the interaction marker's
 * offset from the origin on frame 0 (x, z). Returns 0, with (0, 0), when
 * no frame has one. */
int raj_interact_offset(const uint8_t *raj, uint32_t frames, float *x, float *z);

#endif
