/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * motion.c
 *
 * Characters playing their animations. See motion.h and
 * docs/engine/animation.md.
 */
#include "motion.h"

#include <math.h>
#include <stdio.h>

#include "raj.h"
#include "session.h"

#define TWO_PI      ((double)6.2831855f)
#define SLIDE_TURN  0.016666668f   /* ICB 0x4ae134: a sixtieth of a turn */
#define PUSH        15.0f          /* ICB 0x4ae138 */

static const char *name_of(const Session *s, uint32_t id)
{
    return object_name(&s->obj[id]);
}

/* The animation's file, checked; NULL (with a warning) if it is not there.
 * The original stops on a missing file. */
static const uint8_t *anim_file(Session *s, uint32_t id, uint32_t anim, uint32_t *frames)
{
    Mega *m = s->logic[id].mega;
    uint32_t size = 0;
    const uint8_t *raj;

    if (m == NULL)
        return NULL;
    vox_has(&m->vox, anim);
    raj = vox_raj(&m->vox, anim, &size);
    *frames = raj_frames(raj, size);
    if (*frames == 0) {
        fprintf(stderr, "engine finds anim [%s] '%s' missing for object [%s]\n",
                (int)anim < anim_slots(m->vox.ed)->count ? anim_name(m->vox.ed, (int)anim) : "custom", m->vox.name[anim < VOX_ANIMS ? anim : 0],
                name_of(s, id));
        return NULL;
    }
    return raj;
}

/* ICB 0x40b680, ED 0x40ab80, called with the height level. */
void motion_prepare_barriers(Session *s, uint32_t id, int player)
{
    Mega *m = s->logic[id].mega;

    barriers_prepare_mega(&s->barriers, &m->route, m->x, floors_height_level(&s->floors, m->y), m->z, player,
                          s->prop_state, name_of(s, id));
}

/* fmod(a, 1) brought into -0.5..0.5 when beyond it. */
static double turn_diff(double a)
{
    a = fmod(a, 1.0);
    if (fabs(a) > 0.5)
        a = a < 0.0 ? a + 1.0 : a - 1.0;
    return a;
}

/* ICB 0x40a2a0, ED 0x4097a0: one barrier against the point (x, z). ignored: 1 when
 * the barrier is too far for the player's line-crossing test. Returns 0
 * when the barrier stops the character. */
static int barrier_test(Session *s, ObjectLogic *L, const BarrierLine *b, float x, float z, float radius,
                        int *ignored)
{
    double dist = (double)b->nz * z + (double)b->nx * x - b->c;
    float fdist = (float)dist;

    *ignored = 1;
    if (fabs(dist) < radius) {
        double along_x = (double)b->nz * x, along_z = (double)b->nx * z, d, e, slide;

        /* Past the ends of the wall. */
        if (along_z - along_x - b->lstart < 0.0 || along_x - along_z - b->lend < 0.0)
            return 1;
        *ignored = 0;
        /* The angle between the character's pan and the wall, folded
         * into -0.25..0.25: head on is blocked. */
        d = turn_diff((double)L->pan - b->pan);
        e = d;
        if (d < -0.25)
            e = d + 0.5;
        if (d > 0.25)
            e -= 0.5;
        if (fabs(e) >= 0.1944444477558136)
            return 0;
        if (s->bump)
            return 0;
        /* Along the wall, in the direction the character was going. */
        slide = d > 0.25 || d < -0.25 ? turn_diff((double)b->pan + 0.5) : b->pan;
        s->bump_pan = (float)slide;
        s->bump = 1;
        if (s->bump_pan > L->pan)
            s->bump_pan = s->bump_pan + SLIDE_TURN;
        else if (s->bump_pan < L->pan)
            s->bump_pan = s->bump_pan - SLIDE_TURN;
        if (fdist > 0.0f)
            s->bump_push = b->pan + 0.25f;
        else if (fdist < 0.0f)
            s->bump_push = b->pan - 0.25f;
        return 1;
    }
    if (fabs(dist) < 100.0)
        *ignored = 0;
    return 1;
}

