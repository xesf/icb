/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * stage.c
 *
 * ICB 0x474900: which characters are drawn, and where. A character is
 * drawn when it is in the camera's view (0x40dd40), more than 100 units
 * in front of the camera, and its box is on the screen (0x401000). Its
 * animation's frame gives the bones (.rab) and the height of its ORG
 * marker (.raj), which lifts it; it turns by its pan less the frame's
 * ORG pan, which the stage then clears (+168).
 *
 * Each character is lit by the three strongest of the camera's lamps
 * where it stands (lights.c); one too dark for its shade percentage is
 * "in shadow", hidden from sight. That is done after each logic cycle
 * (stage_update), as the original draws once a cycle, so that the logic
 * runs the same with a window or without. A character's own lamp
 * (fn_set_dynamic_light, the gun's flash) joins the camera's from it on.
 */
#include "stage.h"

#include <math.h>
#include <string.h>

#include "../core/clu.h"
#include "../core/hash.h"
#include "../core/random.h"
#include "../gfx/depth.h"
#include "../gfx/lights.h"
#include "../gfx/model.h"
#include "../gfx/props.h"
#include "raj.h"
#include "session.h"
#include "weather.h"

/* The player's shadows option (ICB 0x922358): -1 simple, 0 off, 1 to 3
 * one for each of that many lamps shining down (not done yet). -1 at
 * start (0x438f90). */
static int shadow_option = -1;

/* The characters' own lamps, laid out as the camera's (their +1184). */
static uint8_t mega_lamps[STAGE_MAX][LIGHTS_LAMP_SIZE];

static void wr16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8);
}

static void wr32(uint8_t *p, uint32_t v)
{
    wr16(p, v), wr16(p + 2, v >> 16);
}

/* ICB 0x4421a0: a character whose lamp is on puts it where the
 * character stands, turned with it, and on the list of lamps, where it
 * stays for the characters after it too. The fixed parts are those of
 * ICB 0x441f40: it lights the points around it, fading in over the
 * first 100 units, at 128 of 128. */
static void add_mega_lamp(CameraLights *c, uint8_t *L, const Mega *m, float pan)
{
    uint8_t *st = L + 68;
    double a = (double)pan * (double)-6.2831855f, sa = sin(a), ca = cos(a);
    double ox = m->lamp_offset[0], oz = m->lamp_offset[2];
    int k;

    if (m->lamp_cycles == 0)
        return;
    memset(L, 0, LIGHTS_LAMP_SIZE);
    L[0] = 1;                  /* states */
    L[3] = m->lamp_reach_set;  /* not read by the lighting */
    for (k = 0; k < 3; k++)
        wr16(st + 2 * k, m->lamp_colour[k]);
    wr16(st + 6, m->lamp_max);
    wr32(st + 8, (uint32_t)((int32_t)(int64_t)m->x + (int32_t)(int64_t)(ca * ox - sa * oz)));
    wr32(st + 12, (uint32_t)(m->lamp_offset[1] + (int32_t)(int64_t)m->y));
    wr32(st + 16, (uint32_t)((int32_t)(int64_t)m->z + (int32_t)(int64_t)(sa * ox + ca * oz)));
    wr16(st + 24, 4096);       /* its direction, unused by a point lamp */
    wr16(st + 30, 128);
    wr32(st + 32, 0);
    wr32(st + 36, 10000);
    wr32(st + 40, (uint32_t)m->lamp_fade2);
    wr32(st + 44, (uint32_t)m->lamp_reach2);
    lights_add(c, L);
}

static PrimList prims;
static uint32_t chars[640 * 480];
static uint16_t depth[640 * 480];
static int depth_ready;

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static RasterTexture textures[MEGA_MAX];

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

/* ICB 0x475ed0 (part): after a shot, the first frame whose second
 * marker is the hand's (INT or INT0) throws out a case from the hand
 * (ICB 0x40c880) and flashes the gun there, both in the character's
 * space, the hand's height taken from the origin's. Not done: when the
 * character turns a bone (vox +1798 == 1, aiming), the original turns
 * the point with it. */
