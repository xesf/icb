/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * raster.c
 *
 * The Gouraud polygon fillers of gfxlib.dll (DrawGouraudTexturedPolygon
 * 0x10002fe0, DrawGouraudUnTexturedPolygon 0x10002720).
 *
 * A polygon is walked from its top vertex down two chains of edges, the
 * right one forwards through the vertices and the left one backwards; a
 * polygon wound the other way draws nothing. Edges are 16.16 fixed
 * point; a row or a pixel is drawn when its integer coordinate is at or
 * past the edge (the "+ 0xffff" ceilings), and the start values are
 * stepped forward to it. Colours and texture coordinates change along a
 * span by gradients worked out once for the polygon from its first three
 * vertices (the polygon is planar), and down the left edge by that
 * edge's own slopes. Every pixel written gets the polygon's depth in the
 * depth buffer: there is no depth test.
 *
 * The pixels: the library's span loops are MMX code whose constants are
 * patched in before each polygon (0x1000b2a8 for textured spans,
 * 0x10004ac3 for plain ones). Each colour channel runs as an 8.8 value
 * minus 0x8000, stepped with a saturating add. A plain pixel is its
 * integer part; a textured pixel is texel x colour / 128, saturated:
 * ((colour >> 1) x (texel << 2)) >> 16.
 *
 * The left edge's start values: the original steps them to the first
 * row with the slopes of the record after the edge's (0x10002ec0 reads
 * +0x50), not the edge's own; it does not matter, as the engine's
 * vertices sit on whole pixels and that step is then 0. We use the
 * edge's own slopes.
 *
 * The original reads the texture through a copy of its own, in columns of
 * four texels (0x100049a0), with both coordinates packed in two words that
 * are added (0x1000b2a8); that gives the texel plain 16.16 coordinates do,
 * wrapped to the level's size, but for textures of more than 32768 texels,
 * whose fraction is cut short.
 *
 * The engine clips a polygon to the screen before it asks for it
 * (raster_clip).
 */
#include "gfx/raster.h"

#include <stdlib.h>
#include <string.h>

/* An edge from a vertex to the next: the original's 13-word record. */
typedef struct {
    int32_t x, y;
    int32_t c[3];     /* colour bytes 0, 1, 2, each << 16 */
    int32_t u, v;
    int32_t dx;
    int32_t dc[3];
    int32_t du, dv;
} Edge;

#define MAX_VERTICES 16

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int raster_texture(RasterTexture *t, const uint8_t *file, uint32_t size, const uint8_t *palette_file,
                   uint32_t palette_size)
{
    uint32_t i, w, h, more;

    memset(t, 0, sizeof(*t));
    if (size < 1080 || memcmp(file, "RTX", 4) != 0 || (rd32(file + 4) != 1 && rd32(file + 4) != 2))
        return 0;
    if (palette_file == NULL || palette_size < 1036 || memcmp(palette_file, "RTX", 4) != 0)
        palette_file = file;
    /* Version 2 (El Dorado) has one more value before the palette. */
    more = rd32(file + 4) == 2 ? 4 : 0;
    t->holes = more && rd32(file + 8) == 1;   /* ED 0x46f660, 0x47ec10 */
    for (i = 0; i < 256; i++)
        t->palette[i] = rd32(palette_file + 8 + more + 4 * i) & 0xffffff;
    w = rd32(file + 1032 + more);
    h = rd32(file + 1036 + more);
    /* RegisterTexture wants powers of two. */
    if (w == 0 || h == 0 || (w & (w - 1)) || (h & (h - 1)) || w > 1024 || h > 1024)
        return 0;
    t->width = (int)w;
    t->height = (int)h;
    for (i = 0; i < TEXTURE_LEVELS && (w || h); i++) {
        uint32_t off = rd32(file + 1040 + more + 4 * i);
        uint32_t lw = w ? w : 1, lh = h ? h : 1;

        if (off > size || lw * lh > size - off)
            break;
        t->level[i] = file + off;
        t->levels = (int)i + 1;
        w >>= 1;
        h >>= 1;
    }
    return t->levels > 0;
}

/* (v + 0xffff) >> 16 with an arithmetic shift (sar). */
static int32_t ceil16(int32_t v)
{
    int32_t a = (int32_t)((uint32_t)v + 0xffffu);

    return a >= 0 ? a >> 16 : -(int32_t)((~(uint32_t)a >> 16) + 1);
}

