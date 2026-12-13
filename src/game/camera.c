/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * camera.c
 *
 * Cameras and the camera director. Addresses are ICB's. The original
 * director can follow another object than the player (a field of the
 * stage object); not reversed yet, so it always follows the player.
 */
#include "camera.h"

#include <math.h>
#include <string.h>

#include "session.h"

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int32_t ftol(double v)
{
    return (int32_t)(int64_t)v;
}

int32_t cameras_of_floor(const Cameras *c, int32_t floor)
{
    return floor >= 0 && floor < 48 ? c->of_floor[floor] : CAMERA_NONE;
}

int cameras_shows_floor(const Cameras *c, int32_t cam, int32_t floor)
{
    uint32_t i;

    if (cameras_of_floor(c, floor) == cam)
        return 1;
    if (cam < 0 || cam >= 48)
        return 0;
    for (i = 0; i < c->link_count[cam] && i < CAMERA_LINK_MAX; i++)
        if (c->link[cam][i] == floor)
            return 1;
    return 0;
}

/* ICB 0x40db80. A floor item has its camera's short name at +20 and the
 * offset of the camera's path at +28 (0: no camera). Floors with the same
 * path share a camera number. */
void cameras_build(Session *s)
{
    Cameras *c = &s->cameras;
    uint32_t i, k, size;

    c->count = 0;
    memset(c->link_count, 0, sizeof(c->link_count));
    for (i = 0; i < 48; i++)
        c->of_floor[i] = CAMERA_NONE;
    for (i = 0; i < s->floors.count && i < 48; i++) {
        const uint8_t *f = linked_item(&s->floors.file, i, &size);
        uint32_t off = f && size >= 32 ? rd32(f + 28) : 0;
        const char *path;

        if (off == 0 || off >= size || memchr(f + off, 0, size - off) == NULL)
            continue;   /* "floor %d camera missing" */
        path = (const char *)f + off;
        for (k = 0; k < c->count && strcmp(c->path[k], path) != 0; k++)
            ;
        if (k == c->count) {
            if (c->count == CAMERA_MAX)
                continue;
            c->path[k] = path;
            c->name[k] = (const char *)f + 20;
            c->count++;
        }
        c->of_floor[i] = (int32_t)k;
    }
}

/* Part of ICB 0x468e20. The file has items ("clumps"), each a list of
 * walkareas: u32 at +8 the count, then their offsets from the item. */
void cameras_load_walkareas(Cameras *c, const uint8_t *data, uint32_t size)
{
    uint32_t i, k, isize;

    c->walkarea_count = 0;
    if (data == NULL || size == 0 || linked_parse(&c->walk_file, data, size) != LINKED_OK)
        return;
    for (i = 0; i < c->walk_file.count; i++) {
        const uint8_t *item = linked_item(&c->walk_file, i, &isize);

        if (item == NULL || isize < 12)
            continue;
        for (k = 0; k < rd32(item + 8) && 12 + 4 * k + 4 <= isize; k++) {
            uint32_t off = rd32(item + 12 + 4 * k), n;
            const uint8_t *w = item + off;
            Walkarea *wa;

            if (off + 64 > isize || c->walkarea_count == WALKAREA_MAX)
                continue;
            n = rd32(w + 60);
            if (off + 64 + 12 * n >= isize)
                continue;
            wa = &c->walkarea[c->walkarea_count++];
            wa->rec = w;
            wa->name = (const char *)w + 32;
            wa->x = (int32_t)rd32(w + 40);
            wa->y = (int32_t)rd32(w + 44);
            wa->z = (int32_t)rd32(w + 48);
            wa->w = (int32_t)rd32(w + 52);
            wa->d = (int32_t)rd32(w + 56);
            wa->points = n;
            wa->path = (const char *)w + 64 + 12 * n;
        }
    }
}

void cameras_reset(Cameras *c)
{
    c->current = CAMERA_NONE;
    c->manual = 0;
    c->in_walkarea = 0;
    c->walkarea_settle = 0;
    c->floor_settle = 0;
    c->player_floor = 0;
}

