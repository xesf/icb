/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * sight.c
 *
 * Line of sight. Addresses are ICB's. Most of the arithmetic is x87 in
 * the original; here intermediates are doubles, stored as floats where
 * the original stores floats, so a ray that grazes a barrier's end can
 * come out differently.
 */
#include "sight.h"

#include <math.h>
#include <string.h>

#include "session.h"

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

/* MSVC's _ftol: toward zero. */
static int32_t ftol(double v)
{
    return (int32_t)(int64_t)v;
}

/* --- the map ----------------------------------------------------------- */

/* ICB 0x432e70. A slice item: bottom, top, xmin, xmax, zmin, zmax (floats),
 * the number of cells, cells per row, then a u32 offset per cell. A cell:
 * the number of barriers and the offset of their u32 ids. Offsets are from
 * the item. The bounds of the grid are the first slice's. */
int los_map_load(LosMap *m, const uint8_t *data, uint32_t size)
{
    uint32_t i, isize;
    const uint8_t *p;

    memset(m, 0, sizeof(*m));
    if (data == NULL || linked_parse(&m->file, data, size) != LINKED_OK || m->file.count == 0)
        return 0;
    p = linked_item(&m->file, 0, &isize);
    if (p == NULL || isize < 32 || rd32(p + 28) == 0)
        return 0;
    m->xmin = rdf(p + 8);
    m->xmax = rdf(p + 12);
    m->zmin = rdf(p + 16);
    m->zmax = rdf(p + 20);
    m->row = rd32(p + 28);
    m->x0 = ftol(m->xmin * 0.001);
    m->z0 = ftol(m->zmin * 0.001);
    m->slices = m->file.count < LOS_SLICE_MAX ? m->file.count : LOS_SLICE_MAX;
    for (i = 0; i < m->slices; i++) {
        const uint8_t *q = linked_item(&m->file, i, &isize);

        m->slice_bottom[i] = q && isize >= 8 ? rdf(q) : 0.0f;
        m->slice_top[i] = q && isize >= 8 ? rdf(q + 4) : 0.0f;
    }
    m->bottom = m->slice_bottom[0];
    m->top = m->slice_top[m->slices - 1];
    m->loaded = 1;
    return 1;
}

/* Cell bounds: top, bottom of the slice, then x and z ranges. */
typedef struct {
    float top, bottom, xmin, xmax, zmin, zmax;
} Cell;

/* 1000-unit cell index, rounding down. */
static int32_t cell_index(float v)
{
    if (v < 0.0f)
        return -1 - ftol((v - -1.0) * -0.001);
    return ftol(v * 0.001f);
}

/* ICB 0x432f50: the cell of a point; 0 when it is outside the grid. */
static int los_locate(const LosMap *m, const float p[3], int32_t idx[3], Cell *c)
{
    int32_t cx, cz;
    uint32_t k;

    if (p[0] < m->xmin || p[0] > m->xmax || p[2] < m->zmin || p[2] > m->zmax || p[1] < m->bottom ||
        p[1] > m->top)
        return 0;
    cx = cell_index(p[0]);
    c->xmin = (float)(1000 * cx);
    c->xmax = (float)(1000 * cx + 999);
    idx[0] = cx - m->x0;
    cz = cell_index(p[2]);
    c->zmin = (float)(1000 * cz);
    c->zmax = (float)(1000 * cz + 999);
    idx[2] = cz - m->z0;
    for (k = 0; k < m->slices && !(p[1] <= m->slice_top[k]); k++)
        ;
    if (k == m->slices)
        k = m->slices - 1;   /* cannot happen: p[1] <= top */
    idx[1] = (int32_t)k;
    c->bottom = m->slice_bottom[k];
    c->top = m->slice_top[k];
    return 1;
}

#define CELL_BARRIER_MAX 512

/* ICB 0x47ec10: the barriers of a cell, then those of the props on the
 * routing slice of the same index and on the floor height `level`. */
