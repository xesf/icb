/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The Remora's settings. See remora.h.
 */
#include "remora.h"

#include <stdio.h>
#include <string.h>

void remora_reset(Remora *r)
{
    memset(r, 0, sizeof(*r));
    r->mode = 1;
    r->prev_mode = 1;
    r->zoom = 200;
    r->zoom_min = 100;
    r->zoom_max = 512;
}

void remora_set_mode(Remora *r, int32_t mode)
{
    if (!r->up)
        return;
    if (r->mode != mode)
        r->mode_changed = 1;
    /* The original also resets the display state (0x45fa60). */
    r->prev_mode = r->mode;
    r->mode = mode;
}

void remora_set_zoom(Remora *r, int32_t zoom)
{
    r->zoom = zoom > r->zoom_max ? r->zoom_max : zoom < r->zoom_min ? r->zoom_min : zoom;
}

static void check_zoom(int32_t zoom, const char *which)
{
    if (zoom < 100 || zoom > 512)
        fprintf(stderr, "Zoom %d out of range %d-%d in _remora::Set%sZoom()\n", zoom, 100, 512, which);
}

void remora_set_max_zoom(Remora *r, int32_t zoom)
{
    check_zoom(zoom, "Maximum");
    if (zoom < r->zoom_min)
        r->zoom_min = zoom;
    r->zoom_max = zoom;
}

void remora_set_min_zoom(Remora *r, int32_t zoom)
{
    check_zoom(zoom, "Minimum");
    if (zoom > r->zoom_max)
        r->zoom_max = zoom;
    r->zoom_min = zoom;
}

void remora_add_floor_range(Remora *r, int32_t from, int32_t to, uint32_t slices)
{
    if (to >= (int32_t)slices)
        to = (int32_t)slices - 1;
    if (to <= from)
        return;
    if (to - from + 1 > 4)
        fprintf(stderr, "Range (%d-%d) greater than maximum %d in _remora::AddFloorRange()\n", from, to, 4);
    if (r->ranges >= REMORA_RANGES)
        return;
    r->range[r->ranges][0] = (uint8_t)from;
    r->range[r->ranges][1] = (uint8_t)to;
    r->ranges++;
}
