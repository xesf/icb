/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * barriers.c
 *
 * Barriers and the barriers of animating props. Addresses are ICB's.
 */
#include "barriers.h"

#include <stdio.h>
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

int barriers_get_line(const Barriers *b, uint32_t i, BarrierLine *out)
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
    out->pan = rdf(p + 28);
    out->c = rdf(p + 32);
    out->lstart = rdf(p + 36);
    out->lend = rdf(p + 40);
    out->nx = rdf(p + 44);
    out->nz = rdf(p + 48);
    return 1;
}

/* A routing box: z1, x1, z2, x2, then its lists (barriers.md). */
static int box_holds(const uint8_t *box, float x, float z)
{
    return x > rdf(box + 4) && x < rdf(box + 12) && z > rdf(box) && z < rdf(box + 8);
}

/* Slice i of pxwgrouting, or NULL. */
static const uint8_t *route_slice(const Barriers *b, uint32_t i, uint32_t *size)
{
    const uint8_t *p = i < b->slice_count ? linked_item(&b->route, i, size) : NULL;

    return p != NULL && *size >= 12 ? p : NULL;
}

/* Box j of a slice, or NULL. */
static const uint8_t *route_box(const uint8_t *slice, uint32_t size, uint32_t j)
{
    uint32_t off;

    if (j >= rd32(slice + 8) || 12 + 4 * j + 4 > size)
        return NULL;
    off = rd32(slice + 12 + 4 * j);
    /* 36 bytes up to its list of children, which may be empty. */
    return off + 36 <= size && 4 * (uint64_t)rd32(slice + off + 32) <= size - off - 36 ? slice + off : NULL;
}

/* ICB 0x40bb40 (in part): lists the prop on the routing box that holds
 * the start of one of its barriers. */
