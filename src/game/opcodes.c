/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * opcodes.c
 *
 * The script opcode functions of a game. Functions not reversed yet are a
 * stand-in that returns 0: it lets the script go on while objects are set
 * up (init scripts mostly declare things), and pauses the script until the
 * next cycle otherwise, so a script moves one call per cycle.
 */
#include "opcodes.h"
#include "session.h"
#include "look.h"
#include "motion.h"
#include "custom.h"
#include "animate.h"
#include "route.h"
#include "stairs.h"
#include "icons.h"
#include "chi.h"
#include "player_moves.h"
#include "remora.h"
#include "raj.h"
#include "../core/random.h"
#include "../core/hash.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fn_not_reversed(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)params;
    *result = 0;
    return s->initialising ? SCRIPT_FN_CONTINUE : SCRIPT_FN_PAUSE;
}


/* ICB 0x430740, ED 0x439900: fn_random(n), a number from 0 to n - 1. */
static int fn_random(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t n = (int32_t)params[0];

    (void)ctx;
    *result = n ? msvc_rand() % n : 0;   /* the original faults on 0 */
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x441940: fn_kill_me. The object shuts itself down for good. */
static int fn_kill_me(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    session_shut_down_object(ctx, "fn_kill_me");
    return SCRIPT_FN_PAUSE;
}

/* ICB 0x430d90: fn_no_logic. Freezes the object's logic: the session
 * cycle no longer runs its scripts. */
static int fn_no_logic(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    (void)params;
    s->logic[s->cur_id].mode = LOGIC_MODE_NONE;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x441ac0: fn_pause(cycles), our name. Holds the script on this call
 * for the given number of cycles, then lets it go on. */
static int fn_pause(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = &s->logic[s->cur_id];

    (void)result;
    if (!L->looping) {
        L->looping = 1;
        L->loop_counter = (int32_t)params[0];
    }
    if (L->loop_counter) {
        L->loop_counter--;
        return SCRIPT_FN_REPEAT;
    }
    L->looping = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42e0f0: fn_get_objects_lvar_value(object, variable). The value of
 * another object's variable, found by names. An unknown variable gives
 * index -1, and the original then reads the word before the variables
 * (the name hash of the object's last script); that read is kept. An
 * unknown object faults in the original; here the result is 0. */
static int fn_get_objects_lvar_value(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = linked_find_hash(&s->objects, hash_string((const char *)params[0]));
    const ScriptObject *obj;
    int32_t i;

    *result = 0;
    if (id < 0)
        return SCRIPT_FN_CONTINUE;
    obj = &s->obj[id];
    i = object_var_find(obj, (const char *)params[1]);
    if (i >= 0) {
        *result = object_var_get(obj, i);
    } else {
        uint32_t at = 0;
        const uint8_t *f = obj->data + OBJ_VARS;

        at = (uint32_t)f[0] | (uint32_t)f[1] << 8 | (uint32_t)f[2] << 16 | (uint32_t)f[3] << 24;
        if (at >= 4 && at <= obj->size)
            *result = (int32_t)((uint32_t)obj->data[at - 4] | (uint32_t)obj->data[at - 3] << 8 |
                                (uint32_t)obj->data[at - 2] << 16 | (uint32_t)obj->data[at - 1] << 24);
    }
    return SCRIPT_FN_CONTINUE;
}

/* --- events (ICB 0x4262a0..0x426670, wrappers 0x425d60..0x425f80) ----
 * Thin calls into the event manager (src/game/events.c) for the current
 * object. Only fn_is_event_waiting is the original name; the others are
 * ours, after the manager method each one calls. */

#define EVENTS(ctx) (&((Session *)(ctx))->game->events)
#define CUR(ctx)    (((Session *)(ctx))->cur_id)
#define STR(v)      ((const char *)(v))
#define HEARING(ctx) (&((Session *)(ctx))->game->hearing)

/* An object of the session by name; -1 if there is none, which the
 * manager then reports as out of range. */
static int32_t object_id(void *ctx, ScriptValue name)
{
    return linked_find_hash(&((Session *)ctx)->objects, hash_string(STR(name)));
}

/* ICB 0x4262a0 */
static int fn_register_for_event(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    events_register(EVENTS(ctx), CUR(ctx), STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4262c0 */
static int fn_unregister_for_event(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    events_unregister(EVENTS(ctx), CUR(ctx), STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4262e0: (object, event) */
static int fn_register_object_for_event(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    events_register(EVENTS(ctx), (uint32_t)object_id(ctx, params[0]), STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426330: (object, event) */
static int fn_unregister_object_for_event(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    events_unregister(EVENTS(ctx), (uint32_t)object_id(ctx, params[0]), STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426380: to every object listening. */
static int fn_post_event(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    events_post(EVENTS(ctx), STR(params[0]), (int32_t)CUR(ctx));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4263a0: (event, cycles) */
static int fn_post_future_event(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    events_post_repeating(EVENTS(ctx), STR(params[0]), (uint32_t)params[1], 0, (uint32_t)params[1]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4263c0: (event, start, interval, end) */
static int fn_post_repeating_event(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    events_post_repeating(EVENTS(ctx), STR(params[0]), (uint32_t)params[1], (uint32_t)params[2],
                          (uint32_t)params[3]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4263f0: also forgets any sound heard. */
static int fn_clear_all_events(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    events_clear_all(EVENTS(ctx), CUR(ctx));
    hearing_clear_heard(HEARING(ctx), (int32_t)CUR(ctx));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426420: (event) -> 1 if it was pending, and takes it. */
static int fn_is_event_waiting(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = events_check_waiting(EVENTS(ctx), CUR(ctx), STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426450: (object, event) */
static int fn_did_object_send_last_event(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = events_did_object_send_last(EVENTS(ctx), CUR(ctx), object_id(ctx, params[0]), STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4264c0: (event) -> object id */
static int fn_get_id_of_last_object_to_post_event(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = events_last_sender(EVENTS(ctx), CUR(ctx), STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4264f0: (object, event) */
static int fn_post_named_event_to_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    events_post_to_object(EVENTS(ctx), STR(params[1]), object_id(ctx, params[0]), (int32_t)CUR(ctx));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426550: (object id, event) */
static int fn_post_named_event_to_object_id(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    events_post_to_object(EVENTS(ctx), STR(params[1]), (int32_t)params[0], (int32_t)CUR(ctx));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426580 */
static int fn_shut_down_event_processing(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    events_shut_down_object(EVENTS(ctx), CUR(ctx));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4265a0: (event) */
static int fn_is_registered_for_event(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = events_is_registered(EVENTS(ctx), CUR(ctx), STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4265d0: (object, event) */
static int fn_is_object_registered_for_event(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = events_is_registered(EVENTS(ctx), (uint32_t)object_id(ctx, params[0]), STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426630 and 0x426670: its hearing too. */
static int fn_suspend_events(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    events_set_suspended(EVENTS(ctx), CUR(ctx), 1);
    hearing_suspend(HEARING(ctx), (int32_t)CUR(ctx), 1);
    return SCRIPT_FN_CONTINUE;
}

static int fn_unsuspend_events(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    events_set_suspended(EVENTS(ctx), CUR(ctx), 0);
    hearing_suspend(HEARING(ctx), (int32_t)CUR(ctx), 0);
    return SCRIPT_FN_CONTINUE;
}

/* --- placing objects and asking where they are ---------------------- */

static ObjectLogic *cur_logic(void *ctx)
{
    Session *s = ctx;

    return &s->logic[s->cur_id];
}

/* ICB 0x425350 (thunk 0x422910), ED 0x431520: op 387 (ED 299),
 * fn_sync_with_object(name, value), our name. Two objects meet: each
 * marks itself waiting (logic +40 = 42) and remembers the other (+36).
 * The second to arrive finds the first waiting, marks itself met (43)
 * and goes on; the first, repeating until then, finds the other met,
 * clears both marks and goes on. The second parameter is not read. */
static int fn_sync_with_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx), *P;
    int32_t *partner = &LOGIC_AREA(L, 36), *mark = &LOGIC_AREA(L, 40);

    (void)result;
    if (!L->looping) {
        *partner = object_id(ctx, params[0]);
        *mark = 42;
        L->looping = 1;
    }
    if (*partner < 0 || (uint32_t)*partner >= s->count) {
        fprintf(stderr, "fn_sync_with_object: no object %s\n", STR(params[0]));
        L->looping = 0;
        return SCRIPT_FN_CONTINUE;
    }
    P = &s->logic[*partner];
    if (LOGIC_AREA(P, 40) == 42) {
        *mark = 43;
        L->looping = 0;
        return SCRIPT_FN_CONTINUE;
    }
    if (LOGIC_AREA(P, 40) == 43) {
        LOGIC_AREA(P, 40) = 0;
        *mark = 0;
        L->looping = 0;
        return SCRIPT_FN_CONTINUE;
    }
    return SCRIPT_FN_REPEAT;
}

static const char *cur_name(void *ctx)
{
    Session *s = ctx;

    return object_name(&s->obj[s->cur_id]);
}

/* The logic record of an object named by a script, or NULL. */
static ObjectLogic *named_logic(void *ctx, ScriptValue name)
{
    Session *s = ctx;
    int32_t id = object_id(ctx, name);

    return id < 0 ? NULL : &s->logic[id];
}

/* ICB 0x42c440: fn_create_mega. Takes a character record from the
 * session's pool of 24. It does not make the object a character yet:
 * fn_set_voxel_image_path does. */
static int fn_create_mega(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    (void)params;
    if (s->mega_count == MEGA_MAX) {
        fprintf(stderr, "%s: fn_create_mega: no character records left\n", cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    memset(&s->megas[s->mega_count], 0, sizeof(Mega));
    s->megas[s->mega_count].visible = 1;   /* ICB 0x441420 */
    s->megas[s->mega_count].clearance = 25;   /* ICB 0x441420 */
    s->megas[s->mega_count].speech_colour[1] = 230;
    s->megas[s->mega_count].speech_colour[2] = 230;
    s->megas[s->mega_count].anim_speed = 1;
    s->megas[s->mega_count].foot_weight = 100;
    s->megas[s->mega_count].height = 170;
    s->megas[s->mega_count].inventory_active = 1;
    s->megas[s->mega_count].shadows = 1;
    s->megas[s->mega_count].next_anim = anim_slots(s->game->el_dorado)->none;
    cur_logic(ctx)->mega = &s->megas[s->mega_count++];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42c640: fn_set_voxel_image_path(character, outfit). Names the
 * character's images and makes the object a character (image type 1).
 * Its animation set uses the weapon set as it is now. The original also
 * names the mesh, textures and palette here, for drawing. */
static int fn_set_voxel_image_path(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    if (L->mega == NULL) {
        fprintf(stderr, "%s: fn_set_voxel_image_path before fn_create_mega\n", cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    snprintf(L->mega->character, sizeof(L->mega->character), "%s", STR(params[0]));
    snprintf(L->mega->outfit, sizeof(L->mega->outfit), "%s", STR(params[1]));
    snprintf(L->mega->mesh, sizeof(L->mega->mesh), "mesh.rap");
    L->mega->no_crouch = s->game->el_dorado && (strcmp(L->mega->outfit, "barrel") == 0 || strcmp(L->mega->outfit, "dress") == 0);
    snprintf(L->mega->texture, sizeof(L->mega->texture), "material.revtex");
    vox_init(&L->mega->vox, s->game->el_dorado, &s->outfits, s->root, L->mega->character, L->mega->outfit, L->mega->weapon);
    L->anim = anim_slots(s->game->el_dorado)->stand;   /* ICB 0x408430, for the current object */
    L->anim_step = 0;
    L->image_type = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42c830: fn_init_from_nico_file. Places a prop at the position
 * stored under its name in pxwgfeatures, on the floor under it. A prop
 * with no position or no floor is shut down. */
static int fn_init_from_nico_file(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    Nico n;

    (void)result;
    (void)params;
    if (!nico_find(&s->features, cur_name(ctx), &n)) {
        session_shut_down_object(s, "fn_init_from_nico_file - no nico");
        return SCRIPT_FN_PAUSE;
    }
    L->prop_x = n.x;
    L->prop_y = n.y >= n.floor_y ? n.y : n.floor_y;
    L->prop_z = n.z;
    L->pan = n.pan;
    L->prop_pan = n.pan;
    L->floor = floors_find(&s->floors, n.x, n.z, n.floor_y, 0);
    if (L->floor == -1) {
        session_shut_down_object(s, "fn_init_from_nico_file - no floor");
        return SCRIPT_FN_PAUSE;
    }
    L->position_set = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42ca80: fn_init_from_marker_file. Places a character at the
 * marker with its name. Its floor is found after its first logic cycle. */
static int fn_init_from_marker_file(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    const Marker *m = markers_find(&s->markers, cur_name(ctx));

    (void)result;
    (void)params;
    if (m == NULL || L->mega == NULL) {
        session_shut_down_object(s, "fn_init_from_marker_file - no marker");
        return SCRIPT_FN_PAUSE;
    }
    L->mega->x = m->x;
    L->mega->y = m->y;
    L->mega->z = m->z;
    L->pan = m->pan;
    L->position_set = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42cba0: fn_init_mega_from_nico. Places a character at a nico
 * position, standing on its floor height. */
static int fn_init_mega_from_nico(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    Nico n;

    (void)result;
    (void)params;
    if (!nico_find(&s->features, cur_name(ctx), &n) || L->mega == NULL) {
        session_shut_down_object(s, "fn_init_mega_from_nico - no nico");
        return SCRIPT_FN_PAUSE;
    }
    L->mega->x = n.x;
    L->mega->y = n.floor_y;
    L->mega->z = n.z;
    L->pan = n.pan;
    L->position_set = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42eca0, 0x42ed30, 0x42edc0: fn_get_objects_x/y/z(object), whole
 * units, cut toward zero. */
static int get_coord(void *ctx, ScriptValue *result, ScriptValue name, int axis)
{
    ObjectLogic *L = named_logic(ctx, name);
    float v = 0;

    if (L != NULL) {
        if (L->image_type && L->mega)
            v = axis == 0 ? L->mega->x : axis == 1 ? L->mega->y : L->mega->z;
        else
            v = axis == 0 ? L->prop_x : axis == 1 ? L->prop_y : L->prop_z;
    }
    *result = (int32_t)v;
    return SCRIPT_FN_CONTINUE;
}

static int fn_get_objects_x(void *ctx, ScriptValue *result, ScriptValue *params)
{
    return get_coord(ctx, result, params[0], 0);
}

static int fn_get_objects_y(void *ctx, ScriptValue *result, ScriptValue *params)
{
    return get_coord(ctx, result, params[0], 1);
}

static int fn_get_objects_z(void *ctx, ScriptValue *result, ScriptValue *params)
{
    return get_coord(ctx, result, params[0], 2);
}

/* ICB 0x431190: fn_is_mega_within_area(object, x1, z1, x2, z2), strictly
 * inside. */
static int fn_is_mega_within_area(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = named_logic(ctx, params[0]);
    const Mega *m = L ? L->mega : NULL;

    *result = m != NULL &&
              (float)(int32_t)params[1] < m->x && (float)(int32_t)params[3] > m->x &&
              (float)(int32_t)params[2] < m->z && (float)(int32_t)params[4] > m->z;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x430c20: fn_is_object_on_this_floor(object, floor name). */
static int fn_is_object_on_this_floor(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = named_logic(ctx, params[0]);
    int32_t floor = linked_find_hash(&s->floors.file, hash_string(STR(params[1])));

    *result = L != NULL && floor == L->floor;
    return SCRIPT_FN_CONTINUE;
}

/* --- prop animations (ICB 0x407820..0x407cc0) -------------------------
 * pxwgpropanims has an item per prop, named after it: a u16 count, then
 * u16 offsets (from the item start) of its animations. An animation: u16
 * offset of its name, two u16 not read here, a u8 frame count, a u8 not
 * read here, then the frames, one byte each. Playing an animation sets
 * the prop's state to each frame in turn, one per cycle. */

/* The current prop's item in pxwgpropanims, or NULL. */
static const uint8_t *prop_item(void *ctx, uint32_t *size)
{
    Session *s = ctx;
    int32_t i = linked_find_hash(&s->prop_anims, hash_string(cur_name(ctx)));

    return i < 0 ? NULL : linked_item(&s->prop_anims, (uint32_t)i, size);
}

/* The animation of the current prop with that name, or NULL. */
static const uint8_t *prop_anim(void *ctx, const char *anim)
{
    uint32_t size = 0;
    const uint8_t *p = prop_item(ctx, &size);
    int32_t i = propanims_find(p, size, anim);

    return i < 0 ? NULL : propanims_anim(p, size, (uint32_t)i);
}

#define ANIM_FRAMES(a)   PROPANIM_FRAMES(a)
#define ANIM_FRAME(a, i) PROPANIM_FRAME(a, i)

/* ICB 0x407820: fn_prop_animate(anim). Plays the animation through, one
 * frame per cycle, holding the script on this call until the last frame
 * is shown. A prop without the animation is shut down. */
static int fn_prop_animate(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    const uint8_t *a = prop_anim(ctx, STR(params[0]));

    (void)result;
    if (a == NULL) {
        session_shut_down_object(s, "by fn_prop_animate");
        return SCRIPT_FN_PAUSE;
    }
    if (!L->looping) {
        s->prop_state[s->cur_id] = ANIM_FRAME(a, 0);
        L->anim_step = 0;
        L->looping = 1;
        return SCRIPT_FN_REPEAT;
    }
    if (L->anim_step == (uint32_t)(ANIM_FRAMES(a) - 1)) {
        L->looping = 0;
        return SCRIPT_FN_CONTINUE;
    }
    L->anim_step++;
    s->prop_state[s->cur_id] = ANIM_FRAME(a, L->anim_step);
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x407cc0: fn_test_prop_anim(anim). Does the prop have it, with at
 * least one frame? */
static int fn_test_prop_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    const uint8_t *a = prop_anim(ctx, STR(params[0]));

    *result = a != NULL && ANIM_FRAMES(a) != 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x407b70 and 0x407a10: show the first or last frame at once.
 * Quirk: a prop without the animation is shut down and the call answers
 * "repeat". */
static int prop_set_frame(void *ctx, const char *anim, int last, const char *why)
{
    Session *s = ctx;
    const uint8_t *a = prop_anim(ctx, anim);

    if (a == NULL) {
        session_shut_down_object(s, why);
        return SCRIPT_FN_REPEAT;
    }
    s->prop_state[s->cur_id] = last ? ANIM_FRAME(a, ANIM_FRAMES(a) - 1) : ANIM_FRAME(a, 0);
    return SCRIPT_FN_CONTINUE;
}

static int fn_prop_set_to_first_frame(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return prop_set_frame(ctx, STR(params[0]), 0, "by fn_prop_set_to_first_frame");
}

static int fn_prop_set_to_last_frame(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return prop_set_frame(ctx, STR(params[0]), 1, "by fn_prop_set_to_last_frame");
}

/* --- character and object state ------------------------------------- */

/* ICB 0x42d260 and 0x42d290, our names after their log messages ("set
 * interact", "stop interact"). They set and clear logic record +198. */
static int fn_set_interact(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    cur_logic(ctx)->interact = 1;
    return SCRIPT_FN_CONTINUE;
}

static int fn_stop_interact(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    cur_logic(ctx)->interact = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42eb10, our name: prints a value to the debug log (a number, or
 * the object's name and a string if it is 256 or more, so a pointer). The
 * log is compiled out; while a debug key is held the call repeats. */
static int fn_print(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)result;
    (void)params;
    return SCRIPT_FN_CONTINUE;
}

/* The weapon table at ICB 0x4acce0 (ED 0x4a22d0): the animation set
 * names (vox.c), then whether each is armed. */
static const uint8_t weapon_armed[4] = { 0, 1, 0, 1 };

/* The set called `name`, or -1. */
static int32_t weapon_find(const Session *s, const char *name)
{
    uint32_t i, n = vox_set_count(s->game->el_dorado);

    for (i = 0; i < n; i++)
        if (strcmp(name, vox_set_name(s->game->el_dorado, i)) == 0)
            return (int32_t)i;
    return -1;
}

/* ICB 0x42e610, ED 0x437e40 (ED op 0): fn_set_weapon(name). An unknown
 * name pauses the script and changes nothing. */
static int fn_set_weapon(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);
    int32_t i = weapon_find(ctx, STR(params[0]));

    (void)result;
    if (i < 0) {
        fprintf(stderr, "%s: fn_set_weapon: no weapon %s\n", cur_name(ctx), STR(params[0]));
        return SCRIPT_FN_PAUSE;
    }
    if (L->mega)
        L->mega->weapon = i;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42e7c0 (op 250), ED 0x438750 (189): fn_set_anim_set (our name)(set).
 * As fn_set_weapon, and the character's animations are remade from the
 * set's folder (0x408430: back to standing, frame 0). The player also
 * goes to the still state of the set (0x4acd28): stood, armed, crouched
 * or crouched armed. */
static int32_t still_state(const Session *s, uint32_t set)
{
    static const int32_t icb[4] = { PLAYER_STOOD, PLAYER_ARMED, PLAYER_CROUCHED, PLAYER_ARMED_CROUCHED };

    return s->game->el_dorado ? (set ? ED_PLAYER_CROUCHED : ED_PLAYER_STOOD) : icb[set & 3];
}

static int fn_set_anim_set(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    uint32_t i;

    (void)result;
    if ((i = (uint32_t)weapon_find(s, STR(params[0]))) == (uint32_t)-1) {
        fprintf(stderr, "%s: fn_set_anim_set: no weapon %s\n", cur_name(ctx), STR(params[0]));
        return SCRIPT_FN_PAUSE;
    }
    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    L->mega->weapon = i;
    if (s->player_live && (int32_t)s->cur_id == s->player_id)
        s->player.state = still_state(s, i);   /* ICB 0x4576d0 */
    vox_init(&L->mega->vox, s->game->el_dorado, &s->outfits, s->root, L->mega->character, L->mega->outfit, i);
    L->anim = anim_slots(s->game->el_dorado)->stand;
    L->anim_step = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42e950 (op 298), ED 0x438920 (222): fn_set_player_pose(set). As
 * fn_set_anim_set, for the player, who is then still and goes back to
 * that state after being held. The original logs the names it tries. */
static int fn_set_player_pose(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    int32_t i = weapon_find(s, STR(params[0]));

    (void)result;
    if (i < 0) {
        fprintf(stderr, "WARNING - fn_set_player_pose %s specified weapon does not exist [%s]\n", cur_name(ctx),
                STR(params[0]));
        return SCRIPT_FN_PAUSE;
    }
    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    L->mega->weapon = (uint32_t)i;
    s->player.state = s->player.previous = still_state(s, (uint32_t)i);
    vox_init(&L->mega->vox, s->game->el_dorado, &s->outfits, s->root, L->mega->character, L->mega->outfit,
             (uint32_t)i);
    L->anim = anim_slots(s->game->el_dorado)->stand;
    L->anim_step = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4415a0: fn_get_persons_weapon(object): 1 if it holds a gun. */
static int fn_get_persons_weapon(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = named_logic(ctx, params[0]);

    *result = L && L->mega && L->mega->weapon < 4 ? weapon_armed[L->mega->weapon] : 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x432240: fn_set_to_dead. */
static int fn_set_to_dead(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    (void)params;
    if (L->mega)
        L->mega->dead = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42e580: fn_get_state_flag(object): is the character dead? */
static int fn_get_state_flag(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = named_logic(ctx, params[0]);

    *result = L && L->mega ? L->mega->dead : 0;
    return SCRIPT_FN_CONTINUE;
}

static void position(const ObjectLogic *L, float *x, float *y, float *z)
{
    if (L->image_type && L->mega) {
        *x = L->mega->x;
        *y = L->mega->y;
        *z = L->mega->z;
    } else {
        *x = L->prop_x;
        *y = L->prop_y;
        *z = L->prop_z;
    }
}

/* ICB 0x42ef20: fn_is_object_near(object, distance), our name. Is the
 * object less than distance away on the ground and less than 200 in
 * height? The original's error message calls it fn_is_object_dead, a
 * message copied from elsewhere: the code is a distance test. */
static int fn_is_object_near(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = named_logic(ctx, params[0]);
    float x0, y0, z0, x1, y1, z1, dx, dz;
    int32_t d = (int32_t)params[1];

    *result = 0;
    if (L == NULL)
        return SCRIPT_FN_CONTINUE;
    position(cur_logic(ctx), &x0, &y0, &z0);
    position(L, &x1, &y1, &z1);
    if (fabs((double)y1 - y0) >= 200.0)
        return SCRIPT_FN_CONTINUE;
    dx = x1 - x0;
    dz = z1 - z0;
    *result = (double)(d * d) > (double)dx * dx + (double)dz * dz;
    return SCRIPT_FN_CONTINUE;
}

/* --- built-in logic set-up (ICB 0x412870, 0x412a10, 0x4130d0) ---------
 * Some objects hand their logic to the engine: simple animators and two
 * kinds of door. The setters store parameters and switch the logic mode;
 * from then on the session runs the built-in logic instead of scripts
 * (not reversed yet: such objects stand still). */

/* ICB 0x407e30: Validate_prop_anim. The index of the current prop's
 * named animation if it has frames. Quirk: a missing animation also gives
 * 0, the index of the first. */
static int32_t validate_prop_anim(void *ctx, const char *anim)
{
    uint32_t size = 0;
    const uint8_t *p = prop_item(ctx, &size);
    int32_t i = propanims_find(p, size, anim);
    const uint8_t *a = i < 0 ? NULL : propanims_anim(p, size, (uint32_t)i);

    return a != NULL && ANIM_FRAMES(a) ? i : 0;
}

#define CUSTOM(L, off) LOGIC_AREA(L, off)

static int32_t cur_prop_item(void *ctx)
{
    Session *s = ctx;

    return linked_find_hash(&s->prop_anims, hash_string(cur_name(ctx)));
}

/* ICB 0x412870: fn_set_custom_simple_animator. Loops the prop's first
 * animation. A prop whose first animation has no frames is shut down. */
static int fn_set_custom_simple_animator(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    int32_t item = cur_prop_item(ctx);
    uint32_t size = 0;
    const uint8_t *p = item < 0 ? NULL : linked_item(&s->prop_anims, (uint32_t)item, &size);
    const uint8_t *a = propanims_anim(p, size, 0);

    (void)result;
    (void)params;
    if (a == NULL || ANIM_FRAMES(a) == 0) {
        session_shut_down_object(s, "by fn_set_custom_simple_animator");
        return SCRIPT_FN_PAUSE;
    }
    L->anim_step = 0;
    L->mode = LOGIC_MODE_SIMPLE_ANIMATOR;
    CUSTOM(L, 36) = item;
    L->far_mode = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x412a10: fn_set_custom_button_operated_door(param). Also raises
 * the prop's height by 179. */
static int fn_set_custom_button_operated_door(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    CUSTOM(L, 56) = (int32_t)params[0];
    CUSTOM(L, 60) = 0;
    L->mode = LOGIC_MODE_BUTTON_DOOR;
    CUSTOM(L, 64) = cur_prop_item(ctx);
    CUSTOM(L, 68) = validate_prop_anim(ctx, "opening");
    CUSTOM(L, 72) = validate_prop_anim(ctx, "closing");
    L->custom_kind = 1;
    L->prop_y += 179.0f;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4130d0: fn_set_custom_auto_door(p0, p1, p2). */
static int fn_set_custom_auto_door(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    CUSTOM(L, 36) = (int32_t)params[0];
    CUSTOM(L, 40) = (int32_t)params[1];
    CUSTOM(L, 56) = (int32_t)params[2];
    CUSTOM(L, 72) = (int32_t)params[1];
    L->mode = LOGIC_MODE_AUTO_DOOR;
    CUSTOM(L, 44) = cur_prop_item(ctx);
    CUSTOM(L, 48) = validate_prop_anim(ctx, "opening");
    CUSTOM(L, 52) = validate_prop_anim(ctx, "closing");
    L->custom_kind = 7;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42ca10: fn_has_nico, our name. Does the current object have a
 * position in pxwgfeatures? */
static int fn_has_nico(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    Nico n;

    (void)params;
    *result = nico_find(&s->features, cur_name(ctx), &n);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42f460: fn_object_name_to_list(object). Adds an object to the
 * current object's near list (at most 10; the original does not stop at
 * 10, it only logs). */
static int fn_object_name_to_list(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);
    int32_t n = LOGIC_AREA(L, 32);

    (void)result;
    if (n < 0 || n >= 10) {
        fprintf(stderr, "%s: fn_object_name_to_list: list full\n", cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    LOGIC_AREA(L, 36 + 4 * n) = object_id(ctx, params[0]);
    LOGIC_AREA(L, 32) = n + 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x430180: fn_near_list(distance). Is a living character of the near
 * list within distance (and less than 200 in height)? */
static int fn_near_list(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = custom_near_list(ctx, (int32_t)params[0]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x410230: fn_register_chi. The current object is Chi, the companion
 * whom doors also open for. */
static int fn_register_chi(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    (void)params;
    s->chi_id = (int32_t)s->cur_id;
    s->chi_registered = 1;
    return SCRIPT_FN_CONTINUE;
}

/* --- Chi (chi.c) ------------------------------------------------------
 * The names are ours unless the executable's messages give them. */

/* Puts an object at the head of the player's history (used = 1): chi
 * will go through it as the player did. */
static void history_push_object(Session *s, int32_t id)
{
    Player *p = &s->player;

    p->history_at = (p->history_at + 1) % PLAYER_HISTORY;
    p->history[p->history_at].used = 1;
    p->history[p->history_at].floor = id;
}

/* ICB 0x40ea10 (body 0x40f080): op 141, fn_chi. Chi's logic, a cycle a
 * call; it never ends. */
static int fn_chi(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    return chi_cycle(ctx);
}

/* ICB 0x40e9f0 (body 0x40ebb0): op 140, fn_simple_chi. */
static int fn_simple_chi(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)result;
    (void)params;
    fprintf(stderr, "fn_simple_chi not supported\n");
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40ea30 (body 0x40ebd0): op 189, fn_start_chi_following. */
static int fn_start_chi_following(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Chi *c = &((Session *)ctx)->chi;

    (void)result;
    (void)params;
    c->following = 1;
    c->at = ((Session *)ctx)->player.history_at;
    c->mode = CHI_FOLLOWING;
    /* The deciding state; El Dorado also counts her registered again. */
    if (((Session *)ctx)->game->el_dorado) {
        ((Session *)ctx)->chi_registered = 1;
        c->state = 3;
    } else {
        c->state = 7;
    }
    c->timer = 100;
    c->fight = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40eb10 (body 0x40ec30): op 249, fn_stop_chi_following. */
static int fn_stop_chi_following(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Chi *c = &((Session *)ctx)->chi;

    (void)result;
    (void)params;
    c->following = 0;
    c->mode = CHI_STOPPED;
    if (((Session *)ctx)->game->el_dorado)
        ((Session *)ctx)->chi_registered = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40eb90 (body 0x40eea0): op 376, fn_set_chi_distances(near, far):
 * she walks up to the player beyond `far` and stops within `near`. */
static int fn_set_chi_distances(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Chi *c = &((Session *)ctx)->chi;

    (void)result;
    c->near2 = (float)(params[0] * params[0]);
    c->far2 = (float)(params[1] * params[1]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40ea70 (body 0x40ee00): op 197, fn_get_chi_mode: 1 following,
 * 2 lost, 3 stopped. */
static int fn_get_chi_mode(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    *result = ((Session *)ctx)->chi.mode;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40ea90 (body 0x410180): op 223, fn_is_chi_following: chi is
 * there, running, following and alive. */
static int fn_is_chi_following(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    const ObjectLogic *L;

    (void)params;
    *result = 0;
    if (!s->chi_registered || s->chi_id < 0 || (uint32_t)s->chi_id >= s->count)
        return SCRIPT_FN_CONTINUE;
    L = &s->logic[s->chi_id];
    if (L->status != OBJ_STATUS_HELD && s->chi.following)
        *result = !(L->mega && L->mega->dead);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40eab0 (body 0x4101f0): op 224, fn_wait_for_chi: waits until chi
 * has caught up with the player's history. */
static int fn_wait_for_chi(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    (void)params;
    return s->player.history_at != s->chi.at ? SCRIPT_FN_REPEAT : SCRIPT_FN_CONTINUE;
}

/* ICB 0x40eaf0 (body 0x410210): op 230, fn_chi_catch_up: chi counts as
 * having caught up. */
static int fn_chi_catch_up(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    (void)params;
    s->chi.at = s->player.history_at;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40ead0 (body 0x40edb0): op 225, fn_add_to_chi_history: the
 * current object (a door or lift the player used) goes into the
 * history. */
static int fn_add_to_chi_history(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    (void)params;
    history_push_object(s, (int32_t)s->cur_id);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40ea50 (body 0x40ec60): op 191, fn_add_interaction_to_chi_history:
 * the object the current character uses (mega +812). */
static int fn_add_interaction_to_chi_history(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    const Mega *m = s->logic[s->cur_id].mega;

    (void)result;
    (void)params;
    if (m)
        history_push_object(s, (int32_t)m->interact_target);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40eb50 (body 0x40ecf0): op 309, fn_send_chi_to_named_object(name):
 * the named object goes into the history. */
static int fn_send_chi_to_named_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = linked_find_hash(&s->objects, hash_string(STR(params[0])));

    (void)result;
    if (id < 0)
        fprintf(stderr, "fn_send_chi_to_named_object - object [%s] does not exist\n", STR(params[0]));
    history_push_object(s, id);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40eb70 (body 0x40ee20): op 354, fn_chi_check_trouble: when chi
 * has caught up and sees the player, or is fighting (state 11), the
 * player counts as in trouble (she joins the fight). */
static int fn_chi_check_trouble(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    (void)params;
    if ((s->chi.at == s->player.history_at && s->player_id >= 0 &&
         sight_bit(s->sight.sees, s->cur_id, (uint32_t)s->player_id)) ||
        s->chi.state == 11)
        s->chi.fight = 1;
    return SCRIPT_FN_CONTINUE;
}

/* --- line of sight (ICB 0x4266b0..0x426be0) ---------------------------
 * Objects watch others; the engine tells a watcher with a
 * "line_of_sight" event when it starts to see one (src/game/sight.c).
 * The names of the watch functions are ours. */

#define SIGHT(ctx) (&((Session *)(ctx))->sight)

/* ICB 0x4266b0: fn_watch_object(object), our name. The original does not
 * check the name; an unknown one corrupts its tables. */
static int fn_watch_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t id = object_id(ctx, params[0]);

    (void)result;
    if (id >= 0)
        sight_watch(SIGHT(ctx), CUR(ctx), (uint32_t)id);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426710: fn_stop_watching_object(object), our name. */
static int fn_stop_watching_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t id = object_id(ctx, params[0]);

    (void)result;
    if (id >= 0)
        sight_unwatch(SIGHT(ctx), CUR(ctx), (uint32_t)id);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426770: fn_object_watches(watcher, object), our name. */
static int fn_object_watches(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t w = object_id(ctx, params[0]), id = object_id(ctx, params[1]);

    (void)result;
    if (w >= 0 && id >= 0)
        sight_watch(SIGHT(ctx), (uint32_t)w, (uint32_t)id);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426800: fn_object_stops_watching(watcher, object), our name. */
static int fn_object_stops_watching(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t w = object_id(ctx, params[0]), id = object_id(ctx, params[1]);

    (void)result;
    if (w >= 0 && id >= 0)
        sight_unwatch(SIGHT(ctx), (uint32_t)w, (uint32_t)id);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426890: fn_can_see(object), our name. Did the last test find
 * that the current object sees it? 0 for an unknown name. */
static int fn_can_see(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t id = object_id(ctx, params[0]);

    *result = id >= 0 && sight_bit(SIGHT(ctx)->sees, CUR(ctx), (uint32_t)id);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426930: fn_can_object_see(watcher, object), our name. */
static int fn_can_object_see(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t w = object_id(ctx, params[0]), id = object_id(ctx, params[1]);

    *result = w >= 0 && id >= 0 && sight_bit(SIGHT(ctx)->sees, (uint32_t)w, (uint32_t)id);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x440960 (SetFieldOfView), from 0x426a40: fn_set_field_of_view(deg),
 * our name. Megas only; 360 turns the test off. */
static int fn_set_field_of_view(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    if (CUR(ctx) < SIGHT_OBJECT_MAX && cur_logic(ctx)->image_type == 1)
        SIGHT(ctx)->fov[CUR(ctx)] = (uint32_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4409b0 (SetSightRange), from 0x426a60: fn_set_sight_range(d). */
static int fn_set_sight_range(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    if (CUR(ctx) < SIGHT_OBJECT_MAX)
        SIGHT(ctx)->range[CUR(ctx)] = (uint32_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4409f0 (SetSightHeight), from 0x426a80: fn_set_sight_height(h):
 * how far above or below its eyes the object looks. */
static int fn_set_sight_height(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    if (CUR(ctx) < SIGHT_OBJECT_MAX)
        SIGHT(ctx)->height[CUR(ctx)] = (float)(uint32_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426aa0: fn_line_of_sight_suspend. The current object sees nothing
 * and nobody sees it, until fn_line_of_sight_unsuspend. */
static int fn_line_of_sight_suspend(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    sight_suspend(SIGHT(ctx), CUR(ctx));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426ad0: fn_line_of_sight_unsuspend. */
static int fn_line_of_sight_unsuspend(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    if (CUR(ctx) < SIGHT_OBJECT_MAX)
        SIGHT(ctx)->suspended[CUR(ctx)] = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426b00: fn_line_of_sight_now(object, stance). A test made now,
 * whatever the height: stance 0 as the object stands, 1 standing, 2
 * crouching. */
static int fn_line_of_sight_now(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t id = object_id(ctx, params[0]);

    *result = id >= 0 && sight_test(ctx, CUR(ctx), (uint32_t)id, 0, (int)params[1], 1);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426ba0: fn_can_see_in_dark(flag). Characters in shadow do not
 * hide from this object. */
static int fn_can_see_in_dark(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    if (CUR(ctx) < SIGHT_OBJECT_MAX)
        SIGHT(ctx)->sees_in_dark[CUR(ctx)] = params[0] != 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x432010, ED 0x43a890: fn_shadows_on(). The current character
 * casts shadows (when the player's options draw them). */
static int fn_shadows_on(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    (void)params;
    if (m == NULL)
        fprintf(stderr, "%s: fn_shadows_on says people only!\n", cur_name(ctx));
    else
        m->shadows = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x432050: fn_shadows_off(). */
static int fn_shadows_off(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    (void)params;
    if (m == NULL)
        fprintf(stderr, "%s: fn_shadows_off says people only!\n", cur_name(ctx));
    else
        m->shadows = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x43a930 (thunk 0x436750): ops 349 and 351, fn_set_shadows(on),
 * our name. */
static int fn_set_shadows(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    if (m == NULL)
        fprintf(stderr, "%s: fn_shadows_off says people only!\n", cur_name(ctx));
    else
        m->shadows = (uint8_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x439880: op 342, fn_radial_interact(radius). The player can use
 * this prop from any side within the radius. */
static int fn_radial_interact(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    if (L->image_type != 0)
        fprintf(stderr, "fn_radial_interact - object [%s] is not a prop!\n", cur_name(ctx));
    L->interact_flags |= 4;
    L->interact_radius = (int32_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x43b2e0: op 343, fn_link_interact_floors(a, b), our name. Once
 * per pair. */
static int fn_link_interact_floors(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    player_link_floors(ctx, STR(params[0]), STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x432090, ED 0x43a980: fn_set_shade_percentage(percent). The
 * current character is in shadow, hidden from sight, when the light on
 * it is below this much of 12288 (stage.c). 0 at start: never. */
static int fn_set_shade_percentage(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    if (m == NULL) {
        fprintf(stderr, "fn_set_shade_percentage [%s] says people only!\n", cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    if (params[0] > 99)
        fprintf(stderr, "fn_set_shade_percentage [%s] percentages usually go 0-99\n", cur_name(ctx));
    m->shade_percentage = (uint8_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x46f520 (ED 0x468f10): fn_set_screen_offset(x, y), our name. The scene is
 * drawn moved by x and 2 * y pixels. */
static int fn_set_screen_offset(void *ctx, ScriptValue *result, ScriptValue *params)
{
    GameState *g = ((Session *)ctx)->game;

    (void)result;
    g->shake.offset[0] = g->shake.target[0] = (int32_t)params[0];
    g->shake.offset[1] = g->shake.target[1] = (int32_t)params[1];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x46f550 (ED 0x468f40): fn_shake_screen(cycles, x range, y range,
 * x step, y step). Runs for cycles calls, one a cycle: each call shows
 * the offset the last one chose and picks the next, a random step of at
 * most the step size (6 at most), kept within the range (3 at most), in
 * 1000 tries. A step that cannot reach the range from where it is starts
 * from 0. When the cycles are over it goes back to 0, and the call ends
 * once the scene shows 0. */
static int fn_shake_screen(void *ctx, ScriptValue *result, ScriptValue *params)
{
    GameState *g = ((Session *)ctx)->game;
    int32_t rx = (int32_t)params[1], ry = (int32_t)params[2];
    int32_t sx = (int32_t)params[3], sy = (int32_t)params[4];
    int32_t x, y, tries;

    (void)result;
    if (rx > 3)
        rx = 3;
    if (ry > 3)
        ry = 3;
    g->shake.range[0] = rx, g->shake.range[1] = ry;
    if (sx > 6)
        sx = 6;
    if (sy > 6)
        sy = 6;
    if (!g->shake.running) {
        g->shake.running = 1;
        g->shake.cycles = (int32_t)params[0];
        if (g->shake.cycles < 0)
            fprintf(stderr, "%s: cycles < 0 in fn_shake_screen???\n", cur_name(ctx));
    }
    g->shake.offset[0] = g->shake.target[0];
    g->shake.offset[1] = g->shake.target[1];
    if (g->shake.cycles <= 0) {
        int moved = g->shake.target[0] || g->shake.target[1];

        g->shake.target[0] = g->shake.target[1] = 0;
        if (moved)
            return SCRIPT_FN_REPEAT;
        g->shake.running = 0;
        return SCRIPT_FN_CONTINUE;
    }
    g->shake.cycles--;
    if (sx + g->shake.target[0] < -rx || g->shake.target[0] - sx > rx)
        g->shake.offset[0] = 0;
    if (sy + g->shake.target[1] < -ry || g->shake.target[1] - sy > ry)
        g->shake.offset[1] = 0;
    x = msvc_rand() % (2 * sx + 1) - sx + g->shake.offset[0];
    y = msvc_rand() % (2 * sy + 1) - sy + g->shake.offset[1];
    for (tries = 1; tries <= 1000; tries++) {
        if (x <= rx && x >= -rx && y <= ry && y >= -ry)
            break;
        x = msvc_rand() % (2 * sx + 1) - sx + g->shake.offset[0];
        y = msvc_rand() % (2 * sy + 1) - sy + g->shake.offset[1];
    }
    if (tries > 1000) {
        x = g->shake.offset[0];
        y = g->shake.offset[1];
    }
    g->shake.target[0] = x;
    g->shake.target[1] = y;
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x442060 (ED 0x446560): turns a character's own lamp on for
 * cycles (0: off), of colour r, g, b (0..255), at an offset from its
 * feet, ahead of it in z, reaching reach units (0: none given). */
void mega_lamp(void *ctx, Mega *m, int32_t cycles, int32_t r, int32_t g, int32_t b,
                      int32_t ox, int32_t oy, int32_t oz, int32_t reach)
{
    uint16_t c[3];
    int k;

    m->lamp_cycles = cycles ? cycles + 1 : 0;
    if (r > 255 || r < 0 || g > 255 || g < 0 || b > 255 || b < 0)
        fprintf(stderr, "%s: Dynamic light rgb %d,%d,%d out of range (0-255)\n", cur_name(ctx), (int)r, (int)g,
                (int)b);
    c[0] = (uint16_t)((r << 12) / 256);
    c[1] = (uint16_t)((g << 12) / 256);
    c[2] = (uint16_t)((b << 12) / 256);
    m->lamp_max = c[0];
    for (k = 0; k < 3; k++) {
        m->lamp_colour[k] = c[k];
        if (c[k] > m->lamp_max)
            m->lamp_max = c[k];
    }
    m->lamp_offset[0] = (int16_t)ox;
    m->lamp_offset[1] = (int16_t)oy;
    m->lamp_offset[2] = (int16_t)oz;
    m->lamp_reach_set = reach != 0;
    if (reach) {
        m->lamp_reach2 = reach * reach;
        m->lamp_fade2 = reach * reach / 100;
    }
}

/* ICB 0x441fa0: fn_set_dynamic_light(cycles, r, g, b, x, y, z, reach),
 * our name after its message. The current character's own lamp. */
static int fn_set_dynamic_light(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    if (m != NULL)
        mega_lamp(ctx, m, params[0], params[1], params[2], params[3], params[4], params[5], params[6], params[7]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x441fe0: fn_set_mega_dynamic_light(object, cycles, r, g, b, x,
 * y, z, reach), our name. A named character's lamp. */
static int fn_set_mega_dynamic_light(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = object_id(ctx, params[0]);

    (void)result;
    if (id >= 0 && (uint32_t)id < s->count && s->logic[id].mega != NULL)
        mega_lamp(ctx, s->logic[id].mega, params[1], params[2], params[3], params[4], params[5], params[6],
                  params[7], params[8]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40d880: the puffs start again, one after another, below the
 * floor of -64. */
static void smoke_reset(Smoke *k)
{
    int i;

    k->floor = -64;
    for (i = 0; i < 8; i++) {
        k->done[i] = 0;
        k->life[i] = (int16_t)(k->floor + (k->mode != 1 ? 2 * i : 4 * i));
    }
    k->finished = 0;
}

/* ICB 0x40d800: fn_set_smoke(mode, x, y, z), our name. The current
 * character smokes from (x, y, z) in its space: mode 0 none, 1 a steady
 * trail, 2 one breath out (a guard exhaling his cigarette). */
static int fn_set_smoke(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    if (m == NULL)
        return SCRIPT_FN_CONTINUE;
    m->smoke.mode = (uint8_t)params[0];
    smoke_reset(&m->smoke);
    m->smoke.pos[0] = (int16_t)params[1];
    m->smoke.pos[1] = (int16_t)params[2];
    m->smoke.pos[2] = (int16_t)params[3];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42b540 (op 0 and op 320, through 0x427090): fn_do_nothing
 * (our name). Calls left in the scripts by the designers: a prop's
 * "this object will close down", a guard's "lp". */
static int fn_do_nothing(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)result;
    (void)params;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42ba20 (body 0x430320): op 113, fn_get_found_object (our name).
 * The object a search left in +76: fn_object_name_to_list's find, or
 * what hits a lift (999 nothing). */
static int fn_get_found_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    *result = LOGIC_AREA(cur_logic(ctx), 76);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429140 (body 0x4295f0): op 91, fn_get_remora_mode (our name).
 * The Remora's mode while it is up (0x8ea504), else -1. The parameter is
 * not read. */
static int fn_get_remora_mode(void *ctx, ScriptValue *result, ScriptValue *params)
{
    const Remora *r = &((Session *)ctx)->remora;

    (void)params;
    *result = r->up ? r->mode : -1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429180 (body 0x4296b0): op 136, fn_add_remora_icon(icon) (our
 * name): to the icons that fn_remora_choose offers. The original also
 * reads its picture ahead of time. */
static int fn_add_remora_icon(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    icons_add(&((Session *)ctx)->game->icons, icon_list_remora, STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x408e10 (body 0x408e30): op 356, fn_preload_custom_anims (our
 * name). Opens the current character's animation set file (vox image
 * +1464, hash +1608) through the resource cache. Nothing to do here. */
static int fn_preload_custom_anims(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)result;
    (void)params;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42bec0 (body 0x431120): op 285, fn_set_object_type (our name).
 * Sets the current object's kind (+124): 5 the player and chi, 3 a
 * guard, 2 a mine. */
static int fn_set_object_type(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    cur_logic(ctx)->custom_kind = (int32_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4561f0 (body 0x45b680): op 351, fn_is_player_striking (our
 * name). Is the player throwing an unarmed blow (state 21)? */
static int fn_is_player_striking(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)params;
    *result = s->player.state == PLAYER_STRIKE;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42b660 (body 0x42d5e0): op 38, fn_is_mega_near_prop (our
 * name)(range). Is a character that is not held less than 200 from the
 * current prop in height and less than range from it in x and in z (a
 * square, not a circle)? Laser beams and kiefer's body ask. The prop's
 * own position (+148) is read even for a character. */
static int fn_is_mega_near_prop(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    const ObjectLogic *me = cur_logic(ctx);
    double range = (double)(int32_t)params[0];
    uint32_t i;

    *result = 0;
    for (i = 0; i < s->count; i++) {
        const ObjectLogic *o = &s->logic[i];
        const Mega *m = o->mega;

        if (o->image_type != 1 || o->status == OBJ_STATUS_HELD || m == NULL)
            continue;
        if (fabs((double)me->prop_y - m->y) < 200.0
                && range > fabs((double)me->prop_x - m->x)
                && range > fabs((double)me->prop_z - m->z)) {
            *result = 1;
            break;
        }
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x466f90 (body 0x4677f0, ED op 300, 0x460df0): op 388, fn_route_to_xz_straight (our
 * name)(x, z, run, end_stand). Walks (or runs) the current character in
 * a straight line to (x, z), through barriers, and ends stepping into a
 * stand if end_stand. Waits while another character has made a route
 * this cycle. Result 1 when there, 0 when no route could be made. */
static int fn_route_to_xz_straight(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    int32_t r = 0;

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping == 42) {
        if (L->turning)
            return SCRIPT_FN_REPEAT;
        L->looping = 0;
        *result = 1;
        return SCRIPT_FN_CONTINUE;
    }
    if (L->looping < 2) {
        L->looping = 1;   /* ICB 0x409660: the animations are loaded here */
        if (route_busy(s))
            return SCRIPT_FN_REPEAT;
        if (!route_make(s, &r, (int32_t)params[0], (int32_t)params[1], params[2] != 0, 3, params[3] != 0)) {
            *result = r;
            L->looping = 0;
            return SCRIPT_FN_CONTINUE;
        }
    }
    if (route_follow(s)) {
        /* El Dorado waits for a turn under way to finish (looping 42). */
        if (s->game->el_dorado && L->turning) {
            L->looping = 42;
            return SCRIPT_FN_REPEAT;
        }
        L->looping = 0;
        *result = 1;
        return SCRIPT_FN_CONTINUE;
    }
    return SCRIPT_FN_REPEAT;
}

/* Ops 170 and 11: as op 388, but round the barriers that cross a square
 * about the character as wide as the way is long (on x plus on z); if
 * that finds no way, in a straight line. */
static int route_to_xz_limited(void *ctx, ScriptValue *result, ScriptValue *params, int end_stand)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    Mega *m = L->mega;
    RouteBuilder *b = &s->route_builder;
    int32_t r = 0, x = (int32_t)params[0], z = (int32_t)params[1], mx, mz, d;
    int ok;

    if (m == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping < 2) {
        L->looping = 1;
        if (route_busy(s))
            return SCRIPT_FN_REPEAT;
        mx = (int32_t)m->x;
        mz = (int32_t)m->z;
        d = (x - mx < 0 ? mx - x : x - mx) + (z - mz < 0 ? mz - z : z - mz);
        b->limited = 1;
        b->limit[0] = mx - d;
        b->limit[1] = mz - d;
        b->limit[2] = mx + d;
        b->limit[3] = mz + d;
        ok = route_make(s, &r, x, z, params[2] != 0, 0, end_stand);
        b->limited = 0;
        if (!ok) {
            if (r) {
                L->looping = 0;
                *result = 1;
                return SCRIPT_FN_CONTINUE;
            }
            route_make(s, &r, x, z, params[2] != 0, 3, end_stand);
        }
    }
    if (route_follow(s)) {
        /* El Dorado's op 11 waits for a turn under way (looping 42; it
         * follows the ended route meanwhile). */
        if (end_stand && s->game->el_dorado && L->turning) {
            L->looping = 42;
            return SCRIPT_FN_REPEAT;
        }
        L->looping = 0;
        *result = 1;
        return SCRIPT_FN_CONTINUE;
    }
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x466ef0 (body 0x467690, ED op 134, 0x460c90): op 170,
 * fn_route_to_xz (our name)(x, z, run, unused). Never ends in a stand. */
static int fn_route_to_xz(void *ctx, ScriptValue *result, ScriptValue *params)
{
    return route_to_xz_limited(ctx, result, params, 0);
}

/* ICB 0x466ed0 (body 0x467470, ED 0x460ac0): op 11,
 * fn_route_to_xz_and_stand (our name)(x, z, run, unused). As op 170,
 * ending in a stand. Its log line calls it "tiny". */
static int fn_route_to_xz_and_stand(void *ctx, ScriptValue *result, ScriptValue *params)
{
    return route_to_xz_limited(ctx, result, params, 1);
}

/* ICB 0x42bb00 (body 0x42e210, ED 0x438420): fn_set_objects_lvar_value(object,
 * variable, value). Sets another object's variable, found by names. As
 * with the getter, an unknown variable is index -1: the word before the
 * variables (the name hash of the object's last script) is written. An
 * unknown object faults in the original; here nothing happens. */
static int fn_set_objects_lvar_value(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = linked_find_hash(&s->objects, hash_string((const char *)params[0]));
    ScriptObject *obj;
    int32_t i;

    (void)result;
    if (id < 0) {
        fprintf(stderr, "fn_set_objects_lvar_value - object [%s] not found\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    obj = &s->obj[id];
    i = object_var_find(obj, (const char *)params[1]);
    if (i >= 0) {
        object_var_set(obj, i, (int32_t)params[2]);
    } else {
        uint8_t *f = obj->data + OBJ_VARS;
        uint32_t at = (uint32_t)f[0] | (uint32_t)f[1] << 8 | (uint32_t)f[2] << 16 | (uint32_t)f[3] << 24;
        uint32_t v = (uint32_t)(int32_t)params[2];

        fprintf(stderr, "[%s] fn_set_objects_lvar_value - object [%s] has no variable [%s]\n",
                cur_name(ctx), STR(params[0]), STR(params[1]));
        if (at >= 4 && at <= obj->size) {
            obj->data[at - 4] = (uint8_t)v;
            obj->data[at - 3] = (uint8_t)(v >> 8);
            obj->data[at - 2] = (uint8_t)(v >> 16);
            obj->data[at - 1] = (uint8_t)(v >> 24);
        }
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42b7e0 (body 0x42ea60, ED 0x438a30): fn_set_custom(set). The current
 * character's custom animations come from this set (+884) from now on
 * (+1331), until a custom animation ends. The name must be lower case. */
static int fn_set_custom(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    if (m == NULL) {
        fprintf(stderr, "fn_set_custom finds [%s] is not a mega\n", cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    snprintf(m->custom, sizeof(m->custom), "%s", STR(params[0]));
    m->use_custom = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42c160 (body 0x42ee50, ED 0x438fd0): fn_has_mega_our_height(object). Is that
 * character at exactly the current character's height? The original
 * faults on an unknown object or one that is not a character; here the
 * result is then 0. */
static int fn_has_mega_our_height(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = linked_find_hash(&s->objects, hash_string((const char *)params[0]));
    const Mega *me = cur_logic(ctx)->mega;

    *result = 0;
    if (id < 0 || s->logic[id].mega == NULL || me == NULL) {
        fprintf(stderr, "fn_has_mega_our_height - [%s] is not a mega\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    *result = s->logic[id].mega->y == me->y;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4294c0 (body 0x429c40): op 215, fn_wait_for_remora (our name).
 * The Remora object's script waits here until the player brings the
 * Remora up. The first call clears the object's events, the Remora's
 * icons and its page; once it is up, the mode it was brought up for (or
 * the scanner) starts, "logic_rerun" is posted to the object and the
 * call ends. */
static int fn_wait_for_remora(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    (void)params;
    if (!L->looping) {
        L->looping = 1;
        events_clear_all(&s->game->events, s->cur_id);
        icons_reset(&s->game->icons, icon_list_remora);
        remora_clear(&s->remora);
        return SCRIPT_FN_REPEAT;
    }
    if (!s->remora.up)
        return SCRIPT_FN_REPEAT;
    remora_start_mode(&s->remora);
    events_post_to_object(&s->game->events, "logic_rerun", (int32_t)s->cur_id, (int32_t)s->cur_id);
    L->looping = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x441120 (body 0x441b80, ED 0x4461b0): fn_object_rerun_logic_context(object).
 * That object reruns its logic context next cycle (+199). The original
 * faults on an unknown name. */
static int fn_object_rerun_logic_context(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = named_logic(ctx, params[0]);

    (void)result;
    if (L == NULL) {
        fprintf(stderr, "fn_object_rerun_logic_context - object [%s] does not exist\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    L->context_request = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40d2d0 (body 0x40d540): fn_set_neck_bone(bone). The bone the
 * current character turns its head by, in both bone turns (+1758,
 * +1798 of its animation set). */
static int fn_set_neck_bone(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    if (m == NULL) {
        fprintf(stderr, "fn_set_neck_bone called by non mega %s\n", cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    m->neck.bone = m->look.bone = (int16_t)(int8_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40d5e0 (op 336), ED 0x40c8f0 (256): fn_set_neck_vector(x, y, z,
 * speed). */
static int fn_set_neck_vector(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    look_vector(ctx, (int32_t)CUR(ctx), (int32_t)params[0], (int32_t)params[1], (int32_t)params[2], (int32_t)params[3]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40d670 (op 337), ED 0x40c980 (257): fn_set_object_neck_vector (our
 * name)(object, x, y, z, speed). */
static int fn_set_object_neck_vector(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    look_vector(ctx, object_id(ctx, params[0]), (int32_t)params[1], (int32_t)params[2], (int32_t)params[3],
                (int32_t)params[4]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40d370 (op 338), ED 0x40c6b0 (258): fn_simple_look (our name)
 * (direction). */
static int fn_simple_look(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    look_simple(ctx, (int32_t)CUR(ctx), (int32_t)params[0]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40d3e0 (op 339), ED 0x40c720 (259): fn_object_simple_look (our
 * name)(object, direction). */
static int fn_object_simple_look(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    look_simple(ctx, object_id(ctx, params[0]), (int32_t)params[1]);
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x40c660 (op 307): fn_set_mega_height(height). Where the player's
 * eyes look for this character's head. */
static int fn_set_mega_height(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    if (m == NULL)
        fprintf(stderr, "fn_set_mega_height called for %s which is not a mega!\n", cur_name(ctx));
    else
        m->height = (int32_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x441100 (body 0x441550): op 229, fn_set_to_exclusive_coords (our
 * name, from its error message). Sets the current character's +1332. */
static int fn_set_to_exclusive_coords(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    (void)params;
    if (m == NULL) {
        fprintf(stderr, "terminal misuse of fn_set_to_exclusive_coords\n");
        return SCRIPT_FN_CONTINUE;
    }
    m->exclusive_coords = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42af50 (body 0x42afd0): op 360, fn_set_footstep_sfx (our
 * name)(sfx). The footstep sound on floors without one of their own. */
static int fn_set_footstep_sfx(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    s->footstep_sfx = hash_string(STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42af70 (body 0x42b000): op 361, fn_set_floor_footstep_sfx (our
 * name)(floor, sfx). "special" and "ladder" set those sounds; any other
 * name is a floor's (up to 32). The original warns at 32 and writes on;
 * an unknown floor is index -1. */
static int fn_set_floor_footstep_sfx(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    const char *floor = STR(params[0]);
    uint32_t sfx = hash_string(STR(params[1]));

    (void)result;
    if (strcmp(floor, "special") == 0) {
        s->footstep_special = sfx;
    } else if (strcmp(floor, "ladder") == 0) {
        s->footstep_ladder = sfx;
    } else if (s->footstep_floor_count == 32) {
        fprintf(stderr, "trying to set more than the maximum (32) amount of specific floor footsteps "
                        "(trying %s=%s)\n", floor, STR(params[1]));
    } else {
        s->footstep_floor[s->footstep_floor_count].floor = linked_find_hash(&s->floors.file, hash_string(floor));
        s->footstep_floor[s->footstep_floor_count].sfx = sfx;
        s->footstep_floor_count++;
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42b110 (op 362), ED 0x435490 (278): fn_set_footstep_weight (our
 * name)(percent). How loud this character's steps are, 0 to 200. */
static int fn_set_footstep_weight(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;
    int32_t weight = (int32_t)params[0];

    (void)result;
    if (m == NULL) {
        fprintf(stderr, "Cant set footstep weight for non-mega %s\n", cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    if (weight < 0 || weight > 200)
        fprintf(stderr, "Cant set %s footstep weight to %d, allowed range is 0-200%%\n", cur_name(ctx), weight);
    m->foot_weight = (uint8_t)weight;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42b180 (op 363), ED 0x435500 (279): fn_set_special_footsteps
 * (our name)(on). This character steps with the session's special sound,
 * whatever the floor. */
static int fn_set_special_footsteps(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    if (m == NULL) {
        fprintf(stderr, "Cant set special footsteps for non-mega %s\n", cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    if (params[0] && s->footstep_special == 0)
        fprintf(stderr, "Mega %s set special footstep on but no special footstep has been specified\n", cur_name(ctx));
    m->special_footsteps = params[0] != 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x441240 (op 412): fn_set_sparkle (our name)(x, y, z). A sparkle
 * shows at this point of the world, kept as an offset from the object,
 * so it moves with it. */
static int fn_set_sparkle(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);
    int mega = L->image_type == 1 && L->mega != NULL, i;
    int32_t at[3], d;

    (void)result;
    at[0] = (int32_t)(mega ? L->mega->x : L->prop_x);
    at[1] = (int32_t)(mega ? L->mega->y : L->prop_y);
    at[2] = (int32_t)(mega ? L->mega->z : L->prop_z);
    d = (int32_t)params[0] - at[0];
    if (d > 32000 || d < -32000)   /* only x is checked */
        fprintf(stderr, "Sparkle position too far away from object, sparkle %d,%d,%d object %d,%d,%d\n",
                (int32_t)params[0], (int32_t)params[1], (int32_t)params[2], at[0], at[1], at[2]);
    for (i = 0; i < 3; i++)
        L->sparkle_offset[i] = (int16_t)((int32_t)params[i] - at[i]);
    L->sparkle = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x441340 (op 413): fn_stop_sparkle (our name)(). */
static int fn_stop_sparkle(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    cur_logic(ctx)->sparkle = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x433500 (op 56): fn_forget_icon_choice (our name)(). The icon
 * chosen in a menu (ED 0x5e7114) is not chosen any more. */
static int fn_forget_icon_choice(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    ((Session *)ctx)->game->menu.chosen = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x4334a0 (op 57): fn_is_icon_chosen (our name)(). */
static int fn_is_icon_chosen(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    *result = ((Session *)ctx)->game->menu.chosen;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42aa60 (body 0x42ada0) and 0x42aa80 (body 0x42ad60): ops 390
 * and 391, fn_preload_music and fn_play_music (our names)(hash). Wait
 * while sound memory is kept for music (fn_speak_allocate_music), fade
 * the music playing, then load (0x42ab60) or play (0x42ac70) that of the
 * hash, which cuts the fade short. */
static int fn_preload_music(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    if (((Session *)ctx)->game->music_bytes)
        return SCRIPT_FN_REPEAT;
    sound_fade_music(ctx);
    sound_preload_music(ctx, (uint32_t)params[0], 0);
    return SCRIPT_FN_CONTINUE;
}

static int fn_play_music(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    if (((Session *)ctx)->game->music_bytes)
        return SCRIPT_FN_REPEAT;
    sound_fade_music(ctx);
    sound_play_music(ctx, (uint32_t)params[0], 0);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42aaa0 (body 0x42ade0): op 392, fn_stop_music() (our name):
 * fades the music and waits until it is silent. */
static int fn_stop_music(void *ctx, ScriptValue *result, ScriptValue *params)
{
    GameState *g = ((Session *)ctx)->game;

    (void)result;
    (void)params;
    if (g->music_bytes)
        return SCRIPT_FN_REPEAT;
    sound_fade_music(ctx);
    return sound_music_playing(&g->sound) ? SCRIPT_FN_REPEAT : SCRIPT_FN_CONTINUE;
}

/* ICB 0x42ab20 (body 0x42af00): op 397, fn_speak_stop_music(), and
 * ED 0x434f90 (0x4352a0): op 304, fn_stop_sting() (our names): fades the
 * music and does not wait. */
static int fn_speak_stop_music(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    sound_fade_music(ctx);
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x435220 and 0x4351a0: fn_preload_sting(name), fn_play_sting(name).
 * El Dorado's music goes by name; one ending in "_t" loops. */
static int sting(Session *s, const char *name, int start)
{
    size_t n = strlen(name);
    int loop = n >= 2 && strcmp(name + n - 2, "_t") == 0;

    if (n < 3)
        fprintf(stderr, "%s(%s): Invalid sting name!\n", start ? "fn_play_sting" : "fn_preload_sting", name);
    sound_fade_music(s);
    (start ? sound_play_music : sound_preload_music)(s, hash_string(name), loop);
    return SCRIPT_FN_CONTINUE;
}

static int fn_preload_sting(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return sting(ctx, STR(params[0]), 0);
}

static int fn_play_sting(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return sting(ctx, STR(params[0]), 1);
}

/* ICB 0x42ae20 (thunk 0x42aac0): op 394, fn_speak_allocate_music(secs,
 * hz). Keeps 64000 bytes a second of sound memory for music (1 to 20
 * seconds), leaving 30 - 1.08 a second of speech. */
static int fn_speak_allocate_music(void *ctx, ScriptValue *result, ScriptValue *params)
{
    GameState *g = ((Session *)ctx)->game;
    int32_t secs = (int32_t)params[0];

    (void)result;
    if (secs <= 0 || secs > 20)
        fprintf(stderr, "Invalid parameter to speak_allocate_music(secs, hz): secs = %d\n", (int)secs);
    g->speech_secs = (float)(30.0 - (double)secs * 1.08);
    g->music_bytes = 64000 * secs;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42af20 (thunk 0x42ab40): op 398, fn_speak_deallocate_music(),
 * our name. */
static int fn_speak_deallocate_music(void *ctx, ScriptValue *result, ScriptValue *params)
{
    GameState *g = ((Session *)ctx)->game;

    (void)result;
    (void)params;
    g->music_bytes = 0;
    g->speech_secs = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42ae80 and 0x42aec0 (thunks 0x42aae0, 0x42ab00): ops 395 and
 * 396, fn_speak_preload_music and fn_speak_play_music(hash): as ops 390
 * and 391 without the wait; they complain without memory kept. */
static int fn_speak_preload_music(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    if (!((Session *)ctx)->game->music_bytes)
        fprintf(stderr, "speak_preload_music() called before speak_allocate_music()!\n");
    sound_fade_music(ctx);
    sound_preload_music(ctx, (uint32_t)params[0], 0);
    return SCRIPT_FN_CONTINUE;
}

static int fn_speak_play_music(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    if (!((Session *)ctx)->game->music_bytes)
        fprintf(stderr, "speak_play_music() called before speak_allocate_music()!\n");
    sound_fade_music(ctx);
    sound_play_music(ctx, (uint32_t)params[0], 0);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42bea0 (body 0x431620), ED op 207 (0x43a000): op 276,
 * fn_register_stairway(other end, down, length). Registers the current
 * object as a stair end; the result is its number of steps. */
static int fn_register_stairway(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = stairs_register(ctx, STR(params[0]), (uint8_t)params[1] != 0, (uint32_t)params[2], 1, 18);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42bee0 (body 0x4315f0), ED op 216 (0x439fd0): op 286,
 * fn_register_ladder (our name)(other end, down, length): as
 * fn_register_stairway, with rungs 24 high. */
static int fn_register_ladder(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = stairs_register(ctx, STR(params[0]), (uint8_t)params[1] != 0, (uint32_t)params[2], 0, 24);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42c1a0 and 0x42c1c0 (bodies 0x431650, 0x431670), ED ops 283 and
 * 284: ops 369 and 370, fn_activate_stair_or_ladder and
 * fn_deactivate_stair_or_ladder (our names)(index). Both ends. */
static int fn_activate_stair_or_ladder(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    stairs_set_state(ctx, (uint32_t)params[0], 1);
    return SCRIPT_FN_CONTINUE;
}

static int fn_deactivate_stair_or_ladder(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    stairs_set_state(ctx, (uint32_t)params[0], 0);
    return SCRIPT_FN_CONTINUE;
}

/* Screen fades (fade.c), our names. "To" raises the overlay to its
 * colour over the cycles and leaves it on; "from" lowers it and turns
 * it off. The number is the blend; ED's inverse ones take 255 minus
 * each component. */
static int fade_op(void *ctx, int32_t blend, int up, const ScriptValue *c2, const ScriptValue *c, ScriptValue cycles, int invert)
{
    int32_t a[3] = { 0, 0, 0 }, b[3];
    int i;

    for (i = 0; i < 3; i++) {
        if (c2)
            a[i] = (int32_t)c2[i];
        b[i] = invert ? 255 - (int32_t)c[i] : (int32_t)c[i];
    }
    return fade_cycle(&((Session *)ctx)->game->fade, blend, up, a, b, (int32_t)cycles);
}

#define FADE_OP(fn, blend, up, invert) \
    static int fn(void *ctx, ScriptValue *result, ScriptValue *params) \
    { \
        (void)result; \
        return fade_op(ctx, blend, up, NULL, params, params[3], invert); \
    }

/* ICB 0x427170, 0x4271a0, 0x4271d0, 0x427200, 0x427230, 0x427260: ops
 * 310, 311 and 323 to 326 (r, g, b, cycles); ED 0x432d50, 0x432d80,
 * 0x432db0, 0x432de0, 0x432e10, 0x432e50: ops 232, 233, 244 to 247. */
FADE_OP(fn_fade_to_colour, 0, 1, 0)
FADE_OP(fn_fade_from_colour, 0, 0, 0)
FADE_OP(fn_fade_to_colour_1, 1, 1, 0)
FADE_OP(fn_fade_from_colour_1, 1, 0, 0)
FADE_OP(fn_fade_to_colour_2, 2, 1, 0)
FADE_OP(fn_fade_from_colour_2, 2, 0, 0)
FADE_OP(fn_fade_to_inverse_colour, 1, 1, 1)
FADE_OP(fn_fade_from_inverse_colour, 1, 0, 1)

/* ICB 0x427290, ED 0x432e90: op 327 (ED 248), (r2, g2, b2, r, g, b,
 * cycles) in blend 3. */
static int fn_fade_to_two_colours(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return fade_op(ctx, 3, 1, params, params + 3, params[6], 0);
}

/* ICB 0x4272e0: op 322, (blend, up, r2, g2, b2, r, g, b, cycles). */
static int fn_fade(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return fade_op(ctx, (int32_t)params[0], params[1] != 0, params + 2, params + 5, params[8], 0);
}

/* ICB 0x427300's start: before the camera is loaded, the bars move at
 * once. */
static int bars_op(void *ctx, int32_t mode, const int32_t colour[3], int32_t percent, int32_t cycles)
{
    Session *s = ctx;

    if (!s->cameras.set.loaded)
        cycles = 1;
    return bars_cycle(&s->game->bars, mode, colour, percent, cycles);
}

/* ICB 0x4272c0: op 312, fn_screen_bars(mode, r, g, b, percent, cycles),
 * our name: bars over the top and bottom of the screen, each percent of
 * half its height; mode 0 draws them at once, 1 fades them in or out,
 * 2 puts them in place and fades them. */
static int fn_screen_bars(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t c[3] = { (int32_t)params[1], (int32_t)params[2], (int32_t)params[3] };

    (void)result;
    return bars_op(ctx, (int32_t)params[0], c, (int32_t)params[4], (int32_t)params[5]);
}

/* ICB 0x4270a0: op 203, fn_widescreen(on), our name: black bars of 27%
 * (64 lines each) in 6 cycles, or away. */
static int fn_widescreen(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t c[3] = { 0, 0, 0 };

    (void)result;
    return bars_op(ctx, 0, c, params[0] ? 27 : 0, 6);
}

/* ICB 0x4312e0 (thunk 0x42be60): op 268, fn_register_conveyor(x0, y,
 * z0, x1, z1, dx, dz), our name. At most 10. */
static int fn_register_conveyor(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int i;

    (void)result;
    for (i = 0; i < 10 && s->conveyor[i].used; i++)
        ;
    if (i == 10) {
        fprintf(stderr, "too many conveyors!\n");
        return SCRIPT_FN_CONTINUE;
    }
    s->conveyor[i].x0 = (float)(int32_t)params[0];
    s->conveyor[i].y = (float)(int32_t)params[1];
    s->conveyor[i].z0 = (float)(int32_t)params[2];
    s->conveyor[i].x1 = (float)(int32_t)params[3];
    s->conveyor[i].z1 = (float)(int32_t)params[4];
    s->conveyor[i].dx = (float)(int32_t)params[5];
    s->conveyor[i].dz = (float)(int32_t)params[6];
    s->conveyor[i].used = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4313a0 (thunk 0x42be80): op 269, fn_stop_conveyor(x0, y), our
 * name: the conveyor that starts at x0 at height y. */
static int fn_stop_conveyor(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int i;

    (void)result;
    for (i = 0; i < 10; i++)
        if (s->conveyor[i].used == 1 && (float)(int32_t)params[0] == s->conveyor[i].x0 &&
            (float)(int32_t)params[1] == s->conveyor[i].y) {
            s->conveyor[i].used = 0;
            return SCRIPT_FN_CONTINUE;
        }
    fprintf(stderr, "no conveyor @ %d,%d\n", (int)(int32_t)params[0], (int)(int32_t)params[1]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x430760 (op 127), ED 0x439920 (103): fn_change_session(session,
 * door). The session to change to at the next frame (lower case), the
 * door to arrive by, and the player's "hits" to take along. Pauses. */
static int fn_change_session(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    GameState *g = s->game;
    size_t i;

    (void)result;
    snprintf(g->next_session, sizeof(g->next_session), "%s", STR(params[0]));
    for (i = 0; g->next_session[i]; i++)
        g->next_session[i] = (char)tolower((unsigned char)g->next_session[i]);
    g->change_session = 1;
    if (g->el_dorado) {   /* 0x439920: only that; there is no second argument */
        g->arrival[0] = '\0';
        return SCRIPT_FN_PAUSE;
    }
    snprintf(g->arrival, sizeof(g->arrival), "%s", STR(params[1]));
    g->arrived = 1;
    if (s->player_id >= 0) {
        const ScriptObject *obj = &s->obj[s->player_id];
        int32_t v = object_var_find(obj, "hits");

        if (v >= 0)
            g->player_hits = object_var_get(obj, v);
    }
    return SCRIPT_FN_PAUSE;
}

/* ICB 0x430850 (thunk 0x42ba80): op 128, fn_changed_sessions(). 1 in
 * the first cycle of a session changed to; the current object (the
 * player) then stands at the arrival door's nico, facing its way, with
 * the "hits" it had; chi stands 75 ahead of it. */
static int fn_changed_sessions(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    GameState *g = s->game;
    ObjectLogic *L = cur_logic(ctx);
    Nico n;
    int32_t v;

    (void)params;
    *result = g->arrived;
    if (!g->arrived)
        return SCRIPT_FN_CONTINUE;
    if (!nico_find(&s->features, g->arrival, &n)) {
        fprintf(stderr, "fn_changed_sessions: no nico %s\n", g->arrival);
        return SCRIPT_FN_CONTINUE;
    }
    if (L->mega) {
        L->mega->x = n.x;
        L->mega->y = n.floor_y;
        L->mega->z = n.z;
    }
    L->pan = n.pan;
    v = object_var_find(&s->obj[s->cur_id], "hits");
    if (v >= 0)
        object_var_set(&s->obj[s->cur_id], v, g->player_hits);
    L->position_set = 1;
    if (L->mega && (int32_t)s->cur_id == linked_find_hash(&s->objects, hash_string("chi"))) {
        double a = n.pan * (double)6.2831855f;

        L->mega->x = (float)(sin(a) * 75.0 + L->mega->x);
        L->mega->z = (float)(cos(a) * 75.0 + L->mega->z);
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x430aa0 (thunk 0x42bd00): op 234, fn_arrived_by(door), our name:
 * 1 in the first cycle of a session changed to through that door. */
static int fn_arrived_by(void *ctx, ScriptValue *result, ScriptValue *params)
{
    GameState *g = ((Session *)ctx)->game;

    *result = g->arrived && strcmp(STR(params[0]), g->arrival) == 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x431f50 (thunk 0x42bfc0): op 303, fn_push_coords(), our name
 * (the original logs "mega pushed"). Keeps where the current character
 * is, for the micro session saved on leaving. */
static int fn_push_coords(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    (void)params;
    if (m != NULL) {
        m->coords_saved = 1;
        m->saved_x = m->x;
        m->saved_y = m->y;
        m->saved_z = m->z;
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x431f90 (thunk 0x42bfe0): op 304, fn_drop_pushed_coords(), our
 * name. */
static int fn_drop_pushed_coords(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    (void)params;
    if (m != NULL)
        m->coords_saved = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42e7a0 (thunk 0x42be20, through 0x441680): ops 57 and 252,
 * fn_is_armed(), our name: 1 when the current character holds a gun
 * (weapon set 1 or 3, ICB 0x441780). */
static int fn_is_armed(void *ctx, ScriptValue *result, ScriptValue *params)
{
    const Mega *m = cur_logic(ctx)->mega;

    (void)params;
    if (m == NULL) {
        fprintf(stderr, "%d not a mega but called Fetch_megas_weapon_type\n", (int)((Session *)ctx)->cur_id);
        *result = 0;
        return SCRIPT_FN_CONTINUE;
    }
    *result = !m->vox.ed && (m->weapon == 1 || m->weapon == 3);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4279f0 (thunk 0x427820): op 292, fn_add_health_pack(_, show),
 * our name. Picks up a health pack unless 2 are carried: 0 when taken,
 * 1 when not. `show` flashes the icon. */
static int fn_add_health_pack(void *ctx, ScriptValue *result, ScriptValue *params)
{
    GameState *g = ((Session *)ctx)->game;

    if ((uint32_t)g->health_packs < 2) {
        g->health_packs++;   /* ICB 0x45b120 */
        if (params[1])
            icon_menu_got_packs(&g->menu, 1);
        *result = 0;
    } else {
        *result = 1;
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x427aa0 (thunk 0x427860): op 294, fn_add_clips(count, show), our
 * name. Spare clips, at most as many as the global bullets_per_clip (ICB
 * 0x45b8e0; so in the original); the result is what is left over. */
static int fn_add_clips(void *ctx, ScriptValue *result, ScriptValue *params)
{
    GameState *g = ((Session *)ctx)->game;
    int32_t max = globals_get(&g->globals, hash_string("bullets_per_clip"), "bullets_per_clip", 1);
    int32_t room = max - g->clips, n = (int32_t)params[0];

    if (room < n) {
        *result = n - room;
        n = room;
    } else {
        *result = 0;
    }
    g->clips += n;   /* ICB 0x45b150 */
    if (g->clips > max)
        g->clips = max;
    if (params[1])
        icon_menu_got_clips(&g->menu, n);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x431ed0 (thunk 0x42bf40): op 296, fn_set_bullets(count), our name:
 * the bullets in the player's gun (ICB 0x45b190). */
static int fn_set_bullets(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    ((Session *)ctx)->game->bullets = (int32_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x428ce0 (op 182): fn_register_for_auto_interaction(). The player
 * uses this object by walking or running into reach. */
static int fn_register_for_auto_interaction(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int i;

    (void)result;
    (void)params;
    for (i = 0; i < AUTO_INTERACT_MAX; i++) {
        if (s->auto_interact[i] == s->cur_id + 1)
            fprintf(stderr, "fn_register_for_auto_interaction finds double registration of %s\n", cur_name(ctx));
        if (s->auto_interact[i] == 0) {
            s->auto_interact[i] = (uint8_t)(s->cur_id + 1);
            return SCRIPT_FN_CONTINUE;
        }
    }
    fprintf(stderr, "%s: no room for auto interaction\n", cur_name(ctx));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x428c60 (op 272): fn_unregister_for_auto_interaction(). */
static int fn_unregister_for_auto_interaction(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int i;

    (void)result;
    (void)params;
    for (i = 0; i < AUTO_INTERACT_MAX; i++)
        if (s->auto_interact[i] == s->cur_id + 1) {
            s->auto_interact[i] = 0;
            return SCRIPT_FN_CONTINUE;
        }
    fprintf(stderr, "fn_unregister_for_auto_interaction cant unregister non registered object [%s]\n", cur_name(ctx));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x441e00 (thunk 0x441140), 0x441ea0 (0x441160): the player's blow
 * or shot at this character runs its "strike" or "shoot" script instead. */
static int fn_set_strike_overide(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = named_logic(ctx, params[0]);

    (void)result;
    if (L && L->mega)
        L->mega->strike_override = (uint8_t)params[1];
    return SCRIPT_FN_CONTINUE;
}

static int fn_set_shoot_overide(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = named_logic(ctx, params[0]);

    (void)result;
    if (L && L->mega)
        L->mega->shoot_override = (uint8_t)params[1];
    return SCRIPT_FN_CONTINUE;
}

/* Using a prop, from its interaction script (animate_interact); our
 * names. The "stay" ones end where the animation does, the "go to" ones
 * only walk there. */
/* ICB 0x427cf0 (op 19) */
static int fn_use_prop(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_interact(ctx, STR(params[0]), 0, 1, 0);
}

/* ICB 0x427d10 (op 20) */
static int fn_use_prop_custom(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_interact(ctx, STR(params[0]), 1, 1, 0);
}

/* ICB 0x427db0 (op 195) */
static int fn_go_to_prop_custom(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_interact(ctx, STR(params[0]), 1, 0, 1);
}

/* ICB 0x427dd0 (op 196) */
static int fn_go_to_prop(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_interact(ctx, STR(params[0]), 0, 0, 1);
}

/* ICB 0x427e30 (op 316) */
static int fn_use_prop_custom_stay(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_interact(ctx, STR(params[0]), 1, 0, 0);
}

/* ICB 0x427e50 (op 317) */
static int fn_use_prop_stay(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_interact(ctx, STR(params[0]), 0, 0, 0);
}

/* ICB 0x42c500 (op 39), ED 0x436830 (39): socket_force_new_logic(script).
 * In a script called through a socket: the object it belongs to drops
 * what it does and runs this script of its own as its logic. */
static int socket_force_new_logic(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    uint32_t id = (uint32_t)s->socket_id;
    ObjectLogic *o = &s->logic[id];
    int32_t i = object_script_find(&s->obj[id], hash_string(STR(params[0])));

    (void)result;
    if (i < 0) {
        fprintf(stderr, "socket_force_new_logic - object %s has no script %s\n", object_name(&s->obj[id]), STR(params[0]));
        return SCRIPT_FN_TERMINATE;
    }
    o->pc[1] = o->chosen = session_script(s, object_script_hash(&s->obj[id], (uint32_t)i));
    o->level = 1;
    o->looping = 0;
    if (o->image_type == 1 && o->mega)
        o->mega->interacting = 0;
    o->speech_state = 3;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42e700 (op 288), ED 0x4386b0 (218): fn_is_an_object_crouching(object). */
static int fn_is_an_object_crouching(void *ctx, ScriptValue *result, ScriptValue *params)
{
    const ObjectLogic *o = named_logic(ctx, params[0]);

    *result = o && o->mega &&
              (o->mega->vox.ed ? o->mega->weapon == 1 : o->mega->weapon == 2 || o->mega->weapon == 3);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x425ce0 (op 274), ED 0x4318d0 (205): fn_add_y(units). */
static int fn_add_y(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    if (m == NULL)
        fprintf(stderr, "fn_add_y cant be used on a prop - %s\n", cur_name(ctx));
    else
        m->y += (float)(int32_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x431eb0, ED 0x43a770 (op 219): fn_snap_to_height(), our name. Onto
 * a floor height within 15, as after a ladder. */
static int fn_snap_to_height(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    (void)params;
    if (m)
        m->y = floors_height_level(&((Session *)ctx)->floors, m->y);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42d490 (op 94), ED 0x4376a0 (85): fn_call_socket_id(id, script). */
static int fn_call_socket_id(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t r = 0;

    if ((uint32_t)params[0] < ((Session *)ctx)->count)
        session_call_socket(ctx, (uint32_t)params[0], STR(params[1]), &r);
    *result = r;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42d2c0 (op 35): fn_call_socket(object, script). */
static int fn_call_socket(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t id = object_id(ctx, params[0]), r = 0;

    if (id >= 0 && !session_call_socket(ctx, (uint32_t)id, STR(params[1]), &r))
        fprintf(stderr, "fn_call_socket couldnt find script %s in object %s\n", STR(params[1]), STR(params[0]));
    *result = r;
    return SCRIPT_FN_CONTINUE;
}

/* The Remora's settings (remora.c); "our names". */

/* ICB 0x429160 (body 0x429620): op 92, fn_set_remora_mode(mode). Only
 * while the Remora is up. */
static int fn_set_remora_mode(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    remora_set_mode(&((Session *)ctx)->remora, (int32_t)params[0]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42a350 (thunk 0x4293e0): op 129, fn_set_remora_zoom(zoom),
 * our name. */
static int fn_set_remora_zoom(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    remora_set_zoom(&((Session *)ctx)->remora, (int32_t)params[0]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4293a0 and 0x4293c0 (bodies 0x42a2b0, 0x42a300): ops 246 and
 * 247, fn_set_remora_max_zoom and fn_set_remora_min_zoom(zoom), 100 to
 * 512. */
static int fn_set_remora_max_zoom(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    remora_set_max_zoom(&((Session *)ctx)->remora, (int32_t)params[0]);
    return SCRIPT_FN_CONTINUE;
}

static int fn_set_remora_min_zoom(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    remora_set_min_zoom(&((Session *)ctx)->remora, (int32_t)params[0]);
    return SCRIPT_FN_CONTINUE;
}

/* --- the Remora's pages (docs/engine/remora.md) ------------------------ */

/* ICB 0x429120 (body 0x4295d0): op 65, fn_is_remora_up (our name). */
static int fn_is_remora_up(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    *result = ((Session *)ctx)->remora.up != REMORA_OFF;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429360 (body 0x429690): op 123, fn_clear_remora_page (our name). */
static int fn_clear_remora_page(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    remora_clear(&((Session *)ctx)->remora);
    return SCRIPT_FN_CONTINUE;
}

/* The page's texts, by the hash of their name. All but the heading have
 * a number first, which is not read. */
static int remora_page_text(void *ctx, ScriptValue text, int style, int tab, int x, const char *fn)
{
    const char *t = remora_text(ctx, (uint32_t)text);

    if (t != NULL)
        remora_add_text(ctx, t, style, tab, x);
    else if (((Session *)ctx)->game->hud != NULL)
        fprintf(stderr, "Unable to find text for reference %x in %s()\n", (uint32_t)text, fn);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4292a0 (body 0x429790): op 257, fn_remora_paragraph_text. */
static int fn_remora_paragraph_text(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return remora_page_text(ctx, params[1], REMORA_PARAGRAPH, 1, 5, "fn_remora_paragraph_text");
}

/* ICB 0x4292c0 (body 0x4297f0): op 258, fn_remora_main_heading: starts a
 * new page. */
static int fn_remora_main_heading(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return remora_page_text(ctx, params[0], REMORA_HEADING, 0, 0, "fn_remora_main_heading");
}

/* ICB 0x4292e0 (body 0x429850): op 259, fn_remora_sub_heading. */
static int fn_remora_sub_heading(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return remora_page_text(ctx, params[1], REMORA_HEADING, 0, 5, "fn_remora_sub_heading");
}

/* ICB 0x429300 (body 0x4298b0): op 260, fn_remora_option_text. */
static int fn_remora_option_text(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return remora_page_text(ctx, params[1], REMORA_OPTION, 0, 5, "fn_remora_option_text");
}

/* ICB 0x429320 (body 0x429910): op 261, fn_remora_warning_text. */
static int fn_remora_warning_text(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return remora_page_text(ctx, params[1], REMORA_WARNING, 0, 0, "fn_remora_warning_text");
}

/* ICB 0x429340 (body 0x429970): op 381, fn_remora_blank_line (our name). */
static int fn_remora_blank_line(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    remora_add_text(ctx, "", 0, 0, 0);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429380 (body 0x429640): op 122, fn_remora_picture(not read, how
 * far right, name). */
static int fn_remora_picture(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t x = (int32_t)params[1];

    (void)result;
    remora_add_picture(ctx, x < 0 ? 0 : x, STR(params[2]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4291e0 (body 0x429750): op 139, fn_remora_choose(): offers the
 * Remora's icons. */
static int fn_remora_choose(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    if (!((Session *)ctx)->remora.up)
        fprintf(stderr, "fn_remora_choose() cannot be used outside the Remora\n");
    icon_menu_open(ctx, icon_list_remora, 1, 0);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4294a0 (body 0x429a10): fn_remora_fix_motion_scan_xz() does
 * nothing. */
static int fn_remora_fix_motion_scan_xz(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)result;
    (void)params;
    return SCRIPT_FN_CONTINUE;
}

/* --- the Remora's menus. Where the player is in them is in the "remora"
 * object's variables menu_level_1 to menu_level_5; its logic context picks
 * the script for that page, so a new page is new levels and a rerun. */

/* ICB 0x42a3c0 */
static void remora_new_page(Session *s)
{
    s->game->menu.chosen = 0;
    icons_reset(&s->game->icons, icon_list_remora);
    remora_clear(&s->remora);
    s->logic[s->cur_id].context_request = 1;
}

/* Out of so many levels; 0 if it was at the top. */
static int remora_levels_up(Session *s, uint32_t by)
{
    int32_t level[REMORA_LEVELS];
    int at = REMORA_LEVELS - 1;

    remora_get_levels(s, level);
    while (at >= 0 && level[at] == 0)
        at--;
    if (at < 0)
        return 0;
    for (; by > 0 && at >= 0; by--)
        level[at--] = 0;
    remora_set_levels(s, level);
    return 1;
}

/* The three calls below offer one icon; when the player takes it a line
 * is spoken, and then they do what they are for. 0 (go on) once the line
 * is over; *taken: the icon was taken this cycle. */
static int remora_icon_then_line(Session *s, const char *icon, uint32_t line, int *taken)
{
    ObjectLogic *L = cur_logic(s);
    Remora *r = &s->remora;

    *taken = 0;
    if (!L->looping) {
        icons_reset(&s->game->icons, icon_list_remora);
        icons_add(&s->game->icons, icon_list_remora, icon);
        icon_menu_open(s, icon_list_remora, 1, 0);
        L->looping = 1;
        r->step = 1;
        return 1;
    }
    if (r->step == 1) {
        if (s->game->menu.chosen && icon_menu_chose(&s->game->menu, icon)) {
            s->game->menu.chosen = 0;
            *taken = 1;
            remora_speak(s, line);
            r->step = 2;
        }
        return 1;
    }
    if (r->speech_cycles)
        return 1;
    r->step = 0;
    L->looping = 0;
    return 0;
}

/* ICB 0x429220 (body 0x429ce0): op 166, fn_remora_go_to(level1, ...,
 * level5), our name: to that page. */
static int fn_remora_go_to(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t level[REMORA_LEVELS];
    int i;

    (void)result;
    for (i = 0; i < REMORA_LEVELS; i++)
        level[i] = (int32_t)params[i];
    remora_set_levels(ctx, level);
    remora_new_page(ctx);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429240 (body 0x429d10): op 165, fn_remora_choose_go_to(level1,
 * ..., level5, icon, line), our name. */
static int fn_remora_choose_go_to(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t level[REMORA_LEVELS];
    int i, taken;

    (void)result;
    if (!cur_logic(ctx)->looping) {
        for (i = 0; i < REMORA_LEVELS; i++)
            level[i] = (int32_t)params[i];
        remora_set_levels(ctx, level);
    }
    if (remora_icon_then_line(ctx, STR(params[5]), (uint32_t)params[6], &taken))
        return SCRIPT_FN_REPEAT;
    remora_new_page(ctx);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429200 (body 0x429e30): op 180, fn_remora_choose_mode(icon, mode,
 * line), our name. */
static int fn_remora_choose_mode(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int taken;

    (void)result;
    if (remora_icon_then_line(ctx, STR(params[0]), (uint32_t)params[2], &taken))
        return SCRIPT_FN_REPEAT;
    remora_set_mode(&((Session *)ctx)->remora, (int32_t)params[1]);
    remora_new_page(ctx);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429280 (body 0x429fd0): op 232, fn_remora_choose_back(levels,
 * icon, line), our name: back that many levels. */
static int fn_remora_choose_back(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int taken, more = remora_icon_then_line(s, STR(params[1]), (uint32_t)params[2], &taken);

    (void)result;
    if (taken) {
        icons_reset(&s->game->icons, icon_list_remora);
        remora_levels_up(s, (uint32_t)params[0]);
    }
    if (more)
        return SCRIPT_FN_REPEAT;
    remora_new_page(s);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429260 (body 0x429f50): op 121, fn_remora_back(levels), our name.
 * It does nothing at the top. */
static int fn_remora_back(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    if (remora_levels_up(ctx, (uint32_t)params[0]))
        remora_new_page(ctx);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4294e0 (body 0x42a160): op 233, fn_remora_speak(who, line), our
 * name: a line in the Remora, and waits for its end. `who` is not read. */
static int fn_remora_speak(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    if (!L->looping) {
        L->looping = 1;
        remora_speak(ctx, (uint32_t)params[1]);
        return SCRIPT_FN_REPEAT;
    }
    if (((Session *)ctx)->remora.speech_cycles)
        return SCRIPT_FN_REPEAT;
    L->looping = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429560 (body 0x429990): op 367, fn_remora_progress(cycles), our
 * name: a bar that fills up. */
static int fn_remora_progress(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);
    Remora *r = &((Session *)ctx)->remora;

    (void)result;
    if (!L->looping) {
        L->looping = 1;
        r->step = 1;
        r->progress = 0;
        r->progress_end = (int32_t)params[0];
        return SCRIPT_FN_REPEAT;
    }
    if (r->step == 1) {
        if (++r->progress >= (int32_t)params[0])
            r->step = 2;
        return SCRIPT_FN_REPEAT;
    }
    L->looping = 0;
    r->progress = -1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429400 (body 0x42a370): op 201, fn_remora_noise(), our name: six
 * cycles of static, if the Remora is up. */
static int fn_remora_noise(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);
    Remora *r = &((Session *)ctx)->remora;

    (void)result;
    (void)params;
    if (!r->up)
        return SCRIPT_FN_CONTINUE;
    L->looping = 1;
    if (remora_noise(r))
        return SCRIPT_FN_REPEAT;
    L->looping = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429480 (body 0x42a260): op 202, fn_is_mail(name), our name: is
 * this the mail that waits? Not used by the scripts. */
static int fn_is_mail(void *ctx, ScriptValue *result, ScriptValue *params)
{
    const char *mail = ((Session *)ctx)->game->mail, *name = STR(params[0]);

    *result = name != NULL && mail[0] != '\0' && strcmp(name, mail) == 0;
    return SCRIPT_FN_CONTINUE;
}

/* --- the Remora brought up by a script --------------------------------- */

/* Up in a mode, at once. */
static void remora_bring_up(Session *s, int32_t mode)
{
    Player *p = &s->player;

    p->by_screen = 0;
    p->state = PLAYER_REMORA;
    s->remora.start_mode = mode;
    remora_open(s, mode);
    player_read_controls(s);
    remora_cycle(s, p->momentum, p->turn, p->buttons);
}

/* Away, at once; the player stands. */
static void remora_put_away(Session *s)
{
    remora_set_mode(&s->remora, REMORA_MOTION_SCAN);
    remora_close(s, 1);
    remora_cycle(s, PLAYER_STOP, 0, 0);
    s->player.state = PLAYER_STOOD;
}

/* ICB 0x4290e0 (body 0x429a30): op 208, fn_remora_script_activate(mode). */
static int fn_remora_script_activate(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    s->game->menu.chosen = 0;
    remora_bring_up(s, (int32_t)params[0]);
    s->player.latch_remora = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429100 (body 0x429ad0): op 209, fn_remora_script_deactivate():
 * the player puts it away, and a gun too. */
static int fn_remora_script_deactivate(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    Mega *m;

    (void)result;
    (void)params;
    if (!s->remora.up)
        return SCRIPT_FN_CONTINUE;
    s->game->menu.chosen = 0;
    remora_put_away(s);
    if (s->player_id >= 0 && (m = s->logic[s->player_id].mega) != NULL) {
        m->weapon = 0;
        vox_init(&m->vox, s->game->el_dorado, &s->outfits, s->root, m->character, m->outfit, 0);
    }
    camera_update_props(s);
    s->player.latch_remora = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429540 (body 0x429580): op 207, fn_use_remora() (our name), after
 * fn_remora_script_activate: the player uses it until it is put away. */
static int fn_use_remora(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    Player *p = &s->player;

    (void)result;
    (void)params;
    if (!s->remora.up)
        return SCRIPT_FN_CONTINUE;
    player_read_controls(s);
    remora_cycle(s, p->momentum, p->turn, p->buttons);
    if (s->game->menu.active)
        icon_menu_cycle(s);
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x42b9c0 (body 0x4304f0), ED 0x435db0 (body 0x439780):
 * fn_set_watch(character). The camera follows that character; the
 * player's own name ends it. In In Cold Blood the player stops meanwhile,
 * and a Remora that was up goes away and comes back. */
static int fn_set_watch(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    GameState *g = s->game;
    int32_t id = linked_find_hash(&s->objects, hash_string(STR(params[0])));

    (void)result;
    if (id < 0 || s->logic[id].mega == NULL) {
        fprintf(stderr, "fn_set_watch - object [%s] is not a character here\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    g->watch = id == s->player_id ? 0 : id;
    if (g->el_dorado)
        return SCRIPT_FN_CONTINUE;
    if (id == s->player_id) {
        if (g->watch_remora)
            remora_bring_up(s, g->watch_remora - 1);
        g->watch_remora = 0;
    } else if (s->remora.up) {
        g->watch_remora = s->remora.mode + 1;
        remora_put_away(s);
    } else {
        g->watch_remora = 0;
    }
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x4366b0 (body 0x43b260): op 339, fn_dice_game() (our name): Tulio
 * plays Zaragoza until one of them has nothing left. */
static int fn_dice_game(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    (void)params;
    if (!L->looping) {
        s->glow.actors_on = 0;
        dice_open(s);
        L->looping = 1;
    }
    player_read_controls(s);
    dice_cycle(s, s->player.turn, s->player.buttons);
    if (s->dice.up == DICE_UP)
        return SCRIPT_FN_REPEAT;
    s->glow.actors_on = s->glow.props_on = 1;
    L->looping = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x436710 (body 0x43b320): op 348, fn_close_map() (our name): and the
 * player goes back to what it did before. */
static int fn_close_map(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    (void)params;
    s->map = MAP_OFF;
    s->player.state = s->player.previous;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429520 (body 0x42a1d0): op 308, fn_clear_remora_floor_ranges (our
 * name). Not used by the scripts. */
static int fn_clear_remora_floor_ranges(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    ((Session *)ctx)->remora.ranges = 0;
    ((Session *)ctx)->remora.slices = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x429500 (body 0x42a1b0): op 307, fn_add_remora_floor_range(from,
 * to): line of sight slices the Remora shows together. */
static int fn_add_remora_floor_range(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    remora_add_floor_range(&s->remora, (int32_t)params[0], (int32_t)params[1], s->los.slices);
    return SCRIPT_FN_CONTINUE;
}

/* Icon lists (icons.c): what the player carries, and the Remora's.
 * Adding an icon also loads its picture ("inventory_icon\pc\"), which
 * is not drawn yet. All "our names". */

/* ICB 0x4277e0 (body 0x427970): op 43, fn_add_inventory_item(item). */
static int fn_add_inventory_item(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    icons_add(&((Session *)ctx)->game->icons, icon_list_inventory, STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x427800 (body 0x4279d0): op 44, fn_remove_inventory_item(item):
 * one fewer. */
static int fn_remove_inventory_item(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    icons_remove(&((Session *)ctx)->game->icons, icon_list_inventory, STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4276a0 (body 0x4278a0): op 45, fn_is_carrying(item). */
static int fn_is_carrying(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = icons_carrying(&((Session *)ctx)->game->icons, icon_list_inventory, STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4276c0 (body 0x4278d0): op 178, fn_carrying_how_many(item). */
static int fn_carrying_how_many(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = icons_how_many(&((Session *)ctx)->game->icons, icon_list_inventory, STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x427760 (body 0x427b70): op 116, fn_add_icon_to_icon_list(list,
 * icon). */
static int fn_add_icon_to_icon_list(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    icons_add(&((Session *)ctx)->game->icons, STR(params[0]), STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x427780 (body 0x427bd0): op 117, fn_remove_icon_from_icon_list(list,
 * icon). */
static int fn_remove_icon_from_icon_list(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    icons_remove(&((Session *)ctx)->game->icons, STR(params[0]), STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4277c0 (body 0x427c10): op 119, fn_destroy_icon_list(list). */
static int fn_destroy_icon_list(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    icons_destroy(&((Session *)ctx)->game->icons, STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x427740 (body 0x427bf0): op 240, fn_reset_icon_list(list). */
static int fn_reset_icon_list(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    icons_reset(&((Session *)ctx)->game->icons, STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4291a0 (body 0x429710): op 137, fn_remove_remora_icon(icon). */
static int fn_remove_remora_icon(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    icons_remove(&((Session *)ctx)->game->icons, icon_list_remora, STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4291c0 (body 0x429730): op 138, fn_reset_remora_icons. */
static int fn_reset_remora_icons(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    icons_reset(&((Session *)ctx)->game->icons, icon_list_remora);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x427c30 (op 242), ED 0x433670 (op 184): fn_interact_choose(list).
 * The player chooses an icon of the list, or none with the inventory
 * button; the script waits. The original keeps "it is open" in the
 * object's looping flag (+4). */
static int fn_interact_choose(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    if (!L->looping) {
        if (!s->player.has_target)
            fprintf(stderr, "fn_interact_choose() can only be called from an interact script\n");
        L->looping = 1;
        icon_menu_open(s, STR(params[0]), 1, 0);
        s->player.by_screen = 0;
        return SCRIPT_FN_REPEAT;
    }
    player_read_controls(s);
    if (icon_menu_cycle(s))
        return SCRIPT_FN_REPEAT;
    L->looping = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x427930 (op 59), ED 0x4334d0 (op 55): fn_chose_icon(icon), our
 * name: is this the icon chosen in the menu? */
static int fn_chose_icon(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = icon_menu_chose(&((Session *)ctx)->game->menu, STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x433730 (op 344): fn_close_icon_menu(), our name. */
static int fn_close_icon_menu(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    icon_menu_close(&((Session *)ctx)->game->menu);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42a1f0, 0x42a230 and 0x42a290 (ops 120, 118 and 204):
 * fn_send_mail(name), fn_is_mail_waiting() and fn_clear_mail(), our
 * names. A mail for the Remora: its icon flashes until it is read. */
static int fn_send_mail(void *ctx, ScriptValue *result, ScriptValue *params)
{
    GameState *g = ((Session *)ctx)->game;

    (void)result;
    snprintf(g->mail, sizeof(g->mail), "%s", STR(params[0]));
    icon_menu_got_mail(&g->menu);
    return SCRIPT_FN_CONTINUE;
}

static int fn_is_mail_waiting(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    *result = ((Session *)ctx)->game->mail[0] != '\0';
    return SCRIPT_FN_CONTINUE;
}

static int fn_clear_mail(void *ctx, ScriptValue *result, ScriptValue *params)
{
    GameState *g = ((Session *)ctx)->game;

    (void)result;
    (void)params;
    g->mail[0] = '\0';
    g->menu.mail = 0;
    return SCRIPT_FN_CONTINUE;
}

/* El Dorado's inventory ops name the list. ED ops 41 and 42 (0x433510,
 * 0x433580) close an open icon menu first. */
static int fn_add_item_to_list(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    icon_menu_close(&((Session *)ctx)->game->menu);
    icons_add(&((Session *)ctx)->game->icons, STR(params[0]), STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

static int fn_remove_item_from_list(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    icon_menu_close(&((Session *)ctx)->game->menu);
    icons_remove(&((Session *)ctx)->game->icons, STR(params[0]), STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

/* ED ops 43 and 140 (0x433440, 0x433470): fn_is_carrying and
 * fn_carrying_how_many, with the list named. */
static int fn_is_carrying_in_list(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = icons_carrying(&((Session *)ctx)->game->icons, STR(params[0]), STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

static int fn_carrying_how_many_in_list(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = icons_how_many(&((Session *)ctx)->game->icons, STR(params[0]), STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x427720 (body 0x427960): op 60, fn_clear_icon_selected: clears
 * the icon menu's "an icon was chosen" flag (0x914710). */
static int fn_clear_icon_selected(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    ((Session *)ctx)->game->menu.chosen = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x427700 (body 0x427900): op 61, fn_is_icon_selected: that flag. */
static int fn_is_icon_selected(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    *result = ((Session *)ctx)->game->menu.chosen;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4561b0 (body 0x456b40): op 279, fn_set_player_has_gun (our
 * name)(flag). Player +596: without it the player cannot draw a gun. */
static int fn_set_player_has_gun(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    s->player.has_gun = (uint8_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42be00 (body 0x42e6e0), ED op 190 (0x438690): op 251,
 * fn_is_crouching (our name). 1 if
 * the current character's animation set is a crouched one (0x441790). */
static int fn_is_crouching(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);
    const Mega *m = L->mega;

    (void)params;
    *result = m && (m->vox.ed ? m->weapon == 1 : m->weapon == 2 || m->weapon == 3);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42c220 (body 0x432150), ED op 287 (0x43aa40): op 374,
 * fn_set_visible(on). Shows or hides the current character (mega +1359,
 * ED +1299); a hidden one is never in view. */
static int fn_set_visible(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    if (L->mega == NULL) {
        fprintf(stderr, "%s fn_set_visible is for megas only\n", cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    L->mega->visible = (uint8_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42be40 (body 0x4312a0), ED op 197 (0x439c80): op 264,
 * fn_am_i_player (our name). 1 if the current object is the player. */
static int fn_am_i_player(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)params;
    if (!s->player_live)
        fprintf(stderr, "no live player - must stop\n");
    *result = (int32_t)s->cur_id == s->player_id;
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x45ace0 (body 0x45b560): op 318, fn_set_interact_distance(object,
 * distance). How near the player must be to use the prop; 0 means the
 * default, 500. El Dorado only. */
static int fn_set_interact_distance(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = linked_find_hash(&s->objects, hash_string(STR(params[0])));
    int32_t d = (int32_t)params[1];

    (void)result;
    if (id < 0) {
        fprintf(stderr, "[%s] callling fn_set_interact_distance finds [%s] is not a legal object\n", cur_name(ctx),
                STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    s->logic[id].interact_dist2 = d ? (float)(d * d) : 250000.0f;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4410e0 (body 0x441d00, ED 0x446340): fn_gosub(script). Runs
 * the current object's script of that name as logic level 2; when it
 * ends, level 1 goes on after the call. Called from elsewhere than level
 * 1, the original warns ("illegal gosub") and does it anyway. */
static int fn_gosub(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    const ScriptObject *obj = &s->obj[s->cur_id];
    int32_t i = object_script_find(obj, hash_string(STR(params[0])));

    (void)result;
    if (L->level != 1)
        fprintf(stderr, "object [%s] has performed an illegal gosub\n", cur_name(ctx));
    if (i < 0) {
        fprintf(stderr, "fn_gosub - cant find script [%s] in object [%s]\n", STR(params[0]), cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    L->pc[2] = session_script(s, object_script_hash(obj, (uint32_t)i));
    L->level = 2;
    L->looping = 0;
    if (L->mega)
        L->mega->use_custom = 0;
    L->saved_looping = 0;
    return SCRIPT_FN_PAUSE_TOO;
}

/* ICB 0x4410c0 (body 0x441c20), ED 0x4458e0 (0x446250):
 * fn_new_script(script). The current object goes over to its script of
 * that name, which runs from its start at logic level 1 next cycle; the
 * one that called does not go on. */
static int fn_new_script(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    const ScriptObject *obj = &s->obj[s->cur_id];
    int32_t i = object_script_find(obj, hash_string(STR(params[0])));

    (void)result;
    if (i < 0) {
        fprintf(stderr, "fn_new_script - cant find script [%s] in object [%s]\n", STR(params[0]), cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    L->pc[1] = L->chosen = session_script(s, object_script_hash(obj, (uint32_t)i));
    L->level = 1;
    L->looping = 0;
    if (L->mega) {
        L->mega->use_custom = 0;
        if (s->game->el_dorado) {
            L->mega->interact_target = 0;
            L->mega->interacting = 0;
        }
    }
    return SCRIPT_FN_TERMINATE;
}

/* ICB 0x442b40 (op 88), ED 0x447960 (81): fn_mega_interacts(object,
 * script). The character uses an object as the player would, with the
 * object's script of that name; its own script then goes on. */
static int fn_mega_interacts(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    int32_t id = object_id(ctx, params[0]), i;

    (void)result;
    if (id < 0 || L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    L->mega->interact_target = (uint32_t)id;
    L->mega->interacting = 1;
    i = object_script_find(&s->obj[id], hash_string(STR(params[1])));
    if (i < 0) {
        fprintf(stderr, "fn_mega_interacts cant find script for object [%s] in object [%s]\n", STR(params[0]),
                cur_name(ctx));
        return SCRIPT_FN_PAUSE;
    }
    L->pc[2] = session_script(s, object_script_hash(&s->obj[id], (uint32_t)i));
    L->level = 2;
    return SCRIPT_FN_PAUSE_TOO;
}

/* Where another object is, for the teleports; 0 if there is none. */
static int object_place(void *ctx, int32_t id, float *x, float *y, float *z)
{
    Session *s = ctx;
    const ObjectLogic *o;

    if (id < 0 || (uint32_t)id >= s->count)
        return 0;
    o = &s->logic[id];
    if (o->image_type == 1 && o->mega) {
        *x = o->mega->x;
        *y = o->mega->y;
        *z = o->mega->z;
    } else {
        *x = o->prop_x;
        *y = floors_level_below(&s->floors, o->prop_y);
        *z = o->prop_z;
    }
    return 1;
}

static void find_floor(Session *s, ObjectLogic *L)
{
    floors_update(&s->floors, &L->floor, L->mega->x, L->mega->y, L->mega->z);
}

/* ICB 0x42d6d0 (op 67), ED 0x4378e0 (62): fn_teleport(object, x, z). To
 * the object's place, or "from_origin" (the height then stays), and
 * (x, z) on. */
static int fn_teleport(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);
    float x = 0.0f, y, z = 0.0f;

    (void)result;
    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    y = L->mega->y;
    if (strcmp(STR(params[0]), "from_origin") != 0 && !object_place(ctx, object_id(ctx, params[0]), &x, &y, &z)) {
        fprintf(stderr, "Destination [%s] for teleport does not exist\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    L->mega->x = (float)(int32_t)params[1] + x;
    L->mega->y = y;
    L->mega->z = (float)(int32_t)params[2] + z;
    find_floor(ctx, L);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42d9f0 (op 85), ED 0x437c00: fn_teleport_z(object), and ICB
 * 0x42db10 (op 93), ED 0x437d20 (84): fn_teleport_y_to_id(id). To an
 * object's height. */
static int teleport_height(void *ctx, int32_t id)
{
    ObjectLogic *L = cur_logic(ctx);
    float x, y, z;

    if (L->mega && object_place(ctx, id, &x, &y, &z)) {
        L->mega->y = y;
        find_floor(ctx, L);
    }
    return SCRIPT_FN_CONTINUE;
}

static int fn_teleport_z(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return teleport_height(ctx, object_id(ctx, params[0]));
}

static int fn_teleport_y_to_id(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return teleport_height(ctx, (int32_t)params[0]);
}

/* ICB 0x42ccf0 (op 70), 0x42ce50 (340, panless) and 0x42cf80 (227, the
 * height only); ED 0x436f10 (65), 0x437070 and 0x4371a0 (174): to a
 * nico, standing. */
static int teleport_nico(void *ctx, ScriptValue name, int place, int pan)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    Nico n;

    if (L->mega == NULL || !nico_find(&s->features, STR(name), &n)) {
        fprintf(stderr, "%s: no nico marker %s to teleport to\n", cur_name(ctx), STR(name));
        return SCRIPT_FN_CONTINUE;
    }
    if (place) {
        L->mega->x = n.x;
        L->mega->z = n.z;
    }
    L->mega->y = n.floor_y;
    if (pan)
        L->pan = n.pan;
    L->anim = anim_slots(s->game->el_dorado)->stand;
    L->anim_step = 0;
    if (!place && (int32_t)s->cur_id == s->player_id)
        motion_prepare_barriers(s, s->cur_id, 1);
    return SCRIPT_FN_CONTINUE;
}

static int fn_teleport_to_nico(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return teleport_nico(ctx, params[0], 1, 1);
}

static int fn_panless_teleport_to_nico(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return teleport_nico(ctx, params[0], 1, 0);
}

static int fn_teleport_to_nico_y(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return teleport_nico(ctx, params[0], 0, 0);
}

/* ICB 0x42d1a0 (op 69), ED 0x437390 (64): fn_get_pan_from_nico(nico).
 * The object faces as the nico does. */
static int fn_get_pan_from_nico(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Nico n;

    (void)result;
    if (nico_find(&((Session *)ctx)->features, STR(params[0]), &n))
        cur_logic(ctx)->pan = n.pan;
    else
        fprintf(stderr, "%s: no nico marker (fn_get_pan_from_nico) %s\n", cur_name(ctx), STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x430de0 (op 393), ED 0x439a70 (305): fn_set_sleep(object, on).
 * Freezes another object's logic, or lets it run. */
static int fn_set_sleep(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *o = named_logic(ctx, params[0]);

    (void)result;
    if (o == NULL) {
        fprintf(stderr, "fn_set_sleep illegal object [%s]\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    o->mode = params[1] ? LOGIC_MODE_NONE : LOGIC_MODE_SCRIPT;
    if (params[1])
        o->unknown_180 = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x431140 (op 352), ED 0x439b20 (269): fn_do_not_disturb(on). The
 * logic does not run the context again, as in a conversation (+203). */
static int fn_do_not_disturb(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    cur_logic(ctx)->speech_state = params[0] != 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x432100 (op 371), ED 0x43a9f0 (285): fn_set_door_width(width). How
 * far the character's routes keep from the ends of walls (mega +1384). */
static int fn_set_door_width(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    if (m == NULL)
        fprintf(stderr, "fn_set_door_width only for megas [%s]\n", cur_name(ctx));
    else
        m->clearance = (uint8_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4321a0 (op 375), ED 0x43aad0 (288): fn_set_object_visible(object,
 * on). */
static int fn_set_object_visible(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *o = named_logic(ctx, params[0]);

    (void)result;
    if (o == NULL || o->mega == NULL)
        fprintf(stderr, "fn_set_object_visible [%s] is not a mega\n", STR(params[0]));
    else
        o->mega->visible = params[1] != 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x432350 (op 383), ED 0x43ac80 (295): fn_set_mega_wait_for_player().
 * The character waits until it comes into the camera's view. */
static int fn_set_mega_wait_for_player(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    (void)params;
    if (L->mega == NULL)
        fprintf(stderr, "fn_set_mega_wait_for_player called for [%s] but not a mega\n", cur_name(ctx));
    else
        L->mode = LOGIC_MODE_HOLD_4;
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x4080f0 (op 272): fn_preload_basics(character, outfit, _). Loads
 * the outfit's file ahead; nothing for the logic. */
static int fn_preload_basics(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)result;
    (void)params;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x425300: fn_gun_flash(), our name. One cycle of white light,
 * 150 up and 100 ahead of the current character, reaching 200, and a
 * shot: a flash at its gun and a spent case (stage.c). */
static int fn_gun_flash(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    (void)params;
    if (m != NULL) {
        mega_lamp(ctx, m, 1, 255, 255, 255, 0, 150, 100, 200);
        m->shot = 1;
    }
    return SCRIPT_FN_CONTINUE;
}

/* A variable of an object by name, or `otherwise`; *var is its place, or
 * -1. */
static int32_t object_value(const ScriptObject *obj, const char *name, int32_t otherwise, int32_t *var)
{
    int32_t i = object_var_find(obj, name);

    if (var)
        *var = i;
    return i < 0 ? otherwise : object_var_get(obj, i);
}

/* What a shot at the player costs, by the distance squared. */
static int32_t shot_hits(double dist2)
{
    return dist2 < 40000.0 ? 4 : dist2 < 250000.0 ? 2 : 1;
}

/* ICB 0x425420 (thunk 0x422770): op 124, fn_shoot(target, percent), our
 * name. The current object, a guard or a gun, shoots at a character: it
 * hits that often out of 100, and always from under 300 away or when the
 * shooter crouches; but not a target on another floor, and then there is
 * no ricochet either. The player loses 4, 2 or 1 of its "hits" and is thrown (look.c);
 * the target's gun_shot script does the rest. A miss is a ricochet. An
 * evil character counts its bullets and clips in its own variables. */
static int fn_shoot(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx), *it;
    ScriptObject *obj = &s->obj[s->cur_id];
    int32_t id = object_id(ctx, params[0]), percent = (int32_t)params[1], roll, var, r;
    int crouched = 0, on_floor;
    double dx, dz, dist2;

    (void)result;
    sound_from_object(s, (int32_t)s->cur_id, L->sfx[0], "gunshot", "gunshot", NULL, 0, 127);
    if (L->mega != NULL && object_value(obj, "gun_effects", 1, NULL) == 1) {
        mega_lamp(s, L->mega, 1, 255, 255, 255, 0, 150, 100, 200);
        L->mega->shot = 1;
    }
    if (id < 0 || s->logic[id].mega == NULL) {   /* the original does not look */
        fprintf(stderr, "%s: fn_shoot at %s, not a character\n", cur_name(ctx), STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    it = &s->logic[id];
    if (L->mega != NULL) {
        crouched = L->mega->weapon == 2 || L->mega->weapon == 3;   /* ICB 0x441790 */
        dx = (double)L->mega->x - it->mega->x;
        dz = (double)L->mega->z - it->mega->z;
        on_floor = L->mega->y == it->mega->y;
    } else {
        dx = (double)L->prop_x - it->mega->x;
        dz = (double)L->prop_z - it->mega->z;
        on_floor = floors_is_height(&s->floors, it->mega->y);
    }
    dist2 = dx * dx + dz * dz;
    roll = msvc_rand() % 100;
    if (percent && (roll < percent || (float)dist2 < 90000.0f || crouched)) {
        if (on_floor) {
            if (id == s->player_id) {
                int32_t hits = object_value(&s->obj[id], "hits", 0, &var), cost = shot_hits(dist2);

                s->hit = 3;
                s->hit_by = (int8_t)s->cur_id;
                if (var >= 0)
                    object_var_set(&s->obj[id], var, (uint32_t)hits > (uint32_t)cost ? hits - cost : 0);
            }
            if (!session_call_socket(s, (uint32_t)id, "gun_shot", &r))
                fprintf(stderr, "no gun_shot for object %s\n", STR(params[0]));
            it->conversation = SPEECH_NO_CONVERSATION;   /* ICB 0x4742e0 */
        }
    } else {
        sound_from_object(s, (int32_t)s->cur_id, L->sfx[1], "ricochet", "ricochet", NULL, 0, 127);
    }
    if (L->mega != NULL && L->mega->evil) {
        int32_t bullets = object_value(obj, "cur_bullets", 0, &var);

        if (var >= 0 && bullets) {
            object_var_set(obj, var, bullets - 1);
        } else if (var >= 0) {
            int32_t at, clips = object_value(obj, "number_of_clips", 0, &at);

            if (at < 0)
                fprintf(stderr, "object %s has no number_of_clips\n", cur_name(ctx));
            if (clips) {
                object_var_set(obj, at, clips - 1);
                object_var_set(obj, var,
                               globals_get(&s->game->globals, hash_string("bullets_per_clip"), "bullets_per_clip", 1));
            }
        }
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x431ef0 (thunk 0x42bf60): op 297, fn_show_health(), our name: the
 * health bar shows for 12 cycles; the scripts call it when the player is
 * hurt. */
static int fn_show_health(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    ((Session *)ctx)->show_health = 12;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x47e4d0: op 357, fn_activate_timer(global, per_second, low). Shows
 * a global variable, which a script counts down, as minutes and seconds;
 * it is red below `low`. Drawn in hud.c. */
static int fn_activate_timer(void *ctx, ScriptValue *result, ScriptValue *params)
{
    GameState *g = ((Session *)ctx)->game;

    (void)result;
    g->timer.on = 1;
    g->timer.global = hash_string(STR(params[0]));
    if (globals_find(&g->globals, g->timer.global) == -1)
        fprintf(stderr, "No global variable %s which fn_activate_timer() has been told to follow!\n", STR(params[0]));
    g->timer.per_second = (int32_t)params[1];
    g->timer.low = (int32_t)params[2];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x47e4c0 (0x47e4b0): op 358, fn_stop_timer(), our name. */
static int fn_stop_timer(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    ((Session *)ctx)->game->timer.on = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x428da0 (thunk 0x428d80): op 287, ED 0x434670 (thunk 0x434650): op
 * 217, fn_play_movie(name, fade), our name. The movie, from the game's
 * folder, is shown before the next frame; the script goes on after it. */
static int fn_play_movie(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);
    GameState *g = ((Session *)ctx)->game;
    const char *p = STR(params[0]);

    (void)result;
    if (L->looping) {
        if (g->movie[0])
            return SCRIPT_FN_REPEAT;
        L->looping = 0;
        return SCRIPT_FN_CONTINUE;
    }
    /* ICB 0x428e10, ED 0x4346e0 */
    if (strlen(p) > 8)
        fprintf(stderr, "Movie stream name must not exceed 8 characters in length!!!\n");
    for (; *p; p++)
        if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z'))) {
            fprintf(stderr, "Can't register movie: %s as filename must consist of lowercase characters ONLY.\n",
                    STR(params[0]));
            break;
        }
    snprintf(g->movie, sizeof(g->movie), "%s", STR(params[0]));
    options_saw_movie(&g->options, g->el_dorado, g->movie);
    g->movie_fades = params[1] != 0;
    L->looping = 1;
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x431280 (thunk 0x42bdc0): op 245, ED 0x439c60 (thunk 0x436010): op
 * 186, fn_end_mission(), our name. The mission ends with this frame, well
 * or badly: by the player's "state" (mission.c). */
static int fn_end_mission(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    ((Session *)ctx)->game->mission_over = 1;   /* ICB 0x443380, ED 0x448100 */
    return SCRIPT_FN_PAUSE;
}

/* ICB 0x426be0: fn_mega_never_in_shadow(flag). The dark does not hide
 * this character. */
static int fn_mega_never_in_shadow(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    if (CUR(ctx) < SIGHT_OBJECT_MAX)
        SIGHT(ctx)->never_in_shadow[CUR(ctx)] = params[0] != 0;
    return SCRIPT_FN_CONTINUE;
}

/* --- cameras (ICB 0x40da90.., 0x42dc30.., 0x432290..) ------------------
 * src/game/camera.c. */

#define CAMS(ctx) (&((Session *)(ctx))->cameras)

static int32_t floor_named(void *ctx, ScriptValue name)
{
    return linked_find_hash(&((Session *)ctx)->floors.file, hash_string(STR(name)));
}

/* ICB 0x40da90: fn_floor_and_floor_camera_linked(floor, floor). Each
 * floor shows in the other's camera view too. */
static int fn_floor_and_floor_camera_linked(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    if (!cameras_link(CAMS(ctx), floor_named(ctx, params[0]), floor_named(ctx, params[1])))
        fprintf(stderr, "%s: fn_floor_and_floor_camera_linked: bad floors %s, %s\n", cur_name(ctx),
                STR(params[0]), STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40e700: fn_switch_to_manual_camera(set, camera, floor). Shows the
 * camera "set\pc\camera" and treats the floor's camera as the one in
 * view, until fn_release_manual_camera. */
static int fn_switch_to_manual_camera(void *ctx, ScriptValue *result, ScriptValue *params)
{
    char path[256];

    (void)result;
    snprintf(path, sizeof(path), "%s\\pc\\%s", STR(params[0]), STR(params[1]));
    cameras_show_manual(ctx, path, cameras_of_floor(CAMS(ctx), floor_named(ctx, params[2])));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40e8a0: fn_release_manual_camera, our name ("Releasing manual
 * camera"). The director picks the camera again. */
static int fn_release_manual_camera(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    if (CAMS(ctx)->manual)
        cameras_reset(CAMS(ctx));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42dc30: fn_is_object_on_our_floor(object). Is it in the view of
 * our floor's camera? Always 0 in a session's first cycle. */
static int fn_is_object_on_our_floor(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = object_id(ctx, params[0]);

    *result = 0;
    if (s->first_cycle)
        return SCRIPT_FN_CONTINUE;
    if (id < 0) {
        fprintf(stderr, "fn_is_object_on_our_floor - illegal object [%s]\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    *result = cameras_shows_floor(&s->cameras, cameras_of_floor(&s->cameras, cur_logic(ctx)->floor),
                                  s->logic[id].floor);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42dd20: fn_is_dead_body_on_our_floor, our name. Is a dead
 * character (not held) in the view of our floor's camera? */
static int fn_is_dead_body_on_our_floor(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t cam = cameras_of_floor(&s->cameras, cur_logic(ctx)->floor);
    uint32_t i;

    (void)params;
    *result = 0;
    for (i = 0; i < s->mega_list_count; i++) {
        const ObjectLogic *o = &s->logic[s->mega_list[i]];

        if (s->mega_list[i] != CUR(ctx) && o->mega && o->mega->dead && o->status != OBJ_STATUS_HELD &&
            cameras_shows_floor(&s->cameras, cam, o->floor)) {
            *result = 1;
            break;
        }
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42f270: fn_are_we_on_camera, our name. Is the current object in
 * the view of the camera in use? */
static int fn_are_we_on_camera(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    *result = cameras_object_in_view(ctx, CUR(ctx));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42f290: fn_hold_if_off_screen. Holds the script on this call
 * while the character is out of view. */
static int fn_hold_if_off_screen(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    return cameras_object_in_view(ctx, CUR(ctx)) ? SCRIPT_FN_CONTINUE : SCRIPT_FN_REPEAT;
}

/* ICB 0x42dfb0: fn_are_we_on_screen. Is the current character in the
 * camera's view, in front of the camera by more than the near depth, and
 * is some of a 200 unit box around its feet on the screen? 0 with no
 * camera file loaded. */
static int fn_are_we_on_screen(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    const CameraSet *c = &s->cameras.set;
    const Mega *m = cur_logic(ctx)->mega;
    float pos[3], film[3];

    (void)params;
    *result = 0;
    if (!c->loaded || m == NULL)   /* "non mega object" for the latter */
        return SCRIPT_FN_CONTINUE;
    if (cameras_object_in_view(s, s->cur_id)) {
        pos[0] = m->x, pos[1] = m->y, pos[2] = m->z;
        camera_world_to_film(c, pos, film);
        if (-(double)CAMERA_NEAR > film[2]) {
            int32_t at[3] = { (int32_t)(int64_t)m->x, (int32_t)(int64_t)m->y, (int32_t)(int64_t)m->z };
            static const int16_t upright[3] = { 0, 0, 0 };

            if (!camera_box_off_screen(c, at, upright))
                *result = 1;
        }
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42de00: fn_is_object_on_screen(name). Is the object's position
 * (a character's feet, a prop's point) on the screen and at least the
 * near depth in front of the camera? Whether it is in the camera's view
 * is not asked. */
static int fn_is_object_on_screen(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    const CameraSet *c = &s->cameras.set;
    int32_t id = object_id(ctx, params[0]);
    const ObjectLogic *L;
    float pos[3], film[3];
    int on;

    *result = 0;
    if (!c->loaded)
        return SCRIPT_FN_CONTINUE;
    if (id < 0) {
        fprintf(stderr, "fn_is_object_on_screen [%s]: no such object\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    L = &s->logic[id];
    if (L->image_type != 0 && L->mega != NULL) {
        pos[0] = L->mega->x, pos[1] = L->mega->y, pos[2] = L->mega->z;
    } else {
        pos[0] = L->prop_x, pos[1] = L->prop_y, pos[2] = L->prop_z;
    }
    on = camera_world_to_film(c, pos, film);
    if (-(double)CAMERA_NEAR < film[2])
        on = 0;
    *result = on;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x432290: fn_set_camera_hold(flag). A prop with animations then
 * sleeps while its camera is not in use (far mode 1; 5 is the default). */
static int fn_set_camera_hold(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    if (linked_find_hash(&s->prop_anims, hash_string(cur_name(ctx))) >= 0)
        cur_logic(ctx)->far_mode = params[0] ? 1 : 5;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x432390: fn_set_mega_off_camera_hold. The character sleeps while
 * it is out of the player's view. */
static int fn_set_mega_off_camera_hold(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    cur_logic(ctx)->mode = LOGIC_MODE_OFF_CAMERA_HOLD;
    cur_logic(ctx)->far_mode = 2;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4323e0: fn_set_mega_slice_hold(height). The same, but it also
 * wakes within that height of the player. */
static int fn_set_mega_slice_hold(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    L->mode = LOGIC_MODE_SLICE_HOLD;
    L->far_mode = 4;
    if (L->mega)
        L->mega->slice_hold = (int32_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42d6b0 (op 46; 0x45b6a0), ED 0x4378c0 (44; 0x45aaf0):
 * fn_reset_player (our name). After a script has moved the player's
 * character about: it stands, and what it had begun is forgotten. (Two
 * more bytes that nothing reads are cleared, player +589 and ED +649.) */
static int fn_reset_player(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    Player *p = &s->player;

    (void)result;
    (void)params;
    if (s->game->el_dorado)
        s->ladder_top = 0;   /* the camera follows again */
    p->step_count = 0;
    p->latch_forward = 0;
    p->latch_interact = 0;
    p->state = PLAYER_STOOD;   /* ICB 0x4576e0 */
    if (s->player_id >= 0)
        s->logic[s->player_id].anim_step = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x42cb30: fn_set_as_player(object). El Dorado's sessions have no
 * object named "player"; a script picks the character to play. The
 * original also clears two flags of the old and new players' character
 * records (+1289, +1290) and sets a byte of their logic records (+457);
 * their meaning is not known yet. */
static int fn_set_as_player(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = object_id(ctx, params[0]);

    (void)result;
    if (id < 0) {
        fprintf(stderr, "fn_set_as_player: no object %s\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    /* The old one and the new one both choose again what to do. */
    if (s->player_live && s->player_id >= 0) {
        ObjectLogic *old = &s->logic[s->player_id];

        old->context_request = 1;
        if (old->mega)   /* 0x40c0c0 */
            old->mega->look.to[0] = old->mega->look.to[1] = old->mega->look.to[2] = 0;
    }
    s->player_id = id;   /* 0x45aa60, Set_player_id */
    s->player_live = 1;
    if (s->logic[id].mega)
        s->logic[id].mega->route.parent = NULL;
    s->player.latch_back = 0;
    s->player.step_count = 0;
    fn_reset_player(ctx, result, params);
    s->logic[id].context_request = 1;
    return SCRIPT_FN_CONTINUE;
}

/* --- the player (src/game/player.c) ---------------------------------- */

/* ICB 0x456b60: fn_player, our name (op 12). The player's script calls
 * it in a loop: one cycle of the player's control. */
static int fn_player(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    return player_logic(ctx);
}

/* ICB 0x456900: fn_prime_player_history(). The floor history starts at
 * the player's floor. */
static int fn_prime_player_history(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    player_prime_history(ctx);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x45b630: fn_can_hear_players_feet(). El Dorado's (ED 0x45aad0)
 * leaves the result alone. */
static int fn_can_hear_players_feet(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)params;
    if (!s->game->el_dorado)
        *result = player_feet_heard(s, s->cur_id);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42f0b0: fn_is_mega_near_mega(a, b, range). Within 200 in height
 * and nearer than range across. */
static int fn_is_mega_near_mega(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t a = object_id(ctx, params[0]), b = object_id(ctx, params[1]), r = (int32_t)params[2];
    const Mega *ma, *mb;
    double dx, dz;
    float dxf;

    *result = 0;
    if (a < 0 || b < 0 || (ma = s->logic[a].mega) == NULL || (mb = s->logic[b].mega) == NULL) {
        fprintf(stderr, "fn_is_mega_near_mega: %s or %s is not a character\n", STR(params[0]), STR(params[1]));
        return SCRIPT_FN_CONTINUE;
    }
    if (fabs((double)ma->y - mb->y) < 200.0) {
        dx = (double)ma->x - mb->x;
        dxf = (float)dx;   /* the original multiplies by dx stored as a float */
        dz = (double)ma->z - mb->z;
        *result = dx * dxf + dz * dz < (double)(int32_t)((uint32_t)r * (uint32_t)r);
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x431050: fn_set_evil(flag). An armed player targets evil
 * characters first. */
static int fn_set_evil(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    if (m == NULL) {
        fprintf(stderr, "fn_set_evil - object %s is not a person! what is this?\n", cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    if (params[0] == 0 || params[0] == 1)
        m->evil = (uint8_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4306d0: fn_three_sixty_interact(). The player can use this prop
 * from any side, facing it. */
static int fn_three_sixty_interact(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    cur_logic(ctx)->interact_flags |= 2;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x430720: op 389, fn_interact_crouched (our name). The player uses
 * this prop crouching. */
static int fn_interact_crouched(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    cur_logic(ctx)->interact_flags |= 1;
    return SCRIPT_FN_CONTINUE;
}

/* --- conversations (src/game/speech.c) ------------------------------- */

/* Calls f(s, &r) and puts r into *result. */
#define SPEECH_RESULT(call)          \
    do {                             \
        int32_t r_ = (int32_t)*result; \
        int rc_ = (call);            \
        *result = r_;                \
        return rc_;                  \
    } while (0)

/* ICB 0x472d30, ED 0x46c630: fn_request_speech(scene), ICB op 48. */
static int fn_request_speech(void *ctx, ScriptValue *result, ScriptValue *params)
{
    SPEECH_RESULT(speech_request(ctx, STR(params[0]), &r_));
}

/* ICB 0x472f40, ED 0x46c840: fn_add_talker(name). */
static int fn_add_talker(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return speech_add_talker(ctx, STR(params[0]));
}

/* ICB 0x473040, ED 0x46c9a0: fn_issue_speech_request. */
static int fn_issue_speech_request(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    return speech_issue_request(ctx);
}

/* ICB 0x473110, ED 0x46cac0: fn_confirm_requests. */
static int fn_confirm_requests(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    SPEECH_RESULT(speech_confirm(ctx, &r_));
}

/* ICB 0x473240, ED 0x46cbf0: fn_check_speech_invite. */
static int fn_check_speech_invite(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    SPEECH_RESULT(speech_check_invite(ctx, &r_));
}

/* ICB 0x473310, ED 0x46d310: fn_converse. */
static int fn_converse(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    return speech_converse(ctx);
}

/* ICB 0x472c40: fn_get_speech_status. */
static int fn_get_speech_status(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    SPEECH_RESULT(speech_status(ctx, &r_));
}

/* ICB 0x4737e0, ED 0x46d940: fn_speak(who, line). */
static int fn_speak(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return speech_speak(ctx, STR(params[0]), STR(params[1]));
}

/* ICB 0x473e40: op 54, fn_speak_face_object (our name)(who, target). */
static int fn_speak_face_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return speech_command(ctx, STR(params[0]), SPEECH_FACE, STR(params[1]));
}

/* ICB 0x473f20: op 55, fn_speak_play_generic_anim(who, anim). */
static int fn_speak_play_generic_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return speech_command(ctx, STR(params[0]), SPEECH_GENERIC_ANIM, STR(params[1]));
}

/* ICB 0x474160: op 222, fn_speak_play_custom_anim (our name)(who, anim). */
static int fn_speak_play_custom_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return speech_command(ctx, STR(params[0]), SPEECH_CUSTOM_ANIM, STR(params[1]));
}

/* ICB 0x474220: op 364, fn_speak_reverse_custom_anim (our name). */
static int fn_speak_reverse_custom_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return speech_command(ctx, STR(params[0]), SPEECH_REVERSE_CUSTOM_ANIM, STR(params[1]));
}

/* ICB 0x474480: op 56, fn_speak_wait_for_everyone (our name). */
static int fn_speak_wait_for_everyone(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    return speech_commands_pending(ctx);
}

/* ICB 0x474000: op 221, fn_speak_set_custom(who, set). The character's
 * animations come from this set until a custom animation ends. */
static int fn_speak_set_custom(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = object_id(ctx, params[0]);
    Mega *m;

    (void)result;
    if (id < 0 || (m = s->logic[id].mega) == NULL) {
        fprintf(stderr, "speak_set_custom cant find object [%s]\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    snprintf(m->custom, sizeof(m->custom), "%s", STR(params[1]));
    m->use_custom = 1;
    s->logic[id].looping = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4740a0: op 365, fn_speak_end_custom (our name)(who). Back to
 * the character's own animation set. */
static int fn_speak_end_custom(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = object_id(ctx, params[0]);

    (void)result;
    if (id >= 0 && s->logic[id].mega)
        s->logic[id].mega->use_custom = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4732f0: op 299, fn_end_conversation (our name). */
static int fn_end_conversation(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)result;
    (void)params;
    if (s->speech.active)
        speech_end(s);
    return SCRIPT_FN_PAUSE;
}

/* ICB 0x474770: op 147, fn_speak_end_conversation (our name). */
static int fn_speak_end_conversation(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    speech_end(ctx);
    return SCRIPT_FN_PAUSE;
}

/* ICB 0x473bc0: fn_speech_colour(r, g, b) of the current character. */
static int fn_speech_colour(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    Mega *m = s->logic[s->cur_id].mega;

    (void)result;
    if (m == NULL) {
        fprintf(stderr, "non mega %u called fn_speech_colour\n", s->cur_id);
        return SCRIPT_FN_CONTINUE;
    }
    m->speech_colour[0] = (uint8_t)params[0];
    m->speech_colour[1] = (uint8_t)params[1];
    m->speech_colour[2] = (uint8_t)params[2];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x473c70: op 379, fn_set_default_speech_colour (our name)(r, g, b),
 * for lines of objects that are not characters. */
static int fn_set_default_speech_colour(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)result;
    speech_default_colour[0] = (uint8_t)params[0];
    speech_default_colour[1] = (uint8_t)params[1];
    speech_default_colour[2] = (uint8_t)params[2];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x473ca0: op 380, fn_reset_default_speech_colour (our name). */
static int fn_reset_default_speech_colour(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)result;
    (void)params;
    speech_default_colour[0] = 255;
    speech_default_colour[1] = 245;
    speech_default_colour[2] = 100;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x456a90 (op 253), ED 0x457470 (op 191): fn_hold_player (our
 * name). */
static int fn_hold_player(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    player_hold(ctx);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x456b20 (op 255), ED 0x4574f0 (op 193): fn_release_player (our
 * name). */
static int fn_release_player(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    player_release(ctx);
    return SCRIPT_FN_CONTINUE;
}

/* Animation and turning: animate.c. */
static int fn_set_last_frame_generic_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_set_last_frame_generic_anim(ctx, STR(params[0]));
}

static int fn_face_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_face_object(ctx, STR(params[0]));
}

static int fn_play_generic_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_play_generic_anim(ctx, STR(params[0]));
}

static int fn_easy_play_generic_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_easy_play_generic_anim(ctx, STR(params[0]));
}

static int fn_easy_play_generic_anim_with_pan(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_easy_play_generic_anim_with_pan(ctx, STR(params[0]));
}

static int fn_reverse_generic_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_reverse_generic_anim(ctx, STR(params[0]));
}

static int fn_set_first_frame_generic_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_set_first_frame_generic_anim(ctx, STR(params[0]));
}

static int fn_play_custom_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_play_custom_anim(ctx, STR(params[0]));
}

static int fn_easy_play_custom_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_easy_play_custom_anim(ctx, STR(params[0]));
}

static int fn_easy_play_custom_anim_with_pan(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_easy_play_custom_anim_with_pan(ctx, STR(params[0]));
}

static int fn_reverse_custom_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_reverse_custom_anim(ctx, STR(params[0]));
}

static int fn_set_first_frame_custom_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_set_first_frame_custom_anim(ctx, STR(params[0]));
}

static int fn_set_last_frame_custom_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_set_last_frame_custom_anim(ctx, STR(params[0]));
}

static int fn_preload_generic_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_preload_generic_anim(ctx, STR(params[0]));
}

static int fn_preload_custom_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_preload_custom_anim(ctx, STR(params[0]));
}

static int fn_load_custom_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_load_custom_anim(ctx, STR(params[0]));
}

static int fn_face_nico(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_face_nico(ctx, STR(params[0]), 0);
}

/* ED 0x42dd20 (op 202): fn_face_nico_or_away (our name)(nico, away).
 * As fn_face_nico, or half a turn from it. */
static int fn_face_nico_or_away(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_face_nico(ctx, STR(params[0]), params[1] != 0);
}

/* ICB 0x432220 (op 372), ED 0x43ab50 (286): fn_set_look_height (our
 * name)(height). How far above this prop's place the player's head turns
 * to look at it; 170 when not set (-1). */
static int fn_set_look_height(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    cur_logic(ctx)->look_height = (int32_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* A file of the character's outfit cluster to draw it with. */
static int set_outfit_file(void *ctx, char *to, size_t size, const char *name, const char *extension)
{
    if (cur_logic(ctx)->mega == NULL) {
        fprintf(stderr, "%s: only a character has a mesh and a texture\n", cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    if ((size_t)snprintf(to, size, "%s.%s", name, extension) >= size)
        fprintf(stderr, "_vox_image::Set_texture [%s] string too long\n", name);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42e8f0 (op 318; 0x408c00), ED 0x438880 (240): fn_set_texture (our
 * name)(name). "material" at first. */
static int fn_set_texture(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    return set_outfit_file(ctx, m ? m->texture : NULL, sizeof(m->texture), STR(params[0]), "revtex");
}

/* ED 0x4388c0 (op 298; 0x407e40): fn_set_mesh (our name)(name). "mesh" at
 * first. */
static int fn_set_mesh(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    return set_outfit_file(ctx, m ? m->mesh : NULL, sizeof(m->mesh), STR(params[0]), "rap");
}

/* ED 0x43aa90 (op 338): fn_inventory_active(on). Whether the player may
 * open the inventory as this character (read by ED 0x45b750, the
 * controls, not reversed yet). */
static int fn_inventory_active(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    if (params[0] != 0 && params[0] != 1)
        fprintf(stderr, "Must pass either 0 or 1 into fn_inventory_active\n");
    if (m)
        m->inventory_active = (uint8_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x46ccd0 (op 322): fn_speak_set_mood(object, mood). The face of an
 * El Dorado hero while it talks (mega +1124), and the gestures it makes
 * while it listens. Waits until a gesture under way is over. */
static int fn_speak_set_mood(void *ctx, ScriptValue *result, ScriptValue *params)
{
    static const char *const moods[] = { "neutral", "happy", "sad", "upset", "puzzled", "angry" };   /* 0x4b0038 */
    ObjectLogic *L = named_logic(ctx, params[0]);
    int i;

    (void)result;
    if (L == NULL || L->mega == NULL) {
        fprintf(stderr, "speak_set_mood(%s) object not found!\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    if (!speech_idle_settle(ctx, object_id(ctx, params[0])))
        return SCRIPT_FN_REPEAT;
    for (i = 0; i < 6; i++)
        if (strcmp(moods[i], STR(params[1])) == 0) {
            L->mega->mood = i;
            L->mega->idle_step = 0;
            return SCRIPT_FN_CONTINUE;
        }
    fprintf(stderr, "Unrecognised mood %s for mega %s\n", STR(params[1]), STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

static int fn_face_coord(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_face_coord(ctx, (int32_t)params[0], (int32_t)params[1], 1);
}

/* ICB 0x422e90 (op 305), ED 0x42e170 (229): fn_face_coord_speed (our
 * name)(x, z, speed). */
static int fn_face_coord_speed(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_face_coord(ctx, (int32_t)params[0], (int32_t)params[1], (int32_t)params[2]);
}

/* ICB 0x426df0 (op 306), ED 0x4329e0 (230): fn_face_sound (our
 * name)(sound, speed). Turns to where that sound was last heard, by
 * anyone; nothing if it never was. */
static int fn_face_sound(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t x = 0, z = 0;

    (void)result;
    if (!cur_logic(ctx)->looping && !hearing_last_place(HEARING(ctx), STR(params[0]), &x, &z))
        return SCRIPT_FN_CONTINUE;
    return animate_face_coord(ctx, x, z, (int32_t)params[1]);
}

static int fn_face_object_speed(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_face_object_speed(ctx, STR(params[0]), (int32_t)params[1]);
}

/* ICB 0x431f10: fn_set_anim_speed(frames). How many frames an easy
 * animation moves on per cycle (mega +1343). */
static int fn_set_anim_speed(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    if (L->image_type != 1 || L->mega == NULL) {
        fprintf(stderr, "%s: fn_set_anim_speed says people only!\n", cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    L->mega->anim_speed = (uint8_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* Menus of choices: ICB 0x4744b0 (op 145), 0x474530 (144), 0x474550
 * (135), 0x474590 (146), 0x4745d0 (134), 0x4746a0 (133), 0x474720 (142),
 * 0x474740 (143), 0x474780 (148). All names but 146's and 143's are ours. */
static int fn_speak_new_menu(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    speech_menu_new(ctx);
    return SCRIPT_FN_CONTINUE;
}

static int fn_speak_close_menu(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    speech_menu_close(ctx);
    return SCRIPT_FN_CONTINUE;
}

static int fn_speak_add_chooser_icon(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    speech_menu_add(ctx, STR(params[0]), 1);
    return SCRIPT_FN_CONTINUE;
}

static int fn_speak_add_special_chooser_icon(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    speech_menu_add(ctx, STR(params[0]), 0);
    return SCRIPT_FN_CONTINUE;
}

static int fn_speak_user_chooser(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    return speech_menu_choose(ctx);
}

static int fn_speak_user_chose(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = speech_menu_chosen(ctx, STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x474720: answers 1; no script calls it. */
static int fn_speak_true(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)params;
    *result = 1;
    return SCRIPT_FN_CONTINUE;
}

static int fn_speak_menu_choices_remain(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    *result = speech_menu_choices(ctx);
    return SCRIPT_FN_CONTINUE;
}

static int fn_speak_clear_menu(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    speech_menu_clear(ctx);
    return SCRIPT_FN_CONTINUE;
}

/* --- lifts (src/game/lift.c) ---------------------------------------- */

/* ICB 0x42f730: fn_lift_process_list(feature, radius, up). */
static int fn_lift_process_list(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = lift_player(ctx, STR(params[0]), (int32_t)params[1], (int32_t)params[2]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42f570: op 96, fn_lift_process_list_megas (our name). */
static int fn_lift_process_list_megas(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = lift_list(ctx, STR(params[0]), (int32_t)params[1], (int32_t)params[2]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42fb10: op 173, fn_lift_platform_list (our name)(feature,
 * radius, unused, too_near). */
static int fn_lift_platform_list(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t r = (int32_t)*result;
    int rc = lift_list_on(ctx, STR(params[0]), (int32_t)params[1], (int32_t)params[2], (int32_t)params[3], &r);

    *result = r;
    return rc;
}

/* ICB 0x4300d0: op 366, fn_register_platform_coords (our name)(x1, z1,
 * x2, z2). */
static int fn_register_platform_coords(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    lift_register(ctx, (int32_t)params[0], (int32_t)params[1], (int32_t)params[2], (int32_t)params[3]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x430e70: fn_use_lift(lift). Sets the lift's "request" variable to
 * 2. */
static int fn_use_lift(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = object_id(ctx, params[0]), v;

    (void)result;
    if (id < 0 || (v = object_var_find(&s->obj[id], "request")) < 0) {
        fprintf(stderr, "fn_use_lift: object %s has no request variable\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    object_var_set(&s->obj[id], v, 2);
    return SCRIPT_FN_CONTINUE;
}

/* --- hearing and sound effects (src/game/hearing.c) ----------------- */

/* ICB 0x426cf0: fn_sound_new_entry(name): listen for this sound too. */
static int fn_sound_new_entry(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    if (!hearing_listen(HEARING(ctx), (int32_t)CUR(ctx), STR(params[0])))
        fprintf(stderr, "fn_sound_new_entry: no room for %s\n", STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426d30: fn_sound_remove_entry(name) */
static int fn_sound_remove_entry(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    hearing_unlisten(HEARING(ctx), (int32_t)CUR(ctx), STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426c20: fn_sound_set_hearing_sensitivity(0..9), 9 the keenest. */
static int fn_sound_set_hearing_sensitivity(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    hearing_set_sensitivity(HEARING(ctx), (int32_t)CUR(ctx), (uint32_t)params[0]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426c60: fn_sound_heard_something() */
static int fn_sound_heard_something(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    *result = hearing_heard_something(HEARING(ctx), (int32_t)CUR(ctx));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426ca0: fn_sound_heard_this(name) */
static int fn_sound_heard_this(void *ctx, ScriptValue *result, ScriptValue *params)
{
    *result = hearing_heard_this(HEARING(ctx), (int32_t)CUR(ctx), STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x426d70 and 0x426db0: fn_sound_suspend(), fn_sound_unsuspend() */
static int fn_sound_suspend(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    hearing_suspend(HEARING(ctx), (int32_t)CUR(ctx), 1);
    return SCRIPT_FN_CONTINUE;
}

static int fn_sound_unsuspend(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    hearing_suspend(HEARING(ctx), (int32_t)CUR(ctx), 0);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x427050: fn_sound_link_floors(floor, floor) */
static int fn_sound_link_floors(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    hearing_link_floors(ctx, STR(params[0]), STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42a580: fn_set_sfx(kind, sfx), our name: the object's own sfx for
 * "gunshot", "ricochet" or "tinkle", or a door's for "open" and "close".
 * The original writes an unknown kind to +76. */
static int fn_set_sfx(void *ctx, ScriptValue *result, ScriptValue *params)
{
    static const char *const kinds[5] = { "gunshot", "ricochet", "tinkle", "open", "close" };
    static const int slot[5] = { 0, 1, 2, 0, 1 };
    int k;

    (void)result;
    for (k = 4; k >= 0; k--)
        if (strcmp(STR(params[0]), kinds[k]) == 0)
            break;
    if (k < 0) {
        fprintf(stderr, "fn_set_sfx: unknown kind %s\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    cur_logic(ctx)->sfx[slot[k]] = hash_string(STR(params[1]));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42a6f0 (our name fn_object_sfx(sfx, sound)) and 0x42a7b0
 * (fn_object_sfx_restart(sfx, sound, wait)): the object starts an sfx as
 * the sound named, `wait` cycles from when it can be heard. Characters
 * near enough may hear it. */
static int fn_object_sfx(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    sound_from_object(ctx, (int32_t)CUR(ctx), 0, STR(params[0]), STR(params[1]), NULL, 0, 127);
    return SCRIPT_FN_CONTINUE;
}

static int fn_object_sfx_restart(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    sound_from_object(ctx, (int32_t)CUR(ctx), 0, STR(params[0]), STR(params[1]), NULL, params[2], 127);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42a760 (our name fn_sfx_from_object(object, sfx, sound, x, y, z,
 * relative)) and 0x42a7e0 (the same, with a wait). With no object it is
 * at the point; placed relative to the object's prop position, or at a
 * point, the sound is only played: only one made at an object can be
 * heard. */
static int sfx_from_object(Session *s, const ScriptValue *params, int32_t wait)
{
    const char *object = params[0] ? STR(params[0]) : "";
    float at[3];
    int32_t id;
    Nico n;

    at[0] = (float)params[3];
    at[1] = (float)params[4];
    at[2] = (float)params[5];
    if (*object == '\0') {
        sound_at_point(s, (int32_t)s->cur_id, STR(params[1]), STR(params[2]), at, wait);
        return SCRIPT_FN_CONTINUE;
    }
    if (params[6]) {
        if (!nico_find(&s->features, object, &n)) {
            fprintf(stderr, "fn_sfx_from_object: no position for %s\n", object);
            return SCRIPT_FN_CONTINUE;
        }
        at[0] += n.x;
        at[1] += n.y;
        at[2] += n.z;
        sound_at_point(s, (int32_t)s->cur_id, STR(params[1]), STR(params[2]), at, wait);
        return SCRIPT_FN_CONTINUE;
    }
    id = object_id(s, params[0]);
    if (id < 0) {
        fprintf(stderr, "fn_sfx_from_object: no object %s\n", object);
        return SCRIPT_FN_CONTINUE;
    }
    sound_from_object(s, id, 0, STR(params[1]), STR(params[2]), at, wait, 127);
    return SCRIPT_FN_CONTINUE;
}

static int fn_sfx_from_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return sfx_from_object(ctx, params, 0);
}

static int fn_sfx_from_object_restart(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return sfx_from_object(ctx, params, params[7]);
}

/* ICB 0x42a720: fn_sfx_at_point(sfx, sound, x, y, z), our name. Only
 * played: no one hears it. */
static int fn_sfx_at_point(void *ctx, ScriptValue *result, ScriptValue *params)
{
    float at[3];

    (void)result;
    at[0] = (float)params[2];
    at[1] = (float)params[3];
    at[2] = (float)params[4];
    sound_at_point(ctx, (int32_t)CUR(ctx), STR(params[0]), STR(params[1]), at, 0);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42a830: fn_sfx_volume_pan(sfx, sound, volume, pan), our name. */
static int fn_sfx_volume_pan(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    if (params[2] < 0 || params[2] > 127)
        fprintf(stderr, "volume out of range in fn_play_sfx_special (you did %d max is 127)\n", (int)params[2]);
    if (params[3] < -127 || params[3] > 127)
        fprintf(stderr, "pan out of range in fn_play_sfx_special (you did %d)\n", (int)params[3]);
    sound_flat(ctx, STR(params[0]), STR(params[1]), params[2], params[3]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42a890: fn_stop_object_sfx(sound), our name: the object's own, or
 * another's as "object::sound". */
static int fn_stop_object_sfx(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    const char *name = STR(params[0]), *colons = strstr(name, "::");
    char object[64];
    int32_t id = (int32_t)s->cur_id;

    (void)result;
    if (colons) {
        snprintf(object, sizeof(object), "%.*s", (int)(colons - name), name);
        id = linked_find_hash(&s->objects, hash_string(object));
        if (id < 0)
            return SCRIPT_FN_CONTINUE;
        name = colons + 2;
    }
    sound_stop(s, id, name);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42e470: fn_get_object_state_flag(object), our name: the value of
 * the object's variable "state" (a door's: 0 open). */
static int fn_get_object_state_flag(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = object_id(ctx, params[0]), v;

    *result = 0;
    if (id < 0 || (v = object_var_find(&s->obj[id], "state")) < 0) {
        fprintf(stderr, "fn_get_object_state_flag: %s has no state\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    *result = object_var_get(&s->obj[id], v);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x413530: fn_is_door_open(door), our name: is the automatic door's
 * state (+36) 0, open? */
static int fn_is_door_open(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = object_id(ctx, params[0]);

    *result = id >= 0 && LOGIC_AREA(&s->logic[id], 36) == 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40e7b0: fn_is_current_camera(name), our name: does the path of
 * the camera in use contain the name? 0 before any camera. */
static int fn_is_current_camera(void *ctx, ScriptValue *result, ScriptValue *params)
{
    const Cameras *c = CAMS(ctx);

    *result = c->shown_path && strstr(c->shown_path, STR(params[0])) != NULL;
    return SCRIPT_FN_CONTINUE;
}

/* --- following and going up to someone ------------------------------- */

/* The first cycles of a route function: 1 when a route is wanted now, 0
 * to ask again next cycle (another character made one in this one). */
static int route_turn_to_ask(Session *s, ObjectLogic *L)
{
    L->looping = 1;   /* ICB 0x409660, ED 0x408960: loads the animations */
    return !route_busy(s);
}

/* What the simpler ones share: a route to (x, z), then along it. */
static int route_to_place(void *ctx, ScriptValue *result, float x, float z, int run, int barriers, int end_stand)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    int32_t r = 0;

    if (L->looping < 2) {
        if (!route_turn_to_ask(s, L))
            return SCRIPT_FN_REPEAT;
        if (!route_make(s, &r, (int32_t)x, (int32_t)z, run, barriers, end_stand)) {
            *result = r;
            L->looping = 0;
            return SCRIPT_FN_CONTINUE;
        }
    }
    if (route_follow(s)) {
        L->looping = 0;
        *result = 1;
        return SCRIPT_FN_CONTINUE;
    }
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x467890 (op 95), ED 0x460ef0 (86): fn_route_to_nico(nico, run,
 * unused). Goes to a nico position, round the barriers, and stands. The
 * name is the one in its messages. */
static int fn_route_to_nico(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);
    Nico n;

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (((Session *)ctx)->game->el_dorado && L->looping == 42) {   /* as op 300 */
        if (L->turning)
            return SCRIPT_FN_REPEAT;
        L->looping = 0;
        *result = 1;
        return SCRIPT_FN_CONTINUE;
    }
    if (!nico_find(&((Session *)ctx)->features, STR(params[0]), &n)) {
        fprintf(stderr, "fn_route_to_nico - object [%s] cant find nico [%s]\n", cur_name(ctx), STR(params[0]));
        L->looping = 0;
        return SCRIPT_FN_CONTINUE;
    }
    return route_to_place(ctx, result, n.x, n.z, params[1] != 0, 0, 1);
}

/* ICB 0x468450 (op 108), ED 0x462160 (94): fn_route_to_marker(marker,
 * run, unused, unused). */
static int fn_route_to_marker(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);
    const Marker *m = markers_find(&((Session *)ctx)->markers, STR(params[0]));

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (m == NULL) {
        fprintf(stderr, "fn_route_to_marker - object [%s] cant find marker [%s]\n", cur_name(ctx), STR(params[0]));
        L->looping = 0;
        return SCRIPT_FN_CONTINUE;
    }
    return route_to_place(ctx, result, m->x, m->z, params[1] != 0, 0, 1);
}

/* ICB 0x4675f0 (op 409): fn_route_to_xz_in_box (our name)(x, z, run,
 * end_stand). Only the barriers of the routing box at the end count. */
static int fn_route_to_xz_in_box(void *ctx, ScriptValue *result, ScriptValue *params)
{
    if (cur_logic(ctx)->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    return route_to_place(ctx, result, (float)(int32_t)params[0], (float)(int32_t)params[1], params[2] != 0, 1,
                          params[3] != 0);
}

/* ICB 0x468120 (op 248) and 0x4680f0 (345), ED 0x461e30 (187) and
 * 0x461e00 (263): to within `near` of a nico position or, when there is
 * none of that name, of a character. */
static int go_near(void *ctx, ScriptValue *result, ScriptValue *params, int end_stand)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    int32_t r = 0;
    float x, z;
    Nico n;
    int rc;

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (nico_find(&s->features, STR(params[0]), &n)) {
        x = n.x;
        z = n.z;
    } else {
        const ObjectLogic *o = named_logic(ctx, params[0]);

        if (o == NULL || o->mega == NULL) {
            fprintf(stderr, "[%s] calling route_to_near finds no nico or character [%s]\n", cur_name(ctx),
                    STR(params[0]));
            L->looping = 0;
            return SCRIPT_FN_CONTINUE;
        }
        x = o->mega->x;
        z = o->mega->z;
    }
    rc = route_go_near(s, &r, x, z, params[1] != 0, (int32_t)params[3], end_stand);
    *result = r;
    return rc;
}

/* fn_route_near (our name)(name, run, unused, near): ends in a stand. */
static int fn_route_near(void *ctx, ScriptValue *result, ScriptValue *params)
{
    return go_near(ctx, result, params, 1);
}

/* fn_route_near_no_stand (our name): the script goes on at once. */
static int fn_route_near_no_stand(void *ctx, ScriptValue *result, ScriptValue *params)
{
    return go_near(ctx, result, params, 0);
}

/* The route ends here once the character is within `near`. */
static int cut_when_near(void *ctx, int r, double d2, int32_t near)
{
    if (r == SCRIPT_FN_REPEAT && cur_logic(ctx)->looping >= 2 && (double)(near * near) > d2)
        route_cut_short(&cur_logic(ctx)->mega->path);
    return r;
}

/* ICB 0x4679d0 (op 263), ED 0x461080 (196):
 * fn_route_to_interacting_mega (our name)(run, unused, near). Up to
 * within `near` of the character it uses (a body to search). */
static int fn_route_to_interacting_mega(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    Mega *m = L->mega;
    const Mega *o = m && m->interact_target < s->count ? s->logic[m->interact_target].mega : NULL;
    int32_t near = (int32_t)params[2];
    double d2, dx, dz;

    if (o == NULL)
        return SCRIPT_FN_CONTINUE;
    dx = o->x - m->x;
    dz = o->z - m->z;
    d2 = dx * dx + dz * dz;
    if (L->looping < 2) {
        if (!route_turn_to_ask(s, L))
            return SCRIPT_FN_REPEAT;
        if ((double)(near * near) > d2) {
            L->looping = 0;
            *result = 1;
            return SCRIPT_FN_CONTINUE;
        }
    }
    return cut_when_near(ctx, route_to_place(ctx, result, o->x, o->z, params[0] != 0, 0, 1), d2, near);
}

/* ICB 0x426f00 (op 313), ED 0x432af0 (235): fn_route_to_sound (our
 * name)(sound, run, unused, near). To where that sound was last heard. */
static int fn_route_to_sound(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    int32_t x, z, near = (int32_t)params[3], d2, r = 0;

    if (L->mega == NULL || !hearing_last_place(HEARING(ctx), STR(params[0]), &x, &z))
        return SCRIPT_FN_CONTINUE;
    d2 = (z - (int32_t)L->mega->z) * (z - (int32_t)L->mega->z) + (x - (int32_t)L->mega->x) * (x - (int32_t)L->mega->x);
    if (!L->looping) {
        if (d2 < near * near) {
            *result = 1;
            return SCRIPT_FN_CONTINUE;
        }
        /* This one does not wait its turn. */
        if (!route_make(s, &r, x, z, params[1] != 0, 0, 1)) {
            *result = r;
            return SCRIPT_FN_CONTINUE;
        }
    }
    if (route_follow(s)) {
        L->looping = 0;
        *result = 1;
        return SCRIPT_FN_CONTINUE;
    }
    if (d2 < near * near)
        route_cut_short(&L->mega->path);
    return SCRIPT_FN_REPEAT;
}

static int follow(void *ctx, ScriptValue *result, ScriptValue name, RouteFollow *f)
{
    Session *s = ctx;
    int32_t r = 0;
    int rc;

    f->id = object_id(ctx, name);
    if (f->id < 0 || s->logic[f->id].mega == NULL || cur_logic(ctx)->mega == NULL) {
        fprintf(stderr, "fn_spectre_route_to_mega - illegal object [%s]\n", STR(name));
        return SCRIPT_FN_CONTINUE;
    }
    rc = route_to_mega(s, &r, f);
    *result = r;
    return rc;
}

/* ICB 0x467b90 (op 346), ED 0x4618a0 (264): fn_spectre_route_to_mega(
 * character, run, unused, near, moved). Follows a character, on to other
 * floors too, until within `near`; a new route each time it has moved
 * `moved` from where the last one led. */
static int fn_spectre_route_to_mega(void *ctx, ScriptValue *result, ScriptValue *params)
{
    RouteFollow f = { 0, 0, 0, 0, 0, 0 };

    f.run = params[1] != 0;
    f.near = (int32_t)params[3];
    f.moved = (int32_t)params[4];
    return follow(ctx, result, params[0], &f);
}

/* ED 0x461240 (op 340): fn_chase_mega (our name)(character, near, walk,
 * moved). The same at its own pace: walking within `walk`, running again
 * from there up to `moved`; farther off it goes on as it was. */
static int fn_chase_mega(void *ctx, ScriptValue *result, ScriptValue *params)
{
    RouteFollow f = { 0, 0, 0, 0, 0, 0 };

    f.own_pace = 1;
    f.near = (int32_t)params[1];
    f.walk_near = (int32_t)params[2];
    f.moved = (int32_t)params[3];
    return follow(ctx, result, params[0], &f);
}

/* --- where things are, continued ------------------------------------- */

/* ICB 0x42dbb0 (op 71), ED 0x437dc0 (66): fn_are_we_on_this_floor(floor).
 * 0 in the session's first cycle. */
static int fn_are_we_on_this_floor(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t floor = linked_find_hash(&s->floors.file, hash_string(STR(params[0])));

    *result = !s->first_cycle && floor >= 0 && floor == cur_logic(ctx)->floor;
    return SCRIPT_FN_CONTINUE;
}

/* Is the character within `near` of the nico, and 200 in height? */
static int near_nico(const Mega *m, const Nico *n, int32_t near)
{
    double dx = m->x - n->x, dz = m->z - n->z;

    return fabs((double)m->y - n->y) < 200.0 && (double)(near * near) > dx * dx + dz * dz;
}

/* ICB 0x42f2e0 (op 90), ED 0x439460 (83): fn_object_near_nico(character,
 * nico, near). */
static int fn_object_near_nico(void *ctx, ScriptValue *result, ScriptValue *params)
{
    const ObjectLogic *o = named_logic(ctx, params[0]);
    Nico n;

    *result = 0;
    if (o == NULL || o->mega == NULL || !nico_find(&((Session *)ctx)->features, STR(params[1]), &n))
        fprintf(stderr, "fn_object_near_nico: [%s] or [%s] is wrong\n", STR(params[0]), STR(params[1]));
    else
        *result = near_nico(o->mega, &n, (int32_t)params[2]);
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x430340 (op 99): fn_hold_while_list_near_nico(nico, near). Waits
 * while a character of the object's near list is there and alive: its
 * "give_state" answers 0. For doors that must not close on anybody. */
static int fn_hold_while_list_near_nico(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    int32_t i, n = LOGIC_AREA(L, 32);
    Nico at;

    if (n <= 0) {
        *result = 0;
        return SCRIPT_FN_CONTINUE;
    }
    if (!nico_find(&s->features, STR(params[0]), &at)) {
        fprintf(stderr, "[%s] fn_hold_while_list_near_nico: no nico [%s]\n", cur_name(ctx), STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    for (i = 0; i < n && i < 10; i++) {
        int32_t id = LOGIC_AREA(L, 36 + 4 * i), state = 0;

        if (id < 0 || (uint32_t)id >= s->count || s->logic[id].mega == NULL)
            continue;
        if (!session_call_socket(s, (uint32_t)id, "give_state", &state))
            fprintf(stderr, "fn_hold_while_list_near_nico - object doesnt have 'give_state' script. Perhaps its not a mega\n");
        if (!state && near_nico(s->logic[id].mega, &at, (int32_t)params[1]))
            return SCRIPT_FN_REPEAT;
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42f510 (op 98): fn_object_id_to_list(id). As
 * fn_object_name_to_list. */
static int fn_object_id_to_list(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);
    int32_t n = LOGIC_AREA(L, 32);

    (void)result;
    if (n < 0 || n >= 10) {
        fprintf(stderr, "%s: fn_object_id_to_list: list full\n", cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    LOGIC_AREA(L, 36 + 4 * n) = (int32_t)params[0];
    LOGIC_AREA(L, 32) = n + 1;
    return SCRIPT_FN_CONTINUE;
}

/* --- heights --------------------------------------------------------- */

/* ICB 0x408210 (op 188), ED 0x407380 (148) and ICB 0x407f60 (194), ED
 * 152: the character stands on a prop that moves: while the prop plays
 * the animation, it takes the height the animation gives, a frame a
 * cycle. It is not disturbed meanwhile (speech state 1). */
static int inherit_height(void *ctx, int32_t prop, const char *anim, int by_id)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    uint32_t size = 0;
    int32_t item = prop < 0 ? -1 : linked_find_hash(&s->prop_anims, hash_string(object_name(&s->obj[prop]))), i, y = 0;
    const uint8_t *p = item < 0 ? NULL : linked_item(&s->prop_anims, (uint32_t)item, &size), *a;

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    i = propanims_find(p, size, anim);
    if ((a = i < 0 ? NULL : propanims_anim(p, size, (uint32_t)i)) == NULL) {
        fprintf(stderr, "fn_inherit_prop_anim_height object [%s] prop [%s] cant find anim [%s]\n", cur_name(ctx),
                prop < 0 ? "?" : object_name(&s->obj[prop]), anim);
        return SCRIPT_FN_PAUSE;
    }
    if (!L->looping) {
        /* Only the one by id looks whether the animation has heights;
         * without them the other would read the item's start. */
        if (!propanims_height(p, size, a, 0, &y)) {
            if (!by_id)
                fprintf(stderr, "[%s] fn_inherit_prop_anim_height: [%s] has no heights\n", cur_name(ctx), anim);
            return SCRIPT_FN_CONTINUE;
        }
        LOGIC_AREA(L, 36) = 0;
        L->looping = 1;
        L->speech_state = 1;
    } else {
        if (LOGIC_AREA(L, 36) >= PROPANIM_FRAMES(a) - 1) {
            L->looping = 0;
            L->speech_state = 0;
            return SCRIPT_FN_CONTINUE;
        }
        LOGIC_AREA(L, 36)++;
        if (!propanims_height(p, size, a, (uint32_t)LOGIC_AREA(L, 36), &y))
            return SCRIPT_FN_REPEAT;
    }
    L->mega->y = (float)y;
    return SCRIPT_FN_REPEAT;
}

/* fn_inherit_prop_anim_height(prop, anim) */
static int fn_inherit_prop_anim_height(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return inherit_height(ctx, object_id(ctx, params[0]), STR(params[1]), 0);
}

/* fn_inherit_prop_anim_height_id(id, anim) */
static int fn_inherit_prop_anim_height_id(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t id = (int32_t)params[0];

    (void)result;
    return inherit_height(ctx, id >= 0 && (uint32_t)id < ((Session *)ctx)->count ? id : -1, STR(params[1]), 1);
}

/* ICB 0x42d0c0 (op 193), ED 0x4372b0 (151): fn_snap_to_nico_y(nico). To
 * the height of the floor the nico stands on. */
static int fn_snap_to_nico_y(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;
    Nico n;

    (void)result;
    if (m == NULL || !nico_find(&((Session *)ctx)->features, STR(params[0]), &n))
        fprintf(stderr, "[%s] fn_snap_to_nico_y: no nico marker [%s]\n", cur_name(ctx), STR(params[0]));
    else
        m->y = n.floor_y;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x425a50 (op 214): fn_apply_anim_y(anim). Moves the character by
 * the height a generic animation climbs, first frame to last: playing it
 * does not. */
static int fn_apply_anim_y(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    Mega *m = cur_logic(ctx)->mega;
    int type = anim_type(s->game->el_dorado, STR(params[0]));
    uint32_t size = 0, frames;
    const uint8_t *raj;

    (void)result;
    if (m == NULL)
        return SCRIPT_FN_CONTINUE;
    if (type >= anim_slots(s->game->el_dorado)->count) {
        fprintf(stderr, "fn_apply_anim_y [%s] cant find generic anim [%s]\n", cur_name(ctx), STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    vox_has(&m->vox, (uint32_t)type);
    raj = vox_raj(&m->vox, (uint32_t)type, &size);
    if ((frames = raj_frames(raj, size)) == 0)
        fprintf(stderr, "engine finds anim [%s] missing for object [%s]\n", STR(params[0]), cur_name(ctx));
    else
        m->y += (float)(raj_org_y(raj, frames - 1) - raj_org_y(raj, 0));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x432440 (op 402), ED 0x43ad70 (314): fn_lock_y(nico). The
 * character's floor is looked for at the nico's height, not its own, as
 * while it climbs between two floors. */
static int fn_lock_y(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;
    Nico n;

    (void)result;
    if (m == NULL || !nico_find(&((Session *)ctx)->features, STR(params[0]), &n)) {
        fprintf(stderr, "fn_lock_y by [%s] for nico [%s] finds no such nico\n", cur_name(ctx), STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    m->floor_y_set = 1;
    m->floor_y = n.y;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4324e0 (op 403), ED 0x43ae10 (315): fn_unlock_y (our name). */
static int fn_unlock_y(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    if (cur_logic(ctx)->mega)
        cur_logic(ctx)->mega->floor_y_set = 0;
    return SCRIPT_FN_CONTINUE;
}

/* --- ladders for characters ------------------------------------------
 * The player climbs by itself (player_moves.c); others climb by script,
 * with these. */

/* ICB 0x432500 (op 405): fn_turn_round (our name). Half a turn at once.
 * The pan is not brought back into range. */
static int fn_turn_round(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    cur_logic(ctx)->pan += 0.5f;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4325b0, 0x432520 (0x4334a0): stands `off` in front of the ladder
 * the character uses. */
static int snap_to_ladder(void *ctx, double off)
{
    Session *s = ctx;
    Mega *m = cur_logic(ctx)->mega;
    uint32_t i;

    for (i = 0; m && i < s->stairs.count; i++)
        if (s->stairs.s[i].owner == m->interact_target) {
            const Stair *t = &s->stairs.s[i];
            double a = ((double)t->pan + 0.5) * 6.2831855;

            m->x = (float)(sin(a) * off + t->x);
            m->z = (float)(cos(a) * off + t->z);
            break;
        }
    return SCRIPT_FN_CONTINUE;
}

/* Op 406: fn_snap_to_ladder_top (our name): to climb down. */
static int fn_snap_to_ladder_top(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    return snap_to_ladder(ctx, 85.0);
}

/* Op 407: fn_snap_to_ladder_foot (our name): to climb up. */
static int fn_snap_to_ladder_foot(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    return snap_to_ladder(ctx, 40.0);
}

/* ICB 0x422990 (op 408), ED 0x42dc40 (329): fn_face_exactly (our name).
 * After a turn, or a face function that found it near enough and turned
 * the torso the rest of the way: the whole body faces the target. */
static int fn_face_exactly(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *L = cur_logic(ctx);

    (void)result;
    (void)params;
    if (L->mega) {
        L->mega->look.to[2] = 0;
        L->pan = L->mega->face_pan;
    }
    return SCRIPT_FN_CONTINUE;
}

/* --- using objects --------------------------------------------------- */

/* The character uses object id; the object's script of that name runs as
 * its own (level 2), with the object's variables. */
static int interact_with(void *ctx, int32_t id, const char *script, const char *op)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    int32_t i;

    if (id < 0 || (uint32_t)id >= s->count || L->mega == NULL) {
        fprintf(stderr, "%s: [%s] has no such object\n", op, cur_name(ctx));
        return SCRIPT_FN_CONTINUE;
    }
    L->mega->interact_target = (uint32_t)id;
    L->mega->interacting = 1;
    if ((i = object_script_find(&s->obj[id], hash_string(script))) < 0) {
        fprintf(stderr, "%s cant find script [%s] of [%s] for [%s]\n", op, script, object_name(&s->obj[id]),
                cur_name(ctx));
        return SCRIPT_FN_PAUSE;
    }
    L->pc[2] = session_script(s, object_script_hash(&s->obj[id], (uint32_t)i));
    L->level = 2;
    return SCRIPT_FN_PAUSE_TOO;
}

/* ICB 0x442cd0 (op 153), ED op 121: fn_mega_generic_interact(object). */
static int fn_mega_generic_interact(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return interact_with(ctx, object_id(ctx, params[0]), "interact", "fn_mega_generic_interact");
}

/* ICB 0x442a30 (op 270), ED op 201: fn_interact_with_id(id, script). */
static int fn_interact_with_id(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return interact_with(ctx, (int32_t)params[0], STR(params[1]), "fn_interact_with_id");
}

/* ICB 0x427e70 (op 199), ED op 156: fn_set_interacting(object). The
 * character counts as using the object, for the functions that go to it
 * and play on it. */
static int fn_set_interacting(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;
    int32_t id = object_id(ctx, params[0]);

    (void)result;
    if (id < 0 || m == NULL) {
        fprintf(stderr, "fn_set_interacting: [%s] finds no object [%s]\n", cur_name(ctx), STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    m->interact_target = (uint32_t)id;
    m->interacting = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x427ef0 (op 200), ED 0x433930 (157): fn_clear_interacting (our
 * name). The script goes on next cycle. */
static int fn_clear_interacting(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    if (cur_logic(ctx)->mega)
        cur_logic(ctx)->mega->interacting = 0;
    return SCRIPT_FN_PAUSE;
}

/* A door side the character can use: on its floor at the character's
 * height, and, if `faced`, turned as the character is. */
static int door_side(Session *s, const ObjectLogic *L, int32_t id, int faced)
{
    const ObjectLogic *o = &s->logic[id];
    double d = (double)L->pan - o->prop_pan;

    if (floors_find(&s->floors, o->prop_x, o->prop_z, L->mega->y, 0) != L->floor)
        return 0;
    if (d > 0.5)
        d -= 1.0;
    else if (d < -0.5)
        d += 1.0;
    return !faced || fabs(d) < 0.2;
}

/* ICB 0x428070 (op 213): fn_sony_door_interact(near side, far side,
 * sides). A door has an object for each side; picks the one on the
 * character's side as what it uses: the near one if faced, else the far
 * one when the door has 2 sides. Result 1 when there is one. The player
 * standing within 50 of it steps back. */
static int fn_sony_door_interact(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    int32_t id;

    *result = 0;
    if (params[2] < 1 || params[2] > 2)
        fprintf(stderr, "fn_sony_door_interact - illegal number of sides %d\n", (int)params[2]);
    if (L->looping || L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if ((id = object_id(ctx, params[0])) < 0 || !door_side(s, L, id, 1)) {
        if (params[2] == 1)
            return SCRIPT_FN_CONTINUE;
        if ((id = object_id(ctx, params[1])) < 0 || !door_side(s, L, id, 0))
            return SCRIPT_FN_CONTINUE;
    }
    L->mega->interact_target = (uint32_t)id;
    if (s->player.target_dist < 2500.0f)
        L->mega->backwards = 1;
    *result = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4134d0 (op 238), ED 0x411720 (2): fn_hold_auto_door (our
 * name)(door, held). An automatic door stays as it is while held (logic
 * +56, the last parameter of fn_set_custom_auto_door). */
static int fn_hold_auto_door(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *o = named_logic(ctx, params[0]);

    (void)result;
    if (o)
        CUSTOM(o, 56) = (int32_t)params[1];
    return SCRIPT_FN_CONTINUE;
}

/* --- the player ------------------------------------------------------ */

/* ICB 0x428bb0 (op 130), ED 0x434480 (104): fn_player_has_target (our
 * name). Is there something the player could use? */
static int fn_player_has_target(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    *result = ((Session *)ctx)->player.has_target;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x428bd0 (op 131), ED 0x4344a0 (105): fn_get_player_target (our
 * name): its id. */
static int fn_get_player_target(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    *result = ((Session *)ctx)->player.target;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x428bf0 (op 132), ED 0x4344c0 (106):
 * fn_is_object_interact_object(object). */
static int fn_is_object_interact_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t id = object_id(ctx, params[0]);

    if (id < 0)
        fprintf(stderr, "fn_is_object_interact_object finds [%s] is not an object\n", STR(params[0]));
    *result = id == ((Session *)ctx)->player.target;
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x43ae30 (op 213): fn_set_manual_interact_object(object): what the
 * player uses next. ED 0x43aea0 (op 214): fn_clear_manual_interact_object
 * (our name). */
static int fn_set_manual_interact_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t id = object_id(ctx, params[0]);

    (void)result;
    if (id < 0)
        fprintf(stderr, "fn_set_manual_interact_object finds [%s] is not an object\n", STR(params[0]));
    ((Session *)ctx)->player.target = id;
    return SCRIPT_FN_CONTINUE;
}

static int fn_clear_manual_interact_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    ((Session *)ctx)->player.target = -1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x42c420 (op 58): fn_wait_for_player (our name). Until the
 * player's own logic ran in the last frame: it is not in a script. */
static int fn_wait_for_player(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    return ((Session *)ctx)->player.moved_before ? SCRIPT_FN_CONTINUE : SCRIPT_FN_REPEAT;
}

/* ICB 0x456a40 (op 228), ED 0x457420 (175): fn_is_player_id (our
 * name)(id). */
static int fn_is_player_id(void *ctx, ScriptValue *result, ScriptValue *params)
{
    const Session *s = ctx;

    *result = s->player_live && (int32_t)params[0] == s->player_id;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x441640 (op 300), ED 0x445ca0 (224), and ICB 0x441660 (301), ED
 * 0x445cc0 (225): fn_is_player_running and fn_is_player_walking (our
 * names): its state. */
static int fn_is_player_running(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    *result = ((Session *)ctx)->player.state == PLAYER_RUNNING;
    return SCRIPT_FN_CONTINUE;
}

static int fn_is_player_walking(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)params;
    *result = ((Session *)ctx)->player.state == PLAYER_WALKING;
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x445c60 (op 328): fn_is_player_still (our name): standing,
 * crouched or with the inventory open. */
static int fn_is_player_still(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t state = ((Session *)ctx)->player.state;

    (void)params;
    *result = state == ED_PLAYER_STOOD || state == ED_PLAYER_CROUCHED || state == ED_PLAYER_INVENTORY;
    return SCRIPT_FN_CONTINUE;
}

/* Which controls ops 400 and 312 mean. */
static int control_held(const Player *p, int32_t which)
{
    switch (which) {
    case 0: return (p->buttons & PLAYER_BUTTON_INTERACT) != 0;
    case 1: return (p->buttons & PLAYER_BUTTON_ATTACK) != 0;
    case 2: return p->momentum == PLAYER_FORWARD;
    case 3: return p->momentum == PLAYER_BACK;
    case 4: return p->turn == PLAYER_TURN_RIGHT || p->turn == 4;
    case 5: return p->turn == PLAYER_TURN_LEFT || p->turn == 3;
    case 6: return (p->buttons & PLAYER_BUTTON_INVENTORY) != 0;
    }
    return 0;
}

/* ICB 0x430050 (op 400), ED 0x4395e0 (312): fn_wait_for_control (our
 * name)(which). Until the control is held: 0 interact, 1 attack, 2
 * forward, 3 back, 4 right, 5 left. El Dorado adds 6, the inventory, and
 * -1, any of them: the result says which. While waiting its result is
 * 999. */
static int fn_wait_for_control(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t which = (int32_t)params[0], i;

    player_read_controls(s);
    if (!s->game->el_dorado)
        return which >= 0 && which < 6 && control_held(&s->player, which) ? SCRIPT_FN_CONTINUE : SCRIPT_FN_REPEAT;
    for (i = 0; i < 7; i++)
        if ((which == -1 || which == i) && control_held(&s->player, i)) {
            if (which == -1)
                *result = i;
            return SCRIPT_FN_CONTINUE;
        }
    *result = 999;
    return SCRIPT_FN_REPEAT;
}

/* --- El Dorado's conversations and files ----------------------------- */

/* ED 0x46ce10 (op 323): fn_speak_start_gestures (our name)(character).
 * It gestures while it has nothing to do (speech.c). */
static int fn_speak_start_gestures(void *ctx, ScriptValue *result, ScriptValue *params)
{
    int32_t id = object_id(ctx, params[0]);

    (void)result;
    if (id >= 0)
        speech_idle_start(ctx, id);
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x46ce80 (op 324): fn_speak_stop_gestures (our name)(character).
 * Waits until it stands. */
static int fn_speak_stop_gestures(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = object_id(ctx, params[0]);

    (void)result;
    if (id < 0 || s->logic[id].mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (!speech_idle_settle(s, id))
        return SCRIPT_FN_REPEAT;
    s->logic[id].mega->idle = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x4388e0 (op 330; 0x407fb0, Set_override_pose):
 * fn_set_held_object (our name)(set). The character holds the object of
 * that animation set ("<set>\\pose.rap") whatever it plays. ED 0x438900
 * (op 331; 0x408000): fn_reset_held_object (our name). */
static int fn_set_held_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Mega *m = cur_logic(ctx)->mega;

    (void)result;
    if (m && (size_t)snprintf(m->held_set, sizeof(m->held_set), "%s", STR(params[0])) >= sizeof(m->held_set))
        fprintf(stderr, "_vox_image::Set_override_pose [%s] string too long\n", STR(params[0]));
    return SCRIPT_FN_CONTINUE;
}

static int fn_reset_held_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    if (cur_logic(ctx)->mega)
        cur_logic(ctx)->mega->held_set[0] = '\0';
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x43aec0 (op 332), 0x43afa0 (333), 0x43b030 (334, 335), 0x43b0c0
 * (336) and 0x43aef0 (347): fn_preload_file (our name): a file, a mesh,
 * a texture or the two files of an animation of the character's outfit.
 * They wait until it is loaded; ours are in memory. */
static int fn_preload_file(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)result;
    (void)params;
    return SCRIPT_FN_CONTINUE;
}

/* ED 0x4308d0 (op 350): fn_preload_megas_custom_anim(character, set,
 * anim). As fn_set_custom and fn_preload_custom_anim, for another. */
static int fn_preload_megas_custom_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    ObjectLogic *o = named_logic(ctx, params[0]);

    (void)result;
    if (o == NULL || o->mega == NULL) {
        fprintf(stderr, "fn_preload_megas_custom_anim: [%s] is not a mega\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    snprintf(o->mega->custom, sizeof(o->mega->custom), "%s", STR(params[1]));
    vox_init_custom(&o->mega->vox, STR(params[2]), o->mega->custom, 1);
    o->mega->use_custom = 0;
    return SCRIPT_FN_CONTINUE;
}

static int fn_cycle_custom_anim(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    return animate_cycle_custom_anim(ctx, STR(params[0]));
}

/* --- the rest -------------------------------------------------------- */

/* ICB 0x441950 (op 103), ED 0x445f80 (89): fn_kill_object(object). It
 * shuts down for good, like fn_kill_me, and forgets its events; a prop
 * shows its first state. */
static int fn_kill_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    int32_t id = object_id(ctx, params[0]);

    (void)result;
    if (id < 0) {
        fprintf(stderr, "fn_kill_object finds no object [%s]\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    if ((uint32_t)id == s->cur_id)
        fprintf(stderr, "fn_kill_object dont kill yourself! [%s]\n", STR(params[0]));
    events_shut_down_object(EVENTS(ctx), (uint32_t)id);
    s->prop_state[id] = 0;
    s->logic[id].status = OBJ_STATUS_HELD;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x441bf0 (op 89), ED 0x446220 (82): fn_restart_object. Its logic
 * context chooses again, this cycle. */
static int fn_restart_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    cur_logic(ctx)->level = 0;
    return SCRIPT_FN_TERMINATE;
}

/* ICB 0x4231e0 (op 84), ED op 77: fn_snap_face_object(object). Faces it
 * at once; within 0.1 of a turn the torso turns instead. */
static int fn_snap_face_object(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;
    ObjectLogic *L = cur_logic(ctx);
    const ObjectLogic *o = named_logic(ctx, params[0]);
    float x, y, z;

    (void)result;
    if (o == NULL || L->mega == NULL) {
        fprintf(stderr, "fn_snap_face_object finds no object [%s]\n", STR(params[0]));
        return SCRIPT_FN_CONTINUE;
    }
    position(o, &x, &y, &z);
    if (motion_face(s, s->cur_id, x, z)) {
        L->pan = L->mega->turn_to;
        L->mega->turn_to = 0.0f;
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x427a80 (op 293) and 0x427b50 (295): fn_remove_health_packs and
 * fn_remove_clips (our names)(count). No script uses them. */
static int fn_remove_health_packs(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    ((Session *)ctx)->game->health_packs -= (int32_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

static int fn_remove_clips(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    ((Session *)ctx)->game->clips -= (int32_t)params[0];
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x40e800 (op 404), ED op 316: fn_is_current_location(location).
 * Always 1: the original makes the location's name and does not compare
 * it. No script uses it. */
static int fn_is_current_location(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)params;
    *result = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x441b10 (ops 414 to 418), ED 0x446140 (352 to 356):
 * fn_missing_routine. */
static int fn_missing_routine(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    fprintf(stderr, "fn_missing_routine shutting down [%s]\n", cur_name(ctx));
    session_shut_down_object(ctx, "by fn_missing_routine");
    return SCRIPT_FN_PAUSE;
}

static const struct {
    const char *name;
    ScriptFn    fn;
} reversed[] = {
    { "fn_route_to_nico", fn_route_to_nico },
    { "fn_route_to_marker", fn_route_to_marker },
    { "fn_route_to_xz_in_box", fn_route_to_xz_in_box },
    { "fn_route_near", fn_route_near },
    { "fn_route_near_no_stand", fn_route_near_no_stand },
    { "fn_route_to_interacting_mega", fn_route_to_interacting_mega },
    { "fn_route_to_sound", fn_route_to_sound },
    { "fn_spectre_route_to_mega", fn_spectre_route_to_mega },
    { "fn_chase_mega", fn_chase_mega },
    { "fn_are_we_on_this_floor", fn_are_we_on_this_floor },
    { "fn_object_near_nico", fn_object_near_nico },
    { "fn_hold_while_list_near_nico", fn_hold_while_list_near_nico },
    { "fn_object_id_to_list", fn_object_id_to_list },
    { "fn_inherit_prop_anim_height", fn_inherit_prop_anim_height },
    { "fn_inherit_prop_anim_height_id", fn_inherit_prop_anim_height_id },
    { "fn_snap_to_nico_y", fn_snap_to_nico_y },
    { "fn_apply_anim_y", fn_apply_anim_y },
    { "fn_lock_y", fn_lock_y },
    { "fn_unlock_y", fn_unlock_y },
    { "fn_turn_round", fn_turn_round },
    { "fn_snap_to_ladder_top", fn_snap_to_ladder_top },
    { "fn_snap_to_ladder_foot", fn_snap_to_ladder_foot },
    { "fn_face_exactly", fn_face_exactly },
    { "fn_mega_generic_interact", fn_mega_generic_interact },
    { "fn_interact_with_id", fn_interact_with_id },
    { "fn_set_interacting", fn_set_interacting },
    { "fn_clear_interacting", fn_clear_interacting },
    { "fn_sony_door_interact", fn_sony_door_interact },
    { "fn_hold_auto_door", fn_hold_auto_door },
    { "fn_player_has_target", fn_player_has_target },
    { "fn_get_player_target", fn_get_player_target },
    { "fn_is_object_interact_object", fn_is_object_interact_object },
    { "fn_set_manual_interact_object", fn_set_manual_interact_object },
    { "fn_clear_manual_interact_object", fn_clear_manual_interact_object },
    { "fn_reset_player", fn_reset_player },
    { "fn_wait_for_player", fn_wait_for_player },
    { "fn_is_player_id", fn_is_player_id },
    { "fn_is_player_running", fn_is_player_running },
    { "fn_is_player_walking", fn_is_player_walking },
    { "fn_is_player_still", fn_is_player_still },
    { "fn_wait_for_control", fn_wait_for_control },
    { "fn_speak_start_gestures", fn_speak_start_gestures },
    { "fn_speak_stop_gestures", fn_speak_stop_gestures },
    { "fn_set_held_object", fn_set_held_object },
    { "fn_reset_held_object", fn_reset_held_object },
    { "fn_preload_file", fn_preload_file },
    { "fn_preload_megas_custom_anim", fn_preload_megas_custom_anim },
    { "fn_cycle_custom_anim", fn_cycle_custom_anim },
    { "fn_kill_object", fn_kill_object },
    { "fn_restart_object", fn_restart_object },
    { "fn_snap_face_object", fn_snap_face_object },
    { "fn_remove_health_packs", fn_remove_health_packs },
    { "fn_remove_clips", fn_remove_clips },
    { "fn_is_current_location", fn_is_current_location },
    { "fn_missing_routine", fn_missing_routine },
    { "fn_set_player_pose", fn_set_player_pose },
    { "fn_face_coord_speed", fn_face_coord_speed },
    { "fn_face_sound", fn_face_sound },
    { "fn_play_common_xa_music", fn_do_nothing },
    { "fn_play_mission_xa_music", fn_do_nothing },
    { "fn_play_common_vag_music", fn_do_nothing },
    { "fn_play_mission_vag_music", fn_do_nothing },
    { "fn_play_common_fx", fn_do_nothing },
    { "fn_play_mission_fx", fn_do_nothing },
    { "fn_set_xyz", fn_do_nothing },
    { "fn_set_pan", fn_do_nothing },
    { "fn_breathe", fn_do_nothing },
    { "fn_floor_exists", fn_do_nothing },
    { "fn_nothing_341", fn_do_nothing },
    { "fn_message_var", fn_print },
    { "fn_display_objects_lvar", fn_print },
    { "fn_register_for_event", fn_register_for_event },
    { "fn_unregister_for_event", fn_unregister_for_event },
    { "fn_register_object_for_event", fn_register_object_for_event },
    { "fn_unregister_object_for_event", fn_unregister_object_for_event },
    { "fn_post_event", fn_post_event },
    { "fn_post_future_event", fn_post_future_event },
    { "fn_post_repeating_event", fn_post_repeating_event },
    { "fn_clear_all_events", fn_clear_all_events },
    { "fn_is_event_waiting", fn_is_event_waiting },
    { "fn_did_object_send_last_event", fn_did_object_send_last_event },
    { "fn_get_id_of_last_object_to_post_event", fn_get_id_of_last_object_to_post_event },
    { "fn_post_named_event_to_object", fn_post_named_event_to_object },
    { "fn_post_named_event_to_object_id", fn_post_named_event_to_object_id },
    { "fn_shut_down_event_processing", fn_shut_down_event_processing },
    { "fn_is_registered_for_event", fn_is_registered_for_event },
    { "fn_is_object_registered_for_event", fn_is_object_registered_for_event },
    { "fn_suspend_events", fn_suspend_events },
    { "fn_unsuspend_events", fn_unsuspend_events },
    { "fn_create_mega", fn_create_mega },
    { "fn_set_voxel_image_path", fn_set_voxel_image_path },
    { "fn_init_from_nico_file", fn_init_from_nico_file },
    { "fn_init_from_marker_file", fn_init_from_marker_file },
    { "fn_init_mega_from_nico", fn_init_mega_from_nico },
    { "fn_get_objects_x", fn_get_objects_x },
    { "fn_get_objects_y", fn_get_objects_y },
    { "fn_get_objects_z", fn_get_objects_z },
    { "fn_is_mega_within_area", fn_is_mega_within_area },
    { "fn_is_object_on_this_floor", fn_is_object_on_this_floor },
    { "fn_prop_animate", fn_prop_animate },
    { "fn_set_interact", fn_set_interact },
    { "fn_set_custom_simple_animator", fn_set_custom_simple_animator },
    { "fn_set_custom_button_operated_door", fn_set_custom_button_operated_door },
    { "fn_set_custom_auto_door", fn_set_custom_auto_door },
    { "fn_has_nico", fn_has_nico },
    { "fn_object_name_to_list", fn_object_name_to_list },
    { "fn_near_list", fn_near_list },
    { "fn_register_chi", fn_register_chi },
    { "fn_chi", fn_chi },
    { "fn_simple_chi", fn_simple_chi },
    { "fn_start_chi_following", fn_start_chi_following },
    { "fn_stop_chi_following", fn_stop_chi_following },
    { "fn_set_chi_distances", fn_set_chi_distances },
    { "fn_get_chi_mode", fn_get_chi_mode },
    { "fn_is_chi_following", fn_is_chi_following },
    { "fn_wait_for_chi", fn_wait_for_chi },
    { "fn_chi_catch_up", fn_chi_catch_up },
    { "fn_add_to_chi_history", fn_add_to_chi_history },
    { "fn_add_interaction_to_chi_history", fn_add_interaction_to_chi_history },
    { "fn_send_chi_to_named_object", fn_send_chi_to_named_object },
    { "fn_chi_check_trouble", fn_chi_check_trouble },
    { "fn_watch_object", fn_watch_object },
    { "fn_stop_watching_object", fn_stop_watching_object },
    { "fn_object_watches", fn_object_watches },
    { "fn_object_stops_watching", fn_object_stops_watching },
    { "fn_can_see", fn_can_see },
    { "fn_can_object_see", fn_can_object_see },
    { "fn_set_field_of_view", fn_set_field_of_view },
    { "fn_set_sight_range", fn_set_sight_range },
    { "fn_set_sight_height", fn_set_sight_height },
    { "fn_line_of_sight_suspend", fn_line_of_sight_suspend },
    { "fn_line_of_sight_unsuspend", fn_line_of_sight_unsuspend },
    { "fn_line_of_sight_now", fn_line_of_sight_now },
    { "fn_can_see_in_dark", fn_can_see_in_dark },
    { "fn_mega_never_in_shadow", fn_mega_never_in_shadow },
    { "fn_shadows_on", fn_shadows_on },
    { "fn_shadows_off", fn_shadows_off },
    { "fn_set_shade_percentage", fn_set_shade_percentage },
    { "fn_set_dynamic_light", fn_set_dynamic_light },
    { "fn_set_mega_dynamic_light", fn_set_mega_dynamic_light },
    { "fn_gun_flash", fn_gun_flash },
    { "fn_shoot", fn_shoot },
    { "fn_show_health", fn_show_health },
    { "fn_activate_timer", fn_activate_timer },
    { "fn_stop_timer", fn_stop_timer },
    { "fn_play_movie", fn_play_movie },
    { "fn_end_mission", fn_end_mission },
    { "fn_set_smoke", fn_set_smoke },
    { "fn_do_nothing", fn_do_nothing },
    { "fn_gosub", fn_gosub },
    { "fn_set_interact_distance", fn_set_interact_distance },
    { "fn_set_visible", fn_set_visible },
    { "fn_add_inventory_item", fn_add_inventory_item },
    { "fn_fade_to_colour", fn_fade_to_colour },
    { "fn_fade_from_colour", fn_fade_from_colour },
    { "fn_fade_to_colour_1", fn_fade_to_colour_1 },
    { "fn_fade_from_colour_1", fn_fade_from_colour_1 },
    { "fn_fade_to_colour_2", fn_fade_to_colour_2 },
    { "fn_fade_from_colour_2", fn_fade_from_colour_2 },
    { "fn_fade_to_inverse_colour", fn_fade_to_inverse_colour },
    { "fn_fade_from_inverse_colour", fn_fade_from_inverse_colour },
    { "fn_fade_to_two_colours", fn_fade_to_two_colours },
    { "fn_fade", fn_fade },
    { "fn_preload_music", fn_preload_music },
    { "fn_speak_allocate_music", fn_speak_allocate_music },
    { "fn_speak_deallocate_music", fn_speak_deallocate_music },
    { "fn_speak_preload_music", fn_speak_preload_music },
    { "fn_speak_play_music", fn_speak_play_music },
    { "fn_add_health_pack", fn_add_health_pack },
    { "fn_is_armed", fn_is_armed },
    { "fn_add_clips", fn_add_clips },
    { "fn_interact_choose", fn_interact_choose },
    { "fn_chose_icon", fn_chose_icon },
    { "fn_close_icon_menu", fn_close_icon_menu },
    { "fn_send_mail", fn_send_mail },
    { "fn_dice_game", fn_dice_game },
    { "fn_close_map", fn_close_map },
    { "fn_new_script", fn_new_script },
    { "fn_is_remora_up", fn_is_remora_up },
    { "fn_clear_remora_page", fn_clear_remora_page },
    { "fn_remora_paragraph_text", fn_remora_paragraph_text },
    { "fn_remora_main_heading", fn_remora_main_heading },
    { "fn_remora_sub_heading", fn_remora_sub_heading },
    { "fn_remora_option_text", fn_remora_option_text },
    { "fn_remora_warning_text", fn_remora_warning_text },
    { "fn_remora_blank_line", fn_remora_blank_line },
    { "fn_remora_picture", fn_remora_picture },
    { "fn_remora_choose", fn_remora_choose },
    { "fn_remora_fix_motion_scan_xz", fn_remora_fix_motion_scan_xz },
    { "fn_remora_go_to", fn_remora_go_to },
    { "fn_remora_choose_go_to", fn_remora_choose_go_to },
    { "fn_remora_choose_mode", fn_remora_choose_mode },
    { "fn_remora_choose_back", fn_remora_choose_back },
    { "fn_remora_back", fn_remora_back },
    { "fn_remora_speak", fn_remora_speak },
    { "fn_remora_progress", fn_remora_progress },
    { "fn_remora_noise", fn_remora_noise },
    { "fn_is_mail", fn_is_mail },
    { "fn_remora_script_activate", fn_remora_script_activate },
    { "fn_remora_script_deactivate", fn_remora_script_deactivate },
    { "fn_use_remora", fn_use_remora },
    { "fn_set_watch", fn_set_watch },
    { "fn_clear_remora_floor_ranges", fn_clear_remora_floor_ranges },
    { "fn_is_mail_waiting", fn_is_mail_waiting },
    { "fn_clear_mail", fn_clear_mail },
    { "fn_set_bullets", fn_set_bullets },
    { "fn_register_for_auto_interaction", fn_register_for_auto_interaction },
    { "fn_unregister_for_auto_interaction", fn_unregister_for_auto_interaction },
    { "fn_set_strike_overide", fn_set_strike_overide },
    { "fn_set_shoot_overide", fn_set_shoot_overide },
    { "fn_call_socket", fn_call_socket },
    { "socket_force_new_logic", socket_force_new_logic },
    { "fn_is_an_object_crouching", fn_is_an_object_crouching },
    { "fn_add_y", fn_add_y },
    { "fn_snap_to_height", fn_snap_to_height },
    { "fn_mega_interacts", fn_mega_interacts },
    { "fn_teleport", fn_teleport },
    { "fn_teleport_z", fn_teleport_z },
    { "fn_teleport_y_to_id", fn_teleport_y_to_id },
    { "fn_teleport_to_nico", fn_teleport_to_nico },
    { "fn_panless_teleport_to_nico", fn_panless_teleport_to_nico },
    { "fn_teleport_to_nico_y", fn_teleport_to_nico_y },
    { "fn_get_pan_from_nico", fn_get_pan_from_nico },
    { "fn_set_sleep", fn_set_sleep },
    { "fn_do_not_disturb", fn_do_not_disturb },
    { "fn_set_door_width", fn_set_door_width },
    { "fn_set_object_visible", fn_set_object_visible },
    { "fn_set_mega_wait_for_player", fn_set_mega_wait_for_player },
    { "fn_preload_basics", fn_preload_basics },
    { "fn_call_socket_id", fn_call_socket_id },
    { "fn_use_prop", fn_use_prop },
    { "fn_use_prop_custom", fn_use_prop_custom },
    { "fn_go_to_prop_custom", fn_go_to_prop_custom },
    { "fn_go_to_prop", fn_go_to_prop },
    { "fn_use_prop_custom_stay", fn_use_prop_custom_stay },
    { "fn_use_prop_stay", fn_use_prop_stay },
    { "fn_push_coords", fn_push_coords },
    { "fn_drop_pushed_coords", fn_drop_pushed_coords },
    { "fn_change_session", fn_change_session },
    { "fn_changed_sessions", fn_changed_sessions },
    { "fn_arrived_by", fn_arrived_by },
    { "fn_register_conveyor", fn_register_conveyor },
    { "fn_stop_conveyor", fn_stop_conveyor },
    { "fn_screen_bars", fn_screen_bars },
    { "fn_widescreen", fn_widescreen },
    { "fn_sync_with_object", fn_sync_with_object },
    { "fn_set_shadows", fn_set_shadows },
    { "fn_radial_interact", fn_radial_interact },
    { "fn_link_interact_floors", fn_link_interact_floors },
    { "fn_set_remora_mode", fn_set_remora_mode },
    { "fn_set_remora_zoom", fn_set_remora_zoom },
    { "fn_set_remora_max_zoom", fn_set_remora_max_zoom },
    { "fn_set_remora_min_zoom", fn_set_remora_min_zoom },
    { "fn_add_remora_floor_range", fn_add_remora_floor_range },
    { "fn_remove_inventory_item", fn_remove_inventory_item },
    { "fn_is_carrying", fn_is_carrying },
    { "fn_carrying_how_many", fn_carrying_how_many },
    { "fn_add_icon_to_icon_list", fn_add_icon_to_icon_list },
    { "fn_remove_icon_from_icon_list", fn_remove_icon_from_icon_list },
    { "fn_destroy_icon_list", fn_destroy_icon_list },
    { "fn_reset_icon_list", fn_reset_icon_list },
    { "fn_remove_remora_icon", fn_remove_remora_icon },
    { "fn_reset_remora_icons", fn_reset_remora_icons },
    { "fn_clear_icon_selected", fn_clear_icon_selected },
    { "fn_add_item_to_list", fn_add_item_to_list },
    { "fn_remove_item_from_list", fn_remove_item_from_list },
    { "fn_is_carrying_in_list", fn_is_carrying_in_list },
    { "fn_carrying_how_many_in_list", fn_carrying_how_many_in_list },
    { "fn_is_icon_selected", fn_is_icon_selected },
    { "fn_set_player_has_gun", fn_set_player_has_gun },
    { "fn_is_crouching", fn_is_crouching },
    { "fn_am_i_player", fn_am_i_player },
    { "fn_register_stairway", fn_register_stairway },
    { "fn_register_ladder", fn_register_ladder },
    { "fn_activate_stair_or_ladder", fn_activate_stair_or_ladder },
    { "fn_deactivate_stair_or_ladder", fn_deactivate_stair_or_ladder },
    { "fn_object_rerun_logic_context", fn_object_rerun_logic_context },
    { "fn_set_neck_bone", fn_set_neck_bone },
    { "fn_set_neck_vector", fn_set_neck_vector },
    { "fn_set_object_neck_vector", fn_set_object_neck_vector },
    { "fn_simple_look", fn_simple_look },
    { "fn_object_simple_look", fn_object_simple_look },
    { "fn_set_mega_height", fn_set_mega_height },
    { "fn_set_to_exclusive_coords", fn_set_to_exclusive_coords },
    { "fn_set_footstep_sfx", fn_set_footstep_sfx },
    { "fn_set_floor_footstep_sfx", fn_set_floor_footstep_sfx },
    { "fn_set_footstep_weight", fn_set_footstep_weight },
    { "fn_set_special_footsteps", fn_set_special_footsteps },
    { "fn_set_sparkle", fn_set_sparkle },
    { "fn_stop_sparkle", fn_stop_sparkle },
    { "fn_forget_icon_choice", fn_forget_icon_choice },
    { "fn_is_icon_chosen", fn_is_icon_chosen },
    { "fn_play_music", fn_play_music },
    { "fn_stop_music", fn_stop_music },
    { "fn_speak_stop_music", fn_speak_stop_music },
    { "fn_stop_sting", fn_speak_stop_music },
    { "fn_play_sting", fn_play_sting },
    { "fn_preload_sting", fn_preload_sting },
    { "fn_set_anim_set", fn_set_anim_set },
    { "fn_set_objects_lvar_value", fn_set_objects_lvar_value },
    { "fn_set_custom", fn_set_custom },
    { "fn_has_mega_our_height", fn_has_mega_our_height },
    { "fn_wait_for_remora", fn_wait_for_remora },
    { "fn_route_to_xz_straight", fn_route_to_xz_straight },
    { "fn_route_to_xz", fn_route_to_xz },
    { "fn_route_to_xz_and_stand", fn_route_to_xz_and_stand },
    { "fn_get_found_object", fn_get_found_object },
    { "fn_get_remora_mode", fn_get_remora_mode },
    { "fn_add_remora_icon", fn_add_remora_icon },
    { "fn_preload_custom_anims", fn_preload_custom_anims },
    { "fn_set_object_type", fn_set_object_type },
    { "fn_is_player_striking", fn_is_player_striking },
    { "fn_is_mega_near_prop", fn_is_mega_near_prop },
    { "fn_set_screen_offset", fn_set_screen_offset },
    { "fn_shake_screen", fn_shake_screen },
    { "fn_floor_and_floor_camera_linked", fn_floor_and_floor_camera_linked },
    { "fn_switch_to_manual_camera", fn_switch_to_manual_camera },
    { "fn_release_manual_camera", fn_release_manual_camera },
    { "fn_is_object_on_our_floor", fn_is_object_on_our_floor },
    { "fn_is_dead_body_on_our_floor", fn_is_dead_body_on_our_floor },
    { "fn_are_we_on_camera", fn_are_we_on_camera },
    { "fn_hold_if_off_screen", fn_hold_if_off_screen },
    { "fn_are_we_on_screen", fn_are_we_on_screen },
    { "fn_is_object_on_screen", fn_is_object_on_screen },
    { "fn_player", fn_player },
    { "fn_request_speech", fn_request_speech },
    { "fn_add_talker", fn_add_talker },
    { "fn_issue_speech_request", fn_issue_speech_request },
    { "fn_confirm_requests", fn_confirm_requests },
    { "fn_check_speech_invite", fn_check_speech_invite },
    { "fn_converse", fn_converse },
    { "fn_get_speech_status", fn_get_speech_status },
    { "fn_speak", fn_speak },
    { "fn_speak_face_object", fn_speak_face_object },
    { "fn_speak_play_generic_anim", fn_speak_play_generic_anim },
    { "fn_speak_play_custom_anim", fn_speak_play_custom_anim },
    { "fn_speak_reverse_custom_anim", fn_speak_reverse_custom_anim },
    { "fn_speak_wait_for_everyone", fn_speak_wait_for_everyone },
    { "fn_speak_set_custom", fn_speak_set_custom },
    { "fn_speak_end_custom", fn_speak_end_custom },
    { "fn_end_conversation", fn_end_conversation },
    { "fn_speak_end_conversation", fn_speak_end_conversation },
    { "fn_speech_colour", fn_speech_colour },
    { "fn_set_default_speech_colour", fn_set_default_speech_colour },
    { "fn_reset_default_speech_colour", fn_reset_default_speech_colour },
    { "fn_speak_new_menu", fn_speak_new_menu },
    { "fn_speak_close_menu", fn_speak_close_menu },
    { "fn_speak_add_chooser_icon", fn_speak_add_chooser_icon },
    { "fn_speak_add_special_chooser_icon", fn_speak_add_special_chooser_icon },
    { "fn_speak_user_chooser", fn_speak_user_chooser },
    { "fn_speak_user_chose", fn_speak_user_chose },
    { "fn_speak_true", fn_speak_true },
    { "fn_speak_menu_choices_remain", fn_speak_menu_choices_remain },
    { "fn_speak_clear_menu", fn_speak_clear_menu },
    { "fn_hold_player", fn_hold_player },
    { "fn_face_coord", fn_face_coord },
    { "fn_face_object", fn_face_object },
    { "fn_play_generic_anim", fn_play_generic_anim },
    { "fn_load_custom_anim", fn_load_custom_anim },
    { "fn_easy_play_generic_anim", fn_easy_play_generic_anim },
    { "fn_easy_play_generic_anim_with_pan", fn_easy_play_generic_anim_with_pan },
    { "fn_reverse_generic_anim", fn_reverse_generic_anim },
    { "fn_set_first_frame_generic_anim", fn_set_first_frame_generic_anim },
    { "fn_play_custom_anim", fn_play_custom_anim },
    { "fn_easy_play_custom_anim", fn_easy_play_custom_anim },
    { "fn_easy_play_custom_anim_with_pan", fn_easy_play_custom_anim_with_pan },
    { "fn_reverse_custom_anim", fn_reverse_custom_anim },
    { "fn_set_first_frame_custom_anim", fn_set_first_frame_custom_anim },
    { "fn_set_last_frame_custom_anim", fn_set_last_frame_custom_anim },
    { "fn_preload_generic_anim", fn_preload_generic_anim },
    { "fn_preload_custom_anim", fn_preload_custom_anim },
    { "fn_face_object_speed", fn_face_object_speed },
    { "fn_face_nico", fn_face_nico },
    { "fn_face_nico_or_away", fn_face_nico_or_away },
    { "fn_set_look_height", fn_set_look_height },
    { "fn_set_texture", fn_set_texture },
    { "fn_set_mesh", fn_set_mesh },
    { "fn_inventory_active", fn_inventory_active },
    { "fn_speak_set_mood", fn_speak_set_mood },
    { "fn_set_anim_speed", fn_set_anim_speed },
    { "fn_set_last_frame_generic_anim", fn_set_last_frame_generic_anim },
    { "fn_release_player", fn_release_player },
    { "fn_lift_process_list", fn_lift_process_list },
    { "fn_lift_process_list_megas", fn_lift_process_list_megas },
    { "fn_lift_platform_list", fn_lift_platform_list },
    { "fn_register_platform_coords", fn_register_platform_coords },
    { "fn_use_lift", fn_use_lift },
    { "fn_prime_player_history", fn_prime_player_history },
    { "fn_can_hear_players_feet", fn_can_hear_players_feet },
    { "fn_is_mega_near_mega", fn_is_mega_near_mega },
    { "fn_set_evil", fn_set_evil },
    { "fn_three_sixty_interact", fn_three_sixty_interact },
    { "fn_interact_crouched", fn_interact_crouched },
    { "fn_set_camera_hold", fn_set_camera_hold },
    { "fn_set_mega_off_camera_hold", fn_set_mega_off_camera_hold },
    { "fn_set_mega_slice_hold", fn_set_mega_slice_hold },
    { "fn_set_as_player", fn_set_as_player },
    { "fn_sound_new_entry", fn_sound_new_entry },
    { "fn_sound_remove_entry", fn_sound_remove_entry },
    { "fn_sound_set_hearing_sensitivity", fn_sound_set_hearing_sensitivity },
    { "fn_sound_heard_something", fn_sound_heard_something },
    { "fn_sound_heard_this", fn_sound_heard_this },
    { "fn_sound_suspend", fn_sound_suspend },
    { "fn_sound_unsuspend", fn_sound_unsuspend },
    { "fn_sound_link_floors", fn_sound_link_floors },
    { "fn_set_sfx", fn_set_sfx },
    { "fn_object_sfx", fn_object_sfx },
    { "fn_object_sfx_restart", fn_object_sfx_restart },
    { "fn_sfx_from_object", fn_sfx_from_object },
    { "fn_sfx_from_object_restart", fn_sfx_from_object_restart },
    { "fn_stop_object_sfx", fn_stop_object_sfx },
    { "fn_sfx_at_point", fn_sfx_at_point },
    { "fn_sfx_volume_pan", fn_sfx_volume_pan },
    { "fn_get_object_state_flag", fn_get_object_state_flag },
    { "fn_is_door_open", fn_is_door_open },
    { "fn_is_current_camera", fn_is_current_camera },
    { "fn_stop_interact", fn_stop_interact },
    { "fn_print", fn_print },
    { "fn_set_weapon", fn_set_weapon },
    { "fn_get_persons_weapon", fn_get_persons_weapon },
    { "fn_set_to_dead", fn_set_to_dead },
    { "fn_get_state_flag", fn_get_state_flag },
    { "fn_is_object_near", fn_is_object_near },
    { "fn_test_prop_anim", fn_test_prop_anim },
    { "fn_prop_set_to_first_frame", fn_prop_set_to_first_frame },
    { "fn_prop_set_to_last_frame", fn_prop_set_to_last_frame },
    { "fn_random",              fn_random },
    { "fn_kill_me",             fn_kill_me },
    { "fn_no_logic",            fn_no_logic },
    { "fn_pause",               fn_pause },
    { "fn_get_objects_lvar_value", fn_get_objects_lvar_value },
};

int opcodes_build(ScriptFn *table, const char *const *names, int count)
{
    int i, n = 0;
    size_t k;

    for (i = 0; i < count; i++) {
        table[i] = fn_not_reversed;
        for (k = 0; k < sizeof(reversed) / sizeof(reversed[0]); k++)
            if (names[i] && strcmp(names[i], reversed[k].name) == 0) {
                table[i] = reversed[k].fn;
                n++;
            }
    }
    return n;
}

int opcodes_is_reversed(ScriptFn fn)
{
    return fn != fn_not_reversed;
}
