/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * animate.c
 *
 * The script functions that play characters' animations and turn them,
 * for opcodes.c and the conversation commands. See animate.h and
 * docs/engine/animation.md.
 */
#include "animate.h"

#include <math.h>
#include <stdio.h>

#include "../core/hash.h"
#include "motion.h"
#include "route.h"
#include "raj.h"
#include "session.h"

static const char *who(const Session *s)
{
    return object_name(&s->obj[s->cur_id]);
}

/* ICB 0x424350: op 62, fn_set_last_frame_generic_anim (our name)(anim).
 * The character shows the next-to-last frame of a generic animation, as
 * after playing it (the last frame repeats the first). The original
 * holds the script until the file is loaded; ours are always there. */
int animate_set_last_frame_generic_anim(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    uint32_t size = 0, frames;
    const uint8_t *raj;

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    L->mega->next_anim = anim_type(s->game->el_dorado, name);
    LOGIC_AREA(L, 36) = (int32_t)hash_string(name);
    L->anim = L->mega->next_anim;
    vox_has(&L->mega->vox, (uint32_t)L->anim);
    raj = vox_raj(&L->mega->vox, (uint32_t)L->anim, &size);
    frames = raj_frames(raj, size);
    if (frames == 0)
        fprintf(stderr, "engine finds anim [%s] missing for object [%s]\n", name, who(s));
    L->anim_step = frames >= 2 ? frames - 2 : 0;
    L->looping = 0;
    return SCRIPT_FN_CONTINUE;
}

/* Turning to face something (ICB 0x4229c0, 0x422c20): set the turn up
 * once, then play the turn animation a frame a cycle until it is done,
 * and stand. Answers nothing. */
static int face_point(Session *s, ObjectLogic *L, float x, float z, int32_t speed)
{
    if (L->looping == 0) {
        if (!motion_face(s, s->cur_id, x, z))
            return SCRIPT_FN_CONTINUE;
        L->looping = 1;
    }
    if (L->mega->turn_left != 0.0f) {
        motion_turn(s, s->cur_id, (uint32_t)anim_slots(s->game->el_dorado)->turn, speed);
        return SCRIPT_FN_REPEAT;
    }
    L->looping = 0;
    L->anim = anim_slots(s->game->el_dorado)->stand;
    L->anim_step = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4229c0, ED 0x42dc70: op 14, fn_face_coord (our name)(x, z), and
 * ICB 0x422e90 (op 305), ED 0x42e170 (229): the same, turning `speed`
 * times faster. */
int animate_face_coord(Session *s, int32_t x, int32_t z, int32_t speed)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    return face_point(s, L, (float)x, (float)z, speed);
}

/* ICB 0x422c20, ED 0x42df00: op 15, fn_face_object (our name)(object). A character is
 * faced at its position, a prop at its own. */
int animate_face_object(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    int32_t id = linked_find_hash(&s->objects, hash_string(name));
    const ObjectLogic *T;

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (id < 0) {
        fprintf(stderr, "%s: fn_face_object: no object %s\n", who(s), name);
        return SCRIPT_FN_CONTINUE;
    }
    T = &s->logic[id];
    if (L->looping == 0 && T->image_type == 1 && T->mega)
        return face_point(s, L, T->mega->x, T->mega->z, 1);
    return face_point(s, L, T->prop_x, T->prop_z, 1);
}

/* Frames of animation `anim` of the character, 0 if its file is not
 * there. */
static uint32_t anim_frames(Mega *m, uint32_t anim)
{
    uint32_t size = 0;

    vox_has(&m->vox, anim);
    return raj_frames(vox_raj(&m->vox, anim, &size), size);
}

/* The first call of a generic animation op: ask for the animation (mega
 * next_anim) and wait for its file (looping 100). `named`: remember the
 * name's hash (logic +36). */
static void ask_generic(Session *s, ObjectLogic *L, const char *name, int named)
{
    L->mega->next_anim = anim_type(s->game->el_dorado, name);
    L->looping = 100;
    if (!vox_has(&L->mega->vox, (uint32_t)L->mega->next_anim))
        fprintf(stderr, "engine finds anim [%s] missing for object [%s]\n", name, who(s));
    if (named)
        LOGIC_AREA(L, 36) = (int32_t)hash_string(name);
}