static int32_t slope(int32_t delta, int32_t dy)
{
    return (int32_t)(((int64_t)delta * 65536) / dy);
}

/* Fills the edge records from the top vertex round; returns the number
 * of edges (n), with edge n a copy of edge 0. */
static void build_edges(const RasterVertex *v, int n, int top, Edge *e)
{
    int k, i, j;

    for (k = 0; k < n; k++) {
        const RasterVertex *a, *b;
        int32_t dy;

        i = (top + k) % n;
        j = (i + 1) % n;
        a = &v[i];
        b = &v[j];
        e[k].x = a->x;
        e[k].y = a->y;
        e[k].c[0] = (int32_t)((a->colour & 0xff) << 16);
        e[k].c[1] = (int32_t)((a->colour & 0xff00) << 8);
        e[k].c[2] = (int32_t)(a->colour & 0xff0000);
        e[k].u = a->u;
        e[k].v = a->v;
        dy = b->y - a->y;
        if (abs(dy) <= 0x8000) {
            e[k].dx = 0;
            e[k].dc[0] = e[k].dc[1] = e[k].dc[2] = 0;
            e[k].du = e[k].dv = 0;
        } else {
            e[k].dx = slope(b->x - a->x, dy);
            e[k].dc[0] = slope((int32_t)((b->colour & 0xff) << 16) - e[k].c[0], dy);
            e[k].dc[1] = slope((int32_t)((b->colour & 0xff00) << 8) - e[k].c[1], dy);
            e[k].dc[2] = slope((int32_t)(b->colour & 0xff0000) - e[k].c[2], dy);
            e[k].du = slope(b->u - a->u, dy);
            e[k].dv = slope(b->v - a->v, dy);
        }
    }
    e[n] = e[0];
}

static int32_t mul16(int32_t a, int32_t b)
{
    return (int32_t)(((int64_t)a * b) >> 16);
}

