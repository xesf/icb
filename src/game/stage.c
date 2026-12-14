/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * stage.c
 *
 * ICB 0x474900: which characters are drawn, and where. A character is
 * drawn when it is in the camera's view (0x40dd40), more than 100 units
 * in front of the camera, and its box is on the screen (0x401000). Its
 * animation's frame gives the bones (.rab) and the height of its ORG
 * marker (.raj), which lifts it; it turns by its pan less the frame's
 * ORG pan. Drawing it afterwards clears the logic's anim_pan (+168):
 * that is not done here yet, as nothing draws in the logic's runs.
 *
 * Each character is lit by the three strongest of the camera's lamps
 * where it stands (lights.c).
 */
#include "stage.h"

#include <string.h>

#include "../core/clu.h"
#include "../core/hash.h"
#include "../gfx/depth.h"
#include "../gfx/lights.h"
#include "../gfx/model.h"
#include "raj.h"
#include "session.h"

static PrimList prims;
static uint32_t chars[640 * 480];
static uint16_t depth[640 * 480];
static int depth_ready;

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static RasterTexture textures[MEGA_MAX];

static const uint8_t *outfit_file(const VoxImage *v, const char *name, uint32_t *size)
{
    const CluEntry *e;

    if (v->file == NULL || (e = clu_find(&v->file->clu, hash_string(name))) == NULL ||
        e->offset > v->file->size || e->size > v->file->size - e->offset)
        return NULL;
    *size = e->size;
    return v->file->data + e->offset;
}

static const uint8_t *anim_rab(const VoxImage *v, uint32_t type, uint32_t *size)
{
    const CluEntry *e;

    if (type >= VOX_ANIMS || v->file == NULL || v->present[type] != 1 ||
        (e = clu_find(&v->file->clu, v->rab_hash[type])) == NULL || e->offset > v->file->size ||
        e->size > v->file->size - e->offset)
        return NULL;
    *size = e->size;
    return v->file->data + e->offset;
}

int stage_draw_actors(Session *s, uint32_t *pixels)
{
    const CameraSet *set = &s->cameras.set;
    Projection proj;
    Lights lights;
    CameraLights lamps;
    RasterTarget target;
    uint32_t id;
    int k, drawn = 0;

    if (!set->loaded)
        return 0;
    memcpy(proj.m, set->m, sizeof(proj.m));
    memcpy(proj.t, set->t, sizeof(proj.t));
    proj.focal = set->focal;

    if (set->set_size < 12 || rd32(set->set + 8) >= set->set_size ||
        !lights_read(&lamps, set->set + rd32(set->set + 8), set->set_size - rd32(set->set + 8), camera_prop_state, s))
        memset(&lamps, 0, sizeof(lamps));

    for (id = 0; id < s->count && drawn < MEGA_MAX; id++) {
        ObjectLogic *L = &s->logic[id];
        Mega *m = L->mega;
        VoxImage *v;
        const uint8_t *rab, *raj, *mesh_data, *tex_data;
        uint32_t rab_size, raj_size, mesh_size, tex_size, frame, frames;
        float film[3], pos[3];
        int32_t ipos[3];
        int16_t zero[3] = { 0, 0, 0 };
        RabFrame f;
        Rap mesh;
        ActorPlace place;

        if (m == NULL || !cameras_object_in_view(s, id))
            continue;
        pos[0] = m->x, pos[1] = m->y, pos[2] = m->z;
        camera_world_to_film(set, pos, film);
        if (!(film[2] < -100.0f))
            continue;
        ipos[0] = (int32_t)m->x, ipos[1] = (int32_t)m->y, ipos[2] = (int32_t)m->z;
        if (camera_box_off_screen(set, ipos, zero) == 1)
            continue;
        v = &m->vox;
        if (L->anim < 0 || !vox_has(v, (uint32_t)L->anim))
            continue;
        raj = vox_raj(v, (uint32_t)L->anim, &raj_size);
        rab = anim_rab(v, (uint32_t)L->anim, &rab_size);
        mesh_data = outfit_file(v, "mesh.rap", &mesh_size);
        tex_data = outfit_file(v, "material.revtex", &tex_size);
        if (raj == NULL || rab == NULL || mesh_data == NULL || tex_data == NULL ||
            (frames = raj_frames(raj, raj_size)) == 0)
            continue;
        frame = L->anim_step < frames ? L->anim_step : frames - 1;
        if (!rap_read(&mesh, mesh_data, mesh_size) ||
            !rab_frame(rab, rab_size, frame < rab_frames(rab, rab_size) ? frame : rab_frames(rab, rab_size) - 1, &f) ||
            !raster_texture(&textures[drawn], tex_data, tex_size, NULL, 0))
            continue;
        model_place(&place, pos, raj_marker(raj, frame, 0).y, L->pan, L->anim_pan);
        /* ICB 0x476450: the camera's ambient, plus the character's own
         * (a pulsing highlight, ICB 0x46b3d0, not done yet). */
        {
            int32_t at[3] = { place.pos[0], place.pos[1], place.pos[2] };
            uint16_t ambient[3];

            for (k = 0; k < 3; k++)
                ambient[k] = lamps.ambient[k] > 255 ? 255 : lamps.ambient[k];
            lights_pick(&lamps, at, ambient, &lights);
        }
        model_draw(&prims, &mesh, &f, &place, &proj, &lights, &textures[drawn]);
        drawn++;
    }
    /* Into a buffer of their own, then over the scene, behind what is in
     * front of them. */
    if (!depth_ready) {
        memset(depth, 0xff, sizeof(depth));
        depth_ready = 1;
    }
    target.pixels = chars;
    target.depth = depth;
    target.width = 640;
    target.height = 480;
    prims_draw(&prims, &target);
    {
        uint32_t layr = set->set_size >= 20 ? rd32(set->set + 16) : 0;

        depth_composite(set->props, set->props_size, camera_prop_state, s,
                        layr && layr < set->set_size ? set->set + layr : NULL,
                        layr && layr < set->set_size ? set->set_size - layr : 0, chars, depth, pixels);
    }
    return drawn;
}
