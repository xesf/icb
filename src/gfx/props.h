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
 * background part of every prop, then the foreground part. */
void props_draw(const uint8_t *props, uint32_t props_size, PropStateFn state_of, void *ctx,
                uint32_t *screen);

#endif
