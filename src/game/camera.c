/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * camera.c
 *
 * Cameras, the camera director, and the camera files: projection, the
 * props each picture shows. Addresses are ICB's. The original
 * director can follow another object than the player (a field of the
 * stage object); not reversed yet, so it always follows the player.
 */
#include "camera.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/clu.h"
#include "../core/files.h"
#include "../core/hash.h"
#include "../core/random.h"
#include "session.h"

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int32_t ftol(double v)
{
    return (int32_t)(int64_t)v;
}

static float rdf(const uint8_t *p)
{
    uint32_t u = rd32(p);
    float f;

    memcpy(&f, &u, 4);
    return f;
}

/* 32 bit sums of products, wrapping as the original's do. */
static int32_t dot3(int32_t a0, int32_t b0, int32_t a1, int32_t b1, int32_t a2, int32_t b2)
{
    return (int32_t)(uint32_t)((int64_t)a0 * b0 + (int64_t)a1 * b1 + (int64_t)a2 * b2);
}

/* An arithmetic shift right, whatever the compiler does with >>. */
static int32_t sar(int32_t v, int n)
{
    return v >= 0 ? v >> n : ~(~v >> n);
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

/* The character the camera follows: the player, or the one fn_set_watch
 * chose. NULL if there is none. */
static const ObjectLogic *watched(const Session *s)
{
    int32_t id = s->game->watch ? s->game->watch : s->player_id;

    return id >= 0 && (uint32_t)id < s->count && s->logic[id].mega ? &s->logic[id] : NULL;
}

int cameras_object_in_view(Session *s, uint32_t id)
{
    const ObjectLogic *L = &s->logic[id];
    const Cameras *c = &s->cameras;

    if (L->status == OBJ_STATUS_HELD || (L->mega && !L->mega->visible) || c->current == CAMERA_NONE)
        return 0;
    if ((int32_t)id == s->player_id && !s->game->watch)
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
    float y = floors_height_level(&s->floors, (float)w->y);

    if (c->player_floor < 0 || (uint32_t)c->player_floor >= s->floors.count)
        return 0;
    return y >= floors_rect(&s->floors, (uint32_t)c->player_floor).y && y < s->floors.ceiling[c->player_floor];
}

static void show(Session *s, const char *path, const char *name)
{
    Cameras *c = &s->cameras;

    c->shown_path = path;
    c->shown_name = name;
    c->changes++;
    camera_set_load(s, path, name);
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
        show(s, w->path, w->name);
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

    if ((player = watched(s)) == NULL)
        return 0;   /* the original logs "camera director has no player" */
    m = player->mega;
    /* ICB 0x40e380 */
    c->player_floor = player->floor;
    if (c->manual || s->ladder_top)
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
                show(s, c->path[cam], c->name[cam]);
                return 1;
            }
        }
    }
    return 0;
}

/* ICB 0x46b990: forgets the camera file ("None"). */
void camera_set_free(CameraSet *c)
{
    free(c->file);
    memset(c, 0, sizeof(*c));
    strcpy(c->path, "None");
}

/* ICB 0x46dea0: the projection, from the file's camera. Each column of
 * the file's axes should have length 1; the original logs a scaled
 * camera, then scales it back. */
static void set_projection(CameraSet *c, const uint8_t *cam)
{
    float pos[3], a[9], len[3];
    double turn;
    int i, k;

    for (i = 0; i < 3; i++)
        pos[i] = rdf(cam + 4 + 4 * i);
    for (i = 0; i < 9; i++)
        a[i] = rdf(cam + 16 + 4 * i);
    for (k = 0; k < 3; k++)
        len[k] = (float)sqrt((double)a[k] * a[k] + (double)a[3 + k] * a[3 + k] + (double)a[6 + k] * a[6 + k]);
    for (k = 0; k < 3; k++) {
        if (fabs(len[k] - 1.0) > (double)0.001f) {
            a[k] = a[k] / len[k];
            a[3 + k] = a[3 + k] / len[k];
            a[6 + k] = a[6 + k] / len[k];
        }
    }
    for (k = 0; k < 3; k++) {
        c->m[k] = (int16_t)(int64_t)(a[k] * 4096.0);
        c->m[3 + k] = (int16_t)(int64_t)(a[3 + k] * -4096.0);
        c->m[6 + k] = (int16_t)(int64_t)(a[6 + k] * -16384.0);
    }
    for (i = 0; i < 3; i++)
        c->t[i] = sar((int32_t)(int64_t)(-(pos[0] * (double)c->m[3 * i]) - pos[1] * (double)c->m[3 * i + 1] -
                                         pos[2] * (double)c->m[3 * i + 2]),
                      12);
    c->focal = (uint16_t)(int16_t)(int64_t)(rdf(cam + 52) * -4.0);
    /* The pan the camera looks along. */
    if (c->m[0] == 0) {
        c->facing = c->m[2] <= 0 ? 3072 : 1024;
    } else {
        turn = atan2((double)c->m[2] / (double)c->m[0], 1.0) * (double)0.15915494f * 4096.0;
        c->facing = (int32_t)(int64_t)turn;
        if (c->m[0] < 0)
            c->facing += 2048;
    }
}

