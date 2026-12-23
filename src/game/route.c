/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * route.c
 *
 * Making and following a character's route. The builder is a visibility
 * graph: the barrier lines near the way are listed, their ends pushed out
 * by the character's clearance; the builder finds which ends see which,
 * step by step outwards from the end, then takes the shortest chain from
 * the start. See docs/engine/route.md.
 */
#include "route.h"
#include "session.h"
#include "motion.h"
#include "raj.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define TWO_PI ((double)6.2831855f)

/* The animation types routing plays (anim.c). In Cold Blood loops one
 * walk or run animation; El Dorado alternates half strides, left and
 * right. */
enum {
    ICB_WALK = 0, ICB_WALK_TO_STAND = 1, ICB_WALK_TO_OTHER_STAND = 2, ICB_RUN = 12,
    ED_WALK_LEFT = 0, ED_RUN_LEFT = 1, ED_WALK_RIGHT = 2, ED_WALK_RIGHT_TO_STAND = 3,
    ED_WALK_LEFT_TO_STAND = 4, ED_RUN_RIGHT = 14
};

static float rdf(const uint8_t *p)
{
    float f;
    uint32_t v = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;

    memcpy(&f, &v, 4);
    return f;
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* --- the builder ------------------------------------------------------ */

/* ICB 0x45dc20: pushes both ends of the line (a, b) out along it by k.
 * 0 for a line of no length, which is kept as it is. */
static int extend(float *a, float *b, int32_t k)
{
    double lx, lz, hx, hz, dx, dz, len2, len, ux, uz;
    int swap = 0;

    if (a[0] < b[0]) {
        lx = a[0]; lz = a[1]; hx = b[0]; hz = b[1];
    } else {
        lx = b[0]; lz = b[1]; hx = a[0]; hz = a[1];
        swap = 1;
    }
    dx = hx - lx;
    dz = hz - lz;
    len2 = dx * dx + dz * dz;
    if (len2 <= 0.0)
        return 0;
    len = sqrt(len2);
    ux = dx * (double)k / len;
    uz = dz * (double)k / len;
    if (swap) {
        a[0] = (float)(ux + hx);
        a[1] = (float)(uz + hz);
        b[0] = (float)(lx - ux);
        b[1] = (float)(lz - uz);
    } else {
        a[0] = (float)(lx - ux);
        a[1] = (float)(lz - uz);
        b[0] = (float)(ux + hx);
        b[1] = (float)(uz + hz);
    }
    return 1;
}

/* ICB 0x45d390: adds a line (x1, z1, x2, z2), its ends pushed out. */
static void add_line(RouteBuilder *b, const float *line)
{
    if (b->n + 2 > ROUTE_NODES - 2) {
        /* The original warns at 255 and writes on. */
        fprintf(stderr, "route: too many barriers (%u)\n", b->n + 2);
        return;
    }
    b->p[b->n][0] = line[0];
    b->p[b->n][1] = line[1];
    b->p[b->n + 1][0] = line[2];
    b->p[b->n + 1][1] = line[3];
    b->n += 2;
    if (!extend(b->p[b->n - 2], b->p[b->n - 1], b->clearance))
        fprintf(stderr, "route: extrapolate line failed on line %3.2f %3.2f  %3.2f %3.2f\n",
                line[0], line[1], line[2], line[3]);
}

/* ICB 0x45dd30: do the segments (x1, y1)-(x2, y2) and (x3, y3)-(x4, y4)
 * cross? A box test, then the sides; parallel lines do not. The
 * original's rounding is kept: the differences and the denominator are
 * stored as floats, the products are not. */
static int lines_cross(float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4)
{
    float ax = (float)((double)x2 - x1), bx = (float)((double)x3 - x4);
    float ay = (float)((double)y2 - y1), by = (float)((double)y3 - y4);
    float lo, hi, cx, cy, ff;
    double cyd, f, d, e;

    if ((double)x2 - x1 < 0.0) {
        lo = x2;
        hi = x1;
    } else {
        lo = x1;
        hi = x2;
    }
    if ((double)x3 - x4 > 0.0) {
        if (hi < x4 || x3 < lo)
            return 0;
    } else if (hi < x3 || x4 < lo) {
        return 0;
    }
    if ((double)y2 - y1 < 0.0) {
        lo = y2;
        hi = y1;
    } else {
        lo = y1;
        hi = y2;
    }
    if ((double)y3 - y4 > 0.0) {
        if (hi < y4 || y3 < lo)
            return 0;
    } else if (hi < y3 || y4 < lo) {
        return 0;
    }
    cx = (float)((double)x1 - x3);
    cyd = (double)y1 - y3;
    cy = (float)cyd;
    f = (double)ay * bx - (double)by * ax;
    ff = (float)f;
    d = (double)by * cx - cyd * bx;
    if (f > 0.0) {
        if (d < 0.0 || d > ff)
            return 0;
    } else if (d > 0.0 || d < ff) {
        return 0;
    }
    e = (double)cy * ax - (double)ay * cx;
    if (ff > 0.0f) {
        if (e < 0.0 || e > ff)
            return 0;
    } else if (e > 0.0 || e < ff) {
        return 0;
    }
    return fabs((double)ff) >= 1.1754943508222875e-37;
}

/* ICB 0x464440: Cohen-Sutherland outcode against (x1, z1, x2, z2). */
static int outcode(const int32_t *r, int32_t x, int32_t z)
{
    int c = 0;

    if (x < r[0])
        c = 1;
    else if (x > r[2])
        c = 2;
    if (z < r[1])
        return c | 8;
    if (z > r[3])
        c |= 4;
    return c;
}

/* ICB 0x464170 (through 0x45df70): does the segment touch the square?
 * Clipped Cohen-Sutherland style, with an early yes when a clipped point
 * lies on the square's edge. */
static int touches(const int32_t *r, int32_t x1, int32_t z1, int32_t x2, int32_t z2)
{
    int c1 = outcode(r, x1, z1), c2 = outcode(r, x2, z2), c;
    int32_t x = x1, z = z1;

    while (c1 | c2) {
        if (c1 & c2)
            return 0;
        c = c1 ? c1 : c2;
        if (c & 8) {
            x = x1 + (int32_t)((double)(x2 - x1) * (double)(r[1] - z1) / (double)(z2 - z1));
            if (x >= r[0] && x <= r[2])
                return 1;
            z = r[1];
        } else if (c & 4) {
            x = x1 + (int32_t)((double)(x2 - x1) * (double)(r[3] - z1) / (double)(z2 - z1));
            if (x >= r[0] && x <= r[2])
                return 1;
            z = r[3];
        } else if (c & 2) {
            z = z1 + (int32_t)((double)(z2 - z1) * (double)(r[2] - x1) / (double)(x2 - x1));
            if (z <= r[3] && z >= r[1])
                return 1;
            x = r[2];
        } else if (c & 1) {
            z = z1 + (int32_t)((double)(z2 - z1) * (double)(r[0] - x1) / (double)(x2 - x1));
            if (z <= r[3] && z >= r[1])
                return 1;
            x = r[0];
        }
        if (c == c1) {
            x1 = x;
            z1 = z;
            c1 = outcode(r, x1, z1);
        } else {
            x2 = x;
            z2 = z;
            c2 = outcode(r, x2, z2);
        }
    }
    return 1;
}

/* A barrier's line, if it is on height h; and, while the builder is
 * limited, only if it touches the square. ICB 0x40a880, inner loop. */
static void add_barrier_at(Session *s, uint32_t id, float h)
{
    RouteBuilder *b = &s->route_builder;
    Barrier bar;
    float line[4];

    if (!barriers_get(&s->barriers, id, &bar) || bar.bottom != h)
        return;
    if (b->limited && !touches(b->limit, (int32_t)bar.x1, (int32_t)bar.z1, (int32_t)bar.x2, (int32_t)bar.z2))
        return;
    line[0] = bar.x1;
    line[1] = bar.z1;
    line[2] = bar.x2;
    line[3] = bar.z2;
    add_line(b, line);
}

/* ICB 0x40a810: all the barriers of the routing box at (x, z), whatever
 * their height. */
static void add_box_barriers(Session *s, float x, float h, float z)
{
    uint32_t size, n, off, i;
    const uint8_t *box = barriers_route_box(&s->barriers, x, h, z, &size);
    Barrier bar;
    float line[4];

    if (box == NULL)
        return;
    n = rd32(box + 16);
    off = rd32(box + 20);
    for (i = 0; i < n && off + 4 * i + 4 <= size; i++) {
        if (!barriers_get(&s->barriers, rd32(box + off + 4 * i), &bar))
            continue;
        line[0] = bar.x1;
        line[1] = bar.z1;
        line[2] = bar.x2;
        line[3] = bar.z2;
        add_line(&s->route_builder, line);
    }
}

/* ICB 0x40a880: _barrier_handler::Form_route_barrier_list. From (x1, z1)
 * to (x2, z2) at height h: when both lie in one routing box, the
 * barriers on height h of its child boxes that overlap the rectangle of
 * the two points, then the box's own four sides; else the barriers of
 * the two boxes (0x40a810).
 *
 * The original goes on to grow the rectangle by boxes that overlap it on
 * one axis only, but the tests that pick them need an overlap on both,
 * which the first test has already taken, and the code reads through the
 * pointer it has just cleared: that part can never run. */
static void route_barrier_list(Session *s, float x1, float h, float z1, float x2, float z2)
{
    uint32_t size1 = 0, size2 = 0, nchild, i, k, n;
    const uint8_t *box = barriers_route_box(&s->barriers, x1, h, z1, &size1);
    const uint8_t *end = barriers_route_box(&s->barriers, x2, h, z2, &size2);
    float xmin, xmax, zmin, zmax, line[4];

    if (box == NULL)
        box = end, size1 = size2;
    if (end == NULL)
        end = box;
    if (box == NULL) {
        fprintf(stderr, "_barrier_handler::Form_route_barrier_list start and end not on floor - %s\n",
                object_name(&s->obj[s->cur_id]));
        return;
    }
    if (box != end) {
        add_box_barriers(s, x2, h, z2);
        add_box_barriers(s, x1, h, z1);
        return;
    }
    nchild = rd32(box + 32);
    if (nchild > 32) {
        fprintf(stderr, "_barrier_handler::Form_route_barrier_list too many children\n");
        nchild = 32;   /* the original writes past its list of 32 */
    }
    if (x1 < x2) {
        xmin = x1;
        xmax = x2;
    } else {
        xmin = x2;
        xmax = x1;
    }
    if (z1 < z2) {
        zmin = z1;
        zmax = z2;
    } else {
        zmin = z2;
        zmax = z1;
    }
    for (i = 0; i < nchild && 36 + 4 * i + 4 <= size1; i++) {
        uint32_t off = rd32(box + 36 + 4 * i);
        const uint8_t *c = box + off;

        if (off + 20 > size1)
            continue;
        /* +0 z1, +4 x1, +8 z2, +12 x2 */
        if (rdf(c + 12) < xmin || rdf(c + 4) > xmax || rdf(c + 8) < zmin || rdf(c) > zmax)
            continue;
        n = rd32(c + 16);
        for (k = 0; k < n && off + 20 + 4 * k + 4 <= size1; k++)
            add_barrier_at(s, rd32(c + 20 + 4 * k), h);
    }
    /* The box's sides, as lines x, z, x, z. */
    line[0] = rdf(box + 4); line[1] = rdf(box);     line[2] = rdf(box + 4);  line[3] = rdf(box + 8);
    add_line(&s->route_builder, line);
    line[0] = rdf(box + 12); line[1] = rdf(box);    line[2] = rdf(box + 12); line[3] = rdf(box + 8);
    add_line(&s->route_builder, line);
    line[0] = rdf(box + 4); line[1] = rdf(box);     line[2] = rdf(box + 12); line[3] = rdf(box);
    add_line(&s->route_builder, line);
    line[0] = rdf(box + 4); line[1] = rdf(box + 8); line[2] = rdf(box + 12); line[3] = rdf(box + 8);
    add_line(&s->route_builder, line);
}

#define BIT(row, i) ((row)[(i) >> 3] & (1u << ((i) & 7)))
#define SET(row, i) ((row)[(i) >> 3] |= (uint8_t)(1u << ((i) & 7)))

/* ICB 0x45da30: the search, from point `node` back towards the end
 * through the points that see it; dist is the way so far. Keeps the
 * shortest chain that reaches the end. */
static void search(RouteBuilder *b, uint32_t node, float dist, uint32_t depth)
{
    uint32_t v, i;

    b->stack[depth] = (uint8_t)node;
    for (v = 0; v < b->n; v++) {
        double dx, dz, total;
        float len;

        if (!BIT(b->sees[v], node))
            continue;
        dx = (double)b->p[v][0] - b->p[node][0];
        dz = (double)b->p[v][1] - b->p[node][1];
        len = (float)sqrt(dx * (double)(float)dx + dz * dz);
        if (v != b->n - 1) {
            if (depth + 1 < ROUTE_NODES)
                search(b, v, (float)((double)len + dist), depth + 1);
            continue;
        }
        total = (double)len + dist;   /* "hit the target" */
        if (total < b->best) {
            b->best = (float)total;
            b->count = depth + 1;
            for (i = 0; i <= depth; i++) {
                b->route[i][0] = b->p[b->stack[i]][0];
                b->route[i][1] = b->p[b->stack[i]][1];
            }
        }
    }
}

/* ICB 0x45d570: the route from (x1, z1) to (x2, z2) round the lines
 * added. Returns 0 when found (b->count + 1 points in b->route). */
static int calc(RouteBuilder *b, float x1, float z1, float x2, float z2)
{
    uint32_t n, i, k, v, lev, end;

    b->p[b->n][0] = x1;
    b->p[b->n][1] = z1;
    b->p[b->n + 1][0] = x2;
    b->p[b->n + 1][1] = z2;
    b->n += 2;
    n = b->n;
    end = n - 1;
    for (i = 0; i < n; i++) {
        memset(b->sees[i], 0, (n + 7) >> 3);
        memset(b->layer[i], 0, (n + 7) >> 3);
    }
    memset(b->reached, 0, n);
    memset(b->fresh, 0, n);
    /* The points that see the end; the start among them: a straight line. */
    for (i = 0; i < n - 1; i++) {
        for (k = 0; k < n - 2; k += 2)
            if (k != (i & ~1u) && lines_cross(b->p[i][0], b->p[i][1], b->p[end][0], b->p[end][1],
                                              b->p[k][0], b->p[k][1], b->p[k + 1][0], b->p[k + 1][1]))
                break;
        if (k != n - 2)
            continue;
        if (i == n - 2) {   /* "straight line hit" */
            b->count = 1;
            b->route[0][0] = x1;
            b->route[0][1] = z1;
            b->route[1][0] = x2;
            b->route[1][1] = z2;
            return 0;
        }
        b->reached[i] = 1;
        SET(b->sees[end], i);
        SET(b->layer[0], i);
    }
    /* Step by step: the points that see those found at the step before.
     * Only line ends are looked from; the start is never marked reached,
     * so every step may find it. */
    for (lev = 1; lev < n - 1; lev++) {
        for (v = 0; v < n - 2; v++) {
            if (!BIT(b->layer[lev - 1], v))
                continue;
            for (i = 0; i < n - 1; i++) {
                if (b->reached[i])
                    continue;
                for (k = 0; k < n - 2; k += 2)
                    if (k != (i & ~1u) && k != (v & ~1u)
                            && lines_cross(b->p[i][0], b->p[i][1], b->p[v][0], b->p[v][1],
                                           b->p[k][0], b->p[k][1], b->p[k + 1][0], b->p[k + 1][1]))
                        break;
                if (k != n - 2)
                    continue;
                SET(b->sees[v], i);
                SET(b->layer[lev], i);
                if (i == n - 2)
                    break;
                b->fresh[i] = 1;
            }
        }
        for (i = 0; i < n; i++)
            if (b->fresh[i]) {
                b->reached[i] = 1;
                b->fresh[i] = 0;
            }
    }
    b->count = 0;
    b->best = 3.40282347e+38f;
    search(b, n - 2, 0.0f, 0);
    b->route[b->count][0] = x2;
    b->route[b->count][1] = z2;
    return b->count == 0;
}

/* --- a character's route ---------------------------------------------- */

static const uint8_t *anim_raj(Session *s, uint32_t id, uint32_t type, uint32_t *frames)
{
    Mega *m = s->logic[id].mega;
    uint32_t size = 0;
    const uint8_t *raj;

    *frames = 0;
    if (m == NULL || !vox_has(&m->vox, type))
        return NULL;
    raj = vox_raj(&m->vox, type, &size);
    *frames = raj ? raj_frames(raj, size) : 0;
    return *frames ? raj : NULL;
}

/* ICB 0x434b60: plays animation `type` from the frame whose leg value is
 * nearest the one now shown, if nearer than `best`. Returns the nearest
 * difference found (or best). */
static int32_t switch_anim(Session *s, uint32_t type, int32_t best)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    uint32_t frames, nf, f;
    const uint8_t *raj = anim_raj(s, s->cur_id, (uint32_t)L->anim, &frames);
    const uint8_t *to = anim_raj(s, s->cur_id, type, &nf);
    int32_t leg;

    if (raj == NULL || L->anim_step >= frames || to == NULL) {
        /* The original stops on a missing file. */
        fprintf(stderr, "engine finds anim %d missing for object [%s]\n", to == NULL ? (int)type : L->anim,
                object_name(&s->obj[s->cur_id]));
        return best;
    }
    leg = raj_frame_leg(raj, L->anim_step);
    if (nf == 1) {
        L->anim = (int32_t)type;
        L->anim_step = 0;
        return best;
    }
    for (f = 0; f < nf - 1; f++) {
        int32_t d = raj_frame_leg(to, f) - leg;

        if (d < 0)
            d = -d;
        if (d < best) {
            best = d;
            L->anim = (int32_t)type;
            L->anim_step = f;
        }
    }
    return best;
}

