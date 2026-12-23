/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * model.c
 *
 * Drawing a character the way In Cold Blood does: the frame's bone
 * rotations (.rab) pose the mesh's bones; the mesh's vertices hang from
 * one bone or are weighted between several; the camera projects them;
 * each polygon facing the camera is lit at its corners and put into an
 * ordering table by its depth; the table is drawn from far to near by
 * the graphics library's fillers (raster.c). All of it is fixed point,
 * 4096 = 1, with the original's truncations kept.
 *
 * Not done yet: the camera's real lights (ICB 0x43f6f0; the caller gives
 * lights of its own) and the polygon types no mesh uses.
 */
#include "gfx/model.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SCREEN_W 640
#define SCREEN_H 480

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

/* ------------------------------------------------------------------ */
/* .rab */

uint32_t rab_frames(const uint8_t *rab, uint32_t size)
{
    if (size < 16 || memcmp(rab, "RAB", 4) != 0 || (rd32(rab + 4) != 7 && rd32(rab + 4) != 8))
        return 0;
    if (16 + 4u * rd16(rab + 8) > size)
        return 0;
    return rd16(rab + 8);
}

/* Applies frame f onto out, which holds frame f - 1 for a delta frame. */
static int apply_frame(const uint8_t *rab, uint32_t size, uint32_t f, RabFrame *out)
{
    uint32_t at = rd32(rab + 16 + 4 * f), i, count;
    uint32_t extra = rd32(rab + 4) == 8 ? 8 : 0;   /* four more values first */
    const uint8_t *fr, *p, *end = rab + size;
    int8_t type;

    if (at > size || size - at < 10 + extra)
        return 0;
    fr = rab + at + extra;
    type = (int8_t)fr[8];
    count = fr[9];
    p = fr + 10;
    if (type < 0) {
        /* Differences from the frame before: 2, 5 or 8 bits an angle. */
        int nbytes = type & 0xf;
        int bits = nbytes == 1 ? 2 : nbytes == 2 ? 5 : nbytes == 3 ? 8 : 0;
        int32_t mask = (1 << bits) - 1, bias = bits ? 1 << (bits - 1) : 0;

        if (bits == 0)
            return 0;
        for (i = 0; i < count; i++) {
            uint32_t bone, packed = 0, prev;
            int32_t x, y, z;
            int k;

            if (type & 0x40) {
                bone = i;
            } else {
                if (p >= end)
                    return 0;
                bone = *p++;
            }
            if (end - p < nbytes || bone >= MODEL_BONES)
                return 0;
            for (k = 0; k < nbytes; k++)
                packed |= (uint32_t)p[k] << (8 * k);
            p += nbytes;
            prev = out->rot[bone];
            x = (int32_t)((prev >> 20) & 0x3ff) + (int32_t)((packed >> (2 * bits)) & (uint32_t)mask) - bias;
            y = (int32_t)((prev >> 10) & 0x3ff) + (int32_t)((packed >> bits) & (uint32_t)mask) - bias;
            z = (int32_t)(prev & 0x3ff) + (int32_t)(packed & (uint32_t)mask) - bias;
            x = x < 0 ? x + 1024 : x >= 1024 ? x - 1024 : x;
            y = y < 0 ? y + 1024 : y >= 1024 ? y - 1024 : y;
            z = z < 0 ? z + 1024 : z >= 1024 ? z - 1024 : z;
            out->rot[bone] = (uint32_t)z | ((uint32_t)y | (uint32_t)x << 10) << 10;
        }
    } else if (type == 4) {
        /* Only the bones that turn; the others are 0. */
        memset(out->rot, 0, sizeof(uint32_t) * out->bones);
        for (i = 0; i < count; i++) {
            if (end - p < 5 || p[0] >= MODEL_BONES)
                return 0;
            out->rot[p[0]] = rd32(p + 1);
            p += 5;
        }
    } else if (type == 68) {
        /* Every bone, in order. */
        if ((uint32_t)(end - p) < 4 * count || count > MODEL_BONES)
            return 0;
        for (i = 0; i < count; i++)
            out->rot[i] = rd32(p + 4 * i);
    } else {
        return 0;   /* "Unknown compression" */
    }
    out->x = (int16_t)rd16(fr);
    out->y = (int16_t)rd16(fr + 2);
    out->z = (int16_t)rd16(fr + 4);
    out->parent = rd16(fr + 6);
    out->middle = extra ? (int16_t)rd16(fr - 4) : 0;
    out->squash = extra ? (int16_t)rd16(fr - 2) : 0;
    return 1;
}

/* ICB 0x482590. The original keeps the last frame it decoded and decodes
 * a delta frame from the one before, recursively; starting from the
 * nearest frame that is not a delta gives the same result. */
int rab_frame(const uint8_t *rab, uint32_t size, uint32_t frame, RabFrame *out)
{
    uint32_t n = rab_frames(rab, size), start;

    memset(out, 0, sizeof(*out));
    if (n == 0 || frame >= n)
        return 0;
    out->bones = rab[10] < MODEL_BONES ? rab[10] : MODEL_BONES;
    for (start = frame; start > 0; start--) {
        uint32_t at = rd32(rab + 16 + 4 * start) + (rd32(rab + 4) == 8 ? 8 : 0);

        if (at > size - 10 || (int8_t)rab[at + 8] >= 0)
            break;
    }
    for (; start <= frame; start++)
        if (!apply_frame(rab, size, start, out))
            return 0;
    return 1;
}

/* ------------------------------------------------------------------ */
/* .rap */