/* ICB 0x409880, ED 0x408ba0 */
int motion_test(Session *s, uint32_t id, float x, float y, float z, int player)
{
    ObjectLogic *L = &s->logic[id];
    Mega *m = L->mega;
    float radius = 20.0f, nx = 0.0f, nz = 0.0f;
    uint32_t i, n;
    int moved = 0;

    (void)player;   /* the player's checks are not done yet */
    s->bump_pan = 0.0f;
    s->bump = 0;
    s->bump_push = 3.0f;
    n = m->route.count + m->route.anim_count;
    for (i = 0; i < n; i++) {
        BarrierLine b;
        int ignored, r;

        if (!barriers_get_line(&s->barriers, m->route.ids[i], &b))
            continue;
        if (fabs(y - b.bottom) <= 100.0) {
            r = barrier_test(s, L, &b, x, z, radius, &ignored);
            if (r != 1)
                return r;
        }
    }
    /* The stairs' barriers (from fn_register_stairway) are tested here
     * when nothing was met and the player is not on stairs; no session
     * registers any yet. */
    if (s->bump) {
        L->pan = s->bump_pan;
        if (s->bump_push < 2.0f) {
            double a = (double)s->bump_push * TWO_PI;

            moved = 1;
            nx = (float)(sin(a) * PUSH + m->x);
            nz = (float)(cos(a) * PUSH + m->z);
        }
    }
    if (moved) {
        m->x = nx;
        m->z = nz;
    }
    if (s->bump)
        return MOTION_BUMPED;
    return MOTION_OK;
}

/* ICB 0x433dd0, ED 0x43cbc0 */
int motion_frame(Session *s, uint32_t id, uint32_t anim, int player, uint32_t step)
{
    ObjectLogic *L = &s->logic[id];
    Mega *m = L->mega;
    uint32_t frames, next;
    const uint8_t *raj = anim_file(s, id, anim, &frames);
    int32_t cx, cz, tx, tz;
    float dx, dz, nx, nz;
    double a, c, sn;
    int r;

    if (raj == NULL)
        return MOTION_BLOCKED;
    if (L->anim_step + step >= frames)
        fprintf(stderr, "[%s] Core_advance finds [%s] frame %u of %u\n", name_of(s, id), m->vox.name[anim],
                L->anim_step, frames);
    next = L->anim_step + step;
    if (next >= frames || L->anim_step >= frames) {
        /* The original exits here: "Illegal frame". */
        fprintf(stderr, "[%s] illegal frame %u of %u\n", name_of(s, id), next, frames);
        return MOTION_BLOCKED;
    }
    raj_org_xz(raj, next, &tx, &tz);
    raj_org_xz(raj, L->anim_step, &cx, &cz);
    dx = (float)((double)tx - (double)cx);
    dz = (float)((double)tz - (double)cz);
    a = (double)L->pan * TWO_PI;
    c = cos(a);
    sn = sin(a);
    /* x uses the sine and cosine rounded to floats, z does not. */
    nz = (float)(c * dz - sn * dx + m->z);
    nx = (float)((double)(float)sn * dz + (double)(float)c * dx + m->x);
    r = motion_test(s, id, nx, m->y, nz, player);
    L->anim_step += step;
    if (r == MOTION_OK) {
        m->x = nx;
        m->z = nz;
        motion_prepare_barriers(s, id, player);
    }
    return r;
}

/* ICB 0x433ce0, ED 0x43cad0 */
int motion_frame_retry(Session *s, uint32_t id, uint32_t anim, int player, uint32_t step)
{
    ObjectLogic *L = &s->logic[id];
    uint32_t saved = L->anim_step;
    int r = motion_frame(s, id, anim, player, step);

    if (r == MOTION_BLOCKED)
        return 0;
    if (r == MOTION_OK || r == MOTION_STAIRS)
        return 1;
    L->anim_step = saved;
    r = motion_frame(s, id, anim, player, step);
    return r == MOTION_OK || r == MOTION_STAIRS;
}

