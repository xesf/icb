/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * props.h
 *
 * The props' pictures: each state of a prop (a door half open, say) has
 * run-length pictures that are drawn over the camera's background. See
 * docs/formats/cam.md, "Props".
 */
#ifndef ICB_GFX_PROPS_H
#define ICB_GFX_PROPS_H

#include <stdint.h>

/* Which state a prop is in, by its name. */
typedef uint32_t (*PropStateFn)(void *ctx, const char *name);

/* Draws every prop of a camera's "Prop" section (props_size bytes) in the
 * state state_of gives, over screen (640 x 480, 0xAARRGGBB): first the
 * background part of every prop, then the foreground part. glow: NULL,
 * or the prop that is brighter or darker than the others. */
typedef struct {
    uint32_t       name;        /* hash_string of it */
    uint32_t       level;       /* 128: as it is; up to 255 */
    const uint8_t *tack;        /* El Dorado's section "Tack": which points of the
                                 * background are props; NULL if there is none */
    uint32_t       tack_size;
} PropGlow;
void props_draw(const uint8_t *props, uint32_t props_size, PropStateFn state_of, void *ctx,
                const PropGlow *glow, uint32_t *screen);

#endif