/* El Dorado's animation ops wait a random 0 to 7 cycles (mega +1336)
 * when the file is not cached yet, like a load that takes time. Every
 * file is in memory here, so there is no wait. */

/* The first call of a custom animation op: name the custom animation
 * (from the custom set if the character uses one, ICB 0x408800), and if
 * `plain` stop using the custom set for the generic ones (0x441750). */
static void ask_custom(Session *s, ObjectLogic *L, const char *name, int plain, int32_t looping, int named)
{
    Mega *m = L->mega;

    vox_init_custom(&m->vox, name, m->custom, m->use_custom);
    if (plain)
        m->use_custom = 0;
    L->looping = looping;
    if (!vox_has(&m->vox, (uint32_t)anim_slots(s->game->el_dorado)->custom))
        fprintf(stderr, "engine finds custom anim [%s] missing for object [%s]\n", name, who(s));
    if (named)
        LOGIC_AREA(L, 36) = (int32_t)hash_string(name);
}

/* The custom animation is loaded: play it from its kept slot. */
static void take_custom(ObjectLogic *L)
{
    vox_keep_custom(&L->mega->vox);
    L->anim = anim_slots(L->mega->vox.ed)->kept;
}

/* Playing with barriers (ICB 0x423670 after its first frame): on to the
 * end at the character's speed; a barrier in the way ends it early. */
static int play_with_barriers(Session *s, ObjectLogic *L)
{
    Mega *m = L->mega;
    uint32_t frames = anim_frames(m, (uint32_t)L->anim);

    if (frames == 0 || m->anim_speed + L->anim_step >= frames - 1 ||
        !motion_frame_retry(s, s->cur_id, (uint32_t)L->anim, 0, m->anim_speed)) {
        L->looping = 0;
        return SCRIPT_FN_CONTINUE;
    }
    return SCRIPT_FN_REPEAT;
}

/* Playing through barriers (ICB 0x4239c0 after its first frame). */
static int play_easy(Session *s, ObjectLogic *L)
{
    Mega *m = L->mega;
    uint32_t frames = anim_frames(m, (uint32_t)L->anim);

    if (frames == 0 || m->anim_speed + L->anim_step >= frames - 1) {
        L->looping = 0;
        return SCRIPT_FN_CONTINUE;
    }
    motion_easy_frame(s, s->cur_id, (uint32_t)L->anim, m->anim_speed);
    return SCRIPT_FN_REPEAT;
}

/* Playing through barriers, turning with the markers (0x423d80). */
static int play_easy_pan(Session *s, ObjectLogic *L)
{
    uint32_t frames = anim_frames(L->mega, (uint32_t)L->anim);

    if (frames == 0 || L->anim_step + 1 == frames - 1) {
        L->looping = 0;
        return SCRIPT_FN_CONTINUE;
    }
    motion_easy_frame_pan(s, s->cur_id, (uint32_t)L->anim);
    return SCRIPT_FN_REPEAT;
}

/* Playing backwards with barriers (ICB 0x423400, 0x424f50). */
static int play_reverse(Session *s, ObjectLogic *L)
{
    if (L->anim_step == 0 || !motion_reverse_retry(s, s->cur_id, (uint32_t)L->anim, 0, L->mega->anim_speed)) {
        L->looping = 0;
        return SCRIPT_FN_CONTINUE;
    }
    return SCRIPT_FN_REPEAT;
}

