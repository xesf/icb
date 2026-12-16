/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The Remora, In Cold Blood's hand-held computer (ICB 0x8ea500): the
 * state the scripts set. It cannot be brought up yet.
 */
#ifndef ICB_GAME_REMORA_H
#define ICB_GAME_REMORA_H

#include <stdint.h>

#define REMORA_RANGES 32

typedef struct {
    uint32_t up;             /* +0 */
    int32_t  mode;           /* +4 */
    int32_t  prev_mode;      /* +8 */
    int32_t  zoom;           /* +752: 200 */
    int32_t  zoom_min;       /* +756 (0x8ea7f4): 100 */
    int32_t  zoom_max;       /* +760 (0x8ea7f8): 512 */
    uint8_t  range[REMORA_RANGES][2]; /* +820: floor slices shown together */
    uint8_t  mode_changed;   /* +1024 */
    uint8_t  ranges;         /* +1030 */
} Remora;

struct Session;

/* ICB 0x45e9f0: at the start of a session. */
void remora_reset(Remora *r);
/* ICB 0x45eb00: a new mode, while the Remora is up. */
void remora_set_mode(Remora *r, int32_t mode);
/* ICB 0x45ebe0: the zoom, clamped to the limits. */
void remora_set_zoom(Remora *r, int32_t zoom);
/* ICB 0x42a2b0, 0x42a300: _remora::SetMaximumZoom, SetMinimumZoom. */
void remora_set_max_zoom(Remora *r, int32_t zoom);
void remora_set_min_zoom(Remora *r, int32_t zoom);
/* ICB 0x45f590: _remora::AddFloorRange(from, to); `slices` is the line of
 * sight map's. */
void remora_add_floor_range(Remora *r, int32_t from, int32_t to, uint32_t slices);

#endif