static uint32_t cell_barriers(Session *s, const int32_t idx[3], int32_t level, uint32_t *ids)
{
    const LosMap *m = &s->los;
    uint32_t size, n = 0, cell, off, count, list, i;
    const uint8_t *p = linked_item(&m->file, (uint32_t)idx[1], &size);

    if (p == NULL || size < 32 || idx[0] < 0 || idx[2] < 0)
        return 0;
    cell = (uint32_t)idx[0] + (uint32_t)idx[2] * rd32(p + 28);
    if (cell >= rd32(p + 24) || 32 + 4 * cell + 4 > size)
        return 0;
    off = rd32(p + 32 + 4 * cell);
    if (off + 8 > size)
        return 0;
    count = rd32(p + off);
    list = rd32(p + off + 4);
    for (i = 0; i < count && n < CELL_BARRIER_MAX && list + 4 * i + 4 <= size; i++)
        ids[n++] = rd32(p + list + 4 * i);
    n = barriers_add_props(&s->barriers, (uint32_t)idx[1], s->prop_state, ids, n, CELL_BARRIER_MAX);
    if (level != -1)
        n = barriers_add_props(&s->barriers, (uint32_t)level, s->prop_state, ids, n, CELL_BARRIER_MAX);
    return n;
}

/* ICB 0x422530: the index of the floor height under a point: the highest
 * height at or below y that has a floor holding x and z. -1 if none. */
static int32_t floor_level_at(const FloorWorld *fw, int32_t x, int32_t y, int32_t z)
{
    int32_t h = (int32_t)fw->height_count - 1;
    uint32_t i;

    while (h > -1 && !(y >= ftol(fw->height[h])))
        h--;
    for (; h > -1; h--)
        for (i = 0; i < fw->count; i++) {
            FloorRect r = floors_rect(fw, i);

            if ((double)ftol(fw->height[h]) == r.y && (double)x >= r.x1 && (double)x <= r.x2 &&
                (double)z >= r.z1 && (double)z <= r.z2)
                return h;
        }
    return -1;
}

/* ICB 0x47fe90: where two segments on the ground cross, by Franklin
 * Antonio's method (Graphics Gems III), with its rounding: the result
 * is moved half a unit away from the first point's side. Returns 1 if
 * they cross, 2 if parallel, 0 if not. a = x1, z1, x2, z2. */
static int segments_cross(const float a[4], const float b[4], float out[2])
{
    float ax = a[2] - a[0], bx = b[0] - b[2], ay = a[3] - a[1], by = b[1] - b[3];
    float lo, hi, cx, cy, d, e, f, num, off;

    out[0] = out[1] = 3.4028235e38f;
    if (ax >= 0.0f) {
        hi = a[2];
        lo = a[0];
    } else {
        hi = a[0];
        lo = a[2];
    }
    if (bx <= 0.0f) {
        if (hi < b[0] || b[2] < lo)
            return 0;
    } else if (hi < b[2] || b[0] < lo) {
        return 0;
    }
    if (ay < 0.0f) {
        hi = a[1];
        lo = a[3];
    } else {
        hi = a[3];
        lo = a[1];
    }
    if (by <= 0.0f) {
        if (hi < b[1] || b[3] < lo)
            return 0;
    } else if (hi < b[3] || b[1] < lo) {
        return 0;
    }
    cx = a[0] - b[0];
    cy = a[1] - b[1];
    f = ay * bx - by * ax;
    d = by * cx - cy * bx;
    if (f > 0.0f) {
        if (d < 0.0f || d > f)
            return 0;
    } else if (d > 0.0f || d < f) {
        return 0;
    }
    e = cy * ax - ay * cx;
    if (f > 0.0f) {
        if (e < 0.0f || e > f)
            return 0;
    } else if (e > 0.0f || e < f) {
        return 0;
    }
    if (fabs(f) < 1.175494350822288e-37)
        return 2;
    num = d * ax;
    off = (num < 0.0f) == (f < 0.0f) ? f * 0.5f : f * -0.5f;
    out[0] = (off + num) / f + a[0];
    num = d * ay;
    off = (num < 0.0f) == (f < 0.0f) ? f * 0.5f : f * -0.5f;
    out[1] = (off + num) / f + a[1];
    return 1;
}