/* ICB 0x40da90 */
int cameras_link(Cameras *c, int32_t a, int32_t b)
{
    int32_t ca = cameras_of_floor(c, a), cb = cameras_of_floor(c, b);

    if (a < 0 || b < 0 || ca < 0 || cb < 0)
        return 0;   /* the original writes out of its tables */
    if (c->link_count[ca] < CAMERA_LINK_MAX)
        c->link[ca][c->link_count[ca]++] = b;
    if (c->link_count[cb] < CAMERA_LINK_MAX)
        c->link[cb][c->link_count[cb]++] = a;
    return 1;
}

int cameras_object_in_view(Session *s, uint32_t id)
{
    const ObjectLogic *L = &s->logic[id];
    const Cameras *c = &s->cameras;

    if (L->status == OBJ_STATUS_HELD || (L->mega && !L->mega->visible) || c->current == CAMERA_NONE)
        return 0;
    if ((int32_t)id == s->player_id)
        return 1;
    return cameras_shows_floor(c, c->current, L->floor);
}

/* ICB 0x40de40: does the edge (x1, z1)-(x2, z2) cross the line z = pz,
 * left of px? On doubled coordinates plus one, so no point lies on the
 * line. One edge of an even-odd point-in-polygon test. */
static int edge_crosses(int32_t x1, int32_t z1, int32_t x2, int32_t z2, int32_t px, int32_t pz)
{
    int32_t line = 2 * pz + 1, a = 2 * x1, az = 2 * z1, b = 2 * x2, bz = 2 * z2, x, t;

    if (!((az < line && bz > line) || (az > line && bz < line)))
        return 0;
    if (a > b) {
        t = a; a = b; b = t;
        t = az; az = bz; bz = t;
    }
    if (az >= bz)
        x = b - (b - a) * (line - bz) / (az - bz);
    else
        x = a + (b - a) * (line - az) / (bz - az);
    return x < 2 * px + 1;
}

static int walkarea_holds(const Walkarea *w, float px, float pz)
{
    uint32_t k;
    int inside = 0;

    if (!((float)w->x < px && (float)(w->x + w->w) > px && (float)w->z < pz && (float)(w->z + w->d) > pz))
        return 0;
    for (k = 0; k + 1 < w->points; k++) {
        const uint8_t *p = w->rec + 64 + 12 * k;

        if (edge_crosses((int32_t)rd32(p), (int32_t)rd32(p + 8), (int32_t)rd32(p + 12), (int32_t)rd32(p + 20),
                         ftol(px), ftol(pz)))
            inside = !inside;
    }
    return inside;
}

/* ICB 0x421e40: the floor height that y is, or is within 15 of; else y. */
static float height_level(const FloorWorld *fw, float y)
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

/* ICB 0x422300: the floor holding a character, trying `hint` first. The
 * first test uses the ceiling of the floor the character has now, not
 * that of the hint: a quirk kept. */
static int32_t floor_of_mega(const FloorWorld *fw, const ObjectLogic *L, int32_t hint)
{
    const Mega *m = L->mega;
    uint32_t i;
    FloorRect r;

    if (hint >= 0 && (uint32_t)hint < fw->count && L->floor >= 0 && (uint32_t)L->floor < fw->count) {
        r = floors_rect(fw, (uint32_t)hint);
        if (!(m->y < r.y) && m->y <= fw->ceiling[L->floor] && m->x >= r.x1 && m->x <= r.x2 && m->z >= r.z1 &&
            m->z <= r.z2)
            return hint;
    }
    for (i = 0; i < fw->count; i++) {
        r = floors_rect(fw, i);
        if (!(m->y < r.y) && m->y <= fw->ceiling[i] && m->x >= r.x1 && m->x <= r.x2 && m->z >= r.z1 &&
            m->z <= r.z2)
            return (int32_t)i;
    }
    return hint;
}

