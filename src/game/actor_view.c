/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * actor_view.c
 *
 * See actor_view.h.
 */
#include "actor_view.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../gfx/lights.h"
#include "../gfx/model.h"
#include "raj.h"

static PrimList prims;
static RasterTexture texture;
static uint32_t chars[640 * 480];
static uint16_t depth[640 * 480];

int actor_view_open(ActorView *v, int ed, const char *root, const char *character, const char *outfit, const char *anim,
                    const int32_t offset[3])
{
    actor_view_close(v);
    vox_init(&v->vox, ed, &v->outfits, root, character, outfit, 0);
    if (v->vox.file == NULL) {
        actor_view_close(v);
        return 0;
    }
    v->open = 1;
    memcpy(v->offset, offset, sizeof(v->offset));
    v->rises = 1;
    v->colour[0] = 255;
    actor_view_play(v, NULL, anim, 1, 0);
    return 1;
}

void actor_view_close(ActorView *v)
{
    vox_outfits_free(&v->outfits);
    memset(v, 0, sizeof(*v));
}

static const uint8_t *file_of(const ActorView *v, const char *extension, uint32_t *size)
{
    char name[80];

    snprintf(name, sizeof(name), "%s\\%s.%s", v->set, v->anim, extension);
    return vox_file(&v->vox, name, size);
}

/* The last frame shown; the file has one more. */
static int32_t last_frame(const ActorView *v)
{
    uint32_t size;
    const uint8_t *raj = file_of(v, "raj", &size);
    int32_t frames = raj ? (int32_t)raj_frames(raj, size) : 0;

    return frames > 2 ? frames - 2 : 0;
}

void actor_view_play(ActorView *v, const char *set, const char *anim, int forwards, int loops)
{
    snprintf(v->set, sizeof(v->set), "%s", set ? set : "unarmed");
    snprintf(v->anim, sizeof(v->anim), "%s", anim);
    v->back = !forwards;
    v->loops = loops;
    v->frame = v->back ? last_frame(v) : 0;
}

/* 0x407460 */
static void move_lamp(ActorView *v)
{
    static const int32_t up[3] = { 3, 2, 7 }, down[3] = { 2, 3, 5 };
    int k;

    v->angle = v->angle + 10 >= 360 ? 0 : v->angle + 10;
    v->height += v->rises ? 10 : -10;
    if (v->height > 200) {
        v->height = 200;
        v->rises = 0;
    } else if (v->height < -200) {
        v->height = -200;
        v->rises = 1;
    }
    for (k = 0; k < 3; k++) {
        v->colour[k] += v->grows[k] ? up[k] : -down[k];
        if (v->colour[k] > 255) {
            v->colour[k] = 255;
            v->grows[k] = 0;
        } else if (v->colour[k] < 0) {
            v->colour[k] = 0;
            v->grows[k] = 1;
        }
    }
}

int actor_view_step(ActorView *v)
{
    int32_t last;

    if (!v->open)
        return 0;
    move_lamp(v);
    v->strips = (v->strips + 1) & 0x7FFFFFFF;
    last = last_frame(v);
    v->frame += v->back ? -1 : 1;
    if (v->frame >= 0 && v->frame <= last)
        return 0;
    v->frame = v->back ? last : 0;
    if (v->loops > 0) {
        v->loops--;
        return 0;
    }
    return 1;
}

static int32_t rounded(double x)
{
    return (int32_t)(x < 0.0 ? x - 0.5 : x + 0.5);
}

/* 0x4070e0: the camera, turned half round x and a twelfth round y. */
static void set_camera(const ActorView *v, Projection *p)
{
    const double x = 2048 * 0.0015339808, y = -341 * 0.0015339808;
    int32_t cx = rounded(cos(x) * 4096.0), sx = rounded(sin(x) * 4096.0);
    int32_t cy = rounded(cos(y) * 4096.0), sy = rounded(sin(y) * 4096.0);
    int i;

    p->m[0] = (int16_t)cy;
    p->m[1] = 0;
    p->m[2] = (int16_t)sy;
    p->m[3] = (int16_t)(sx * sy / 4096);
    p->m[4] = (int16_t)cx;
    p->m[5] = (int16_t)(-sx * cy / 4096);
    p->m[6] = (int16_t)(-cx * sy / 4096);
    p->m[7] = (int16_t)sx;
    p->m[8] = (int16_t)(cx * cy / 4096);
    for (i = 6; i < 9; i++)
        p->m[i] = (int16_t)(p->m[i] * 4);
    p->t[0] = v->offset[0] + 170;
    p->t[1] = v->offset[1];
    p->t[2] = v->offset[2] + 1800;
    p->focal = 2476;
}

