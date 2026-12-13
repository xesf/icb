/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * backdrop.h
 *
 * The camera backgrounds: a JPEG variant, always 640 x 480. See
 * docs/formats/backdrop.md.
 */
#ifndef ICB_GFX_BACKDROP_H
#define ICB_GFX_BACKDROP_H

#include <stdint.h>

#define BACKDROP_W 640
#define BACKDROP_H 480

/* Decodes a background picture into BACKDROP_W x BACKDROP_H pixels,
 * 0xAARRGGBB with alpha 0xff. Returns 0 on bad data (the picture is then
 * left partly drawn). */
int backdrop_decode(const uint8_t *data, uint32_t size, uint32_t *pixels);

#endif