/* ICB 0x434ac0: into animation a or b, whichever has the nearer leg
 * frame (a when as near), then `then`. Without a: `then` at once. */
static void step_into(Session *s, uint32_t a, uint32_t b, uint32_t then)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;
    int32_t d;

    if (!vox_has(&m->vox, a)) {
        L->anim_step = 0;
        L->anim = (int32_t)then;
        return;
    }
    m->next_anim = (int32_t)then;
    d = switch_anim(s, a, 1000000);
    if (vox_has(&m->vox, b))
        switch_anim(s, b, d);
}

/* ICB 0x434f80: one frame of the animation, in place; at its end, the
 * next one asked for, or 1 when there is none. */
static int frame_in_place(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;
    uint32_t frames;

    if (anim_raj(s, s->cur_id, (uint32_t)L->anim, &frames) == NULL || frames < 2)
        return 1;
    if (L->anim_step + 1 == frames - 1) {
        if (m->next_anim == anim_slots(m->vox.ed)->none)
            return 1;
        L->anim_step = 0;
        L->anim = m->next_anim;
        m->next_anim = anim_slots(m->vox.ed)->none;
        return 0;
    }
    L->anim_step = (L->anim_step + 1) % (frames - 1);
    return 0;
}

/* ICB 0x468c60: the leg to the route's point `at` from (x, z): its
 * length, and the pan. A change of more than 0.1 of a turn is taken at
 * once, and the drawn pan follows a tenth of a turn a cycle
 * (route_turn). */