static void shot(Mega *m, StageActor *a, const uint8_t *raj)
{
    RajMarker hand;
    int16_t at[3];
    int k;

    a->flash = 0;
    if (m->shot && raj_marker_count(raj, a->frame) > 1 &&
        ((hand = raj_marker(raj, a->frame, 1)).type == RAJ_MARKER_INT || hand.type == RAJ_MARKER_INT0)) {
        at[0] = (int16_t)hand.x;
        at[1] = (int16_t)(hand.y - raj_marker(raj, a->frame, 0).y);
        at[2] = (int16_t)hand.z;
        m->shot = 0;
        a->flash = 1;
        m->case_flying = 1;
        m->case_floor = 0;
        for (k = 0; k < 3; k++)
            a->flash_at[k] = m->case_pos[k] = at[k];
        m->case_vx = 4;
        m->case_vy = 16;
        m->case_bright = 200;
        m->case_bounces = 0;
    }
    a->case_flying = m->case_flying;
    a->case_bright = m->case_bright;
    memcpy(a->case_pos, m->case_pos, sizeof(a->case_pos));
    /* ICB 0x401ba0, drawing the smoke, takes 8 random numbers each
     * frame; they are taken here, once a cycle, so that the logic's
     * random numbers do not depend on the window. */
    a->smoke = m->smoke;
    if (m->smoke.mode)
        for (k = 0; k < 8; k++)
            a->smoke_jitter[k] = msvc_rand() % 5 - 2;
}

/* ED 0x464db0 (a character) and 0x464e90 (a prop): what the player can
 * use now, and how far it is in its 24 frames of glowing. */
static void glow_step(Session *s)
{
    int32_t target = s->player.has_target ? s->player.target : -1, actor = -1, prop = -1;

    if (target >= 0 && (uint32_t)target < s->count) {
        if (s->logic[target].image_type == 1)
            actor = s->glow.actors_on ? target : -1;
        else
            prop = s->glow.props_on ? target : -1;
    }
    if (actor >= 0 || prop >= 0)
        s->glow.phase = actor == s->glow.actor && prop == s->glow.prop ? (s->glow.phase + 1) % 24 : 0;
    s->glow.actor = actor;
    s->glow.prop = prop;
}

void stage_draw_props(Session *s, const CameraSet *c, uint32_t *pixels)
{
    /* ED 0x4aef30; 128 is added, kept to a byte (0x464f30). */
    static const uint8_t level[24] = { 0,  21, 42, 64,  85,  106, 127, 127, 106, 85,  64,  42,
                                       21, 255, 234, 212, 190, 169, 148, 148, 169, 190, 212, 234 };
    uint32_t tack = c->set_size >= 28 ? rd32(c->set + 24) : 0;
    PropGlow glow;

    memset(&glow, 0, sizeof(glow));
    if (s->game->el_dorado && s->glow.prop >= 0 && (uint32_t)s->glow.prop < s->count) {
        glow.name = hash_string(object_name(&s->obj[s->glow.prop]));
        glow.level = (uint8_t)(level[s->glow.phase] + 128);
        if (tack >= 28 && tack < c->set_size) {
            glow.tack = c->set + tack;
            glow.tack_size = c->set_size - tack;
        }
    }
    props_draw(c->props, c->props_size, camera_prop_state, s, glow.level ? &glow : NULL, pixels);
}

/* ICB 0x474900 (which characters), 0x476450 (their lights) and
 * 0x475590 (the shadow flag; ED 0x46f8e0). */
