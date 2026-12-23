/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * world.c
 *
 * Floors, markers and prop positions. The same in both games; addresses
 * are ICB's, ED's are in decomp/functions/ed_engine.tsv.
 */
#include "world.h"
#include "../core/hash.h"

#include <ctype.h>
#include <stdio.h>
#include <math.h>
#include <string.h>

static float rdf(const uint8_t *p)
{
    uint32_t u = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    float f;

    memcpy(&f, &u, sizeof(f));
    return f;
}

static void report(const FloorWorld *fw, const char *message)
{
    if (fw->error)
        fw->error(fw->user, message);
}

FloorRect floors_rect(const FloorWorld *fw, uint32_t floor)
{
    FloorRect r = { 0, 0, 0, 0, 0 };
    uint32_t size;
    const uint8_t *p = linked_item(&fw->file, floor, &size);

    if (p != NULL && size >= 20) {
        r.y = rdf(p);
        r.x1 = rdf(p + 4);
        r.z1 = rdf(p + 8);
        r.x2 = rdf(p + 12);
        r.z2 = rdf(p + 16);
    }
    return r;
}

/* ICB 0x421ac0: floor_world::Initialise. Lists the distinct floor heights
 * and gives each floor a ceiling just below the next height up, so a
 * character belongs to the floor whose height band it is in. */
int floors_init(FloorWorld *fw, const uint8_t *data, uint32_t size)
{
    uint32_t i, j;

    fw->count = fw->height_count = 0;
    if (linked_parse(&fw->file, data, size) != LINKED_OK)
        return 1;
    if (fw->file.header.version != FLOORS_VERSION)
        report(fw, "floors file has the wrong version");
    fw->count = fw->file.count;
    if (fw->count == 0)
        report(fw, "session has no floors");
    if (fw->count > FLOOR_MAX) {
        report(fw, "too many floors");
        fw->count = FLOOR_MAX;   /* the original goes on past its arrays */
    }
    for (i = 0; i < fw->count; i++) {
        float y = floors_rect(fw, i).y;

        for (j = 0; j < fw->height_count && fw->height[j] != y; j++)
            ;
        if (j < fw->height_count)
            continue;
        if (fw->height_count > FLOOR_HEIGHT_MAX) {
            report(fw, "too many floor heights");
            continue;
        }
        fw->height[fw->height_count++] = y;
    }
    for (i = 0; i + 1 < fw->height_count; i++)
        for (j = 0; j + 1 < fw->height_count - i; j++)
            if (fw->height[j] > fw->height[j + 1]) {
                float t = fw->height[j];

                fw->height[j] = fw->height[j + 1];
                fw->height[j + 1] = t;
            }
    fw->height[fw->height_count] = 100000.0f;
    for (i = 0; i < fw->count; i++) {
        float y = floors_rect(fw, i).y;

        fw->ceiling[i] = 0;
        for (j = 0; j < fw->height_count; j++)
            if (fw->height[j] == y)
                fw->ceiling[i] = (float)(fw->height[j + 1] - 1.0);
    }
    return 0;
}

/* ICB 0x421f00: the floor at a point, or -1. The height must equal the
 * floor's exactly once cut to a whole number; margin widens the
 * rectangle. */
int32_t floors_find(const FloorWorld *fw, float x, float z, float y, uint32_t margin)
{
    float h = (float)(int32_t)y;
    float m = (float)margin;
    uint32_t i;

    for (i = 0; i < fw->count; i++) {
        FloorRect r = floors_rect(fw, i);

        if (r.y == h && x >= r.x1 - m && x <= r.x2 + m && z >= r.z1 - m && z <= r.z2 + m)
            return (int32_t)i;
    }
    return -1;
}

int32_t floors_find_near(const FloorWorld *fw, float x, float z, float y)
{
    float h = (float)(int32_t)y;
    uint32_t i;

    for (i = 0; i < fw->count; i++) {
        FloorRect r = floors_rect(fw, i);

        if (h - r.y > -5.0f && h - r.y < 5.0f && x >= r.x1 && x <= r.x2 && z >= r.z1 && z <= r.z2)
            return (int32_t)i;
    }
    return -1;
}

/* ICB 0x421fe0: is the point on this floor, as floors_find tests it? */
int floors_holds(const FloorWorld *fw, uint32_t floor, float x, float z, float y, uint32_t margin)
{
    FloorRect r = floors_rect(fw, floor);
    float m = (float)margin;

    return r.y == (float)(int32_t)y && x >= r.x1 - m && x <= r.x2 + m && z >= r.z1 - m && z <= r.z2 + m;
}

/* ICB 0x4224f0: the highest floor height at or below y; the lowest one
 * if y is below them all. */
float floors_level_below(const FloorWorld *fw, float y)
{
    uint32_t i = fw->height_count;

    if (i == 0)
        return fw->height[0];
    while (i-- > 0)
        if (!(y < fw->height[i]))
            return fw->height[i];
    return fw->height[0];
}

