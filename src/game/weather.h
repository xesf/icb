/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * weather.h
 *
 * The rain, the snow and the lightning of a camera (ICB 0x46d340, ED
 * 0x466d60). See docs/engine/weather.md.
 */
#ifndef ICB_GAME_WEATHER_H
#define ICB_GAME_WEATHER_H

#include <stdint.h>

#include "camera.h"

struct Session;

/* Once a logic cycle: moves the particles, and flashes the screen's
 * overlay for lightning. */
void weather_move(struct Session *s);
/* Draws the particles over a 640 x 480 screen, 0xAARRGGBB. */
void weather_draw(const CameraSet *c, uint32_t *screen);

#endif