/* ICB 0x434230 */
int motion_reverse(Session *s, uint32_t id, uint32_t anim, int player, uint32_t step)
{
    ObjectLogic *L = &s->logic[id];
    Mega *m = L->mega;
    uint32_t frames, back;
    const uint8_t *raj = anim_file(s, id, anim, &frames);
    int32_t cx, cz, tx, tz;
    float dx, dz, nx, nz;
    double a, c, sn;
    int r;

    if (raj == NULL || frames < 2)
        return MOTION_BLOCKED;
    if (L->anim_step) {
        back = L->anim_step >= step ? L->anim_step - step : 0;
    } else {
        back = frames - 2;
        L->anim_step = frames - 1;
    }
    if (back >= frames || L->anim_step >= frames) {
        fprintf(stderr, "[%s] Core_reverse finds illegal frame %u %u of %u\n", name_of(s, id), back, L->anim_step,
                frames);
        return MOTION_BLOCKED;
    }
    raj_org_xz(raj, back, &tx, &tz);
    raj_org_xz(raj, L->anim_step, &cx, &cz);
    dx = (float)((double)tx - (double)cx);
    dz = (float)((double)tz - (double)cz);
    a = (double)L->pan * TWO_PI;
    c = cos(a);
    sn = sin(a);
    nz = (float)(c * dz - sn * dx + m->z);
    nx = (float)((double)(float)sn * dz + (double)(float)c * dx + m->x);
    r = motion_test(s, id, nx, m->y, nz, player);
    L->anim_step = back;
    if (r == MOTION_OK) {
        m->x = nx;
        m->z = nz;
        motion_prepare_barriers(s, id, player);
    }
    return r;
}

/* ICB 0x434160 */
int motion_reverse_retry(Session *s, uint32_t id, uint32_t anim, int player, uint32_t step)
{
    int r = motion_reverse(s, id, anim, player, step);

    if (r == MOTION_BLOCKED)
        return 0;
    if (r == MOTION_OK || r == MOTION_STAIRS)
        return 1;
    /* Unlike motion_frame_retry, the frame is not put back first. */
    r = motion_reverse(s, id, anim, player, step);
    return r == MOTION_OK || r == MOTION_STAIRS;
}

/* ICB 0x4339c0 */
void motion_easy_frame(Session *s, uint32_t id, uint32_t anim, uint32_t step)
{
    ObjectLogic *L = &s->logic[id];
    Mega *m = L->mega;
    uint32_t frames, next;
    const uint8_t *raj = anim_file(s, id, anim, &frames);
    int32_t cx, cz, tx, tz;
    double a, c, sn, dx, dz;

    if (raj == NULL)
        return;
    next = L->anim_step + step;
    if (next >= frames)
        fprintf(stderr, "[%s] Easy_frame_and_motion finds [%s] frame %u of %u\n", name_of(s, id),
                m->vox.name[anim], L->anim_step, frames);
    if (next >= frames || L->anim_step >= frames)
        return;   /* the original exits: "Illegal frame" */
    raj_org_xz(raj, next, &tx, &tz);
    raj_org_xz(raj, L->anim_step, &cx, &cz);
    dx = (float)((double)tx - (double)cx);
    dz = (float)((double)tz - (double)cz);
    a = (double)L->pan * TWO_PI;
    c = cos(a);
    sn = sin(a);
    L->anim_step += step;
    /* Here z uses the rounded sine and cosine, x does not. */
    m->x = (float)(sn * dz + c * dx + m->x);
    m->z = (float)((double)(float)c * dz - (double)(float)sn * dx + m->z);
}

/* ICB 0x433580 */
void motion_easy_frame_pan(Session *s, uint32_t id, uint32_t anim)
{
    ObjectLogic *L = &s->logic[id];
    Mega *m = L->mega;
    uint32_t frames, next;
    const uint8_t *raj = anim_file(s, id, anim, &frames);
    int32_t cx, cz, tx, tz;
    double a, c, sn, dx, dz;

    if (raj == NULL || frames < 2)
        return;
    next = L->anim_step + 1;
    if (next >= frames)
        fprintf(stderr, "[%s] Easy_frame_and_motion finds [%s] frame %u of %u\n", name_of(s, id),
                m->vox.name[anim], L->anim_step, frames);
    if (next >= frames || L->anim_step >= frames)
        return;
    /* The pan follows the marker's, unwrapped. */
    L->pan = (float)((double)(2 * raj_marker(raj, next, 0).pan) * (1.0 / 4096.0) -
                     (double)(2 * raj_marker(raj, L->anim_step, 0).pan) * (1.0 / 4096.0) + L->pan);
    raj_org_xz(raj, next, &tx, &tz);
    raj_org_xz(raj, L->anim_step, &cx, &cz);
    dx = (double)tx - (double)cx;
    dz = (double)tz - (double)cz;
    L->anim_step = (L->anim_step + 1) % (frames - 1);
    L->anim_pan = raj_org_pan(raj, L->anim_step);
    /* The step is turned by the pan less the frame's own. */
    a = ((double)L->pan - L->anim_pan) * TWO_PI;
    c = cos(a);
    sn = sin(a);
    m->x = (float)((double)(float)sn * (float)dz + c * (float)dx + m->x);
    m->z = (float)(c * (float)dz - sn * (float)dx + m->z);
    if (L->pan >= 0.5f)
        L->pan -= 1.0f;
    else if (L->pan <= -0.5f)
        L->pan += 1.0f;
}