static void start_leg(Session *s, float x, float z, Route *r)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;
    const float *p = r->point[r->at];
    double dx = (double)x - p[0], dz = (double)z - p[1], to, d;

    r->left = (float)sqrt(dx * (double)(float)dx + dz * dz);
    L->turning = 0;
    m->turn_left = 0.0f;
    if (m->backwards) {
        dx = (double)x - p[0];
        dz = (double)z - p[1];
    } else {
        dx = (double)p[0] - x;
        dz = (double)p[1] - z;
    }
    to = direction_of((float)dz, (float)dx);
    d = to - L->pan;
    if (fabs(d) <= 0.1) {
        L->pan = (float)to;
        return;
    }
    if (d > 0.5)
        d -= 1.0;
    else if (d < -0.5)
        d -= -1.0;
    m->turn_up = !(d < 0.0);
    m->turn_left = (float)fabs(d);
    L->draw_pan = L->pan;
    L->turning = 1;
    m->route_pan = (float)to;
    L->pan = (float)to;
}

/* ICB 0x467040: create_initial_route. */
static void create(Session *s, int barriers)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;
    Route *r = &m->path;
    RouteBuilder *b = &s->route_builder;
    uint32_t i, n;

    /* ICB 0x466fe0: within 10 on both axes, it is put there. */
    if (!(fabs((double)r->from_x - r->to_x) >= 10.0 || fabs((double)r->from_z - r->to_z) >= 10.0)) {
        m->x = r->to_x;
        m->z = r->to_z;
        r->result = 2;   /* "no route required" */
        return;
    }
    b->clearance = m->clearance;
    m->route_active = 1;
    b->n = 0;
    if (barriers == 0)
        route_barrier_list(s, r->from_x, r->y, r->from_z, r->to_x, r->to_z);
    else if (barriers == 1)
        add_box_barriers(s, r->to_x, r->y, r->to_z);
    if (calc(b, r->from_x, r->from_z, r->to_x, r->to_z)) {
        r->result = 0;   /* "route failed" */
        return;
    }
    /* ICB 0x45d4c0: _prim_route_builder::Give_route. */
    n = b->count + 1;
    if (n >= ROUTE_POINTS) {
        fprintf(stderr, "route too big (%u points)\n", n);
        n = ROUTE_POINTS;
    }
    r->count = n;
    r->at = 1;
    for (i = 0; i < n; i++) {
        r->point[i][0] = b->route[i][0];
        r->point[i][1] = b->route[i][1];
    }
    b->count = 0;
    /* ICB 0x45d440 then keeps a copy of the builder's lines with the
     * route (unless barriers is 3); nothing reads it back. */
    if (L->pan >= 0.5f)
        L->pan = (float)((double)L->pan - 1.0f);
    else if (L->pan <= -0.5f)
        L->pan = (float)((double)L->pan - -1.0f);
    start_leg(s, m->x, m->z, r);
    r->result = 3;
}

