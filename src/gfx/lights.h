/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * lights.h
 *
 * A camera's lamps and shades (the set's "RLP" section) and the three
 * lamps that light a character (ICB 0x43f6f0). See docs/formats/cam.md
 * and docs/engine/render.md.
 */
#ifndef ICB_GFX_LIGHTS_H
#define ICB_GFX_LIGHTS_H

#include <stdint.h>

#include "gfx/model.h"
#include "gfx/props.h"

#define LIGHTS_LAMPS  32   /* "Illegal number of lamps %d" */
#define LIGHTS_SHADES 4
/* The camera's lamps and the characters' own (ICB 0x4421a0), one each.
 * The original's list has room for 32 only; more would overrun it. */
#define LIGHTS_LIST   (LIGHTS_LAMPS + 24)
#define LIGHTS_LAMP_SIZE (68 + 48)   /* a lamp of one state */

/* The section, with each lamp's and shade's state picked (ICB 0x476450:
 * a lamp or shade of more than one state takes the state of the prop it
 * names, kept below its number of states). */
typedef struct {
    const uint8_t *rlp;
    uint32_t       size;
    uint32_t       lamps, shades;
    const uint8_t *lamp[LIGHTS_LIST];
    uint32_t       lamp_state[LIGHTS_LIST];
    const uint8_t *shade[LIGHTS_SHADES];
    uint32_t       shade_state[LIGHTS_SHADES];
    uint16_t       ambient[3];   /* +12: 256 = 1 */
} CameraLights;

int lights_read(CameraLights *c, const uint8_t *rlp, uint32_t size, PropStateFn state_of, void *ctx);

/* The part of ICB 0x4421a0 that adds a lamp of one state (laid out as
 * the section's) to the list. It stays for the characters after. */
void lights_add(CameraLights *c, const uint8_t *lamp);

/* ICB 0x43f6f0: the three lamps lighting a point. ambient is the
 * camera's ambient plus the character's own (each at most 255). Returns
 * the point's brightness. */
int32_t lights_pick(const CameraLights *c, const int32_t pos[3], const uint16_t ambient[3], Lights *out);

/* ICB 0x46e760: what a shade leaves of a lamp's strength between the
 * lamp at lamp and the point at pos. */
int32_t lights_shade(const uint8_t *state, const int32_t pos[3], const int32_t lamp[3], int32_t strength);

#endif