/* ICB 0x46d000: places the weather's particles at random. The loop runs
 * 257 times whatever the count, and draws random numbers even with no
 * weather. */
static void start_weather(Weather *w, const int32_t p[6])
{
    int i;

    w->type = p[0];
    w->count = p[1] > 256 ? 256 : p[1];
    w->flash = 0;
    w->lightning = p[2];
    for (i = 0; i < 3; i++)
        w->wind[i] = p[3 + i];
    for (i = WEATHER_PARTICLES - 1; i >= 0; i--) {
        w->x[i] = (int16_t)(msvc_rand() % 640 - 320);
        w->y[i] = (int16_t)(msvc_rand() % 480 - 240);
        w->z[i] = (int16_t)((msvc_rand() & 0x1ff) - 256);   /* rand() is never negative */
        if (w->type == 1) {
            w->dx[i] = 0;
            w->dy[i] = (int8_t)(msvc_rand() % 50 + 40);
            w->dz[i] = 0;
        } else if (w->type == 2) {
            w->dx[i] = (int8_t)(msvc_rand() % 20 - 10);
            w->dy[i] = (int8_t)(msvc_rand() % 10);
            w->dz[i] = (int8_t)(msvc_rand() % 20 - 10);
        }
    }
}

/* The offset of a section of the set, or 0 if it does not fit. */
static uint32_t section(const CameraSet *c, uint32_t field, uint32_t need)
{
    uint32_t off = rd32(c->set + field);

    return off >= 24 && off <= c->set_size && c->set_size - off >= need ? off : 0;
}

/* ICB 0x46b7f0 and the logic part of 0x46baa0. The original's file name
 * is \M\<mission>\<session>\<name>.CAM; here the session's folder sits
 * beside its cluster. */
static int load_set(Session *s, const char *path, const char *name)
{
    CameraSet *c = &s->cameras.set;
    int i;

    camera_set_free(c);
    snprintf(c->path, sizeof(c->path), "%s/%s.cam", s->dir, name);
    (void)path;
    /* The floors name cameras in capitals; the files are in lower case. */
    for (i = (int)strlen(s->dir); c->path[i] != '\0'; i++)
        if (c->path[i] >= 'A' && c->path[i] <= 'Z')
            c->path[i] = (char)(c->path[i] - 'A' + 'a');
    return camera_set_read(c, c->path);
}

int camera_set_read(CameraSet *c, const char *path)
{
    const CluEntry *e;
    FILE *f;
    Clu clu;
    long size;
    uint32_t off, magic;
    int32_t weather[6];
    int i;

    if (c->path != path)
        snprintf(c->path, sizeof(c->path), "%s", path);
    f = file_open(path);
    if (f == NULL)
        return 0;
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) <= 0 || fseek(f, 0, SEEK_SET) != 0 ||
        (c->file = malloc((size_t)size)) == NULL || fread(c->file, 1, (size_t)size, f) != (size_t)size) {
        fclose(f);
        free(c->file);
        c->file = NULL;
        return 0;
    }
    fclose(f);
    if (clu_parse(&clu, c->file, (size_t)size) != CLU_OK)
        return 0;
    e = clu_find(&clu, hash_string("p.rcvf"));
    if (e == NULL || e->offset > (uint32_t)size || e->size > (uint32_t)size - e->offset || e->size < 24) {
        clu_free(&clu);
        return 0;
    }
    c->set = c->file + e->offset;
    c->set_size = e->size;
    clu_free(&clu);
    /* "Unsupported set": ICB takes "mint", El Dorado "pint" as well. */
    magic = rd32(c->set);
    if (magic != 0x746e696d && magic != 0x746e6970)
        return 0;
    if ((off = section(c, 4, 56)) == 0)
        return 0;
    set_projection(c, c->set + off);
    /* The background (version 7: "Camera %s is out of date"), then its
     * weather. */
    if ((off = section(c, 20, 12)) != 0) {
        uint32_t w = rd32(c->set + off + 8);
        uint32_t pic = rd32(c->set + off + 4);

        /* The picture runs from +4 to the weather (backdrop.md). */
        if (pic < w && w <= c->set_size - off) {
            c->picture = c->set + off + pic;
            c->picture_size = w - pic;
        }

        if (w <= c->set_size - off && c->set_size - off - w >= 24) {
            for (i = 0; i < 6; i++)
                weather[i] = (int32_t)rd32(c->set + off + w + 4 * i);
            start_weather(&c->weather, weather);
        }
    }
    /* The props (ICB 0x46bbb0 loads their pictures): "Prop", version 3,
     * then the address the section was saved at, the count and the
     * props' addresses. A prop starts with its name. */
    if ((off = section(c, 12, 16)) != 0 && rd32(c->set + off) == 0x706f7250 && rd32(c->set + off + 4) == 3) {
        c->props = c->set + off;
        c->props_size = c->set_size - off;
        c->prop_count = rd32(c->props + 12);
        if (c->prop_count > (c->set_size - off - 16) / 4)
            c->prop_count = 0;
    }
    c->loaded = 1;
    return 1;
}

