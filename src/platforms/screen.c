/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * platforms/screen.c
 *
 * See screen.h.
 */
#include "screen.h"

#include <string.h>

screen_rect_t screen_picture_rect(int dst_w, int dst_h)
{
    screen_rect_t r = { 0, 0, dst_w, dst_h };

    if (dst_w * 3 > dst_h * 4) {
        r.w = dst_h * 4 / 3;
        r.x = (dst_w - r.w) / 2;
    } else {
        r.h = dst_w * 3 / 4;
        r.y = (dst_h - r.h) / 2;
    }
    return r;
}

void screen_to_render(const screen_rect_t *pic, int src_w, int src_h, int x, int y, int *out_x, int *out_y)
{
    int rx = pic->w > 0 ? (x - pic->x) * src_w / pic->w : 0;
    int ry = pic->h > 0 ? (y - pic->y) * src_h / pic->h : 0;

    *out_x = rx < 0 ? 0 : rx >= src_w ? src_w - 1 : rx;
    *out_y = ry < 0 ? 0 : ry >= src_h ? src_h - 1 : ry;
}

void screen_present(uint32_t *dst, int dst_w, int dst_h, int dst_pitch, const uint32_t *src, int src_w, int src_h)
{
    static uint16_t column[4096];
    const uint32_t *last = NULL;
    uint32_t *last_row = NULL;
    screen_rect_t pic;
    int x, y;

    if (dst == NULL || src == NULL || dst_w <= 0 || dst_h <= 0 || dst_w > 4096)
        return;
    pic = screen_picture_rect(dst_w, dst_h);
    for (x = 0; x < pic.w; x++)
        column[x] = (uint16_t)(x * src_w / pic.w);
    for (y = 0; y < dst_h; y++) {
        uint32_t *row = dst + (size_t)y * (size_t)dst_pitch;
        const uint32_t *from;

        if (y < pic.y || y >= pic.y + pic.h) {
            memset(row, 0, (size_t)dst_w * 4);
            continue;
        }
        from = src + (size_t)((y - pic.y) * src_h / pic.h) * (size_t)src_w;
        if (from == last) {   /* larger than the picture: the same row again */
            memcpy(row, last_row, (size_t)dst_w * 4);
            continue;
        }
        memset(row, 0, (size_t)pic.x * 4);
        for (x = 0; x < pic.w; x++) {
            uint32_t c = from[column[x]];

            row[pic.x + x] = 0xFF000000u | (c & 0xFF00) | (c >> 16 & 0xFF) | (c & 0xFF) << 16;
        }
        memset(row + pic.x + pic.w, 0, (size_t)(dst_w - pic.x - pic.w) * 4);
        last = from;
        last_row = row;
    }
}
