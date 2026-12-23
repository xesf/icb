/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * platforms/screen.h
 *
 * The 4:3 picture scaled into a 32-bit surface whose bytes are R, G, B, X,
 * as an Android window has them.
 */
#ifndef PLATFORMS_SCREEN_H
#define PLATFORMS_SCREEN_H

#include <stdint.h>

/* Where the picture lands on the surface. */
typedef struct {
    int x, y, w, h;
} screen_rect_t;

screen_rect_t screen_picture_rect(int dst_w, int dst_h);

/* Black bars, and the picture (0xAARRGGBB) with the nearest pixels. */
void screen_present(uint32_t *dst, int dst_w, int dst_h, int dst_pitch, const uint32_t *src, int src_w, int src_h);

/* Surface pixel to picture pixel, clamped to the picture. */
void screen_to_render(const screen_rect_t *pic, int src_w, int src_h, int x, int y, int *out_x, int *out_y);

#endif