static void list_parent_prop(Barriers *b, uint32_t id, int32_t prop)
{
    Barrier bar;
    uint32_t i, j, size, k;
    const uint8_t *slice = NULL, *box;

    if (!barriers_get(b, id, &bar))
        return;
    for (i = 0; i < b->slice_count; i++)
        if (bar.bottom >= b->slice_bottom[i] && bar.bottom < b->slice_top[i])
            break;
    if (i == b->slice_count || (slice = route_slice(b, i, &size)) == NULL || prop < 0)
        return;
    for (j = 0; (box = route_box(slice, size, j)) != NULL; j++)
        if (box_holds(box, bar.x1, bar.z1))
            break;
    if (box == NULL || j >= ROUTE_PARENT_MAX)
        return;
    for (k = 0; k < b->parent_prop_count[i][j]; k++)
        if (b->parent_prop[i][j][k] == (uint8_t)prop)
            return;
    /* The original warns at 16 and writes on into the next box's list. */
    if (k < PARENT_PROP_MAX) {
        b->parent_prop[i][j][k] = (uint8_t)prop;
        b->parent_prop_count[i][j]++;
    }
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
 * done in the first pass. */
static void prepare_prop_barriers(Barriers *b, const Linked *objects, const Linked *anims)
{
    uint16_t scratch[400];
    uint32_t distinct = 0, i, j, f, k;

    memset(scratch, 0, sizeof(scratch));
    /* The first pass: the props by routing box, and a side effect on
     * scratch. */
    for (i = 0; i < anims->count; i++) {
        uint32_t size;
        const uint8_t *item = linked_item(anims, i, &size);
        const char *name = linked_name(anims, i);
        int32_t prop = name ? linked_find_hash(objects, hash_string(name)) : -1;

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
                list_parent_prop(b, id, prop);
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
    if (routing && linked_parse(&b->route, routing, routing_size) == LINKED_OK) {
        for (i = 0; i < b->route.count && i < ROUTE_SLICE_MAX; i++) {
            p = linked_item(&b->route, i, &size);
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

void barriers_mega_props(const Barriers *b, MegaBarriers *m, uint32_t slice, uint32_t parent,
                         const uint32_t *prop_state)
{
    uint32_t i, k;

    m->anim_count = 0;
    if (slice >= ROUTE_SLICE_MAX || parent >= ROUTE_PARENT_MAX)
        return;
    for (i = 0; i < b->parent_prop_count[slice][parent]; i++) {
        uint32_t id = b->parent_prop[slice][parent][i];
        uint32_t at = b->prop[id].table + b->prop[id].per_state * prop_state[id];

        for (k = 0; k < b->prop[id].per_state; k++)
            if (m->count + m->anim_count < MEGA_BARRIER_MAX && at + k < BARRIER_TABLE_MAX)
                m->ids[m->count + m->anim_count++] = b->table[at + k];
    }
}

/* Adds barrier ids to a list while their bottom is the slice's. The
 * original moves on in the list only after adding one: from the first
 * barrier of another height on, it tests that one again each time and
 * adds nothing more. Kept. */
static void add_box_list(const Barriers *b, const uint8_t *list, uint32_t n, float bottom, uint32_t *ids,
                         uint32_t *count)
{
    uint32_t i, at = 0;
    Barrier bar;

    for (i = 0; i < n; i++)
        if (barriers_get(b, rd32(list + 4 * at), &bar) && bar.bottom == bottom) {
            if (*count < MEGA_BARRIER_MAX)
                ids[(*count)++] = rd32(list + 4 * at);
            at++;
        }
}

int barriers_prepare_mega(const Barriers *b, MegaBarriers *m, float x, float h, float z, int player,
                          const uint32_t *prop_state, const char *who)
{
    const uint8_t *slice, *box = NULL;
    uint32_t size, j, i;
    float bottom;

    /* Still in the same box at the same height: the props only. */
    slice = route_slice(b, m->slice, &size);
    if (slice != NULL && h >= rdf(slice) && h < rdf(slice + 4) && m->parent != NULL &&
        box_holds(m->parent, x, z)) {
        barriers_mega_props(b, m, m->slice, m->parent_index, prop_state);
        return 1;
    }
    for (m->slice = 0; m->slice < b->slice_count; m->slice++) {
        slice = route_slice(b, m->slice, &size);
        if (slice != NULL && h >= rdf(slice) && h < rdf(slice + 4))
            break;
    }
    if (m->slice == b->slice_count) {
        /* The original warns and goes on past the last slice. */
        fprintf(stderr, "%s: Prepare_megas_route_barriers ran out of slices\n", who);
        m->slice = 0;
        m->parent = NULL;
        m->count = m->nudge_count = m->anim_count = 0;
        return 0;
    }
    bottom = rdf(slice);
    for (j = 0; (box = route_box(slice, size, j)) != NULL; j++)
        if (box_holds(box, x, z))
            break;
    if (box == NULL) {
        m->parent = NULL;
        m->count = m->nudge_count = m->anim_count = 0;
        return 0;
    }
    m->parent = box;
    m->parent_index = j;
    m->count = 0;
    m->anim_count = 0;
    add_box_list(b, box + rd32(box + 20), rd32(box + 16), bottom, m->ids, &m->count);
    if (player) {
        const uint8_t *list = box + rd32(box + 28);
        uint32_t at = 0;

        /* Here too the list moves on only after an id is added. */
        m->nudge_count = 0;
        for (i = 0; i < rd32(box + 24); i++) {
            Barrier bar;
            uint32_t id = rd32(list + 4 * at);

            if (!barriers_get(b, id, &bar))
                continue;
            if (bar.type == 6) {
                if (bar.bottom != bottom)
                    continue;
                if (m->count < MEGA_BARRIER_MAX)
                    m->ids[m->count++] = id;
                at++;
            } else if (bar.type >= 7) {
                if (bar.bottom != bottom)
                    continue;
                if (m->nudge_count < MEGA_BARRIER_MAX)
                    m->nudge[m->nudge_count++] = id;
                at++;
            } else {
                fprintf(stderr, "%s: illegal barrier [%u], special list - type %u\n", who, id, bar.type);
            }
        }
    }
    for (i = 0; i < rd32(box + 32); i++) {
        const uint8_t *child = box + rd32(box + 36 + 4 * i);
        uint32_t k;

        /* Every barrier of a child box, whatever came before. */
        for (k = 0; k < rd32(child + 16); k++) {
            Barrier bar;
            uint32_t id = rd32(child + 20 + 4 * k);

            if (barriers_get(b, id, &bar) && bar.bottom == bottom && m->count < MEGA_BARRIER_MAX)
                m->ids[m->count++] = id;
        }
    }
    barriers_mega_props(b, m, m->slice, j, prop_state);
    if (m->count + m->anim_count >= MEGA_BARRIER_MAX)
        fprintf(stderr, "[%s] finds too many barriers - found %u + %u, max %d\n", who, m->count, m->anim_count,
                MEGA_BARRIER_MAX);
    return 1;
}

/* ICB 0x40b540. The original reads past the last slice when none holds h
 * ("ran out of slices"); here that gives NULL. */
const uint8_t *barriers_route_box(const Barriers *b, float x, float h, float z, uint32_t *size)
{
    int32_t i = slice_of(b, h);
    const uint8_t *slice, *box;
    uint32_t n, j;

    if (i < 0 || (slice = route_slice(b, (uint32_t)i, &n)) == NULL)
        return NULL;
    for (j = 0; (box = route_box(slice, n, j)) != NULL; j++)
        if (box_holds(box, x, z)) {
            *size = n - (uint32_t)(box - slice);
            return box;
        }
    return NULL;   /* "x %3.1f z %3.1f has no parent box" */
}