/* ICB 0x47f1a0: the ray's height where it meets the barrier; 0 if that is
 * above or below the barrier. */
static int height_at(const float from[3], const float to[3], const Barrier *b, float hit[3])
{
    float hx = hit[0] - from[0], hz = hit[2] - from[2];
    float tx = to[0] - from[0], tz = to[2] - from[2];
    float y = (float)(sqrt(hx * hx + hz * hz) * (to[1] - from[1]) / sqrt(tx * tx + tz * tz) + from[1]);

    if (y < b->bottom || y > b->top)
        return 0;
    hit[1] = y;
    return 1;
}

/* The direction of the whole ray, kept by the tracer (+144..+162). */
typedef struct {
    float d[3], len2;
    uint8_t up[3];   /* x, y, z grow along the ray */
} Ray;

/* ICB 0x47ece0 and 0x47eea0: from p, the point just past the cell's wall
 * that the ray meets first. The side: 1/2 x down/up, 3/4 z up/down, 5/6
 * y up/down. An axis along which the rest of the ray moves less than one
 * unit is not crossed; the point is then 1.7e38, outside every grid. */
static void step_out(const Ray *r, const float p[3], const float to[3], const Cell *c, float out[3], int *side)
{
    float best = 1.7014117e38f, t;
    float dx = to[0] - p[0], dy = to[1] - p[1], dz = to[2] - p[2], v;

    *side = 0;
    if (fabs(r->d[0]) >= 9.999999974752427e-07) {
        *side = r->up[0] ? 2 : 1;
        best = (float)fabs(((r->up[0] ? c->xmax : c->xmin) - p[0]) * r->len2 / r->d[0]);
    }
    if (fabs(r->d[1]) >= 9.999999974752427e-07) {
        t = (float)fabs(((r->up[1] ? c->top : c->bottom) - p[1]) * r->len2 / r->d[1]);
        if (t < best) {
            best = t;
            *side = r->up[1] ? 5 : 6;
        }
    }
    if (fabs(r->d[2]) >= 9.999999974752427e-07) {
        t = (float)fabs(((r->up[2] ? c->zmax : c->zmin) - p[2]) * r->len2 / r->d[2]);
        if (t < best)
            *side = r->up[2] ? 3 : 4;
    }
    out[0] = out[1] = out[2] = 1.7014117e38f;
    switch (*side) {
    case 1:
    case 2:
        v = *side == 1 ? c->xmin - 1.0f : c->xmax + 1.0f;
        if (fabs(dx) >= 1.0) {
            t = (float)fabs((p[0] - v) / dx);
            out[0] = v;
            out[1] = dy * t + p[1];
            out[2] = dz * t + p[2];
        }
        break;
    case 3:
    case 4:
        v = *side == 3 ? c->zmax + 1.0f : c->zmin - 1.0f;
        if (fabs(dz) >= 1.0) {
            t = (float)fabs((p[2] - v) / dz);
            out[0] = dx * t + p[0];
            out[1] = dy * t + p[1];
            out[2] = v;
        }
        break;
    case 5:
    case 6:
        v = *side == 5 ? c->top + 1.0f : c->bottom - 1.0f;
        if (fabs(dy) >= 1.0) {
            t = (float)fabs((p[1] - v) / dy);
            out[0] = dx * t + p[0];
            out[1] = v;
            out[2] = dz * t + p[2];
        }
        break;
    }
}