/* ICB 0x434e20 */
int motion_frame_or_next(Session *s, uint32_t id)
{
    ObjectLogic *L = &s->logic[id];
    Mega *m = L->mega;
    uint32_t frames;

    if (anim_file(s, id, (uint32_t)L->anim, &frames) == NULL)
        return 1;
    if (L->anim_step + 1 == frames - 1) {
        if (m->next_anim == anim_slots(m->vox.ed)->none)
            return 1;
        L->anim_step = 0;
        L->anim = m->next_anim;
        m->next_anim = anim_slots(m->vox.ed)->none;
        return 0;
    }
    motion_frame_retry(s, id, (uint32_t)L->anim, 0, 1);
    return 0;
}

/* ICB 0x4340f0 */
uint32_t motion_wrap_frame(Session *s, uint32_t id)
{
    ObjectLogic *L = &s->logic[id];
    uint32_t frames, loops;

    if (anim_file(s, id, (uint32_t)L->anim, &frames) == NULL || frames < 2)
        return 0;
    loops = L->anim_step / (frames - 1);
    L->anim_step %= frames - 1;
    return loops;
}

/* ICB 0x434990, ED 0x43d8d0 */
int motion_face(Session *s, uint32_t id, float x, float z)
{
    ObjectLogic *L = &s->logic[id];
    Mega *m = L->mega;
    float to = (float)direction_of(z - m->z, x - m->x);
    double d;

    m->face_pan = to;
    d = (double)to - L->pan;
    /* Close enough: the torso turns the rest of the way. */
    if (fabs(d) <= 0.1) {
        m->look.bone = 1;
        m->look.speed = 128;
        m->look.to[2] = (int16_t)(int32_t)(d * 4096.0);
        return 0;
    }
    m->look.to[2] = 0;
    if (d > 0.5)
        d -= 1.0;
    else if (d < -0.5)
        d += 1.0;
    m->turn_up = d >= 0.0;
    m->turn_left = (float)fabs(d);
    m->turn_to = to;
    L->anim_step = 0;
    return 1;
}

/* ICB 0x4345d0, ED 0x43d480 */
void motion_turn(Session *s, uint32_t id, uint32_t anim, int32_t dir)
{
    ObjectLogic *L = &s->logic[id];
    Mega *m = L->mega;
    uint32_t frames, from, to;
    const uint8_t *raj;
    double dp;

    L->anim = (int32_t)anim;
    raj = anim_file(s, id, anim, &frames);
    if (raj == NULL || frames < 2) {
        /* Without the file, finish the turn at once. */
        L->pan = m->turn_to;
        m->turn_left = 0.0f;
        return;
    }
    L->anim_step %= frames - 1;
    if (m->turn_up) {
        /* The pan goes up: the animation runs backwards. */
        if (L->anim_step) {
            to = from = L->anim_step - 1;
        } else {
            to = from = frames - 2;
            L->anim_step = frames - 1;
        }
    } else {
        from = L->anim_step + 1;
        to = from % (frames - 1);
    }
    dp = ((double)(2 * raj_marker(raj, from, 0).pan) * (1.0 / 4096.0) -
          (double)(2 * raj_marker(raj, L->anim_step, 0).pan) * (1.0 / 4096.0)) *
         dir;
    if (dp >= 0.5)
        dp -= 1.0;
    else if (dp <= -0.5)
        dp += 1.0;
    if (fabs(dp) <= m->turn_left) {
        L->pan = (float)(dp + L->pan);
        m->turn_left = (float)(m->turn_left - fabs(dp));
    } else {
        L->pan = m->turn_to;
        m->turn_left = 0.0f;
    }
    L->anim_step = to;
    L->anim_pan = raj_org_pan(raj, to);
    if (L->pan >= 0.5f)
        L->pan -= 1.0f;
    else if (L->pan <= -0.5f)
        L->pan += 1.0f;
}