int camera_set_has_prop(const CameraSet *c, const char *name)
{
    uint32_t i, base, size, at;

    if (!c->loaded || c->props == NULL)
        return 0;
    base = rd32(c->props + 8);
    size = c->set_size - (uint32_t)(c->props - c->set);
    for (i = 0; i < c->prop_count; i++) {
        at = rd32(c->props + 16 + 4 * i) - base;
        if (at < size && memchr(c->props + at, 0, size - at) && strcmp(name, (const char *)c->props + at) == 0)
            return 1;
    }
    return 0;
}

void camera_update_props(Session *s)
{
    uint32_t i;

    for (i = 0; i < s->count; i++) {
        ObjectLogic *L = &s->logic[i];

        if (L->mega != NULL)
            continue;
        L->on_camera = (uint8_t)camera_set_has_prop(&s->cameras.set, object_name(&s->obj[i]));
        if (L->far_mode == 1) {
            if (L->on_camera) {
                L->asleep = 0;
            } else {
                L->asleep = 1;
                L->unknown_180 = 0;
            }
        } else if (L->asleep && L->on_camera) {
            L->asleep = 0;
        }
    }
}

/* ICB 0x46ac30, ED 0x464720. The original keeps a list of names it found no object for, each with
 * state 0, and logs them ("Missing objects"); only the 0 matters. */
uint32_t camera_prop_state(void *ctx, const char *name)
{
    Session *s = ctx;
    int32_t id = linked_find_hash(&s->objects, hash_string(name));

    if (id < 0 || (uint32_t)id >= s->count || s->prop_state == NULL)
        return 0;
    return s->prop_state[id];
}

int camera_set_load(Session *s, const char *path, const char *name)
{
    int ok = load_set(s, path, name);

    if (!ok)
        s->cameras.set.loaded = 0;
    camera_update_props(s);
    return ok;
}

int camera_world_to_film(const CameraSet *c, const float pos[3], float out[3])
{
    const int16_t *m = c->m;
    int32_t x = ftol(pos[0]), y = ftol(pos[1]), z = ftol(pos[2]);
    int32_t fx = c->t[0] + sar(dot3(x, m[0], z, m[2], y, m[1]), 12);
    int32_t fy = c->t[1] + sar(dot3(x, m[3], y, m[4], z, m[5]), 12);
    int32_t fz = c->t[2] + sar(dot3(x, m[6], y, m[7], z, m[8]), 12);

    if (fz != 0) {
        fx = (int32_t)(uint32_t)((int64_t)c->focal * fx) / fz;
        fy = (int32_t)(uint32_t)((int64_t)c->focal * fy) / fz;
    }
    out[0] = (float)fx;
    out[1] = (float)-fy;
    out[2] = (float)(-(double)fz * 0.25);
    return !(fx < -CAMERA_SCREEN_W || fx > CAMERA_SCREEN_W || fy < -CAMERA_SCREEN_H || fy > CAMERA_SCREEN_H);
}

/* A rotation of 4096 = 1, rounded half away from zero. */
static int16_t trig(double v)
{
    v *= 4096.0;
    return (int16_t)(int64_t)(v < 0.0 ? v - 0.5 : v + 0.5);
}

