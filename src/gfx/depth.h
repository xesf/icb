/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * depth.h
 *
 * Laying the characters over the scene so that the scenery in front of
 * them hides them (ICB 0x476450, the part after the characters are
 * drawn). See docs/engine/render.md.
 */
#ifndef ICB_GFX_DEPTH_H
#define ICB_GFX_DEPTH_H

#include <stdint.h>

#include "gfx/props.h"

#define DEPTH_NONE 0xffffu   /* no character at this pixel */

/* chars and z hold the characters, drawn over a buffer cleared to
 * DEPTH_NONE depths; screen holds the background and props. Each 64 x
 * 48 tile with a character in it goes through the props' depth tiles and
 * colour tiles (props, in the states state_of gives) and the camera's
 * depth layers (layr, the set's "Layr" section), and its characters'
 * pixels are laid over screen. chars and z are changed; z is cleared to
 * DEPTH_NONE again. All three are 640 x 480. tints: 0 leaves out what
 * only colours the pixels behind it (the "semi-transparency" option). */
void depth_composite(const uint8_t *props, uint32_t props_size, PropStateFn state_of, void *ctx,
                     const uint8_t *layr, uint32_t layr_size, uint32_t *chars, uint16_t *z, uint32_t *screen,
                     int tints);

#endif