void stage_update(Session *s)
{
    const CameraSet *set = &s->cameras.set;
    Stage *st = &s->stage;
    CameraLights lamps;
    uint32_t id;
    int k;

    st->count = 0;
    s->game->strips++;
    if (s->game->el_dorado)
        glow_step(s);
    if (!set->loaded)
        return;
    if (set->set_size < 12 || rd32(set->set + 8) >= set->set_size ||
        !lights_read(&lamps, set->set + rd32(set->set + 8), set->set_size - rd32(set->set + 8), camera_prop_state, s))
        memset(&lamps, 0, sizeof(lamps));

    for (id = 0; id < s->count && st->count < STAGE_MAX; id++) {
        ObjectLogic *L = &s->logic[id];
        Mega *m = L->mega;
        StageActor *a = &st->actor[st->count];
        const uint8_t *raj;
        uint32_t raj_size, frames;
        float film[3], pos[3];
        int32_t ipos[3];
        int16_t zero[3] = { 0, 0, 0 };

        if (m == NULL || !cameras_object_in_view(s, id))
            continue;
        pos[0] = m->x, pos[1] = m->y, pos[2] = m->z;
        camera_world_to_film(set, pos, film);
        if (!(film[2] < -100.0f))
            continue;
        ipos[0] = (int32_t)m->x, ipos[1] = (int32_t)m->y, ipos[2] = (int32_t)m->z;
        if (camera_box_off_screen(set, ipos, zero) == 1)
            continue;
        if (L->anim >= 0 && vox_has(&m->vox, (uint32_t)L->anim) &&
            (raj = vox_raj(&m->vox, (uint32_t)L->anim, &raj_size)) != NULL &&
            (frames = raj_frames(raj, raj_size)) != 0) {
            int32_t brightness;

            a->id = id;
            a->floor_y = (int32_t)m->y;
            a->shadow = m->shadows;
            a->anim = (uint32_t)L->anim;
            a->frame = L->anim_step < frames ? L->anim_step : frames - 1;
            model_place(&a->place, pos, raj_marker(raj, a->frame, 0).y, L->turning ? L->draw_pan : L->pan,
                        L->anim_pan);
            a->turn[0] = m->neck;
            a->turn[1] = m->jaw;
            a->turn[2] = m->look;
            /* ICB 0x475590 */
            a->turn[3] = !s->game->el_dorado && (int32_t)id == s->player_id ? s->recoil : m->brow_r;
            a->turn[4] = m->brow_l;
            {
                /* The eyelids move while its "state" is 0. */
                int32_t var = object_var_find(&s->obj[id], "state");

                a->strip = var >= 0 && object_var_get(&s->obj[id], var) == 0 ? (int32_t)(s->game->strips & 0x7fffffff)
                                                                            : MODEL_STRIP_STILL;
            }
            shot(m, a, raj);
            /* ICB 0x476450: the camera's ambient, plus the character's
             * own: its glow in El Dorado (0x464e50, the table 0x4aef48);
             * In Cold Blood's option for it is always off (0x922371). */
            add_mega_lamp(&lamps, mega_lamps[st->count], m, L->pan);
            {
                int32_t at[3] = { a->place.pos[0], a->place.pos[1], a->place.pos[2] };
                static const uint8_t glow[24] = { 0,   10,  20,  30, 40, 50, 60, 70, 80, 90, 100, 110,
                                                  128, 120, 110, 90, 80, 70, 60, 50, 40, 30, 20,  10 };
                uint32_t own = (int32_t)id == s->glow.actor ? glow[s->glow.phase] : 0;
                uint16_t ambient[3];

                for (k = 0; k < 3; k++)
                    ambient[k] = lamps.ambient[k] + own > 255 ? 255 : (uint16_t)(lamps.ambient[k] + own);
                brightness = lights_pick(&lamps, at, ambient, &a->lights);
            }
            /* ICB 0x475590: too dark for its shade percentage, the
             * character is in shadow. */
            m->in_shadow = brightness < 12288 * (int32_t)m->shade_percentage / 100;
            st->count++;
        }
        /* ICB 0x474900: taken by the stage, its anim_pan is spent. */
        L->anim_pan = 0.0f;
    }
}