/* ICB 0x47e600: is the ray from `from` to `to` clear of barriers that
 * stop `test`? It walks the grid cell by cell. In each cell it tests the
 * whole ray against the cell's barriers; before the last cell any hit
 * blocks, in the last cell only one nearer than the end. Leaving the grid,
 * passing through a floor between slices, or 100 cells, also block. */
static int trace(Session *s, const float from[3], const float to[3], uint32_t test)
{
    static uint32_t ids[CELL_BARRIER_MAX];
    float p[3], seg[4], hit[3] = { 0.0f, 0.0f, 0.0f };
    int32_t t[3], idx[3];
    Ray r;
    int steps = 0, k;

    for (k = 0; k < 3; k++) {
        r.up[k] = from[k] < to[k];
        r.d[k] = to[k] - from[k];
        p[k] = from[k];
        t[k] = ftol(to[k]);
    }
    r.len2 = r.d[0] * r.d[0] + r.d[1] * r.d[1] + r.d[2] * r.d[2];
    seg[0] = from[0];
    seg[1] = from[2];
    seg[2] = to[0];
    seg[3] = to[2];
    for (;;) {
        Cell c;
        int last, side;
        uint32_t n, i;
        float rest, rx, ry, rz, next[3];

        if (!s->los.loaded || !los_locate(&s->los, p, idx, &c))
            return 0;
        last = !(t[0] < ftol(c.xmin) || t[0] > ftol(c.xmax) || t[1] < ftol(c.bottom) || t[1] > ftol(c.top) ||
                 t[2] < ftol(c.zmin) || t[2] > ftol(c.zmax));
        n = cell_barriers(s, idx, floor_level_at(&s->floors, ftol(p[0]), ftol(p[1]), ftol(p[2])), ids);
        rx = to[0] - p[0];
        ry = to[1] - p[1];
        rz = to[2] - p[2];
        rest = rx * rx + ry * ry + rz * rz;
        for (i = 0; i < n; i++) {
            Barrier b;
            float bs[4], cross[2];

            if (!barriers_get(&s->barriers, ids[i], &b) || barrier_effect(b.type, test) == 2)
                continue;
            bs[0] = b.x1;
            bs[1] = b.z1;
            bs[2] = b.x2;
            bs[3] = b.z2;
            if (segments_cross(seg, bs, cross) != 1)
                continue;
            hit[0] = cross[0];
            hit[2] = cross[1];
            if (!height_at(from, to, &b, hit))
                continue;
            if (!last)
                return 0;
            rx = hit[0] - p[0];
            ry = hit[1] - p[1];
            rz = hit[2] - p[2];
            if (rx * rx + ry * ry + rz * rz < rest)
                return 0;
        }
        if (last)
            return 1;
        step_out(&r, p, to, &c, next, &side);
        memcpy(p, next, sizeof(p));
        if (side == 5 || side == 6) {
            for (i = 0; i < s->floors.count; i++) {
                FloorRect f = floors_rect(&s->floors, i);
                int32_t y = ftol(p[1]), fy = ftol(f.y), x = ftol(p[0]), z = ftol(p[2]);

                if (y <= fy + 1 && y >= fy - 1 && x >= ftol(f.x1) && x <= ftol(f.x2) && z >= ftol(f.z1) &&
                    z <= ftol(f.z2))
                    return 0;
            }
        }
        if (++steps == 100)
            return 0;
    }
}

/* --- who sees whom ----------------------------------------------------- */

/* ICB 0x4400a0 (the part that does not load files). */
void sight_init(Sight *si, uint32_t count)
{
    uint32_t i;

    memset(si, 0, sizeof(*si));
    si->per_cycle = 3;
    si->count = count < SIGHT_OBJECT_MAX ? count : SIGHT_OBJECT_MAX;
    for (i = 0; i < si->count; i++) {
        si->fov[i] = 180;
        si->height[i] = 100.0f;
        si->range[i] = 2000;
    }
    si->enabled = 1;   /* ICB 0x438940, the constructor */
    si->shadows = 1;
}