/* A file that is not there ends the op (the original would stop). */
static int no_file(ObjectLogic *L)
{
    L->looping = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x423670, ED 0x42e730: op 16, fn_play_generic_anim (our name)(anim). Plays a
 * generic animation to its end, moving with it; a barrier in the way ends
 * it early. Its first cycle only moves the character by the animation's
 * last step and sets frame 0. */
int animate_play_generic_anim(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    uint32_t frames;

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping == 0)
        ask_generic(s, L, name, 1);
    if (L->looping != 100)
        return play_with_barriers(s, L);
    /* The file is there (the original waits for it here). */
    L->looping = 1;
    L->anim = L->mega->next_anim;
    if ((frames = anim_frames(L->mega, (uint32_t)L->anim)) == 0)
        return no_file(L);
    L->anim_step = frames - 2;
    motion_frame_retry(s, s->cur_id, (uint32_t)L->anim, 0, 1);
    L->anim_step = 0;
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x4239c0: op 66, fn_easy_play_generic_anim (our name)(anim). As
 * fn_play_generic_anim, through barriers. */
int animate_easy_play_generic_anim(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    uint32_t frames;

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping == 0)
        ask_generic(s, L, name, 1);
    if (L->looping != 100)
        return play_easy(s, L);
    L->anim = L->mega->next_anim;
    L->looping = 1;
    if ((frames = anim_frames(L->mega, (uint32_t)L->anim)) == 0)
        return no_file(L);
    L->anim_step = frames - 2;
    motion_easy_frame(s, s->cur_id, (uint32_t)L->anim, 1);
    L->anim_step = 0;
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x423d80: op 220, fn_easy_play_generic_anim_with_pan (our
 * name)(anim). Through barriers; the character turns with the markers. */
int animate_easy_play_generic_anim_with_pan(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    uint32_t frames;

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping == 0)
        ask_generic(s, L, name, 1);
    if (L->looping != 100)
        return play_easy_pan(s, L);
    L->anim = L->mega->next_anim;
    L->looping = 1;
    if ((frames = anim_frames(L->mega, (uint32_t)L->anim)) == 0)
        return no_file(L);
    L->anim_step = frames - 2;
    motion_easy_frame_pan(s, s->cur_id, (uint32_t)L->anim);
    L->anim_step = 0;
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x423400: op 181, fn_reverse_generic_anim (our name)(anim). Plays a
 * generic animation backwards from its next-to-last frame, with
 * barriers. */
int animate_reverse_generic_anim(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    uint32_t frames;

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping == 0)
        ask_generic(s, L, name, 1);
    if (L->looping != 100)
        return play_reverse(s, L);
    L->anim = L->mega->next_anim;
    L->looping = 1;
    if ((frames = anim_frames(L->mega, (uint32_t)L->anim)) == 0)
        return no_file(L);
    L->anim_step = frames - 2;
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x4245e0: op 219, fn_set_first_frame_generic_anim (our
 * name)(anim). */
int animate_set_first_frame_generic_anim(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping == 0)
        ask_generic(s, L, name, 0);
    L->anim = L->mega->next_anim;
    L->anim_step = 0;
    L->looping = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x424db0, ED 0x430c30 (ED op 63): op 68, fn_play_custom_anim (our name)(anim). The custom
 * animation, with barriers, from frame 0. */
int animate_play_custom_anim(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping == 0)
        ask_custom(s, L, name, 1, 100, 1);
    if (L->looping != 100)
        return play_with_barriers(s, L);
    take_custom(L);
    L->anim_step = 0;
    L->looping = 1;
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x425160, ED 0x431320 (op 76): op 83, fn_easy_play_custom_anim (our name)(anim). As
 * fn_play_custom_anim, through barriers; its first cycle is as
 * fn_easy_play_generic_anim's. */
int animate_easy_play_custom_anim(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping == 0)
        ask_custom(s, L, name, 1, 100, 1);
    if (L->looping != 100)
        return play_easy(s, L);
    take_custom(L);
    L->anim_step = 0;
    L->looping = 1;
    return SCRIPT_FN_REPEAT;
}

/* ED 0x4310a0: op 327, fn_cycle_custom_anim (our name)(anim). As
 * fn_easy_play_custom_anim, but it first moves the character by the
 * animation's last step, as the generic ones do: for one that goes round
 * (swinging along a rope). */
int animate_cycle_custom_anim(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    int first = L->looping == 0 || L->looping == 100;
    int r = animate_easy_play_custom_anim(s, name);
    uint32_t frames;

    if (L->mega && first && r == SCRIPT_FN_REPEAT &&
        (frames = anim_frames(L->mega, (uint32_t)L->anim)) >= 2) {
        L->anim_step = frames - 2;
        motion_easy_frame(s, s->cur_id, (uint32_t)L->anim, 1);
        L->anim_step = 0;
    }
    return r;
}