void route_new_cycle(Session *s)
{
    s->route_made = 0;
}

int route_busy(const Session *s)
{
    return s->first_cycle ? 0 : s->route_made;
}

int route_make(Session *s, int32_t *result, int32_t x, int32_t z, int run, int barriers, int end_stand)
{
    int ed = s->game->el_dorado;
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;
    Route *r = &m->path;

    s->route_made = 1;
    /* In Cold Blood only: the armed player makes no route. */
    if (!ed && (int32_t)s->cur_id == s->player_id && (m->weapon == 1 || m->weapon == 3) /* ICB 0x441780 */) {
        *result = 1;
        return 0;
    }
    /* ICB 0x467430: the old route goes. */
    r->count = 0;
    r->done = 0;
    /* run, walk; El Dorado starts on the right foot */
    r->anim = ed ? (run ? ED_RUN_RIGHT : ED_WALK_RIGHT) : (run ? ICB_RUN : ICB_WALK);
    m->motion = run ? 1 : 0;  /* ICB 0x435040 */
    r->from_x = m->x;
    r->from_z = m->z;
    r->to_x = (float)x;
    r->to_z = (float)z;
    r->y = m->y;
    r->end_stand = end_stand != 0;
    r->end_stand_still = 0;
    r->state = 2;
    create(s, barriers);
    if (r->result == 0) {
        *result = 0;
        return 0;
    }
    if (r->result == 2) {
        *result = 1;
        return 0;
    }
    L->looping = 2;
    if (ed)
        m->right_stride = 1;
    return 1;
}