static uint8_t *bit_byte(uint8_t *table, uint32_t watcher, uint32_t object)
{
    uint32_t at = SIGHT_ROW * watcher + (object >> 3);

    return at < SIGHT_OBJECT_MAX * SIGHT_ROW ? table + at : NULL;
}

int sight_bit(const uint8_t *table, uint32_t watcher, uint32_t object)
{
    const uint8_t *b = bit_byte((uint8_t *)table, watcher, object);

    return b && (*b >> (object & 7) & 1);
}

static void set_bit(uint8_t *table, uint32_t watcher, uint32_t object, int on)
{
    uint8_t *b = bit_byte(table, watcher, object);

    if (b)
        *b = on ? (uint8_t)(*b | 1 << (object & 7)) : (uint8_t)(*b & ~(1 << (object & 7)));
}

/* ICB 0x4402d0 */
void sight_watch(Sight *si, uint32_t watcher, uint32_t object)
{
    if (watcher == object || watcher >= SIGHT_OBJECT_MAX || sight_bit(si->watches_bits, watcher, object))
        return;
    set_bit(si->watches_bits, watcher, object, 1);
    si->watches++;
    si->watching[watcher]++;
}

/* ICB 0x440340 */
void sight_unwatch(Sight *si, uint32_t watcher, uint32_t object)
{
    if (watcher >= SIGHT_OBJECT_MAX || !sight_bit(si->watches_bits, watcher, object))
        return;
    set_bit(si->watches_bits, watcher, object, 0);
    si->watches--;
    si->watching[watcher]--;
    set_bit(si->sees, watcher, object, 0);
}

/* ICB 0x440a50: the watcher stops seeing, and nobody sees it. */
void sight_suspend(Sight *si, uint32_t watcher)
{
    uint32_t i;

    if (watcher >= SIGHT_OBJECT_MAX)
        return;
    si->suspended[watcher] = 1;
    for (i = 0; i < si->count; i++) {
        set_bit(si->sees, i, watcher, 0);
        set_bit(si->sees, watcher, i, 0);
    }
}

/* ICB 0x440ef0: is (tx, tz) inside the watcher's field of view? pan is in
 * turns; fov in degrees. */
static int in_view(float x, float z, float pan, float tx, float tz, uint32_t fov)
{
    double dx = (float)(tx - x), dz = (float)(tz - z), p = pan * 6.2831855f, h, a, b;

    if (fov == 180)
        return sin(p) * dx + cos(p) * dz >= 0.0;
    h = (double)fov * 6.2831855f * 0.0027777778f;
    a = p - h * 0.5;
    b = p - h * -0.5;
    return sin(b) * dz - cos(b) * dx > 0.0 && cos(a) * dx - sin(a) * dz > 0.0;
}

/* ICB 0x441790: a table by weapon state; crouched eyes are lower. */
static int crouched(const Mega *m)
{
    return m->vox.ed ? m->weapon == 1 : m->weapon == 2 || m->weapon == 3;
}