/* ICB 0x424130: op 331, fn_easy_play_custom_anim_with_pan(anim). */
int animate_easy_play_custom_anim_with_pan(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping == 0)
        ask_custom(s, L, name, 1, 100, 1);
    if (L->looping != 100)
        return play_easy_pan(s, L);
    take_custom(L);
    L->anim_step = 0;
    L->looping = 1;
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x424f50, ED 0x430e30 (ED op 208): op 277, fn_reverse_custom_anim (our name)(anim). The
 * custom animation backwards from its next-to-last frame, with
 * barriers. */
int animate_reverse_custom_anim(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    uint32_t frames;

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping == 0)
        ask_custom(s, L, name, 1, 100, 1);
    if (L->looping != 100)
        return play_reverse(s, L);
    take_custom(L);
    if ((frames = anim_frames(L->mega, (uint32_t)anim_slots(L->mega->vox.ed)->kept)) == 0)
        return no_file(L);
    L->anim_step = frames - 2;
    L->looping = 1;
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x424790 and 0x4248e0 (ED 0x4304d0, op 91): ops 104 and 105, fn_set_first_frame_custom_anim
 * and fn_set_last_frame_custom_anim (our names)(anim): show a frame of a
 * custom animation. These keep the custom set. */
static int custom_frame(Session *s, const char *name, int last)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    uint32_t frames;

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping == 0)
        ask_custom(s, L, name, 0, 1, 0);
    take_custom(L);
    frames = anim_frames(L->mega, (uint32_t)anim_slots(L->mega->vox.ed)->kept);
    L->anim_step = last && frames >= 2 ? frames - 2 : 0;
    L->looping = 0;
    return SCRIPT_FN_CONTINUE;
}

int animate_set_first_frame_custom_anim(Session *s, const char *name)
{
    return custom_frame(s, name, 0);
}

int animate_set_last_frame_custom_anim(Session *s, const char *name)
{
    return custom_frame(s, name, 1);
}

/* ICB 0x424a80: op 410, fn_preload_generic_anim (our name)(anim). Loads
 * the files; nothing for the logic. */