int route_approach(Session *s, float x, float z, int back)
{
    Mega *m = s->logic[s->cur_id].mega;
    Route *r = &m->path;
    RouteBuilder *b = &s->route_builder;

    r->count = 0;
    r->done = 0;
    if (s->game->el_dorado) {
        r->anim = back ? anim_type(1, "step_backward") : m->motion ? ED_RUN_RIGHT : ED_WALK_RIGHT;
        if (back)
            s->logic[s->cur_id].anim = r->anim;
    } else {
        r->anim = back ? anim_type(0, "step_backward") : m->motion ? ICB_RUN : ICB_WALK;
    }
    r->from_x = m->x;
    r->from_z = m->z;
    r->to_x = x;
    r->to_z = z;
    r->y = m->y;
    r->end_stand = 0;
    r->end_stand_still = 1;
    r->state = 2;
    b->limited = 1;
    b->limit[0] = (int32_t)x - 500;
    b->limit[1] = (int32_t)z - 500;
    b->limit[2] = (int32_t)x + 500;
    b->limit[3] = (int32_t)z + 500;
    create(s, 0);
    b->limited = 0;
    s->route_made = 1;
    if (r->result == 0)
        create(s, 3);   /* straight at it */
    return r->result != 2;
}

/* ICB 0x468710: one frame along the route: the animation's step, turned
 * by the pan, unless it would pass the point, which is then taken. Next
 * point at the end of a leg; 1 at the end of the route. */
