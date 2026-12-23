/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * lights.c
 *
 * The lamps of a camera (the set's "RLP" section) and how the three that
 * light a character are chosen. Each lamp has one or more states; a
 * state has a colour, a position, a direction and the squared distances
 * over which it fades in and out. A lamp lights the points around it
 * (type 0), in a cone (type 1, a spot), or in a cylinder along its
 * direction (type 2). Shades are flat polygons that block a lamp, with a
 * soft border 32 units wide.
 *
 * A character can carry a lamp of its own (ICB 0x4421a0, mega +1184),
 * laid out as one of the section's; lights_add puts it on the list.
 */
#include "gfx/lights.h"

#include <math.h>
#include <string.h>

#define LAMP_HEAD   68
#define LAMP_STATE  48
#define SHADE_HEAD  44
#define SHADE_STATE 96

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int32_t s32(const uint8_t *p)
{
    return (int32_t)rd32(p);
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static int16_t s16(const uint8_t *p)
{
    return (int16_t)rd16(p);
}

/* A name of at most n bytes, not always ended in the file. */
static void name_of(const uint8_t *p, uint32_t n, char *out)
{
    memcpy(out, p, n);
    out[n] = 0;
}

/* ICB 0x476450 (part). */
int lights_read(CameraLights *c, const uint8_t *rlp, uint32_t size, PropStateFn state_of, void *ctx)
{
    uint32_t i, table;
    char name[40];

    memset(c, 0, sizeof(*c));
    if (rlp == NULL || size < 20 || memcmp(rlp, "RLP", 4) != 0 || rd32(rlp + 4) != 10)
        return 0;
    c->rlp = rlp;
    c->size = size;
    c->lamps = rlp[8] <= LIGHTS_LAMPS ? rlp[8] : LIGHTS_LAMPS;
    c->shades = rlp[9] <= LIGHTS_SHADES ? rlp[9] : LIGHTS_SHADES;
    c->ambient[0] = rd16(rlp + 12);
    c->ambient[1] = rd16(rlp + 14);
    c->ambient[2] = rd16(rlp + 16);
    if (20 + 4 * c->lamps > size)
        return 0;
    for (i = 0; i < c->lamps; i++) {
        uint32_t at = rd32(rlp + 20 + 4 * i), n, st;

        if (at > size || size - at < LAMP_HEAD + LAMP_STATE)
            return 0;
        n = rlp[at];
        if (n == 0 || size - at < LAMP_HEAD + LAMP_STATE * n)
            return 0;
        st = n - 1;
        if (n != 1) {
            name_of(rlp + at + 36, 32, name);
            st = state_of != NULL ? state_of(ctx, name) : 0;
        }
        c->lamp[i] = rlp + at;
        c->lamp_state[i] = st < n ? st : n - 1;
    }
    table = rd16(rlp + 10);
    if (table > size || (size - table) / 4 < c->shades)
        return 0;
    for (i = 0; i < c->shades; i++) {
        uint32_t at = rd32(rlp + table + 4 * i), n, st;

        if (at > size || size - at < SHADE_HEAD + SHADE_STATE)
            return 0;
        n = rd32(rlp + at + 40);
        if (n == 0 || (size - at - SHADE_HEAD) / SHADE_STATE < n)
            return 0;
        st = n - 1;
        if (n != 1) {
            name_of(rlp + at + 8, 32, name);
            st = state_of != NULL ? state_of(ctx, name) : 0;
        }
        c->shade[i] = rlp + at;
        c->shade_state[i] = st < n ? st : n - 1;
    }
    return 1;
}

void lights_add(CameraLights *c, const uint8_t *lamp)
{
    if (c->lamps >= LIGHTS_LIST)
        return;
    c->lamp[c->lamps] = lamp;
    c->lamp_state[c->lamps] = 0;
    c->lamps++;
}

static int32_t dot16(const uint8_t *n, int32_t x, int32_t y, int32_t z)
{
    return (int32_t)((uint32_t)(s16(n) * x) + (uint32_t)(s16(n + 2) * y) + (uint32_t)(s16(n + 4) * z));
}

int32_t lights_shade(const uint8_t *st, const int32_t pos[3], const int32_t lamp[3], int32_t strength)
{
    uint32_t flags = rd32(st);
    int32_t at_lamp, near, far, best = 0, e[4];
    int k, inside = 1;

    if (flags == 0)
        return strength;
    /* Is the shade's plane between the lamp and the point? */
    at_lamp = dot16(st + 68, lamp[0], lamp[1], lamp[2]);
    near = s32(st + 76) - at_lamp;
    far = dot16(st + 68, pos[0], pos[1], pos[2]) - at_lamp;
    if (near <= 0 ? near < far : near > far)
        return strength;
    if (near < 0) {
        near = at_lamp - s32(st + 76);
        far = -far;
    }
    near >>= 12;
    far >>= 12;
    /* Where the ray meets the plane, against each edge: times far, how
     * far outside that edge it is. */
    for (k = 0; k < 4; k++) {
        const uint8_t *n = st + 36 + 8 * k;
        int32_t l;

        if (!(flags & (1u << k))) {
            e[k] = -66;
            continue;
        }
        l = dot16(n, lamp[0], lamp[1], lamp[2]) / 4096;
        e[k] = far * (l - s32(st + 80 + 4 * k)) + near * (dot16(n, pos[0], pos[1], pos[2]) / 4096 - l);
    }
    for (k = 0; k < 4; k++) {
        if (e[k] > 0)
            inside = 0;
        if (e[k] > best)
            best = e[k];
    }
    if (inside)
        return 0;
    if (far == 0)
        return strength;
    return best / far < 32 ? strength * (best / far) / 32 : strength;
}

typedef struct {
    int32_t power;      /* strength times the state's brightness */
    int32_t strength;
    int32_t dist2;
    int32_t dir[3];
} Slot;

static const uint8_t *lamp_state(const CameraLights *c, uint32_t i)
{
    return c->lamp[i] + LAMP_HEAD + LAMP_STATE * c->lamp_state[i];
}

/* Shades of one state act while the lamps are ranked; shades of several
 * states only on the three chosen. */
static int32_t shaded(const CameraLights *c, int several, const int32_t pos[3], const uint8_t *s, int32_t v)
{
    int32_t lamp[3] = { s32(s + 8), s32(s + 12), s32(s + 16) };
    uint32_t k;

    for (k = 0; k < c->shades; k++) {
        uint32_t n = rd32(c->shade[k] + 40);

        if (several ? n != 1 : n <= 1)
            v = lights_shade(c->shade[k] + SHADE_HEAD + SHADE_STATE * c->shade_state[k], pos, lamp, v);
    }
    return v;
}

int32_t lights_pick(const CameraLights *c, const int32_t pos[3], const uint16_t ambient[3], Lights *out)
{
    Slot slot[LIGHTS_LIST + 1];
    uint32_t i, best[3] = { LIGHTS_LIST, LIGHTS_LIST, LIGHTS_LIST };
    int32_t dx = 0, dy = 0, dz = 0, total, count = 0;
    int k;

    memset(out, 0, sizeof(*out));
    memset(slot, 0, sizeof(slot));
    for (k = 0; k < 3; k++)
        out->ambient[k] = ambient[k];
    for (i = 0; i < c->lamps; i++) {
        const uint8_t *L = c->lamp[i], *s = lamp_state(c, i);
        int32_t v = L[0] > 1 ? 128 : rd16(s + 30);
        int32_t rx, ry, rz, d2, d2min, d2full, d2fade, d2max;
        double len;

        if (v == 0)
            continue;
        /* From the lamp to the point, 4096 long. A point on the lamp
         * keeps the direction of the lamp before. */
        rx = pos[0] - s32(s + 8);
        ry = pos[1] - s32(s + 12);
        rz = pos[2] - s32(s + 16);
        d2 = (int32_t)((uint32_t)(rz * rz) + (uint32_t)(ry * ry) + (uint32_t)(rx * rx));
        len = sqrt((double)d2) * (1.0 / 4096.0);
        if (fabs(len) >= 0.000001) {
            dx = (int32_t)(int64_t)((double)rx / len);
            dy = (int32_t)(int64_t)((double)ry / len);
            dz = (int32_t)(int64_t)((double)rz / len);
        } else {
            d2 = 0;
        }
        d2min = s32(s + 32), d2full = s32(s + 36), d2fade = s32(s + 40), d2max = s32(s + 44);
        if (d2 > d2max || d2 < d2min)
            continue;
        if (d2 < d2full)
            v = (int32_t)((uint32_t)v * (uint32_t)(d2 - d2min)) / (d2full - d2min);   /* wraps far away */
        else if (d2fade < 0x40000000 && d2 > d2fade)
            v = (int32_t)((uint32_t)v * (uint32_t)(d2max - d2)) / (d2max - d2fade);
        if (v == 0)
            continue;
        if (L[1] == 1) {
            /* A spot: full inside the cone of cos +4, none outside +8. */
            int32_t inner = s32(L + 4), outer = s32(L + 8);
            int32_t cosa = dx * s16(s + 24) + dy * s16(s + 26) + dz * s16(s + 28);

            if (cosa <= 0)
                continue;
            cosa >>= 12;
            if (cosa < outer)
                continue;
            if (cosa < inner)
                v = (int32_t)((uint32_t)v * (uint32_t)(cosa - outer) / (uint32_t)(inner - outer));
        } else if (L[1] == 2) {
            /* A cylinder along the lamp's direction: full within radius
             * +4, none past +8; its light comes along the direction. */
            int32_t cosa = (s16(s + 26) * dy + s16(s + 28) * dz + s16(s + 24) * dx) >> 12;
            int32_t sina, r;

            if (cosa < -4096)
                cosa = -4096;
            if (cosa > 4096)
                cosa = 4096;
            sina = (int32_t)(int64_t)sqrt((double)(0x1000000 - cosa * cosa));
            r = (int32_t)(int64_t)sqrt((double)d2) * sina >> 12;
            if (r > s32(L + 8))
                continue;
            if (r > s32(L + 4))
                v = (int32_t)((uint32_t)v * (uint32_t)(s32(L + 8) - r) / (uint32_t)(s32(L + 8) - s32(L + 4)));
            dx = s16(s + 24), dy = s16(s + 26), dz = s16(s + 28);
        }
        /* Falling off with the distance, full up to 50 units. */
        {
            uint32_t decay = rd32(L + 12);
            int32_t f = 4096;

            if (decay == 2)
                f = d2 > 0 ? (int32_t)(10240000u / (uint32_t)d2) : 4096;
            else if (decay == 1) {
                int32_t d = (int32_t)(int64_t)sqrt((double)d2);

                f = d > 0 ? 204800 / d : 4096;
            }
            if (decay != 0) {
                if (f > 4096)
                    f = 4096;
                v = (int32_t)((uint32_t)(v * f) >> 12);
            }
        }
        if (v == 0)
            continue;
        v = shaded(c, 0, pos, s, v);
        /* The three strongest, the first one in winning a tie. */
        {
            int32_t power = (int32_t)((uint32_t)v * rd16(s + 6));

            if (power < slot[best[2]].power)
                continue;
            slot[i].power = power;
            slot[i].strength = v;
            slot[i].dist2 = d2;
            slot[i].dir[0] = dx, slot[i].dir[1] = dy, slot[i].dir[2] = dz;
            if (power > slot[best[0]].power) {
                best[2] = best[1], best[1] = best[0], best[0] = i;
            } else if (power > slot[best[1]].power) {
                best[2] = best[1], best[1] = i;
            } else {
                best[2] = i;
            }
        }
    }

    /* The chosen three: rows of directions, columns of colours. */
    total = 16 * (ambient[0] + 2 * ambient[1]);
    if (total)
        count = 1;
    for (k = 0; k < 3; k++) {
        const Slot *sl = &slot[best[k]];
        const uint8_t *L, *s;
        int32_t v, r, g, b, wrap;

        if (best[k] >= LIGHTS_LIST)
            continue;
        count++;
        L = c->lamp[best[k]];
        s = lamp_state(c, best[k]);
        memcpy(&out->dir[3 * k], sl->dir, sizeof(sl->dir));
        v = sl->strength;
        if (L[0] > 1)
            v = (int32_t)((uint32_t)v * rd16(s + 30) >> 7);
        v = shaded(c, 1, pos, s, v);
        r = (int16_t)((uint32_t)v * rd16(s) >> 7);
        g = (int16_t)((uint32_t)v * rd16(s + 2) >> 7);
        b = (int16_t)((uint32_t)v * rd16(s + 4) >> 7);
        out->colour[k] = r;
        out->colour[3 + k] = g;
        out->colour[6 + k] = b;
        total += r + g + b;
        wrap = rd16(L + 16);
        out->wrap[k] = wrap ? (int32_t)(((uint32_t)wrap << 12) /
                                        ((uint32_t)wrap + (uint32_t)(int64_t)sqrt((double)(uint32_t)sl->dist2)))
                            : 0;
        out->back[k] = rd16(L + 18);
    }
    return count > 0 ? total / count : total;
}
