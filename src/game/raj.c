/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * raj.c
 *
 * Character animation info files. See raj.h and docs/formats/raj.md.
 */
#include "raj.h"

#include <stddef.h>

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | rd16(p + 2) << 16; }

/* A 15-bit field holds -0x4000..0x3fff. */
static int32_t s15(uint32_t v)
{
    return v >= 0x4000 ? (int32_t)v - 0x8000 : (int32_t)v;
}

static const uint8_t *frame_at(const uint8_t *raj, uint32_t f)
{
    return raj + rd16(raj + 10 + 2 * f);
}

uint32_t raj_frames(const uint8_t *raj, uint32_t size)
{
    uint32_t n, f;

    if (raj == NULL || size < 10 || rd32(raj) != 0x73616550 || rd32(raj + 4) != RAJ_SCHEMA)
        return 0;
    n = raj[8];
    if (10 + 2 * n > size)
        return 0;
    for (f = 0; f < n; f++) {
        uint32_t off = rd16(raj + 10 + 2 * f);

        if (off + 8 > size || off + 8 + 8 * (uint32_t)raj[off + 4] > size || raj[off + 4] == 0)
            return 0;
    }
    return n;
}

uint32_t raj_speed(const uint8_t *raj)
{
    return raj[9];
}

uint32_t raj_marker_count(const uint8_t *raj, uint32_t f)
{
    return frame_at(raj, f)[4];
}

/* A marker is 8 bytes: the type, then x, y, z and pan packed into 56
 * bits (x: 15, y: 15, z: 15, pan: 11). */
RajMarker raj_marker(const uint8_t *raj, uint32_t f, uint32_t m)
{
    const uint8_t *p = frame_at(raj, f) + 8 + 8 * m;
    uint32_t w = rd16(p + 2), d = rd32(p + 4);
    RajMarker r;

    r.type = p[0];
    r.x = s15((uint32_t)p[1] << 7 | w >> 9);
    r.y = s15((w & 0x1ff) << 6 | d >> 26);
    r.z = s15(d >> 11 & 0x7fff);
    r.pan = d & 0x7ff;
    return r;
}

void raj_org_xz(const uint8_t *raj, uint32_t f, int32_t *x, int32_t *z)
{
    RajMarker m = raj_marker(raj, f, 0);

    *x = m.x;
    *z = m.z;
}

int32_t raj_org_y(const uint8_t *raj, uint32_t f)
{
    return raj_marker(raj, f, 0).y;
}

int32_t raj_frame_leg(const uint8_t *raj, uint32_t f)
{
    return (int16_t)rd16(frame_at(raj, f));
}

int raj_foot(const uint8_t *raj, uint32_t f, int foot)
{
    return frame_at(raj, f)[5 + foot];
}

/* The engine reads the pan as 2 * pan / 4096. */
float raj_org_pan(const uint8_t *raj, uint32_t f)
{
    return (float)((double)(2 * raj_marker(raj, f, 0).pan) * (1.0 / 4096.0));
}

/* ICB 0x4330e0 (file part): the first frame with more than one marker,
 * whose second marker is INT or INT0, against the origin of frame 0. */
int raj_interact_offset(const uint8_t *raj, uint32_t frames, float *x, float *z)
{
    int32_t ox, oz;
    uint32_t f;

    raj_org_xz(raj, 0, &ox, &oz);
    for (f = 0; f < frames; f++) {
        if (raj_marker_count(raj, f) > 1) {
            RajMarker m = raj_marker(raj, f, 1);

            if (m.type == RAJ_MARKER_INT0 || m.type == RAJ_MARKER_INT) {
                *x = (float)m.x - (float)ox;
                *z = (float)m.z - (float)oz;
                return 1;
            }
        }
    }
    *x = 0.0f;
    *z = 0.0f;
    return 0;
}