static int step(Session *s, Route *r)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;
    uint32_t frames;
    const uint8_t *raj;
    int32_t cx, cz, nx, nz;
    double a, c, sn, x, z, ddx, ddz, moved;
    float dx, dz;

    if (r->count == 0) {     /* no way was found; the original walks through stale points */
        r->done = 1;
        return 1;
    }
    if (r->left == 0.0f) {   /* "end of seg" */
        if (r->at == r->count - 1) {
            r->done = 1;     /* "end of route" */
            return 1;
        }
        r->at++;
        start_leg(s, m->x, m->z, r);
    }
    /* In Cold Blood only: into the walk or run. El Dorado plays out the
     * animation it has, then strides (below). */
    if (!s->game->el_dorado && L->anim != r->anim) {
        switch_anim(s, (uint32_t)r->anim, 1000000);
        L->anim = r->anim;
    }
    raj = anim_raj(s, s->cur_id, (uint32_t)L->anim, &frames);
    if (raj == NULL || frames < 2 || L->anim_step + 1 >= frames) {
        /* The original stops: "Illegal frame". */
        fprintf(stderr, "[%s] route: anim %d, illegal frame %u of %u\n", object_name(&s->obj[s->cur_id]), (int)L->anim,
                L->anim_step, frames);
        return 0;
    }
    raj_org_xz(raj, L->anim_step + 1, &nx, &nz);
    raj_org_xz(raj, L->anim_step, &cx, &cz);
    a = (double)L->pan * TWO_PI;
    c = cos(a);
    sn = sin(a);
    dx = (float)((double)(float)nx - cx);
    dz = (float)((double)(float)nz - cz);
    x = sn * dz + c * dx + m->x;
    z = (double)(float)c * dz - (double)(float)sn * dx + m->z;
    ddx = x - m->x;
    ddz = z - m->z;
    moved = sqrt(ddx * (double)(float)ddx + ddz * (double)(float)ddz);
    if (moved <= r->left) {
        m->x = (float)x;
        m->z = (float)z;
        r->left = (float)((double)r->left - (float)moved);
    } else {
        m->x = r->point[r->at][0];
        m->z = r->point[r->at][1];
        r->left = 0.0f;
    }
    if (!s->game->el_dorado || m->backwards) {
        L->anim_step = (L->anim_step + 1) % (frames - 1);
        return 0;
    }
    /* ED 0x462400: at the end of a half stride, the other foot's. */
    if (++L->anim_step != frames - 1)
        return 0;
    L->anim_step = 0;
    if (m->motion != 1)
        L->anim = m->right_stride ? ED_WALK_LEFT : ED_WALK_RIGHT;
    else
        L->anim = m->right_stride ? ED_RUN_LEFT : ED_RUN_RIGHT;
    m->right_stride = !m->right_stride;
    return 0;
}