static void put(uint8_t *p, int bytes, int32_t v)
{
    for (; bytes--; v >>= 8)
        *p++ = (uint8_t)v;
}

/* 0x4073c0 and 0x4075d0: the lamp, laid out as a camera's. It reaches
 * 500, and fades in over the first tenth. */
static void set_lamp(const ActorView *v, const int32_t at[3], Lights *out)
{
    static const uint16_t ambient[3] = { 128, 128, 128 };
    uint8_t lamp[LIGHTS_LAMP_SIZE], *st = lamp + 68;
    double a = v->angle * 3.1415927 * 0.0055555557;
    int32_t most = 0, k;
    CameraLights c;

    memset(&c, 0, sizeof(c));
    memset(lamp, 0, sizeof(lamp));
    lamp[0] = lamp[3] = 1;
    for (k = 0; k < 3; k++) {
        int32_t s = v->colour[k] * 16;

        put(st + 2 * k, 2, s);
        most = s > most ? s : most;
    }
    put(st + 6, 2, most);
    put(st + 8, 4, at[0] + (int32_t)(sin(a) * 100.0));
    put(st + 12, 4, at[1] + v->height);
    put(st + 16, 4, at[2] + (int32_t)(cos(a) * 100.0));
    put(st + 24, 2, 4096);
    put(st + 30, 2, 128);
    put(st + 36, 4, 10000);
    put(st + 40, 4, 500 * 500 / 100);
    put(st + 44, 4, 500 * 500);
    lights_add(&c, lamp);
    lights_pick(&c, at, ambient, out);
}

/* 0x406a10 */
void actor_view_draw(const ActorView *v, uint32_t *screen)
{
    static const BoneTurn still[MODEL_TURNS] = { { -1, 0, { 0, 0, 0 }, { 0, 0, 0 } }, { -1, 0, { 0, 0, 0 }, { 0, 0, 0 } },
                                                 { -1, 0, { 0, 0, 0 }, { 0, 0, 0 } }, { -1, 0, { 0, 0, 0 }, { 0, 0, 0 } },
                                                 { -1, 0, { 0, 0, 0 }, { 0, 0, 0 } } };
    const uint8_t *raj, *rab, *mesh_data, *held_data, *revtex;
    uint32_t raj_size, rab_size, mesh_size, held_size, revtex_size, frame = (uint32_t)v->frame;
    RasterTarget target;
    ActorPlace place;
    Projection proj;
    Lights lights;
    RabFrame f;
    Rap mesh, held;
    char name[40];
    int i;

    if (!v->open)
        return;
    raj = file_of(v, "raj", &raj_size);
    rab = file_of(v, "rab", &rab_size);
    mesh_data = vox_file(&v->vox, "mesh.rap", &mesh_size);
    revtex = vox_file(&v->vox, "material.revtex", &revtex_size);
    snprintf(name, sizeof(name), "%s\\pose.rap", v->set);
    held_data = vox_file(&v->vox, name, &held_size);
    if (raj == NULL || rab == NULL || mesh_data == NULL || revtex == NULL || frame >= raj_frames(raj, raj_size) ||
        frame >= rab_frames(rab, rab_size) || !rab_frame(rab, rab_size, frame, &f) ||
        !rap_read(&mesh, mesh_data, mesh_size) || !raster_texture(&texture, revtex, revtex_size, NULL, 0))
        return;
    memset(&place, 0, sizeof(place));
    place.org_y = raj_marker(raj, frame, 0).y;
    place.pos[1] = place.org_y - 112;
    place.m[0] = place.m[4] = place.m[8] = 4096;
    set_camera(v, &proj);
    set_lamp(v, place.pos, &lights);
    prims.outline = v->outline;
    memcpy(prims.outline_colour, v->outline_colour, sizeof(prims.outline_colour));
    model_draw(&prims, &mesh, held_data && rap_read(&held, held_data, held_size) ? &held : NULL, &f, still, &place, &proj,
               &lights, &texture, v->strips);
    memset(depth, 0xFF, sizeof(depth));
    target.pixels = chars;
    target.depth = depth;
    target.width = 640;
    target.height = 480;
    prims.fine_clip = v->vox.ed != 0;
    prims_draw(&prims, &target);
    for (i = 0; i < 640 * 480; i++)
        if (depth[i] != 0xFFFF)
            screen[i] = 0xFF000000u | chars[i];
}