int rap_read(Rap *r, const uint8_t *data, uint32_t size)
{
    uint32_t k, types, strip, counts, offsets, header;

    memset(r, 0, sizeof(*r));
    if (size < 136 || memcmp(data, "RAP", 4) != 0)
        return 0;
    if (rd32(data + 4) == 10)
        types = 8, strip = 68, counts = 80, offsets = 84, header = 136;
    else if (rd32(data + 4) == 11 && size >= 200)
        types = 16, strip = 100, counts = 112, offsets = 116, header = 200;
    else
        return 0;
    r->data = data;
    r->size = size;
    r->shift = rd32(data + 12);
    r->weight_shift = rd32(data + 20);
    r->plain = rd32(data + 24);
    r->plain_at = header;
    r->single = rd32(data + 28);
    r->weighted = rd32(data + 32);
    r->shadow_count = rd16(data + strip);
    r->strip_frames = rd16(data + strip + 2);
    r->strip_lists = rd32(data + strip + 4);
    r->strip_stride = rd32(data + strip + 8);
    r->bones = rd16(data + counts);
    r->single_at = rd32(data + offsets);
    r->weighted_at = rd32(data + offsets + 4);
    for (k = 0; k < types; k++) {
        r->poly_count[k] = rd32(data + 36 + 4 * k);
        r->poly_at[k] = rd32(data + offsets + 8 + 4 * k);
    }
    r->shadow_at = rd16(data + header - 12);
    r->strip_at = rd16(data + header - 10);
    r->normals_at = rd32(data + header - 8);
    r->bones_at = rd32(data + header - 4);
    if (r->shift > 12 || r->weight_shift > 24 || r->bones > MODEL_BONES ||
        r->bones_at > size || 8u * r->bones > size - r->bones_at ||
        r->plain > (size - header) / 8 || r->single_at > size || r->single > (size - r->single_at) / 12 ||
        r->weighted_at > size || r->weighted > (size - r->weighted_at) / 16 || r->normals_at > size)
        return 0;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Fixed-point helpers */

/* cos and sin of an angle (4096 a turn) times 4096, rounded half away
 * from zero, as every matrix maker of the engine does. */
static void cos_sin(double radians, int32_t *c, int32_t *s)
{
    double vc = cos(radians) * 4096.0, vs = sin(radians) * 4096.0;

    *c = (int32_t)(vc < 0.0 ? vc - 0.5 : vc + 0.5);
    *s = (int32_t)(vs < 0.0 ? vs - 0.5 : vs + 0.5);
}

static double bone_radians(int32_t a)
{
    return (double)a * (double)3.1415927f * 0.00048828125;
}

static void rot_x(int32_t *m, int32_t a)
{
    int32_t c, s;

    cos_sin(bone_radians(a), &c, &s);
    m[0] = 4096, m[1] = 0, m[2] = 0;
    m[3] = 0, m[4] = c, m[5] = -s;
    m[6] = 0, m[7] = s, m[8] = c;
}

static void rot_y(int32_t *m, int32_t a)
{
    int32_t c, s;

    cos_sin(bone_radians(a), &c, &s);
    m[0] = c, m[1] = 0, m[2] = s;
    m[3] = 0, m[4] = 4096, m[5] = 0;
    m[6] = -s, m[7] = 0, m[8] = c;
}

static void rot_z(int32_t *m, int32_t a)
{
    int32_t c, s;

    cos_sin(bone_radians(a), &c, &s);
    m[0] = c, m[1] = -s, m[2] = 0;
    m[3] = s, m[4] = c, m[5] = 0;
    m[6] = 0, m[7] = 0, m[8] = 4096;
}

/* ICB 0x404e40: out = a x b, each element divided by 4096. */
static void mul(const int32_t *a, const int32_t *b, int32_t *out)
{
    int32_t r[9];
    int i, j;

    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            r[3 * i + j] = (a[3 * i] * b[j] + a[3 * i + 1] * b[3 + j] + a[3 * i + 2] * b[6 + j]) / 4096;
    memcpy(out, r, sizeof(r));
}

/* Mx(x) x My(y) x Mz(z). */
static void rot_xyz(int32_t *m, int32_t x, int32_t y, int32_t z)
{
    int32_t a[9], b[9];

    rot_x(m, x);
    rot_y(a, y);
    mul(m, a, m);
    rot_z(b, z);
    mul(m, b, m);
}

/* ------------------------------------------------------------------ */
/* Placing a character */

/* ICB 0x474900 (part): the actor record's place and turn. */
void model_place(ActorPlace *a, const float pos[3], int32_t org_y, float pan, float anim_pan)
{
    int16_t turn = (int16_t)(int64_t)((double)(pan - anim_pan) * 4096.0);
    double r = (double)turn * (double)0.0015339808f;
    double vc = cos(r) * 4096.0, vs = sin(r) * 4096.0;
    int32_t c = (int32_t)(vc < 0.0 ? vc - 0.5 : vc + 0.5);
    int32_t s = (int32_t)(vs < 0.0 ? vs - 0.5 : vs + 0.5);

    /* The turns about x and z are 0: their matrices are exact. */
    a->m[0] = (int16_t)c, a->m[1] = 0, a->m[2] = (int16_t)s;
    a->m[3] = 0, a->m[4] = 4096, a->m[5] = 0;
    a->m[6] = (int16_t)-s, a->m[7] = 0, a->m[8] = (int16_t)c;
    a->pos[0] = (int32_t)(int64_t)pos[0];
    a->pos[1] = (int32_t)(int64_t)pos[1] + org_y;
    a->pos[2] = (int32_t)(int64_t)pos[2];
    a->angle[0] = 0;
    a->angle[1] = turn;
    a->angle[2] = 0;
    a->org_y = org_y;
}

/* ------------------------------------------------------------------ */
/* Drawing */

typedef struct {
    int32_t x, y, z;
    int32_t off;   /* not 0: off the screen or behind the camera */
} ScreenVertex;

/* ED 0x401880 (part): squashes or stretches the body through its root
 * bone, keeping its volume: taller by 1/32 for each step, and narrower
 * by as much, about its middle. The root's own place comes out in the
 * mesh's finer units, unlike the others'; kept (it is 0 in the meshes). */
static void squash_root(const RabFrame *f, uint32_t shift, int32_t org_y, Mat *root)
{
    int32_t step = f->squash * 128, tall, wide;
    int k;

    if (step == 0)
        return;
    if (step < 0) {
        wide = 4096 - step;
        tall = 0x1000000 / wide;
    } else {
        tall = 4096 + step;
        wide = 0x1000000 / tall;
    }
    for (k = 0; k < 9; k++)
        root->m[k] = root->m[k] * (k / 3 == 1 ? tall : wide) / 4096;
    root->t[0] = root->t[0] * wide / 4096 * (1 << shift);
    root->t[1] = (root->t[1] * tall / 4096 + ((4096 - tall) * (f->middle - org_y) >> 12)) * (1 << shift);
    root->t[2] = root->t[2] * wide / 4096 * (1 << shift);
}

/* ICB 0x402a10 (part): the bone a held object hangs from, one more than
 * the mesh's: its place in the parent bone is the frame's position, its
 * turn the frame's last. When the torso (bone 1) is turned, the object
 * is swung round with it, about a point 20 to the side and 50 up from
 * the parent. The original works out x, y and z in place, each from the
 * ones already changed; kept. */
static void held_bone(const RabFrame *f, uint32_t bone, const BoneTurn turn[MODEL_TURNS], const Mat *parent, Mat *out)
{
    uint32_t p = f->rot[bone];
    int32_t t[3] = { f->x, f->y, f->z }, m[9];
    int16_t angle[3] = { 0, 0, 0 };
    int turned = 0, k;

    for (k = 0; k < MODEL_TURNS; k++)
        if (turn[k].bone == 1) {
            angle[0] = (int16_t)(angle[0] + turn[k].at[0]);
            angle[1] = (int16_t)(angle[1] + turn[k].at[1]);
            angle[2] = (int16_t)(angle[2] + turn[k].at[2]);
            turned = 1;
        }
    rot_xyz(out->m, (int16_t)(4 * ((p >> 20) & 0x3ff)), (int16_t)(4 * ((p >> 10) & 0x3ff)), (int16_t)(4 * (p & 0x3ff)));
    if (turned) {
        rot_xyz(m, angle[0], angle[1], (int16_t)(48 * angle[2] / 64));
        t[0] += 20;
        t[2] -= 50;
        for (k = 0; k < 3; k++)
            t[k] = (m[3 * k] * t[0] + m[3 * k + 1] * t[1] + m[3 * k + 2] * t[2]) / 4096;
        t[0] -= 20;
        t[2] += 50;
        rot_xyz(m, angle[0], angle[1], angle[2]);
        mul(m, out->m, out->m);
    }
    for (k = 0; k < 3; k++)
        out->t[k] = (parent->m[3 * k] * t[0] + parent->m[3 * k + 1] * t[1] + parent->m[3 * k + 2] * t[2]) / 4096 +
                    parent->t[k];
    mul(parent->m, out->m, out->m);
}

/* ICB 0x402a10 (part): each bone's place in the model, parents first. */
static void pose_bones(const Rap *mesh, const RabFrame *f, const BoneTurn turn[MODEL_TURNS], int32_t org_y,
                       Mat out[MODEL_BONES + 1])
{
    Mat cur[MODEL_BONES];
    int parent[MODEL_BONES];
    uint32_t i;

    for (i = 0; i < mesh->bones; i++) {
        const uint8_t *b = mesh->data + mesh->bones_at + 8 * i;
        uint32_t p = i < f->bones ? f->rot[i] : 0;
        uint16_t up = rd16(b + 6);
        int32_t x = (int32_t)(4 * ((p >> 20) & 0x3ff)), y = (int32_t)(4 * ((p >> 10) & 0x3ff));
        int32_t z = (int32_t)(4 * (p & 0x3ff));
        int k;

        for (k = 0; k < MODEL_TURNS; k++)
            if (turn[k].bone == (int32_t)i) {
                x += turn[k].at[0];
                y += turn[k].at[1];
                z += turn[k].at[2];
            }
        rot_xyz(cur[i].m, (int16_t)x, (int16_t)y, (int16_t)z);
        cur[i].t[0] = (int16_t)rd16(b);
        cur[i].t[1] = (int16_t)rd16(b + 2);
        cur[i].t[2] = (int16_t)rd16(b + 4);
        parent[i] = up == mesh->bones || up >= mesh->bones ? -1 : up;
    }
    if (mesh->bones && parent[0] < 0)
        squash_root(f, mesh->shift, org_y, &cur[0]);
    /* Each bone takes its parents' places in turn; a bone done has its
     * place in the model and no parent any more. */
    for (i = 0; i < mesh->bones; i++) {
        Mat m = cur[i];
        int q = parent[i];

        while (q >= 0) {
            const Mat *p = &cur[q];
            int32_t t[3];
            int k;

            for (k = 0; k < 3; k++)
                t[k] = (p->m[3 * k] * m.t[0] + p->m[3 * k + 1] * m.t[1] + p->m[3 * k + 2] * m.t[2]) / 4096 + p->t[k];
            mul(p->m, m.m, m.m);
            memcpy(m.t, t, sizeof(t));
            q = parent[q];
        }
        parent[i] = -1;
        cur[i] = m;
        out[i] = m;
    }
    if (f->parent < mesh->bones && mesh->bones < MODEL_BONES)
        held_bone(f, mesh->bones, turn, &out[f->parent], &out[mesh->bones]);
}

/* Applies a bone to a point: (m x v) / 4096 + t. */
static void bone_apply(const Mat *b, int32_t x, int32_t y, int32_t z, int32_t *out)
{
    out[0] = b->t[0] + (b->m[0] * x + b->m[1] * y + b->m[2] * z) / 4096;
    out[1] = b->t[1] + (b->m[3] * x + b->m[4] * y + b->m[5] * z) / 4096;
    out[2] = b->t[2] + (b->m[6] * x + b->m[7] * y + b->m[8] * z) / 4096;
}

/* ICB 0x46f740: the mesh's vertices in the model's space, keeping keep
 * bits of the mesh's finer coordinates (all of them for the character,
 * none for its shadow). Returns how many there are. */
static uint32_t transform(const Rap *mesh, const Mat *bones, uint32_t keep, int32_t (*v)[3])
{
    const uint8_t *d = mesh->data;
    uint32_t i, top = 0, shift = mesh->shift - keep, wshift = mesh->weight_shift - keep;
    int32_t acc[3] = { 0, 0, 0 }, out[3];
    uint32_t cur;

    for (i = 0; i < mesh->plain; i++) {
        const uint8_t *r = d + mesh->plain_at + 8 * i;
        uint16_t at = rd16(r + 6);

        if (at >= MODEL_VERTICES)
            continue;
        v[at][0] = (int16_t)rd16(r);
        v[at][1] = (int16_t)rd16(r + 2);
        v[at][2] = (int16_t)rd16(r + 4);
        if (at > top)
            top = at;
    }
    /* One bone each. */
    for (i = 0; i < mesh->single; i++) {
        const uint8_t *r = d + mesh->single_at + 12 * i;
        uint16_t bone = rd16(r + 6);
        uint32_t at = rd32(r + 8);

        if (bone >= mesh->bones || at >= MODEL_VERTICES)
            continue;
        bone_apply(&bones[bone], (int16_t)rd16(r), (int16_t)rd16(r + 2), (int16_t)rd16(r + 4), out);
        v[at][0] = (int16_t)(out[0] >> shift);
        v[at][1] = (int16_t)(out[1] >> shift);
        v[at][2] = (int16_t)(out[2] >> shift);
        if (at > top)
            top = at;
    }
    /* Weighted between bones: consecutive records for the same vertex
     * add up. The original compares with the next record's vertex, also
     * after the last record, where it reads what follows the list. */
    if (mesh->weighted == 0)
        return top + 1;
    cur = rd32(d + mesh->weighted_at + 8);
    for (i = 0; i < mesh->weighted; i++) {
        const uint8_t *r = d + mesh->weighted_at + 16 * i;
        uint16_t bone = rd16(r + 6);
        int32_t w = (int32_t)rd32(r + 12);
        uint32_t next_at = mesh->weighted_at + 16 * (i + 1) + 8;
        uint32_t next = next_at + 4 <= mesh->size ? rd32(d + next_at) : ~cur;

        if (bone < mesh->bones) {
            bone_apply(&bones[bone], (int16_t)rd16(r), (int16_t)rd16(r + 2), (int16_t)rd16(r + 4), out);
            acc[0] += w * out[0];
            acc[1] += w * out[1];
            acc[2] += w * out[2];
        }
        if (next != cur) {
            if (cur < MODEL_VERTICES) {
                if (cur > top)
                    top = cur;
                v[cur][0] = (int16_t)(acc[0] >> wshift);
                v[cur][1] = (int16_t)(acc[1] >> wshift);
                v[cur][2] = (int16_t)(acc[2] >> wshift);
            }
            acc[0] = acc[1] = acc[2] = 0;
            cur = next;
        }
    }
    return top + 1 < MODEL_VERTICES ? top + 1 : MODEL_VERTICES;
}

/* ICB 0x406150: projects the vertices. */
static void project(const Mat *s, int32_t focal, uint32_t shift, int32_t (*v)[3], uint32_t n, ScreenVertex *out)
{
    uint32_t i;

    for (i = 0; i < n; i++) {
        int32_t x = v[i][0], y = v[i][1], z = v[i][2];
        int32_t scale = 1 << shift;
        int32_t fx = s->t[0] * scale + (x * s->m[0] + y * s->m[1] + z * s->m[2]) / 4096;
        int32_t fy = s->t[1] * scale + (x * s->m[3] + y * s->m[4] + z * s->m[5]) / 4096;
        int32_t fz = s->t[2] * scale + (x * s->m[6] + y * s->m[7] + z * s->m[8]) / 4096;
        int32_t depth;

        if (fz != 0) {
            /* 32-bit products, as the original's imul. */
            out[i].x = (int32_t)((uint32_t)focal * (uint32_t)fx) / fz;
            out[i].y = (int32_t)((uint32_t)focal * (uint32_t)fy) / fz;
        } else {
            out[i].x = out[i].y = 2048;
        }
        depth = fz >> shift;
        out[i].z = 4 * (depth / 4);
        out[i].off = abs(out[i].x) > 1024 || abs(out[i].y) > 1024 || depth < 0;
    }
}

typedef struct {
    int32_t dir[9];   /* the lights' directions in the model's space */
    const Lights *l;
    int wrap, back;   /* any light has a wrap or a back value */
} LocalLights;

/* ICB 0x41aaa0, and 0x41ac60 when a light wraps or lights from behind:
 * a corner's colour from its normal; base is 128 = 1.0. */
static uint32_t light(const LocalLights *ll, const uint8_t *normal, const uint8_t base[3], int way)
{
    const Lights *l = ll->l;
    int32_t n[3], d[3], c[3];
    uint32_t out = 0;
    int k;

    n[0] = (int16_t)rd16(normal);
    n[1] = (int16_t)rd16(normal + 2);
    n[2] = (int16_t)rd16(normal + 4);
    if (way < 0)   /* seen from behind */
        n[0] = -n[0], n[1] = -n[1], n[2] = -n[2];
    for (k = 0; k < 3; k++)
        d[k] = (n[0] * ll->dir[3 * k] + n[1] * ll->dir[3 * k + 1] + n[2] * ll->dir[3 * k + 2]) / 4096;
    if (ll->wrap) {
        d[0] = (int16_t)(d[0] + l->wrap[0]);
        d[1] = (int16_t)(d[1] + l->wrap[1]);
        /* The original adds the third light's wrap to the second's
         * result (lea edx, [ecx+eax]). */
        d[2] = (int16_t)(d[1] + l->wrap[2]);
    }
    for (k = 0; k < 3; k++) {
        if (d[k] >= 0)
            continue;
        if (ll->back) {
            d[k] = -(int16_t)d[k];
            if (d[k] > l->back[k])
                d[k] = (int16_t)l->back[k];
        } else {
            d[k] = 0;
        }
    }
    for (k = 0; k < 3; k++) {
        const int32_t *row = &l->colour[3 * k];
        int32_t v, a;

        c[k] = (row[0] * d[0] + row[1] * d[1] + row[2] * d[2]) / 4096;
        if (c[k] < 0)
            c[k] = 0;
        a = l->ambient[k] + (c[k] >> 4);
        if (ll->wrap || ll->back)
            a = (int16_t)a;
        v = base[k] * a >> 8;
        /* Byte 0 is red: the filler packs it as the top byte. */
        out |= ((uint32_t)(v > 255 ? 255 : v) & 0xff) << (16 - 8 * k);
    }
    return out;
}

/* ICB 0x416ba0, ED 0x41f310: the bucket of a depth (/ 4) in the ordering
 * table, kept to 5..65531. */
static uint32_t bucket_of(PrimList *l, int32_t z)
{
    int32_t b = (z >> l->coarse) + 5;

    if (z < l->nearest)
        l->nearest = z;
    if (z > l->farthest)
        l->farthest = z;
    return (uint32_t)(b < 5 ? 5 : b > 65531 ? 65531 : b);
}

/* ICB 0x437380 and 0x419560: a triangle into the ordering table. */
static void add_prim(PrimList *out, const ScreenVertex *sv, const uint32_t idx[3], const uint32_t colour[3],
                     const uint32_t uv[3], const RasterTexture *tex)
{
    Prim *p;
    int32_t z;
    int k;

    if (out->count >= PRIM_MAX)
        return;
    p = &out->prim[out->count];
    p->flat = 0;
    p->cull = 0;
    p->part = 0;
    p->lines = out->outline;
    p->textured = tex != NULL;
    p->texture = tex;
    for (k = 0; k < 3; k++) {
        const ScreenVertex *s = &sv[idx[k]];

        /* ICB 0x437380: from the screen's centre; the mesh's texels are
         * 8.8, the filler's 16.16. */
        p->v[k].x = (SCREEN_W / 2 + s->x) * 65536;
        p->v[k].y = (SCREEN_H / 2 + s->y) * 65536;
        p->v[k].u = uv ? (int32_t)((uv[k] & 0xffff) << 8) : 0;
        p->v[k].v = uv ? (int32_t)((uv[k] >> 16) << 8) : 0;
        p->v[k].colour = colour[k];
    }
    z = (sv[idx[0]].z + sv[idx[1]].z + sv[idx[2]].z) / 3 / 4;
    p->bucket = bucket_of(out, z);
    p->z = (uint16_t)(z >> 2);
    p->order = out->count;
    out->count++;
}

/* Which way a triangle on the screen faces: 1 the camera, -1 away, 0
 * neither or not on the screen. */
static int facing(const ScreenVertex *sv, const uint32_t idx[3], uint32_t n)
{
    const ScreenVertex *a, *b, *c;
    int32_t area;

    if (idx[0] >= n || idx[1] >= n || idx[2] >= n)
        return 0;
    a = &sv[idx[0]], b = &sv[idx[1]], c = &sv[idx[2]];
    if (a->off || b->off || c->off)
        return 0;
    area = (c->y - a->y) * (b->x - a->x) - (c->x - a->x) * (b->y - a->y);
    return (area > 0) - (area < 0);
}

/* The camera times the character's place (the original's 52-byte
 * record that 0x402a10 and 0x401880 copy to 0x935800). */
static void screen_matrix(const ActorPlace *a, const Projection *p, Mat *s)
{
    int32_t am[9], cm[9];
    int k;

    for (k = 0; k < 9; k++) {
        am[k] = a->m[k];
        cm[k] = p->m[k];
    }
    mul(cm, am, s->m);
    for (k = 0; k < 3; k++)
        s->t[k] = (cm[3 * k] * a->pos[0] + cm[3 * k + 1] * a->pos[1] + cm[3 * k + 2] * a->pos[2]) / 4096 + p->t[k];
}

/* The polygon types, in the header's order; both sides from the ninth on
 * (0x10000 in a strip's list). */
#define TYPE_TEXTURE 0x01
#define TYPE_CORNERS 0x04   /* a normal, or colour, for each corner */
#define TYPE_COLOUR  0x40   /* colours of its own, not lit */
#define TYPE_BOTH    0x10000
static const uint32_t types[8] = { 0x48, 0x4c, 0x49, 0x4d, 0x08, 0x0c, 0x09, 0x0d };

/* The bytes of one polygon, for the types the meshes use; else 0. */
static uint32_t type_size(uint32_t type)
{
    switch (type & 0xffff) {
    case 0x0d: return 24;
    case 0x0c: return 16;
    case 0x4d: return 32;
    case 0x4c: return 20;
    default:   return 0;
    }
}

/* ICB 0x41c090 and its like: a line's end is of the lines' colour, as
 * bright as the light makes the polygon there. Polygons that are not lit
 * (base NULL) have it plain. */
static uint32_t line_colour(const uint8_t of[3], const uint8_t *base, uint32_t lit)
{
    uint32_t out = 0;
    int k;

    for (k = 0; k < 3; k++) {
        uint32_t v = of[k];

        if (base)
            v = base[k] ? v * (lit >> (16 - 8 * k) & 0xff) / base[k] : 0;
        out |= (v > 255 ? 255 : v) << (16 - 8 * k);
    }
    return out;
}

/* ICB emitters 0x41f560 (0x0d), 0x41ed30 (0x0c), 0x41e690 (0x4d) and
 * 0x41e1e0 (0x4c); ED 0x428350, 0x427b20, 0x427420, 0x426f50, and for
 * both sides 0x42b4e0, 0x42a8e0, 0x42a040, 0x429a70: polygons of one
 * type. On both sides, one that faces away is turned round, with its
 * normals. black: own colours are black (a strip that stands still). */
static void draw_list(PrimList *out, const Rap *mesh, uint32_t type, uint32_t at, uint32_t count, int black,
                      const ScreenVertex *sv, uint32_t n, const LocalLights *ll, const RasterTexture *texture)
{
    static const uint8_t grey[3] = { 128, 128, 128 };
    uint32_t size = type_size(type), i, k;
    const uint8_t *d = mesh->data;

    if (size == 0 || at > mesh->size || ((type & TYPE_TEXTURE) && texture == NULL))
        return;
    if (count > (mesh->size - at) / size)
        count = (mesh->size - at) / size;
    for (i = 0; i < count; i++) {
        const uint8_t *r = d + at + size * i;
        uint32_t idx[3], colour[3], uv[3] = { 0, 0, 0 }, normal[3] = { 0, 0, 0 };
        uint8_t base[3];
        int way;

        memcpy(base, type & TYPE_TEXTURE ? grey : r, 3);
        if (type & TYPE_COLOUR) {
            for (k = 0; k < 3; k++) {
                const uint8_t *c = r + 4 * k;

                /* With a texture the original takes the green from the
                 * blue byte. */
                colour[k] = black ? 0
                                  : (uint32_t)c[0] << 16 | (uint32_t)c[type & TYPE_TEXTURE ? 2 : 1] << 8 | c[2];
            }
            r += 12;
        }
        if (type & TYPE_TEXTURE)
            for (k = 0; k < 3; k++, r += 4)
                uv[k] = rd32(r);
        if (type & TYPE_COLOUR) {
            if (type & TYPE_TEXTURE) {
                idx[0] = rd16(r), idx[1] = rd16(r + 4), idx[2] = rd16(r + 6);
            } else {
                idx[0] = rd16(r), idx[1] = rd16(r + 2), idx[2] = rd16(r + 4);
            }
        } else {
            if (!(type & TYPE_TEXTURE))
                r += 4;
            for (k = 0; k < 3; k++) {
                normal[k] = rd16(r + 4 * k);
                idx[k] = rd16(r + 4 * k + 2);
            }
        }
        way = facing(sv, idx, n);
        if (way == 0 || (way < 0 && !(type & TYPE_BOTH)))
            continue;
        if (!(type & TYPE_COLOUR))
            for (k = 0; k < 3; k++) {
                uint32_t from = mesh->normals_at + 8 * normal[k];

                if (from + 6 > mesh->size)
                    colour[k] = 0;
                else
                    colour[k] = light(ll, d + from, base, way);
            }
        if (out->outline)
            for (k = 0; k < 3; k++)
                colour[k] = line_colour(out->outline_colour, type & TYPE_COLOUR ? NULL : base, colour[k]);
        if (way < 0) {
            uint32_t s;

            s = idx[1], idx[1] = idx[2], idx[2] = s;
            s = uv[1], uv[1] = uv[2], uv[2] = s;
            s = colour[1], colour[1] = colour[2], colour[2] = s;
        }
        add_prim(out, sv, idx, colour, type & TYPE_TEXTURE ? uv : NULL, type & TYPE_TEXTURE ? texture : NULL);
    }
}

/* ICB 0x405350, ED 0x403bc0 (part): a mesh's polygons, from its vertices
 * on the screen, then its strip's: strip_frame counts through the
 * strip's frames. */
static void draw_polygons(PrimList *out, const Rap *mesh, const ScreenVertex *sv, uint32_t n, const LocalLights *ll,
                          const RasterTexture *texture, int32_t strip_frame)
{
    uint32_t i, at, frames = mesh->strip_frames ? mesh->strip_frames : 1;
    int still = strip_frame == MODEL_STRIP_STILL;

    for (i = 0; i < RAP_TYPES; i++)
        if (mesh->poly_count[i])
            draw_list(out, mesh, types[i % 8] | (i >= 8 ? TYPE_BOTH : 0), mesh->poly_at[i], mesh->poly_count[i], 0, sv,
                      n, ll, texture);
    if (mesh->strip_lists == 0 || mesh->strip_at > mesh->size ||
        mesh->strip_lists > (mesh->size - mesh->strip_at) / 8)
        return;
    at = mesh->strip_at + 8 * mesh->strip_lists + (still ? 0 : (uint32_t)strip_frame % frames) * mesh->strip_stride;
    for (i = 0; i < mesh->strip_lists; i++) {
        const uint8_t *l = mesh->data + mesh->strip_at + 8 * i;

        draw_list(out, mesh, rd32(l), at, rd32(l + 4), still, sv, n, ll, texture);
        at += type_size(rd32(l)) * rd32(l + 4);
    }
}

/* ICB 0x402a10 and 0x405350. */
void model_draw(PrimList *out, const Rap *mesh, const Rap *held, const RabFrame *frame, const BoneTurn turn[MODEL_TURNS], const ActorPlace *a,
                const Projection *p, const Lights *lights, const RasterTexture *texture, int32_t strip_frame)
{
    static int32_t verts[MODEL_VERTICES][3];
    static ScreenVertex sv[MODEL_VERTICES];
    Mat bones[MODEL_BONES + 1], s;
    LocalLights ll;
    int32_t actor_rot[9], root[9], ident[9];
    uint32_t n, i, k;

    pose_bones(mesh, frame, turn, a->org_y, bones);

    screen_matrix(a, p, &s);

    /* The lights in the model's space (ICB 0x402a10): the character's
     * turn, then the root bone's turns about x (plus a quarter turn) and
     * about its z angle, used as a turn about y. */
    rot_xyz(actor_rot, a->angle[0], a->angle[1], a->angle[2]);
    {
        uint32_t r0 = frame->rot[0];
        int32_t ry[9];

        rot_x(root, (int16_t)(4 * ((r0 >> 20) & 0x3ff) + 1024));
        rot_y(ry, (int16_t)(4 * (r0 & 0x3ff)));
        mul(root, ry, root);
        rot_z(ident, 0);
        mul(root, ident, root);
    }
    mul(actor_rot, root, actor_rot);
    mul(lights->dir, actor_rot, ll.dir);
    ll.l = lights;
    ll.wrap = lights->wrap[0] || lights->wrap[1] || lights->wrap[2];
    ll.back = lights->back[0] || lights->back[1] || lights->back[2];

    n = transform(mesh, bones, mesh->shift, verts);
    project(&s, p->focal, mesh->shift, verts, n, sv);

    draw_polygons(out, mesh, sv, n, &ll, texture, strip_frame);

    /* What it holds ("<set>\\pose.rap"), when the frame has a place for
     * it: all its vertices on that one bone, in the body's light. */
    if (held != NULL && held->plain && frame->parent < mesh->bones && mesh->bones < MODEL_BONES) {
        const Mat *b = &bones[mesh->bones];

        n = 0;
        for (i = 0; i < held->plain; i++) {
            const uint8_t *r = held->data + held->plain_at + 8 * i;
            uint16_t at = rd16(r + 6);
            int32_t v[3];

            if (at >= MODEL_VERTICES)
                continue;
            bone_apply(b, (int16_t)rd16(r), (int16_t)rd16(r + 2), (int16_t)rd16(r + 4), v);
            for (; n <= at; n++)
                memset(verts[n], 0, sizeof(verts[n]));
            for (k = 0; k < 3; k++)
                verts[at][k] = (int16_t)v[k];
        }
        project(&s, p->focal, held->shift, verts, n, sv);
        draw_polygons(out, held, sv, n, &ll, texture, strip_frame);
    }
}

/* A row of a matrix times a point, each row truncated (the engine's
 * 4096 = 1 products). */
static int32_t row_dot(const int32_t *m, const int32_t *p)
{
    return (m[0] * p[0] + m[1] * p[1] + m[2] * p[2]) / 4096;
}

static int32_t clamp_15(int32_t v)
{
    return v > 0x7fff ? 0x7fff : v < -32767 ? -32767 : v;
}

/* ICB 0x46ead0 and 0x46ec70, with the emitter 0x420aa0: the character's
 * shadow. The shadow mesh hangs from the character's bones; each vertex
 * goes into the world, then along the light onto the floor's plane
 * (normal (0, 1, 0), at floor_y), then onto the screen, and its
 * polygons are drawn flat in colour, both faces. */
void model_shadow(PrimList *out, const Rap *mesh, const Rap *shadow, const RabFrame *frame, const BoneTurn turn[MODEL_TURNS],
                  const ActorPlace *a, const Projection *p, const int32_t light[3], uint32_t colour, int32_t floor_y)
{
    static int32_t verts[MODEL_VERTICES][3];
    static ScreenVertex sv[MODEL_VERTICES];
    static const int32_t normal[3] = { 0, 1, 0 };
    Mat bones[MODEL_BONES + 1], cam;
    int32_t world[9], plane[9], plane_t[3], k_[3], dot;
    uint32_t n, i, k, count;
    const uint8_t *d = shadow->data;
    uint32_t at = shadow->shadow_at;

    /* The plane's matrix: p - light * (normal . p - floor_y) / (normal . light). */
    dot = normal[0] * light[0] + normal[1] * light[1] + normal[2] * light[2];
    if (dot == 0)
        return;
    for (k = 0; k < 3; k++)
        k_[k] = clamp_15((int32_t)((uint32_t)light[k] << 12) / dot);
    for (i = 0; i < 3; i++) {
        for (k = 0; k < 3; k++)
            plane[3 * i + k] = (i == k ? 4096 : 0) - normal[k] * k_[i];
        plane_t[i] = floor_y * k_[i] >> 12;
    }

    pose_bones(mesh, frame, turn, a->org_y, bones);
    {
        /* Its vertices name the mesh's bones. */
        Rap on_bones = *shadow;

        on_bones.bones = mesh->bones;
        n = transform(&on_bones, bones, 0, verts);
    }
    for (k = 0; k < 9; k++)
        world[k] = a->m[k];
    for (i = 0; i < n; i++) {
        int32_t w[3];

        for (k = 0; k < 3; k++)
            w[k] = a->pos[k] + row_dot(world + 3 * k, verts[i]);
        for (k = 0; k < 3; k++)
            verts[i][k] = plane_t[k] + row_dot(plane + 3 * k, w);
    }
    for (k = 0; k < 9; k++)
        cam.m[k] = p->m[k];
    for (k = 0; k < 3; k++)
        cam.t[k] = p->t[k];
    project(&cam, p->focal, 0, verts, n, sv);

    /* The shadow's polygons (+68 count, +124 offset): three vertex
     * numbers and a pad, 8 bytes each. */
    count = shadow->shadow_count;
    if (at > shadow->size || count > (shadow->size - at) / 8)
        return;
    for (i = 0; i < count; i++) {
        const uint8_t *r = d + at + 8 * i;
        uint32_t idx[3] = { rd16(r), rd16(r + 2), rd16(r + 4) }, c3[3] = { colour, colour, colour };
        const ScreenVertex *va, *vb, *vc;

        if (idx[0] >= n || idx[1] >= n || idx[2] >= n)
            continue;
        va = &sv[idx[0]], vb = &sv[idx[1]], vc = &sv[idx[2]];
        if (va->off || vb->off || vc->off)
            continue;
        if ((vc->y - va->y) * (vb->x - va->x) - (vc->x - va->x) * (vb->y - va->y) < 0) {
            uint32_t s = idx[1];

            idx[1] = idx[2];
            idx[2] = s;
        }
        add_prim(out, sv, idx, c3, NULL, NULL);
        if (out->count > 0)
            out->prim[out->count - 1].flat = 1;
    }
}

/* A primitive of the gun's effects: its bucket and depth from one
 * depth d, as ICB 0x419560 takes them (inlined in 0x4022b0 and
 * 0x401e00). */
static Prim *effect_prim(PrimList *out, int32_t d, uint32_t order)
{
    Prim *p;

    if (out->count >= PRIM_MAX)
        return NULL;
    p = &out->prim[out->count++];
    memset(p, 0, sizeof(*p));
    p->bucket = bucket_of(out, d);
    p->z = (uint16_t)(d >> 2);
    p->order = order;
    return p;
}

static void effect_vertex(RasterVertex *v, const ScreenVertex *s, uint32_t colour)
{
    v->x = (SCREEN_W / 2 + s->x) * 65536;
    v->y = (SCREEN_H / 2 + s->y) * 65536;
    v->u = v->v = 0;
    v->colour = colour;
}

/* ICB 0x4022b0: the flash at the gun's muzzle, at (x, y, z) in the
 * character's space, in the cycle the shot's case flies out: six
 * triangles from the muzzle, two thin ones 40 ahead and four petals 20
 * ahead reaching 40 out, orange at the muzzle and dark at the tips,
 * added to the scene (E1 mode 0x20). All take the muzzle's bucket. */
void model_flash(PrimList *out, const ActorPlace *a, const Projection *p, const int16_t at[3])
{
    enum { LEN = 35, HALF = 5 };
    const int32_t x = at[0], y = at[1], z = at[2];
    const int32_t pts[18][3] = {
        { x, y + HALF, z + 40 }, { x, y, z + 40 }, { x, y - HALF, z + 40 },
        { x + HALF, y, z + 40 }, { x, y, z + 40 }, { x - HALF, y, z + 40 },
        { x - HALF, y + LEN, z + 20 }, { x, y + LEN + HALF, z + 20 }, { x + HALF, y + LEN, z + 20 },
        { x - LEN, y - HALF, z + 20 }, { x - LEN - HALF, y, z + 20 }, { x - LEN, y + HALF, z + 20 },
        { x - HALF, y - LEN, z + 20 }, { x, y - LEN - HALF, z + 20 }, { x + HALF, y - LEN, z + 20 },
        { x + LEN, y + HALF, z + 20 }, { x + LEN + HALF, y, z + 20 }, { x + LEN, y - HALF, z + 20 },
    };
    int32_t v[19][3];
    ScreenVertex sv[19];
    Mat s;
    int i, k;

    screen_matrix(a, p, &s);
    v[0][0] = x, v[0][1] = y, v[0][2] = z;
    for (i = 0; i < 18; i++)
        for (k = 0; k < 3; k++)
            v[i + 1][k] = (int16_t)pts[i][k];
    project(&s, p->focal, 0, v, 19, sv);
    for (i = 0; i < 6; i++) {
        const ScreenVertex *c = &sv[0], *e0 = &sv[1 + 3 * i], *e1 = &sv[2 + 3 * i], *e2 = &sv[3 + 3 * i];
        Prim *q = effect_prim(out, sv[0].z / 4, out->count);

        if (q == NULL)
            return;
        /* The tips in the order that faces the muzzle one way round;
         * the middle of each tip only decides it. */
        effect_vertex(&q->v[0], c, 0x40c08020u);
        if ((e1->x - e0->x) * (c->y - e0->y) - (e1->y - e0->y) * (c->x - e0->x) >= 0) {
            effect_vertex(&q->v[1], e0, 0x40201008u);
            effect_vertex(&q->v[2], e2, 0x40201008u);
        } else {
            effect_vertex(&q->v[1], e2, 0x40201008u);
            effect_vertex(&q->v[2], e0, 0x40201008u);
        }
    }
}

/* ICB 0x4019b0: a puff of smoke at (x, y) on the screen, of depth d:
 * a fan of 12 triangles of one grey, added to the scene, from the
 * centre to an ellipse of radii w and h with its corners moved by the
 * jitter. The angle steps 341 / 4096 of a radian, not of a turn, so the
 * fan only opens to about a radian, below and right of the centre. */
static void puff(PrimList *out, int16_t x, int16_t y, int32_t d, uint8_t grey, int16_t w, int16_t h,
                 const int32_t jitter[8])
{
    int32_t px = (int32_t)(int64_t)(cos(0.0) * w), py = (int32_t)(int64_t)(sin(0.0) * h), nx, ny;
    uint32_t colour = 0x40000000u | (uint32_t)grey << 16 | (uint32_t)grey << 8 | grey;
    uint32_t angle = 0, j = (uint32_t)x & 7;
    int i;

    for (i = 0; i < 12; i++) {
        double a;
        Prim *q;

        angle = (angle + 341) & 0xfff;
        a = (double)angle * (double)0.000244140625f;
        nx = (int32_t)(int64_t)(cos(a) * w) + jitter[j];
        j = (j + 1) & 7;
        ny = (int32_t)(int64_t)(sin(a) * h) + jitter[j];
        j = (j + 1) & 7;
        if ((q = effect_prim(out, d, out->count)) == NULL)
            return;
        q->v[0].x = (SCREEN_W / 2 + x) * 65536;
        q->v[0].y = (SCREEN_H / 2 + y) * 65536;
        q->v[1].x = (SCREEN_W / 2 + (int16_t)(x + px)) * 65536;
        q->v[1].y = (SCREEN_H / 2 + (int16_t)(y + py)) * 65536;
        q->v[2].x = (SCREEN_W / 2 + (int16_t)(x + nx)) * 65536;
        q->v[2].y = (SCREEN_H / 2 + (int16_t)(y + ny)) * 65536;
        q->v[0].colour = q->v[1].colour = q->v[2].colour = colour;
        px = nx, py = ny;
    }
}

void model_smoke(PrimList *out, const ActorPlace *a, const Projection *p, const Smoke *smoke, const int32_t jitter[8])
{
    int n = smoke->mode == 2 ? 8 : 4, i;
    Mat s;

    if (smoke->mode == 0)
        return;
    screen_matrix(a, p, &s);
    for (i = 0; i < n; i++) {
        int32_t v[1][3], d, size;
        ScreenVertex sv;

        if (smoke->life[i] <= 0)
            continue;
        v[0][0] = smoke->pos[0];
        v[0][1] = (int16_t)(smoke->pos[1] + (int8_t)smoke->dy[i]);
        v[0][2] = (int16_t)(smoke->pos[2] + (int8_t)smoke->dz[i]);
        project(&s, p->focal, 0, v, 1, &sv);
        d = sv.z / 4;
        if (d == 0)
            continue;   /* the original divides by it */
        size = ((int8_t)smoke->size[i] << 7) / d;
        if (size != 0)
            puff(out, (int16_t)sv.x, (int16_t)sv.y, d, (uint8_t)(2 * smoke->life[i]), (int16_t)(3 * size >> 1),
                 (int16_t)size, jitter);
    }
}

/* ICB 0x401e00: a spent case, a box 2 by 2 by 4 at (x, y, z) in the
 * character's space, of 6 Gouraud quads: the end at z brightness *
 * 255/256, the other * 100/256. All take the bucket of the last
 * corner. */
void model_case(PrimList *out, const ActorPlace *a, const Projection *p, const int16_t at[3], uint32_t brightness)
{
    static const int16_t corner[8][3] = {
        { -1, 1, 0 }, { 1, 1, 0 }, { 1, -1, 0 }, { -1, -1, 0 },
        { -1, 1, 4 }, { 1, 1, 4 }, { 1, -1, 4 }, { -1, -1, 4 },
    };
    static const uint8_t quad[6][4] = {
        { 1, 0, 2, 3 }, { 0, 1, 4, 5 }, { 1, 2, 5, 6 }, { 2, 3, 6, 7 }, { 3, 0, 7, 4 }, { 4, 5, 7, 6 },
    };
    int32_t v[8][3], d;
    ScreenVertex sv[8];
    uint32_t c[8];
    Mat s;
    int i, k;

    screen_matrix(a, p, &s);
    for (i = 0; i < 8; i++) {
        uint32_t g = (i < 4 ? 255 : 100) * brightness / 256 & 0xff;

        for (k = 0; k < 3; k++)
            v[i][k] = (int16_t)(at[k] + corner[i][k]);
        c[i] = g << 16 | g << 8 | g;
    }
    project(&s, p->focal, 0, v, 8, sv);
    d = sv[7].z / 4;
    for (i = 0; i < 6; i++) {
        /* ICB 0x436ca0: the corners 0, 1, 3, 2 as a fan of two. */
        static const uint8_t fan[2][3] = { { 0, 1, 3 }, { 0, 3, 2 } };
        uint32_t order = out->count;

        for (k = 0; k < 2; k++) {
            Prim *q = effect_prim(out, d, order);
            int j;

            if (q == NULL)
                return;
            q->part = (uint8_t)k;
            q->cull = 1;
            for (j = 0; j < 3; j++) {
                uint8_t n = quad[i][fan[k][j]];

                effect_vertex(&q->v[j], &sv[n], c[n]);
            }
        }
    }
}

static int far_first(const void *a, const void *b)
{
    const Prim *p = a, *q = b;

    if (p->bucket != q->bucket)
        return p->bucket < q->bucket ? 1 : -1;
    /* In a bucket the last one in is drawn first; the triangles of a
     * quad in their order. */
    if (p->order != q->order)
        return p->order < q->order ? 1 : -1;
    return p->part < q->part ? -1 : 1;
}

/* ICB 0x481a90 and 0x481ad0 over the table 0x435110 resets. */
void prims_begin(PrimList *l, int ed)
{
    int32_t range = l->farthest - (l->nearest - 100), limit = ed ? 1000 : 32000;

    /* The original also counts its buckets from the nearest depth of the
     * frame before. What is nearer than that shares one bucket, in the wrong
     * order; we do not copy it. */
    for (l->coarse = 0; l->coarse < 4 && range >= limit; limit *= 2)
        l->coarse++;
    l->nearest = 20000;
    l->farthest = 0;
}

void prims_draw(PrimList *l, const RasterTarget *dst)
{
    uint32_t i;

    qsort(l->prim, l->count, sizeof(Prim), far_first);
    for (i = 0; i < l->count; i++) {
        const Prim *p = &l->prim[i];
        RasterVertex v[RASTER_CLIPPED];
        int n, k;

        if (p->cull && raster_faces_away(p->v))
            continue;
        if (p->lines) {
            for (k = 0; k < 3; k++)
                raster_line(dst, &p->v[k], &p->v[(k + 1) % 3], p->z);
            continue;
        }
        n = raster_clip(p->v, dst->width, dst->height, l->fine_clip, v);
        /* What was cut is drawn as a fan (ICB 0x437380). */
        for (k = 2; k < n; k++) {
            RasterVertex three[3];

            three[0] = v[0];
            three[1] = v[k - 1];
            three[2] = v[k];
            if (n > 3 && raster_faces_away(three))
                continue;
            if (p->flat)
                raster_flat(dst, three, 3, p->z);
            else if (p->textured)
                raster_gouraud_textured(dst, three, 3, p->texture, p->z);
            else
                raster_gouraud(dst, three, 3, p->z);
        }
    }
    l->count = 0;
}