int route_follow(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;
    Route *r = &m->path;

    if (m->turn_left != 0.0f && !L->turning) {
        motion_turn(s, s->cur_id, (uint32_t)anim_slots(m->vox.ed)->turn, 1);
        return 0;
    }
    if (r->done)
        return r->end_stand ? motion_frame_or_next(s, s->cur_id) : frame_in_place(s);
    if (!step(s, r))
        return 0;
    if (r->end_stand || r->end_stand_still) {
        if (s->game->el_dorado)
            step_into(s, ED_WALK_RIGHT_TO_STAND, ED_WALK_LEFT_TO_STAND, (uint32_t)anim_slots(1)->stand);
        else
            step_into(s, ICB_WALK_TO_STAND, ICB_WALK_TO_OTHER_STAND, (uint32_t)anim_slots(0)->stand);
        return r->end_stand ? motion_frame_or_next(s, s->cur_id) : frame_in_place(s);
    }
    m->route_active = 0;
    return 1;
}

void route_turn(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;
    float d = m->turn_up ? 0.1f : -0.1f;
    double ad = fabs((double)d);

    if (ad < m->turn_left) {
        L->draw_pan = (float)((double)d + L->draw_pan);
        m->turn_left = (float)((double)m->turn_left - ad);
    } else {
        L->turning = 0;
        m->turn_left = 0.0f;
        L->pan = m->route_pan;
    }
    if (L->draw_pan >= 0.5f)
        L->draw_pan = (float)((double)L->draw_pan - 1.0f);
    else if (L->draw_pan <= -0.5f)
        L->draw_pan = (float)((double)L->draw_pan - -1.0f);
}

/* The routes to come only mind the barriers crossing this square. */
static void limit_to(RouteBuilder *b, int32_t x, int32_t z, int32_t d)
{
    b->limited = 1;
    b->limit[0] = x - d;
    b->limit[1] = z - d;
    b->limit[2] = x + d;
    b->limit[3] = z + d;
}

static double distance2(float x0, float z0, float x1, float z1)
{
    float dx = x1 - x0, dz = z1 - z0;

    return (double)dx * dx + (double)dz * dz;
}

/* The route ends where the character is: the last leg has nothing left. */
void route_cut_short(Route *r)
{
    r->left = 0.0f;
    r->at = r->count - 1;
}

int route_go_near(Session *s, int32_t *result, float x, float z, int run, int32_t near, int end_stand)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;
    int32_t d2 = (int32_t)distance2(m->x, m->z, x, z), r = 0, d;

    if (L->looping < 2) {
        L->looping = 1;   /* the animations are loaded here */
        if (route_busy(s))
            return SCRIPT_FN_REPEAT;
        if (d2 < near * near) {
            *result = 1;
            L->looping = 0;
            return SCRIPT_FN_CONTINUE;
        }
        d = (int32_t)(fabs((double)z - m->z) + fabs((double)x - m->x));
        limit_to(&s->route_builder, (int32_t)x, (int32_t)z, d);
        r = 0;
        if (!route_make(s, &r, (int32_t)x, (int32_t)z, run, 0, end_stand)) {
            s->route_builder.limited = 0;
            if (r) {
                L->looping = 0;
                *result = 1;
                return SCRIPT_FN_CONTINUE;
            }
            route_make(s, &r, (int32_t)x, (int32_t)z, run, 3, end_stand);
        }
        s->route_builder.limited = 0;
    }
    if (route_follow(s)) {
        L->looping = 0;
        *result = 1;
        return SCRIPT_FN_CONTINUE;
    }
    if (near * near > d2) {
        route_cut_short(&m->path);
        if (!end_stand) {
            L->looping = 0;
            return SCRIPT_FN_CONTINUE;
        }
    }
    return SCRIPT_FN_REPEAT;
}

/* While following (logic +40): on the way to the last place the other
 * was seen on another floor, or along the player's floor history. */