/* Saturating signed 16-bit add (paddsw). */
static int16_t adds16(int16_t a, int16_t b)
{
    int32_t r = (int32_t)a + b;

    return (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
}

/* The fillers' shared body: edges, gradients, the mip level, spans. */
static void fill(const RasterTarget *dst, const RasterVertex *v, int n, const RasterTexture *t, uint16_t z)
{
    Edge e[MAX_VERTICES + 1];
    int top = 0, bottom = 0, k, level = 0, bottom_k;
    int64_t area64;
    int32_t area, grad_c[3] = { 0, 0, 0 }, grad_u = 0, grad_v = 0, exact = -1, step_u, step_v;
    int32_t left_x = 0, left_c[3] = { 0, 0, 0 }, left_u = 0, left_v = 0, right_x;
    int right_rows, left_rows, row;
    Edge *right, *left, *end;

    if (n < 3 || n > MAX_VERTICES)
        return;
    for (k = 1; k < n; k++) {
        if (v[k].y < v[top].y)
            top = k;
        if (v[k].y > v[bottom].y)
            bottom = k;
    }
    bottom_k = bottom - top;
    if (bottom_k < 0)
        bottom_k += n;
    build_edges(v, n, top, e);

    /* Gradients across the polygon, from its first three vertices (from
     * the top). area is twice the area in pixels, times 256. */
    area64 = (int64_t)(e[1].y - e[2].y) * (e[0].x - e[2].x) - (int64_t)(e[0].y - e[2].y) * (e[1].x - e[2].x);
    area = (int32_t)(area64 >> 24);
    if (area <= 1) {
        if (t)
            level = t->levels - 1;
    } else {
        int32_t dy0 = e[0].y - e[2].y, dy1 = e[1].y - e[2].y;

        if (t) {
            /* The mip level: the texture's area against the screen's. */
            int64_t tex64 = (int64_t)(e[1].v - e[2].v) * (e[0].u - e[2].u) -
                            (int64_t)(e[0].v - e[2].v) * (e[1].u - e[2].u);
            uint32_t tex = (uint32_t)abs((int32_t)(tex64 >> 24));
            uint32_t limit = 2u * (uint32_t)abs(area);
            int l = 1;

            while (tex > limit && l < t->levels) {
                tex = (tex + 2) >> 2;
                level++;
                l++;
            }
        }
        for (k = 0; k < 3; k++)
            grad_c[k] = (int32_t)((((int64_t)dy1 * (e[0].c[k] - e[2].c[k]) -
                                    (int64_t)dy0 * (e[1].c[k] - e[2].c[k])) >> 8) / area);
        grad_u = (int32_t)((((int64_t)dy1 * (e[0].u - e[2].u) - (int64_t)dy0 * (e[1].u - e[2].u)) >> (level + 8)) / area);
        grad_v = (int32_t)((((int64_t)dy1 * (e[0].v - e[2].v) - (int64_t)dy0 * (e[1].v - e[2].v)) >> (level + 8)) / area);
    }
    if (level)
        for (k = 0; k <= n; k++) {
            e[k].u >>= level;
            e[k].v >>= level;
            e[k].du >>= level;
            e[k].dv >>= level;
        }

    /* The texel's place is worked out in 32 bits, which leave a fraction of
     * 31 bits less the two coordinates' bits; 16 are enough for most. */
    if (t) {
        int bits = 0, size;

        for (size = (t->width >> level) * (t->height >> level); size > 1; size >>= 1)
            bits++;
        if (bits > 15)
            exact = -(1 << (bits - 15));
    }
    step_u = grad_u & exact;
    step_v = grad_v & exact;

    end = &e[bottom_k];
    /* The right chain: forwards from the top to its first edge with rows. */
    right = e;
    for (;;) {
        if (right == end)
            return;
        right_rows = ceil16(right[1].y) - ceil16(right->y);
        right_x = right->x + mul16(right->dx, (int32_t)(((uint32_t)right->y + 0xffff) & 0xffff0000u) - right->y);
        right++;
        if (right_rows > 0)
            break;
    }
    /* The left chain: backwards from the top. */
    left = &e[n];
    for (;;) {
        Edge *p;
        int32_t pre;

        if (left == end)
            return;
        p = left - 1;
        left_rows = ceil16(p->y) - ceil16(left->y);
        pre = (int32_t)(((uint32_t)left->y + 0xffff) & 0xffff0000u) - left->y;
        if (pre == 0) {
            left_x = left->x;
            for (k = 0; k < 3; k++)
                left_c[k] = left->c[k];
            left_u = left->u;
            left_v = left->v;
        } else {
            left_x = left->x + mul16(p->dx, pre);
            for (k = 0; k < 3; k++)
                left_c[k] = left->c[k] + mul16(p->dc[k], pre);
            left_u = left->u + mul16(p->du, pre);
            left_v = left->v + mul16(p->dv, pre);
        }
        left = p;
        if (left_rows > 0)
            break;
    }

    row = ceil16((right - 1)->y);
    for (;;) {
        int32_t x0 = ceil16(left_x), count = ceil16(right_x) - x0;

        if (count > 0 && row >= 0 && row < dst->height) {
            int32_t pre = (int32_t)(((uint32_t)left_x + 0xffff) & 0xffff0000u) - left_x;
            int16_t lane[3], step[3];
            int32_t u = (left_u + mul16(grad_u, pre)) & exact, vv = (left_v + mul16(grad_v, pre)) & exact;
            uint32_t *px = dst->pixels + row * dst->width;
            uint16_t *zb = dst->depth ? dst->depth + row * dst->width : NULL;
            int32_t x;

            for (k = 0; k < 3; k++) {
                lane[k] = (int16_t)(uint16_t)((((left_c[k] + mul16(grad_c[k], pre)) >> 8) & 0xffff) - 0x8000);
                step[k] = (int16_t)(uint16_t)((grad_c[k] >> 8) & 0xffff);
            }
            for (x = x0; x < x0 + count; x++) {
                if (x >= 0 && x < dst->width) {
                    uint32_t out = 0;
                    int ch, colour = 1, depth = 1;

                    if (t) {
                        int lw = t->width >> level, lh = t->height >> level;
                        uint32_t texel;

                        if (lw < 1)
                            lw = 1;
                        if (lh < 1)
                            lh = 1;
                        ch = t->level[level][((vv >> 16) & (lh - 1)) * lw + ((u >> 16) & (lw - 1))];
                        texel = t->palette[ch];
                        if (t->holes) {   /* by its colour, and by its number (gfxlib 0x1000b1c0) */
                            colour = texel != t->palette[0];
                            depth = ch != 0;
                        }
                        for (ch = 0; ch < 3; ch++) {
                            uint16_t c = (uint16_t)(lane[ch] + 0x8000);
                            int32_t p = ((int32_t)(c >> 1) * (int32_t)(((texel >> (8 * ch)) & 0xff) << 2)) >> 16;

                            out |= (uint32_t)(p > 255 ? 255 : p) << (8 * ch);
                        }
                        /* The fourth lane: a texel's top byte is 0x80,
                         * which leaves the first corner's as it is. */
                        out |= v[0].colour & 0xff000000u;
                    } else {
                        for (ch = 0; ch < 3; ch++)
                            out |= (uint32_t)((uint16_t)(lane[ch] + 0x8000) >> 8) << (8 * ch);
                        /* The fourth lane: the first corner's top byte,
                         * with no step (gfxlib 0x10002720). It picks how
                         * the pixel is laid over the scene (depth.c). */
                        out |= v[0].colour & 0xff000000u;
                    }
                    if (colour)
                        px[x] = out;
                    if (zb && depth)
                        zb[x] = z;
                }
                for (k = 0; k < 3; k++)
                    lane[k] = adds16(lane[k], step[k]);
                u += step_u;
                vv += step_v;
            }
        }
        row++;
        /* Down the right chain. */
        if (--right_rows == 0) {
            for (;;) {
                if (right == end)
                    return;
                right_rows = ceil16(right[1].y) - ceil16(right->y);
                right_x = right->x + mul16(right->dx, (int32_t)(((uint32_t)right->y + 0xffff) & 0xffff0000u) - right->y);
                right++;
                if (right_rows > 0)
                    break;
            }
        } else {
            right_x += (right - 1)->dx;
        }
        /* Down the left chain. */
        if (--left_rows == 0) {
            for (;;) {
                Edge *p;
                int32_t pre;

                if (left == end)
                    return;
                p = left - 1;
                left_rows = ceil16(p->y) - ceil16(left->y);
                pre = (int32_t)(((uint32_t)left->y + 0xffff) & 0xffff0000u) - left->y;
                left_x = left->x + mul16(p->dx, pre);
                for (k = 0; k < 3; k++)
                    left_c[k] = left->c[k] + mul16(p->dc[k], pre);
                left_u = left->u + mul16(p->du, pre);
                left_v = left->v + mul16(p->dv, pre);
                left = p;
                if (left_rows > 0)
                    break;
            }
        } else {
            left_x += left->dx;
            for (k = 0; k < 3; k++)
                left_c[k] += left->dc[k];
            left_u += left->du;
            left_v += left->dv;
        }
    }
}

/* gfxlib 0x10002fe0, DrawGouraudTexturedPolygon. */
void raster_gouraud_textured(const RasterTarget *dst, const RasterVertex *v, int n, const RasterTexture *t,
                             uint16_t z)
{
    if (t != NULL && t->levels > 0)
        fill(dst, v, n, t, z);
}

/* gfxlib 0x10002720, DrawGouraudUnTexturedPolygon. */
void raster_gouraud(const RasterTarget *dst, const RasterVertex *v, int n, uint16_t z)
{
    fill(dst, v, n, NULL, z);
}

/* gfxlib 0x10001000, DrawFlatUnTexturedPolygon: the first vertex's
 * colour, its top byte too, and the depth z, written with no test. The
 * edges go round from the top vertex, both ways to the bottom one; a
 * span runs from the backward chain to the forward one, so a polygon
 * turning the other way draws nothing. */
void raster_flat(const RasterTarget *dst, const RasterVertex *v, int n, uint16_t z)
{
    /* The original's edge table, kept between calls: its backward chain
     * steps first by the slope of the record after the one it starts
     * from, which only matters for a vertex not on a whole pixel. */
    static int32_t ex[MAX_VERTICES + 2], ey[MAX_VERTICES + 2], edx[MAX_VERTICES + 2];
    int top = 0, bottom = 0, i, k, down, f, b;
    int32_t xr, xl, rows_r, rows_l, row;
    uint32_t colour;

    if (n < 3 || n > MAX_VERTICES)
        return;
    for (i = 1; i < n; i++) {
        if (v[i].y < v[top].y)
            top = i;
        if (v[i].y > v[bottom].y)
            bottom = i;
    }
    for (k = 0; k < n; k++) {
        const RasterVertex *p = &v[(top + k) % n], *q = &v[(top + k + 1) % n];

        ex[k] = p->x;
        ey[k] = p->y;
        edx[k] = q->y == p->y ? 0 : (int32_t)((int64_t)(q->x - p->x) * 65536 / (q->y - p->y));
    }
    ex[n] = ex[0], ey[n] = ey[0], edx[n] = edx[0];
    down = bottom - top < 0 ? bottom - top + n : bottom - top;
    if (down == 0)
        return;
    /* The forward chain (the right side). */
    f = 0;
    for (;;) {
        rows_r = ceil16(ey[f + 1]) - ceil16(ey[f]);
        xr = ex[f] + mul16(edx[f], (int32_t)(((uint32_t)ey[f] + 0xffff) & 0xffff0000u) - ey[f]);
        f++;
        if (rows_r > 0)
            break;
        if (f == down)
            return;
    }
    /* The backward chain (the left side). */
    b = n;
    if (b == down)
        return;
    for (;;) {
        rows_l = ceil16(ey[b - 1]) - ceil16(ey[b]);
        xl = ex[b] + mul16(edx[b + 1], (int32_t)(((uint32_t)ey[b] + 0xffff) & 0xffff0000u) - ey[b]);
        b--;
        if (rows_l > 0)
            break;
        if (b == down)
            return;
    }
    row = ceil16(ey[f - 1]);
    colour = v[0].colour;
    for (;;) {
        int32_t left = ceil16(xl), count = ceil16(xr) - left;

        if (count > 0 && row >= 0 && row < dst->height) {
            int32_t x0 = left < 0 ? 0 : left, x1 = left + count > dst->width ? dst->width : left + count, x;
            uint32_t *px = dst->pixels + (size_t)row * (size_t)dst->width;
            uint16_t *zb = dst->depth ? dst->depth + (size_t)row * (size_t)dst->width : NULL;

            for (x = x0; x < x1; x++) {
                px[x] = colour;
                if (zb)
                    zb[x] = z;
            }
        }
        row++;
        if (--rows_r == 0) {
            for (;;) {
                if (f == down)
                    return;
                rows_r = ceil16(ey[f + 1]) - ceil16(ey[f]);
                xr = ex[f] + mul16(edx[f], (int32_t)(((uint32_t)ey[f] + 0xffff) & 0xffff0000u) - ey[f]);
                f++;
                if (rows_r > 0)
                    break;
            }
        } else {
            xr += edx[f - 1];
        }
        if (--rows_l == 0) {
            for (;;) {
                if (b == down)
                    return;
                rows_l = ceil16(ey[b - 1]) - ceil16(ey[b]);
                xl = ex[b] + mul16(edx[b + 1], (int32_t)(((uint32_t)ey[b] + 0xffff) & 0xffff0000u) - ey[b]);
                b--;
                if (rows_l > 0)
                    break;
            }
        } else {
            xl += edx[b];
        }
    }
}

void raster_line(const RasterTarget *dst, const RasterVertex *a, const RasterVertex *b, uint16_t z)
{
    int32_t x = a->x >> 16, y = a->y >> 16, dx = (b->x >> 16) - x, dy = (b->y >> 16) - y;
    int32_t ax = abs(dx), ay = abs(dy), sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
    int32_t steps = ax > ay ? ax : ay, less = ax > ay ? ay : ax, error = 2 * less - steps, c[3], dc[3], i, k;

    if (steps == 0)
        return;
    for (k = 0; k < 3; k++) {
        c[k] = (int32_t)(a->colour >> (16 - 8 * k) & 0xff) << 8;
        dc[k] = (((int32_t)(b->colour >> (16 - 8 * k) & 0xff) << 8) - c[k]) / steps;
    }
    for (i = 0; i <= steps; i++) {
        if (x >= 0 && x < dst->width && y >= 0 && y < dst->height) {
            dst->pixels[y * dst->width + x] = (uint32_t)(c[0] >> 8) << 16 | (uint32_t)(c[1] >> 8) << 8 |
                                              (uint32_t)(c[2] >> 8);
            dst->depth[y * dst->width + x] = z;
        }
        if (ax > ay) {
            x += sx;
            y += error > 0 ? sy : 0;
        } else {
            y += sy;
            x += error > 0 ? sx : 0;
        }
        error += error > 0 ? 2 * (less - steps) : 2 * less;
        for (k = 0; k < 3; k++)
            c[k] += dc[k];
    }
}

/* ICB 0x435280: a triangle of 16.16 corners whose high words of the
 * cross products say it faces away, as the clipped polygons test it. */
int raster_faces_away(const RasterVertex *v)
{
    int32_t l = (int32_t)(((int64_t)(v[0].x - v[1].x) * (v[2].y - v[1].y)) >> 32);
    int32_t r = (int32_t)(((int64_t)(v[2].x - v[1].x) * (v[0].y - v[1].y)) >> 32);

    return l >= r;
}

/* ICB 0x437c10, ED 0x47f600: the corner t / 256 of the way from a to b. */
static RasterVertex between(const RasterVertex *a, const RasterVertex *b, int32_t t, int ed)
{
    RasterVertex c = *a;
    int k;

    if (!ed) {
        c.x += t * ((b->x - a->x) >> 8);
        c.y += t * ((b->y - a->y) >> 8);
        c.u += t * ((b->u - a->u) >> 8);
        c.v += t * ((b->v - a->v) >> 8);
        return c;
    }
    c.x += (int32_t)((int64_t)t * (b->x - a->x) >> 8);
    c.y += (int32_t)((int64_t)t * (b->y - a->y) >> 8);
    c.u += (int32_t)((int64_t)t * (b->u - a->u) >> 8);
    c.v += (int32_t)((int64_t)t * (b->v - a->v) >> 8);
    c.colour = b->colour & 0xff000000u;
    for (k = 0; k < 24; k += 8) {
        int32_t from = (int32_t)(a->colour >> k & 0xff), to = (int32_t)(b->colour >> k & 0xff);

        c.colour |= (uint32_t)((from + (t * (to - from) >> 8)) & 0xff) << k;
    }
    return c;
}

/* One edge of the screen: ICB 0x437940 (left), 0x438140 (right), 0x437ed0
 * (bottom), 0x437c80 (top). */
static int clip_side(const RasterVertex *in, int n, RasterVertex *out, int down, int far, int32_t limit, int ed)
{
    int i, made = 0;

    for (i = 0; i < n; i++) {
        const RasterVertex *a = &in[i], *b = &in[(i + 1) % n];
        int32_t pa = down ? a->y : a->x, pb = down ? b->y : b->x, t = 256, whole;
        int here = far ? pa < limit : pa >= limit, there = far ? pb < limit : pb >= limit;

        if (here && made < RASTER_CLIPPED)
            out[made++] = *a;
        if (here == there || made == RASTER_CLIPPED)
            continue;
        whole = (far ? pb - pa : pa - pb) >> 16;
        if (whole)
            t = (far ? (limit - pa) >> 16 : pa >> 16) * 256 / whole;
        t = t < 0 ? 0 : t > 256 ? 256 : t;
        out[made] = between(a, b, t, ed);
        if (down)
            out[made].y = limit;
        else
            out[made].x = limit;
        made++;
    }
    return made;
}

int raster_clip(const RasterVertex v[3], int width, int height, int ed, RasterVertex out[RASTER_CLIPPED])
{
    RasterVertex a[RASTER_CLIPPED], b[RASTER_CLIPPED];
    int32_t right = (width - 1) * 65536, bottom = (height - 1) * 65536;
    int k, n;

    if (raster_faces_away(v))
        return 0;
    for (k = 0; k < 3; k++)
        if (v[k].x < 0 || v[k].x >= right || v[k].y < 0 || v[k].y >= bottom)
            break;
    if (k == 3) {
        memcpy(out, v, 3 * sizeof(*v));
        return 3;
    }
    n = clip_side(v, 3, a, 0, 0, 0, ed);
    n = clip_side(a, n, b, 0, 1, right, ed);
    n = clip_side(b, n, a, 1, 1, bottom, ed);
    n = clip_side(a, n, out, 1, 0, 0, ed);
    return n < 3 ? 0 : n;
}