int sight_test(Session *s, uint32_t watcher, uint32_t object, int skip_trace, int stance, int ignore_height)
{
    Sight *si = &s->sight;
    const ObjectLogic *w = &s->logic[watcher], *o = &s->logic[object];
    int w_mega = w->image_type == 1 && w->mega, o_mega = o->image_type == 1 && o->mega;
    float eye[3], to[3], pan, range, dx, dy, dz;

    if (!si->enabled)
        return 0;
    if (si->shadows && !si->sees_in_dark[watcher] && o->mega && o->mega->in_shadow &&
        !si->never_in_shadow[object])
        return 0;
    if (w_mega) {
        const Mega *m = w->mega;

        eye[0] = m->x;
        eye[2] = m->z;
        pan = w->pan;
        if (stance == 2 || (stance == 0 && crouched(m)))
            eye[1] = m->y - -61.0f;
        else if (stance == 0 || stance == 1)
            eye[1] = m->y - -160.0f;
        else
            eye[1] = 0.0f;   /* the original logs "illegal value" */
    } else {
        eye[0] = w->prop_x;
        eye[1] = w->prop_y;
        eye[2] = w->prop_z;
        pan = 0.0f;
    }
    if (o_mega) {
        to[0] = o->mega->x;
        to[2] = o->mega->z;
        to[1] = o->mega->y - (crouched(o->mega) ? -61.0f : -160.0f);
    } else {
        to[0] = o->prop_x;
        to[1] = o->prop_y;
        to[2] = o->prop_z;
    }
    if (!ignore_height && !(to[1] <= eye[1] + si->height[watcher] && to[1] >= eye[1] - si->height[watcher]))
        return 0;
    range = (float)si->range[watcher];
    dx = to[0] - eye[0];
    dy = to[1] - eye[1];
    dz = to[2] - eye[2];
    if (fabs(dy) > range || fabs(dx) > range || fabs(dz) > range)
        return 0;
    if (dx * dx + dy * dy + dz * dz > range * range)
        return 0;
    if (w_mega && si->fov[watcher] != 360) {
        if (!in_view(eye[0], eye[2], pan, to[0], to[2], si->fov[watcher]))
            return 0;
        if (skip_trace)
            return 1;
    }
    return trace(s, eye, to, BARRIER_TEST_SIGHT);
}

/* Not held, and not in the far-away modes 2..4. */
static int awake(const ObjectLogic *L)
{
    return L->status != OBJ_STATUS_HELD && !(L->mode >= 2 && L->mode <= 4);
}

/* Tests one pair and posts "line_of_sight" to the watcher when it starts
 * to see the object. */
static void update_pair(Session *s, uint32_t watcher, uint32_t object, int skip_trace)
{
    Sight *si = &s->sight;
    int now = sight_test(s, watcher, object, skip_trace, 0, 0);

    if (now == sight_bit(si->sees, watcher, object))
        return;
    set_bit(si->sees, watcher, object, now);
    if (now)
        events_post_to_object(&s->game->events, "line_of_sight", (int32_t)watcher, (int32_t)object);
}

/* ICB 0x440ae0: every cycle the player's watches; then, in turn, the
 * watches of up to per_cycle other watchers. A watcher whose target is
 * the player, and whom the player sees, sees the player without a ray
 * test if it is facing that way. */
static void sight_update(Session *s)
{
    Sight *si = &s->sight;
    uint32_t p = s->player_id >= 0 ? (uint32_t)s->player_id : 0, i, w, done = 0;

    /* The original reads player 0 when there is no live player (and logs
     * "no live player - must stop"). */
    if (p < si->count && si->watching[p] > 0 && !si->suspended[p] && s->logic[p].status != OBJ_STATUS_HELD)
        for (i = 0; i < si->count; i++) {
            if (i == p)
                continue;
            if (sight_bit(si->watches_bits, p, i) && s->logic[i].status != OBJ_STATUS_HELD)
                update_pair(s, p, i, 0);
            else
                set_bit(si->sees, p, i, 0);
        }

    w = si->next;
    while (done < si->per_cycle && done < si->watches) {
        if (w != p && si->watching[w] > 0 && !si->suspended[w]) {
            done++;
            if (awake(&s->logic[w]))
                for (i = 0; i < si->count; i++) {
                    if (i == w)
                        continue;
                    if (sight_bit(si->watches_bits, w, i) && !si->suspended[i] && awake(&s->logic[i]))
                        update_pair(s, w, i, i == p ? sight_bit(si->sees, p, w) : 0);
                    else
                        set_bit(si->sees, w, i, 0);
                }
        }
        if (++w == si->count)
            w = 0;
        if (w == si->next)
            break;
    }
    si->next = w;
}

void sight_cycle(Session *s)
{
    if (s->sight.count >= 2 && s->sight.enabled)
        sight_update(s);
}