int animate_preload_generic_anim(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    if (L->mega && !vox_has(&L->mega->vox, (uint32_t)anim_type(s->game->el_dorado, name)))
        fprintf(stderr, "engine finds anim [%s] missing for object [%s]\n", name, who(s));
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x424b80: op 411, fn_preload_custom_anim (our name)(anim). Names
 * the custom animation, which also stops the custom set. */
int animate_preload_custom_anim(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    if (L->mega) {
        vox_init_custom(&L->mega->vox, name, L->mega->custom, L->mega->use_custom);
        L->mega->use_custom = 0;
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x424c70 (and 0x430d70): ops 179 and 355, fn_load_custom_anim
 * (our name)(anim); ED 0x430af0 (op 320). As fn_preload_custom_anim, then waits (looping 100)
 * for the file; every file is in memory here, so it goes on at once. */
int animate_load_custom_anim(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    animate_preload_custom_anim(s, name);
    if (!vox_has(&L->mega->vox, (uint32_t)anim_slots(s->game->el_dorado)->custom))
        fprintf(stderr, "engine finds custom anim [%s] missing for object [%s]\n", name, who(s));
    L->looping = 0;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x422a70: op 271, fn_face_nico (our name)(nico). Turns to the pan
 * of a nico position; within 0.1 of a turn it snaps to it at once. */
int animate_face_nico(Session *s, const char *name, int away)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;

    if (m == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping == 0) {
        Nico n;
        double d;
        float pan;

        if (!nico_find(&s->features, name, &n)) {
            /* The original reads through a null pointer here. */
            fprintf(stderr, "%s: no nico marker (fn_face_nico) %s\n", who(s), name);
            return SCRIPT_FN_CONTINUE;
        }
        pan = n.pan;
        if (away) {   /* ED 0x42dd20: its back to where the nico faces */
            pan += 0.5f;
            if (pan > 0.5f)
                pan -= 1.0f;
        }
        d = (double)pan - L->pan;
        if (fabs(d) <= 0.1) {
            L->pan = pan;
            return SCRIPT_FN_CONTINUE;
        }
        if (d > 0.5)
            d -= 1.0;
        else if (d < -0.5)
            d += 1.0;
        m->turn_up = d >= 0.0;
        m->turn_left = (float)fabs(d);
        m->turn_to = pan;
        L->anim_step = 0;
        L->looping = 1;
    }
    if (m->turn_left == 0.0f) {
        L->looping = 0;
        L->anim = anim_slots(s->game->el_dorado)->stand;
        L->anim_step = 0;
        return SCRIPT_FN_CONTINUE;
    }
    motion_turn(s, s->cur_id, (uint32_t)anim_slots(s->game->el_dorado)->turn, 1);
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x422d50, ED 0x42e030 (ED op 194): op 256, fn_face_object_speed (our name)(object, speed):
 * fn_face_object, turning `speed` times faster. */
int animate_face_object_speed(Session *s, const char *name, int32_t speed)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    int32_t id;

    if (L->mega == NULL)
        return SCRIPT_FN_CONTINUE;
    if (L->looping == 0) {
        const ObjectLogic *T;

        id = linked_find_hash(&s->objects, hash_string(name));
        if (id < 0) {
            fprintf(stderr, "%s: fn_face_object_speed: no object %s\n", who(s), name);
            return SCRIPT_FN_CONTINUE;
        }
        T = &s->logic[id];
        if (!motion_face(s, s->cur_id, T->image_type && T->mega ? T->mega->x : T->prop_x,
                         T->image_type && T->mega ? T->mega->z : T->prop_z))
            return SCRIPT_FN_CONTINUE;
        L->looping = 1;
    }
    if (L->mega->turn_left != 0.0f) {
        motion_turn(s, s->cur_id, (uint32_t)anim_slots(s->game->el_dorado)->turn, speed);
        return SCRIPT_FN_REPEAT;
    }
    L->looping = 0;
    L->anim = anim_slots(s->game->el_dorado)->stand;
    L->anim_step = 0;
    return SCRIPT_FN_CONTINUE;
}


/* ICB 0x4232f0: a talker turns to face object `id` (a conversation's
 * face command). Returns 1 while turning, 0 once it faces it. */
int animate_face_id(Session *s, int32_t id)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;

    if (m == NULL || id < 0 || (uint32_t)id >= s->count)
        return 0;
    if (L->looping == 0) {
        const ObjectLogic *T = &s->logic[id];
        int turn = T->image_type == 1 && T->mega ? motion_face(s, s->cur_id, T->mega->x, T->mega->z)
                                                 : motion_face(s, s->cur_id, T->prop_x, T->prop_z);

        if (!turn) {
            L->anim = anim_slots(s->game->el_dorado)->stand;
            L->anim_step = 0;
            return 0;
        }
        L->looping = 1;
    }
    if (m->turn_left == 0.0f) {
        L->looping = 0;
        L->anim = anim_slots(s->game->el_dorado)->stand;
        L->anim_step = 0;
        return 0;
    }
    motion_turn(s, s->cur_id, (uint32_t)anim_slots(s->game->el_dorado)->turn, 1);
    return 1;
}

/* ICB 0x433380 (and 0x4330e0): where to stand so that the hand of the
 * animation, on the frame of its interaction marker, meets the prop. */
static void interact_place(Session *s, Mega *m, uint32_t anim, float *x, float *z)
{
    const ObjectLogic *prop = &s->logic[m->interact_target];
    uint32_t size = 0;
    const uint8_t *raj = vox_raj(&m->vox, anim, &size);
    uint32_t frames = raj_frames(raj, size);
    float ox = 0.0f, oz = 0.0f;
    double a = ((double)prop->prop_pan + 0.5) * 6.2831855;

    if (frames == 0 || !raj_interact_offset(raj, frames, &ox, &oz))
        fprintf(stderr, "no int marker found in %s\n", m->vox.name[anim]);
    *x = (float)(cos(a) * ox + sin(a) * oz + prop->prop_x);
    *z = (float)(cos(a) * oz - sin(a) * ox + prop->prop_z);
}

static int stand_done(Session *s, ObjectLogic *L, int snap)
{
    Mega *m = L->mega;

    L->looping = 0;
    m->backwards = 0;
    if (snap) {
        m->x = m->use_x;
        m->z = m->use_z;
    }
    L->anim = anim_slots(s->game->el_dorado)->stand;
    L->anim_step = 0;
    m->use_custom = 0;   /* 0x441750 */
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x428310. Looping: 1 walks to the place, 2 is there and turns to
 * face the prop, 3 and 4 play the animation; on the frame where the hand
 * meets the prop, the prop's "trigger" script runs. */
int animate_interact(Session *s, const char *name, int custom, int snap, int only_go)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;
    const ObjectLogic *prop;
    const AnimSlots *slots = anim_slots(s->game->el_dorado);
    uint32_t anim, frames, k, size = 0;
    const uint8_t *raj;
    double d;

    if (m == NULL || m->interact_target >= s->count)
        return SCRIPT_FN_CONTINUE;
    prop = &s->logic[m->interact_target];
    anim = custom ? (uint32_t)slots->custom : (uint32_t)anim_type(s->game->el_dorado, name);
    if (only_go && L->looping == 2) {   /* 0x427f10, 0x427fc0 */
        L->pan = prop->prop_pan;
        return stand_done(s, L, 1);
    }
    if (L->looping == 0) {
        double dx, dz, px, pz, tx, tz;

        if (custom)
            vox_init_custom(&m->vox, name, m->custom, m->use_custom);
        if (!vox_has(&m->vox, anim) || anim_frames(m, anim) == 0) {
            fprintf(stderr, "%s: Core_prop_interact - no animation %s\n", who(s), name);
            return SCRIPT_FN_CONTINUE;   /* the original waits for ever */
        }
        L->looping = 1;
        interact_place(s, m, anim, &m->use_x, &m->use_z);
        dx = m->use_x - m->x;
        dz = m->use_z - m->z;
        if (dx * dx + dz * dz < 1225.0) {
            m->x = m->use_x;
            m->z = m->use_z;
            L->looping = 2;
            return SCRIPT_FN_REPEAT;
        }
        /* Too close to the prop: back off. */
        px = prop->prop_x - m->x;
        pz = prop->prop_z - m->z;
        tx = m->use_x - prop->prop_x;
        tz = m->use_z - prop->prop_z;
        if (tx * tx + tz * tz > px * px + pz * pz)
            m->backwards = 1;
        if (!route_approach(s, m->use_x, m->use_z, m->backwards)) {
            L->looping = 2;
            return SCRIPT_FN_REPEAT;
        }
    }
    switch (L->looping) {
    case 1:
        if (route_follow(s))
            L->looping = 2;
        return SCRIPT_FN_REPEAT;
    case 2:
        d = (double)prop->prop_pan - L->pan;
        if (d > 0.5)
            d -= 1.0;
        else if (d < -0.5)
            d += 1.0;
        m->turn_up = d >= 0.0;
        m->turn_left = (float)fabs(d);
        m->route_pan = prop->prop_pan;
        L->draw_pan = L->pan;
        L->turning = 1;
        L->looping = 3;
        return SCRIPT_FN_REPEAT;
    case 3:
        L->anim = (int32_t)anim;
        L->anim_step = 0;
        L->looping = 4;
        return SCRIPT_FN_REPEAT;
    }
    frames = anim_frames(m, (uint32_t)L->anim);
    if (frames == 0 || m->anim_speed + L->anim_step >= frames - 1)
        return stand_done(s, L, snap);
    motion_easy_frame(s, s->cur_id, (uint32_t)L->anim, m->anim_speed);
    raj = vox_raj(&m->vox, (uint32_t)L->anim, &size);
    for (k = 0; k < m->anim_speed && L->anim_step + k < frames; k++)
        if (raj_marker_count(raj, L->anim_step + k) > 1 &&
            raj_marker(raj, L->anim_step + k, 1).type == RAJ_MARKER_INT) {
            int32_t r;

            if (!session_call_socket(s, m->interact_target, "trigger", &r))
                fprintf(stderr, "%s: interact marker, but the object has no trigger script\n", who(s));
            break;
        }
    return SCRIPT_FN_REPEAT;
}
