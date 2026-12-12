/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * barriers.c
 *
 * Barriers and the barriers of animating props. Addresses are ICB's.
 */
#include "barriers.h"

#include <string.h>

#include "../core/hash.h"
#include "world.h"

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static float rdf(const uint8_t *p)
{
    uint32_t u = rd32(p);
    float f;

    memcpy(&f, &u, 4);
    return f;
}

static uint32_t rd16(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

/* ICB 0x4c5e68: three tests per type. Column 1 is sight; the others are
 * probably routing and shots (not reversed yet). */
static const uint8_t barrier_table[9][3] = {
    { 1, 1, 1 }, { 1, 2, 4 }, { 1, 2, 1 }, { 1, 1, 2 }, { 1, 2, 3 },
    { 1, 2, 2 }, { 1, 2, 2 }, { 1, 2, 2 }, { 1, 2, 2 },
};

int barrier_effect(uint32_t type, uint32_t test)
{
    return type < 9 && test < 3 ? barrier_table[type][test] : 1;
}

/* ICB 0x40b4b0: barrier i of the "Data" item. */
int barriers_get(const Barriers *b, uint32_t i, Barrier *out)
{
    const uint8_t *p;

    if (b->data == NULL || i >= b->data_count)
        return 0;
    p = b->data + (size_t)i * BARRIER_SIZE;
    out->x1 = rdf(p);
    out->z1 = rdf(p + 4);
    out->x2 = rdf(p + 8);
    out->z2 = rdf(p + 12);
    out->bottom = rdf(p + 16);
    out->top = rdf(p + 20);
    out->type = rd32(p + 24);
    return 1;
}

/* The routing slice that holds height y, or -1. */
static int32_t slice_of(const Barriers *b, float y)
{
    uint32_t i;

    for (i = 0; i < b->slice_count; i++)
        if (y >= b->slice_bottom[i] && y < b->slice_top[i])
            return (int32_t)i;
    return -1;
}

/* ICB 0x40bb40: for each prop whose first animation has barriers, the
 * barriers of each state (a state is a frame number, as in prop_state).
 * The prop is listed on the routing slice of its first barrier. The
 * original builds each prop's table in a scratch array that it does not
 * clear: entries for states that no animation shows keep what was there,
 * at first the list of distinct barriers met in a pass over all props
 * (made for a log), then the previous props' entries. Kept here. The
 * original also lists the props by "parent" (routing box) for routing;
 * not done yet. */
static void prepare_prop_barriers(Barriers *b, const Linked *objects, const Linked *anims)
{
    uint16_t scratch[400];
    uint32_t distinct = 0, i, j, f, k;

    memset(scratch, 0, sizeof(scratch));
    /* The first pass, for its side effect on scratch. */
    for (i = 0; i < anims->count; i++) {
        uint32_t size;
        const uint8_t *item = linked_item(anims, i, &size);

        for (j = 0; item && size >= 2 && j < rd16(item); j++) {
            const uint8_t *a = propanims_anim(item, size, j);
            uint32_t n;

            if (a == NULL || a[7] == 0)
                continue;
            n = (uint32_t)a[6] * a[7];
            for (k = 0; k < n && rd16(a + 2) + 2 * k + 2 <= size; k++) {
                uint32_t id = rd16(item + rd16(a + 2) + 2 * k), m;

                if (id == 0xffff)
                    continue;
                for (m = 0; m < distinct && scratch[m] != id; m++)
                    ;
                if (m == distinct && distinct < 400)
                    scratch[distinct++] = (uint16_t)id;
            }
        }
    }

    for (i = 0; i < anims->count; i++) {
        uint32_t size, limit, per, states = 0;
        const uint8_t *item = linked_item(anims, i, &size);
        const uint8_t *first = propanims_anim(item, size, 0);
        const char *name = linked_name(anims, i);
        Barrier bar;
        int32_t slice, id;

        if (first == NULL || first[7] == 0 || name == NULL)
            continue;
        limit = (uint32_t)first[6] * first[7];
        for (k = 0; k < limit && rd16(item + rd16(first + 2) + 2 * k) == 0xffff; k++)
            ;
        if (k == limit || !barriers_get(b, rd16(item + rd16(first + 2) + 2 * k), &bar))
            continue;
        slice = slice_of(b, bar.bottom);
        id = linked_find_hash(objects, hash_string(name));
        if (slice < 0 || id < 0 || id >= BARRIER_PROP_MAX)
            continue;
        if (b->slice_prop_count[slice] < sizeof(b->slice_prop[0]))
            b->slice_prop[slice][b->slice_prop_count[slice]++] = (uint8_t)id;
        per = first[7];
        for (j = 0; j < rd16(item); j++) {
            const uint8_t *a = propanims_anim(item, size, j);
            const uint8_t *list;

            if (a == NULL)
                continue;
            list = item + rd16(a + 2);
            for (f = 0; f < a[6]; f++) {
                uint32_t state = a[8 + f];

                if (state > states)
                    states = state;
                for (k = 0; k < a[7]; k++) {
                    uint32_t at = k + a[7] * state;
                    uint32_t v = rd16(list + 2 * (f * a[7] + k));

                    if (at < 400)
                        scratch[at] = (uint16_t)(v == 0xffff ? 0 : v);
                }
            }
        }
        states++;
        b->prop[id].per_state = (uint8_t)per;
        b->prop[id].states = (uint8_t)states;
        b->prop[id].table = b->table_used;
        for (k = 0; k < per * states && b->table_used < BARRIER_TABLE_MAX; k++)
            b->table[b->table_used++] = k < 400 ? scratch[k] : 0;
    }
}

/* ICB 0x40a520 */
int barriers_init(Barriers *b, const uint8_t *list, uint32_t list_size, const uint8_t *routing,
                  uint32_t routing_size, const Linked *objects, const Linked *prop_anims)
{
    Linked route;
    uint32_t i, size;
    const uint8_t *p;

    memset(b, 0, sizeof(*b));
    if (list == NULL || linked_parse(&b->list_file, list, list_size) != LINKED_OK)
        return 0;
    b->data = linked_find_name(&b->list_file, "Data");
    p = linked_find_name(&b->list_file, "Count");
    b->count = p ? rd32(p) : 0;
    for (i = 0; i < b->list_file.count; i++)
        if (linked_item(&b->list_file, i, &size) == b->data)
            b->data_count = size / BARRIER_SIZE;
    if (b->count < b->data_count)
        b->data_count = b->count;
    if (routing && linked_parse(&route, routing, routing_size) == LINKED_OK) {
        for (i = 0; i < route.count && i < ROUTE_SLICE_MAX; i++) {
            p = linked_item(&route, i, &size);
            if (p && size >= 8) {
                b->slice_bottom[i] = rdf(p);
                b->slice_top[i] = rdf(p + 4);
                b->slice_count = i + 1;
            }
        }
    }
    if (objects && prop_anims)
        prepare_prop_barriers(b, objects, prop_anims);
    return 1;
}

uint32_t barriers_add_props(const Barriers *b, uint32_t slice, const uint32_t *prop_state,
                            uint32_t *ids, uint32_t n, uint32_t max)
{
    uint32_t i, k;

    if (slice >= ROUTE_SLICE_MAX)
        return n;
    for (i = 0; i < b->slice_prop_count[slice]; i++) {
        uint32_t id = b->slice_prop[slice][i];
        uint32_t at = b->prop[id].table + b->prop[id].per_state * prop_state[id];

        /* The original does not check the state against the table. */
        for (k = 0; k < b->prop[id].per_state && n < max; k++)
            if (at + k < BARRIER_TABLE_MAX)
                ids[n++] = b->table[at + k];
    }
    return n;
}
