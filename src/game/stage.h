/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * stage.h
 *
 * Drawing the characters the current camera shows (ICB 0x474900, the
 * "stage" of the original's names: "stagedraw_pc_poly.cpp").
 */
#ifndef ICB_GAME_STAGE_H
#define ICB_GAME_STAGE_H

#include <stdint.h>

struct Session;

/* Draws the characters in view over pixels (640 x 480, 0xAARRGGBB) and
 * writes their depths to depth (may be NULL). Returns how many were
 * drawn. */
int stage_draw_actors(struct Session *s, uint32_t *pixels, uint16_t *depth);

#endif