/* ICB 0x401600, the GTE's MulMatrix: o = a b, truncating. */
static void mul_matrix(const int16_t a[9], const int16_t b[9], int16_t o[9])
{
    int16_t r[9];
    int i, k;

    for (i = 0; i < 3; i++)
        for (k = 0; k < 3; k++)
            r[3 * i + k] = (int16_t)(dot3(a[3 * i], b[k], a[3 * i + 1], b[3 + k], a[3 * i + 2], b[6 + k]) / 4096);
    memcpy(o, r, sizeof(r));
}

int camera_box_off_screen(const CameraSet *c, const int32_t pos[3], const int16_t angle[3])
{
    /* Corners: x and z at -100 or 100, y at 0 or 200. */
    static const int16_t corner[8][3] = { { -100, 0, -100 }, { -100, 0, 100 },   { 100, 0, -100 },
                                          { 100, 0, 100 },   { 100, 200, -100 }, { 100, 200, 100 },
                                          { -100, 200, -100 }, { -100, 200, 100 } };
    int16_t rx[9], ry[9], rz[9], r[9], m[9];
    int32_t t[3], fx, fy, fz;
    int16_t sx, sy, sz, lo[3], hi[3];
    double a;
    int i, k;

    a = angle[0] * 0.0015339808;
    rx[0] = 4096, rx[1] = 0, rx[2] = 0, rx[3] = 0, rx[4] = trig(cos(a)), rx[5] = (int16_t)-trig(sin(a));
    rx[6] = 0, rx[7] = trig(sin(a)), rx[8] = trig(cos(a));
    a = angle[1] * 0.0015339808;
    ry[0] = trig(cos(a)), ry[1] = 0, ry[2] = trig(sin(a)), ry[3] = 0, ry[4] = 4096, ry[5] = 0;
    ry[6] = (int16_t)-trig(sin(a)), ry[7] = 0, ry[8] = trig(cos(a));
    a = angle[2] * 0.0015339808;
    rz[0] = trig(cos(a)), rz[1] = (int16_t)-trig(sin(a)), rz[2] = 0, rz[3] = trig(sin(a)), rz[4] = trig(cos(a));
    rz[5] = 0, rz[6] = 0, rz[7] = 0, rz[8] = 4096;
    mul_matrix(rx, ry, r);
    mul_matrix(r, rz, r);
    /* ICB 0x481750, the GTE's CompMatrix: the camera after the box's
     * own turn and position. */
    mul_matrix(c->m, r, m);
    for (i = 0; i < 3; i++)
        t[i] = c->t[i] + dot3(c->m[3 * i], pos[0], c->m[3 * i + 1], pos[1], c->m[3 * i + 2], pos[2]) / 4096;
    for (i = 0; i < 8; i++) {
        const int16_t *p = corner[i];

        fx = t[0] + dot3(p[0], m[0], p[1], m[1], p[2], m[2]) / 4096;
        fy = t[1] + dot3(p[0], m[3], p[1], m[4], p[2], m[5]) / 4096;
        fz = t[2] + dot3(p[0], m[6], p[1], m[7], p[2], m[8]) / 4096;
        if (fz != 0) {
            sx = (int16_t)((int32_t)(uint32_t)((int64_t)c->focal * fx) / fz);
            sy = (int16_t)((int32_t)(uint32_t)((int64_t)c->focal * fy) / fz);
        } else {
            sx = sy = 2048;
        }
        sz = (int16_t)(fz / 4);
        if (i == 0) {
            lo[0] = hi[0] = sx, lo[1] = hi[1] = sy, lo[2] = hi[2] = sz;
            continue;
        }
        for (k = 0; k < 3; k++) {
            int16_t v = k == 0 ? sx : k == 1 ? sy : sz;

            if (v < lo[k])
                lo[k] = v;
            if (v > hi[k])
                hi[k] = v;
        }
    }
    return lo[0] > CAMERA_SCREEN_W || lo[1] > CAMERA_SCREEN_H || hi[0] < -CAMERA_SCREEN_W ||
           hi[1] < -CAMERA_SCREEN_H || hi[2] < CAMERA_NEAR || lo[2] > CAMERA_FAR;
}

void cameras_show_manual(Session *s, const char *camera, int32_t current)
{
    static char path[257], name[HASH_NAME_LEN + 1];
    Cameras *c = &s->cameras;

    c->current = current;
    c->manual = 1;
    snprintf(path, sizeof(path), "%s", camera);
    /* The file is named by the path's hash ("Built name"). */
    hash_name(path, name);
    c->shown_path = path;
    c->shown_name = name;
    c->changes++;
    camera_set_load(s, path, name);
}