int stage_draw_actors(Session *s, uint32_t *pixels)
{
    const CameraSet *set = &s->cameras.set;
    const Stage *st = &s->stage;
    Projection proj;
    RasterTarget target;
    uint32_t i;
    int drawn = 0;

    if (!set->loaded)
        return 0;
    memcpy(proj.m, set->m, sizeof(proj.m));
    memcpy(proj.t, set->t, sizeof(proj.t));
    proj.focal = set->focal;

    prims_begin(&prims, s->game->el_dorado != 0);
    for (i = 0; i < st->count; i++) {
        const StageActor *a = &st->actor[i];
        VoxImage *v;
        const uint8_t *rab, *mesh_data, *tex_data, *held_data;
        uint32_t rab_size, mesh_size, tex_size, held_size, shadow_size, frames;
        RabFrame f;
        Rap mesh, held;

        if (a->id >= s->count || s->logic[a->id].mega == NULL)
            continue;
        v = &s->logic[a->id].mega->vox;
        rab = anim_rab(v, a->anim, &rab_size);
        mesh_data = vox_file(v, s->logic[a->id].mega->mesh, &mesh_size);
        tex_data = vox_file(v, s->logic[a->id].mega->texture, &tex_size);
        if (rab == NULL || mesh_data == NULL || tex_data == NULL || (frames = rab_frames(rab, rab_size)) == 0)
            continue;
        if (!rap_read(&mesh, mesh_data, mesh_size) || !rab_frame(rab, rab_size, a->frame < frames ? a->frame : frames - 1, &f) ||
            !raster_texture(&textures[drawn], tex_data, tex_size, NULL, 0))
            continue;
        {
            char name[96];

            /* A custom animation has its own set's. */
            const AnimSlots *slots = anim_slots(v->ed);
            const char *set = vox_set_name(v->ed, v->set), *end;
            int length = (int)strlen(set);

            if (((int)a->anim == slots->custom || (int)a->anim == slots->kept) &&
                (end = strrchr(v->name[slots->custom], '\\')) != NULL) {
                set = v->name[slots->custom];
                length = (int)(end - set);
            }
            if (s->logic[a->id].mega->held_set[0]) {   /* ED 0x46f8e0 */
                set = s->logic[a->id].mega->held_set;
                length = (int)strlen(set);
            }
            snprintf(name, sizeof(name), "%.*s\\pose.rap", length, set);
            held_data = vox_file(v, name, &held_size);
        }
        model_draw(&prims, &mesh, held_data && rap_read(&held, held_data, held_size) ? &held : NULL, &f, a->turn, &a->place, &proj, &a->lights, &textures[drawn],
                   a->strip);
        /* ICB 0x402a10: then its shadow. "Simple", the player's option
         * at start: one, straight down, taking 128 off each channel. */
        if (a->shadow && shadow_option == -1) {
            static const int32_t down[3] = { 0, -4096, 0 };
            const uint8_t *shadow_data = vox_file(v, "mesh_shadow.rap", &shadow_size);
            Rap shadow;

            if (shadow_data != NULL && rap_read(&shadow, shadow_data, shadow_size))
                model_shadow(&prims, &mesh, &shadow, &f, a->turn, &a->place, &proj, down, 0x80808080u, a->floor_y);
        }
        /* ICB 0x401880: then the gun's flash and its spent case. */
        if (a->flash)
            model_flash(&prims, &a->place, &proj, a->flash_at);
        if (a->case_flying)
            model_case(&prims, &a->place, &proj, a->case_pos, a->case_bright);
        model_smoke(&prims, &a->place, &proj, &a->smoke, a->smoke_jitter);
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
    prims.fine_clip = s->game->el_dorado != 0;
    prims_draw(&prims, &target);
    {
        uint32_t layr = set->set_size >= 20 ? rd32(set->set + 16) : 0;

        depth_composite(set->props, set->props_size, camera_prop_state, s,
                        layr && layr < set->set_size ? set->set + layr : NULL,
                        layr && layr < set->set_size ? set->set_size - layr : 0, chars, depth, pixels,
                        s->game->options.see_through);
    }
    weather_draw(set, pixels);
    return drawn;
}

/* ICB 0x46f500 and 0x46f510 give the offset: x, and twice y. */
void stage_shake(const Session *s, uint32_t *pixels)
{
    static uint32_t moved[640 * 480];
    int32_t dx = s->game->shake.offset[0], dy = 2 * s->game->shake.offset[1];
    int32_t x, y;

    if (dx == 0 && dy == 0)
        return;
    for (y = 0; y < 480; y++)
        for (x = 0; x < 640; x++) {
            int32_t sx = x - dx, sy = y - dy;

            moved[y * 640 + x] = sx >= 0 && sx < 640 && sy >= 0 && sy < 480 ? pixels[sy * 640 + sx] : 0;
        }
    memcpy(pixels, moved, sizeof(moved));
}