/* ICB 0x421e40: the floor height that y is, or is within 15 of; else y. */
float floors_height_level(const FloorWorld *fw, float y)
{
    uint32_t i;

    for (i = 0; i < fw->height_count; i++)
        if (y == fw->height[i])
            return y;
    for (i = 0; i < fw->height_count; i++)
        if (fabs(y - fw->height[i]) < 15.0)
            return fw->height[i];
    return y;
}

/* ICB 0x421d90: is y exactly one of the floor heights? */
int floors_is_height(const FloorWorld *fw, float y)
{
    uint32_t i;

    for (i = 0; i < fw->height_count; i++)
        if (fw->height[i] == y)
            return 1;
    return 0;
}

/* ICB 0x422130: the floor a character is on, updated after it moves. It
 * stays on its floor while within FLOOR_HYSTERESIS of it, so it does not
 * flicker between two floors that meet; otherwise it takes the first
 * floor that holds it. Off every floor, it keeps the last one. */
void floors_update(const FloorWorld *fw, int32_t *floor, float x, float y, float z)
{
    uint32_t i;

    if (*floor >= 0 && (uint32_t)*floor < fw->count) {
        FloorRect r = floors_rect(fw, (uint32_t)*floor);

        if (r.y <= y && y <= fw->ceiling[*floor] &&
            x >= r.x1 - FLOOR_HYSTERESIS && x <= r.x2 + FLOOR_HYSTERESIS &&
            z >= r.z1 - FLOOR_HYSTERESIS && z <= r.z2 + FLOOR_HYSTERESIS)
            return;
    }
    for (i = 0; i < fw->count; i++) {
        FloorRect r = floors_rect(fw, i);

        if (r.y <= y && y <= fw->ceiling[i] && x >= r.x1 && x <= r.x2 && z >= r.z1 && z <= r.z2) {
            *floor = (int32_t)i;
            return;
        }
    }
    report(fw, "character is on no floor");
}

/* ICB 0x442920: _marker::Initialise. The file is a bare array. */
int markers_load(Markers *mk, const uint8_t *data, uint32_t size)
{
    uint32_t i, n = size / MARKER_SIZE;

    if (n > MARKER_MAX)
        n = MARKER_MAX;   /* the original overflows its array */
    mk->count = n;
    for (i = 0; i < n; i++) {
        const uint8_t *p = data + i * MARKER_SIZE;

        memcpy(mk->m[i].name, p, 32);
        mk->m[i].name[31] = '\0';
        mk->m[i].x = rdf(p + 32);
        mk->m[i].y = rdf(p + 36);
        mk->m[i].z = rdf(p + 40);
        /* p + 44: unused, 0 or the debug heap's cd fill */
        mk->m[i].pan = rdf(p + 48);
    }
    return size / MARKER_SIZE > MARKER_MAX;
}

/* ICB 0x4428c0: _marker::GetMarker, by name, case ignored, on the first
 * 31 characters. */
const Marker *markers_find(const Markers *mk, const char *name)
{
    uint32_t i;
    int k;

    for (i = 0; i < mk->count; i++) {
        const char *a = mk->m[i].name;

        for (k = 0; k < 31; k++) {
            if (tolower((unsigned char)a[k]) != tolower((unsigned char)name[k]))
                break;
            if (a[k] == '\0') {
                k = 31;
                break;
            }
        }
        if (k == 31)
            return &mk->m[i];
    }
    return NULL;
}

int nico_find(const Linked *features, const char *name, Nico *out)
{
    int32_t i = linked_find_hash(features, hash_string(name));
    uint32_t size;
    const uint8_t *p;

    if (i < 0 || (p = linked_item(features, (uint32_t)i, &size)) == NULL || size < 24)
        return 0;
    out->x = rdf(p);
    out->y = rdf(p + 4);
    out->z = rdf(p + 8);
    out->floor_y = rdf(p + 12);
    out->flag = (uint32_t)p[16] | (uint32_t)p[17] << 8 | (uint32_t)p[18] << 16 | (uint32_t)p[19] << 24;
    out->pan = rdf(p + 20);
    return 1;
}

static uint32_t rd16(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

const uint8_t *propanims_anim(const uint8_t *item, uint32_t size, uint32_t i)
{
    uint32_t o;

    if (item == NULL || size < 2 || i >= rd16(item) || 4 + 2 * i > size)
        return NULL;
    o = rd16(item + 2 + 2 * i);
    if (o + 8 > size || o + 8 + item[o + 6] > size)
        return NULL;
    return item + o;
}

int32_t propanims_find(const uint8_t *item, uint32_t size, const char *name)
{
    uint32_t i, n = item && size >= 2 ? rd16(item) : 0;

    for (i = 0; i < n; i++) {
        const uint8_t *a = propanims_anim(item, size, i);
        uint32_t no;

        if (a == NULL)
            return -1;
        no = rd16(a);
        if (no < size && memchr(item + no, 0, size - no) && strcmp((const char *)item + no, name) == 0)
            return (int32_t)i;
    }
    return -1;
}

int propanims_height(const uint8_t *item, uint32_t size, const uint8_t *anim, uint32_t i, int32_t *y)
{
    uint32_t at = rd16(anim + 4);

    if (at == 0 || at + 2 * i + 2 > size)
        return 0;
    *y = (int16_t)rd16(item + at + 2 * i);
    return 1;
}