#define FOLLOW_FAR   4242
#define FOLLOW_TRAIL 4269

/* To (x, z) with these barriers, then with `other`. 0: no way. */
static int make_either(Session *s, int32_t *result, float x, float z, int run, int barriers, int other)
{
    int ok = route_make(s, result, (int32_t)x, (int32_t)z, run, barriers, 0);

    s->route_builder.limited = 0;
    return ok || *result || route_make(s, result, (int32_t)x, (int32_t)z, run, other, 0) || *result;
}

int route_to_mega(Session *s, int32_t *result, const RouteFollow *f)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    const ObjectLogic *T = &s->logic[f->id];
    const Mega *to = T->mega;
    Mega *m = L->mega;
    Player *p = &s->player;
    RouteBuilder *b = &s->route_builder;
    int32_t at;
    int run = f->own_pace ? s->game->follow_running : f->run, new_pace = 0;
    double d2, gone;

    *result = 0;
    if (!L->looping && L->floor != T->floor) {
        LOGIC_AREA(L, 40) = FOLLOW_FAR;
        if (!route_make(s, result, (int32_t)to->x, (int32_t)to->z, run, 1, 0)) {
            if (!*result)
                fprintf(stderr, "fn_spectre_route_to_mega route failed\n");
            return SCRIPT_FN_CONTINUE;
        }
    }
    d2 = distance2(m->x, m->z, to->x, to->z);
    if ((double)(f->near * f->near) > d2) {
        L->looping = 0;
        return SCRIPT_FN_CONTINUE;
    }
    if (f->own_pace) {
        if (d2 < (double)(f->walk_near * f->walk_near)) {
            new_pace = run;
            run = 0;
        } else if (d2 < (double)(f->moved * f->moved)) {
            new_pace = !run;
            run = 1;
        }
        s->game->follow_running = (uint8_t)run;
    }
    if (L->floor == T->floor) {
        LOGIC_AREA(L, 36) = p->history_at;
        LOGIC_AREA(L, 40) = 0;
        /* A new route when the other has moved away from where the last
         * one led (kept at mega +912, +920). */
        gone = L->looping ? distance2(m->saved_x, m->saved_z, to->x, to->z) : 1.0;
        if (!L->looping || (double)(f->moved * f->moved) < gone || new_pace) {
            m->saved_x = to->x;
            m->saved_z = to->z;
            m->backwards = 0;
            limit_to(b, (int32_t)to->x, (int32_t)to->z, f->moved);
            if (!make_either(s, result, to->x, to->z, run, 0, 3)) {
                L->looping = 0;
                return SCRIPT_FN_CONTINUE;
            }
            return SCRIPT_FN_REPEAT;
        }
    } else if (!LOGIC_AREA(L, 40)) {
        /* It has just left this floor: to where the player last did. */
        const float *out = p->floor_exit[L->floor >= 0 && L->floor < PLAYER_FLOOR_MAX ? L->floor : 0];
        int ok;

        LOGIC_AREA(L, 40) = FOLLOW_TRAIL;
        if (f->own_pace) {
            limit_to(b, (int32_t)out[0], (int32_t)out[1], 200);
            ok = route_make(s, result, (int32_t)out[0], (int32_t)out[1], run, 0, 0) || *result;
            b->limited = 0;
            if (!ok) {
                /* The original gives up here even when this one is made. */
                route_make(s, result, (int32_t)out[0], (int32_t)out[1], run, 3, 0);
                ok = *result;
            }
        } else {
            ok = route_make(s, result, (int32_t)out[0], (int32_t)out[1], run, 3, 0);
        }
        if (!ok) {
            if (!*result)
                fprintf(stderr, "fn_spectre_route_to_mega route failed\n");
            L->looping = 0;
            return SCRIPT_FN_CONTINUE;
        }
    }
    if (!route_follow(s))
        return SCRIPT_FN_REPEAT;
    if (LOGIC_AREA(L, 40) != FOLLOW_TRAIL) {
        LOGIC_AREA(L, 40) = 0;
        L->looping = 0;
        *result = 1;
        return SCRIPT_FN_CONTINUE;
    }
    /* On to where the player stepped onto the next floor. */
    at = LOGIC_AREA(L, 36) + 1;
    if (at < 0 || at >= PLAYER_HISTORY)
        at = 0;
    LOGIC_AREA(L, 36) = at;
    limit_to(b, (int32_t)p->history[at].x, (int32_t)p->history[at].z, 200);
    if (!make_either(s, result, p->history[at].x, p->history[at].z, run, 1, 3)) {
        L->looping = 0;
        return SCRIPT_FN_CONTINUE;
    }
    return SCRIPT_FN_REPEAT;
}