/* The player's floor's height range holds the walkarea. */
static int walkarea_on_floor(const Session *s, const Walkarea *w)
{
    const Cameras *c = &s->cameras;
    float y = height_level(&s->floors, (float)w->y);

    if (c->player_floor < 0 || (uint32_t)c->player_floor >= s->floors.count)
        return 0;
    return y >= floors_rect(&s->floors, (uint32_t)c->player_floor).y && y < s->floors.ceiling[c->player_floor];
}

static void show(Cameras *c, const char *path, const char *name)
{
    c->shown_path = path;
    c->shown_name = name;
    c->changes++;
}

/* ICB 0x40e490: enters the first walkarea that holds the player. */
static int enter_walkarea(Session *s, const ObjectLogic *player)
{
    Cameras *c = &s->cameras;
    const Mega *m = player->mega;
    uint32_t i;

    for (i = 0; i < c->walkarea_count; i++) {
        const Walkarea *w = &c->walkarea[i];

        if (!walkarea_on_floor(s, w) || !walkarea_holds(w, m->x, m->z))
            continue;
        show(c, w->path, w->name);
        c->in_walkarea = 1;
        c->walkarea_in = i;
        c->saved[0] = m->x;
        c->saved[2] = m->z;
        c->walkarea_settle = 1;
        c->player_floor = floor_of_mega(&s->floors, player, c->player_floor);
        c->current = cameras_of_floor(c, c->player_floor);
        return 1;
    }
    return 0;
}

int cameras_direct(Session *s)
{
    Cameras *c = &s->cameras;
    const ObjectLogic *player;
    const Mega *m;
    float dx, dz;

    if (s->player_id < 0 || s->logic[s->player_id].mega == NULL)
        return 0;   /* the original logs "camera director has no player" */
    player = &s->logic[s->player_id];
    m = player->mega;
    /* ICB 0x40e380 */
    c->player_floor = player->floor;
    if (c->manual || c->held)
        return 0;
    if (c->in_walkarea) {
        const Walkarea *w = &c->walkarea[c->walkarea_in];

        if (walkarea_on_floor(s, w)) {
            if (c->walkarea_settle) {
                dx = m->x - c->saved[0];
                dz = m->z - c->saved[2];
                if (dx * dx + dz * dz < 900.0f)
                    return 0;
                c->walkarea_settle = 0;
            }
            if (walkarea_holds(w, m->x, m->z)) {
                c->current = cameras_of_floor(c, c->player_floor);
                return 0;
            }
        }
        if (!enter_walkarea(s, player)) {
            c->player_floor = floor_of_mega(&s->floors, player, c->player_floor);
            c->saved[0] = m->x;
            c->saved[1] = m->y;
            c->saved[2] = m->z;
            c->floor_settle = 1;
            c->current = CAMERA_NONE;
            c->in_walkarea = 0;
        }
    }
    if (!c->floor_settle) {
        enter_walkarea(s, player);
    } else if (c->saved[1] != m->y) {
        c->floor_settle = 0;
    } else {
        dx = m->x - c->saved[0];
        dz = m->z - c->saved[2];
        if (dx * dx + dz * dz > 900.0f)
            c->floor_settle = 0;
    }
    /* Follow the player's floor, with 30 units of slack around the floor
     * that chose the camera in view. */
    if (c->player_floor != -1) {
        int32_t cam = cameras_of_floor(c, c->player_floor);

        if (c->current != cam) {
            int change = c->current == CAMERA_NONE;

            if (!change) {
                FloorRect r = floors_rect(&s->floors, (uint32_t)c->current_floor);

                change = m->y != r.y || m->x < r.x1 - 30.0f || m->x > r.x2 - -30.0f || m->z < r.z1 - 30.0f ||
                         m->z > r.z2 - -30.0f;
            }
            if (change && cam >= 0) {
                c->current = cam;
                c->current_floor = c->player_floor;
                show(c, c->path[cam], c->name[cam]);
                return 1;
            }
        }
    }
    return 0;
}
