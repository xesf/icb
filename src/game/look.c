/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * look.c
 *
 * Turned bones. See look.h and docs/engine/look.md.
 */
#include "look.h"

#include "player.h"
#include "session.h"
#include "vox.h"
#include "../core/hash.h"
#include "../core/random.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BONE_TORSO  1    /* turns the whole upper body */
#define BONE_LOOK   23   /* In Cold Blood's player looks with this one */

/* ICB 0x4a5130, ED 0x49a188: z, y, x of each direction. The tables of
 * both games are the same. */
static const int16_t directions[LOOK_DIRECTIONS][3] = {
    { 0, 0, 0 },      { 0, 0, -196 }, { -384, 0, -196 }, { -384, 0, 0 },  { -384, 0, 196 },
    { 0, 0, 196 },    { 384, 0, 196 }, { 384, 0, 0 },    { 384, 0, -196 },
};

/* ICB 0x4801c0 */
static int16_t approach(int16_t at, int16_t to, int16_t speed)
{
    if (at < to) {
        at = (int16_t)(at + speed);
        return at > to ? to : at;
    }
    if (at > to) {
        at = (int16_t)(at - speed);
        return at < to ? to : at;
    }
    return at;
}

/* ICB 0x480210 */
static void turn_cycle(BoneTurn *t)
{
    int k;

    for (k = 0; k < 3; k++)
        t->at[k] = approach(t->at[k], t->to[k], t->speed);
}

/* ICB 0x40c860 */
static int16_t clamp(int16_t v, int16_t lo, int16_t hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static void turn_to(BoneTurn *t, int x, int y, int z)
{
    t->to[0] = (int16_t)x;
    t->to[1] = (int16_t)y;
    t->to[2] = (int16_t)z;
}

/* The jaw and neck bones named by the header of the pose
 * ("<set>\pose.rap") or of the mesh (ICB +82 and +83, ED +114 and
 * +115); -1 when there is none. The head is the bone after the neck. */
static void pose_bones(const Mega *m, int mesh, int *jaw, int *head)
{
    int ed = m->vox.ed, at = ed ? 114 : 82;
    char name[48];
    uint32_t size = 0;
    const uint8_t *rap;

    snprintf(name, sizeof(name), "%s\\pose.rap", vox_set_name(ed, m->vox.set));
    rap = vox_file(&m->vox, mesh ? m->mesh : name, &size);
    *jaw = *head = -1;
    if (rap == NULL || size < (uint32_t)at + 2)
        return;
    *jaw = (int8_t)rap[at];
    *head = (int8_t)rap[at + 1];
    if (*head != -1)
        (*head)++;
}

/* ICB 0x40ca70: while a line is spoken, now and then the head moves a
 * little and the jaw opens somewhere else. */
static void speak(Mega *m)
{
    int jaw, head;

    pose_bones(m, 0, &jaw, &head);
    m->neck.speed = 8;
    m->jaw.speed = 32;
    m->jaw.bone = (int16_t)jaw;
    m->neck.bone = (int16_t)head;
    if (msvc_rand() % 100 < 16) {
        m->neck.to[0] = (int16_t)(msvc_rand() % 192 - 96);
        m->neck.to[2] = (int16_t)(msvc_rand() % 192 - 96);
        m->neck.to[1] = (int16_t)(msvc_rand() % 192 - 96);
    }
    if (msvc_rand() % 100 < 40)
        turn_to(&m->jaw, msvc_rand() % 256, 0, 0);
}

/* ED 0x49a0e0, by mood: how the head is held (x, y, z) and, while
 * speaking, how often (percent) and how far it moves; the jaw's rest
 * and the eyebrows. */
static const struct { int16_t head[3], often, reach, jaw, brows; } moods[6] = {
    { { 0, 0, 0 }, 16, 96, 0, 0 },         /* neutral */
    { { -64, 0, 0 }, 24, 128, 0, 256 },    /* happy */
    { { 64, 0, 0 }, 8, 64, 0, -256 },      /* sad */
    { { 64, 0, 0 }, 8, 96, 0, -256 },      /* upset */
    { { 32, 64, 0 }, 16, 96, 0, -256 },    /* puzzled */
    { { 64, 0, 0 }, 24, 128, 0, 128 },     /* angry */
};

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* The bone of the mesh with this name: after the bones, schema 11 has
 * the hash of each one's name. -1 if none. */
static int bone_named(const Mega *m, const char *name)
{
    uint32_t size = 0, at, i, bones, hash = hash_string(name);
    const uint8_t *rap = vox_file(&m->vox, m->mesh, &size);

    if (rap == NULL || size < 200)
        return -1;
    bones = (uint32_t)rap[112] | (uint32_t)rap[113] << 8;
    at = rd32(rap + 196);
    if (at > size || bones > (size - at) / 12)
        return -1;
    for (i = 0; i < bones; i++)
        if (rd32(rap + at + 8 * bones + 4 * i) == hash)
            return (int)i;
    return -1;
}

/* ED 0x40bda0: the face, every cycle: the mood holds the head and the
 * eyebrows; while speaking the head moves about there and the jaw
 * opens. The original gives y the third number and z the second when it
 * speaks; kept. */
static void face(Mega *m, int speaking)
{
    int mood = m->mood >= 0 && m->mood < 6 ? m->mood : 0, jaw, head, reach = moods[mood].reach;
    const int16_t *hold = moods[mood].head;

    pose_bones(m, 1, &jaw, &head);
    m->jaw.bone = (int16_t)jaw;
    m->neck.bone = (int16_t)head;
    m->brow_r.bone = (int16_t)bone_named(m, "R_eyebrow");
    m->brow_l.bone = (int16_t)bone_named(m, "L_eyebrow");
    m->brow_r.speed = m->brow_l.speed = 256;
    m->neck.speed = 8;
    m->jaw.speed = 32;
    turn_to(&m->brow_r, moods[mood].brows, 0, 0);
    turn_to(&m->brow_l, moods[mood].brows, 0, 0);
    if (!speaking) {
        turn_to(&m->neck, hold[0], hold[1], hold[2]);
        turn_to(&m->jaw, moods[mood].jaw, 0, 0);
        return;
    }
    m->jaw.to[1] = m->jaw.to[2] = 0;
    if (msvc_rand() % 100 < moods[mood].often) {
        m->neck.to[0] = (int16_t)(hold[0] + msvc_rand() % (2 * reach) - reach);
        m->neck.to[2] = (int16_t)(hold[1] + msvc_rand() % (2 * reach) - reach);
        m->neck.to[1] = (int16_t)(hold[2] + msvc_rand() % (2 * reach) - reach);
    }
    if (msvc_rand() % 100 < 40)
        m->jaw.to[0] = (int16_t)(msvc_rand() % 256 - 128);
}

static int crouched(const Mega *m)
{
    return m->vox.ed ? m->weapon == 1 : m->weapon == 2 || m->weapon == 3;
}

/* From the player's eyes to its target: x up or down and z to a side,
 * 4096 a turn, at most a quarter turn. */
static void aim(const Session *s, const ObjectLogic *me, const ObjectLogic *it, int16_t *x, int16_t *z)
{
    const Mega *m = me->mega;
    int ed = s->game->el_dorado;
    float eyes = crouched(m) ? 65.0f : 180.0f, dx, dy, dz, pan = me->turning ? me->draw_pan : me->pan;

    if (it->image_type == 1 && it->mega != NULL) {
        const Mega *im = it->mega;
        const ScriptObject *obj = &s->obj[it - s->logic];
        int32_t var = object_var_find(obj, "state");
        double y = im->y;

        /* Its head, unless its "state" says it is down. */
        if (!ed && it->custom_kind == 4)
            y += 40.0;
        else if (var < 0 || object_var_get(obj, var) == 0) {
            if (ed)
                y += crouched(im) ? im->height / 3 : im->height;
            else
                y += crouched(im) ? 55.0 : 170.0;
        }
        dx = m->x - im->x;
        dy = (float)((double)(eyes + m->y) - y);
        dz = m->z - im->z;
    } else {
        /* A prop: its height is not looked at, only the one set. */
        dx = m->x - it->prop_x;
        dy = eyes - (float)(it->look_height != -1 ? it->look_height : 170);
        dz = m->z - it->prop_z;
    }
    *z = (int16_t)(int32_t)((direction_of(-dz, -dx) - pan) * 4096.0);
    *x = (int16_t)(int32_t)(direction_of((float)sqrt((double)dx * dx + (double)dz * dz), dy) * 4096.0);
    while (*z > 2048)
        *z = (int16_t)(*z - 4096);
    while (*z < -2048)
        *z = (int16_t)(*z + 4096);
}

/* ED 0x40c0f0: the player looks where a script says, else at the target
 * it could interact with. */
static void player_look_ed(Session *s, const ObjectLogic *L, Mega *m)
{
    BoneTurn *t = &m->look;
    int asked, jaw, head;

    memcpy(t->to, m->look_wish, sizeof(t->to));
    asked = t->to[0] || t->to[1] || t->to[2];
    if (!asked) {
        if (!s->player.has_target || L->anim == anim_slots(1)->kept || L->anim == anim_slots(1)->custom)
            return;
        aim(s, L, &s->logic[s->player.target], &t->to[0], &t->to[2]);
        t->to[2] = clamp(t->to[2], -512, 512);
        t->to[0] = clamp(t->to[0], -256, 256);
        t->to[0] = (int16_t)(t->to[0] - abs(t->to[2]) / 3);
    }
    pose_bones(m, 1, &jaw, &head);
    t->bone = (int16_t)head;
    t->speed = 128;
}

/* ICB 0x40cd20: as El Dorado's, but with the gun out the player turns
 * its torso to aim. It changes from one to the other (Player.look,
 * 0x4cc474) only once the turn before has come back to 0. */
static void player_look(Session *s, const ObjectLogic *L, Mega *m)
{
    BoneTurn *t = &m->look;
    Player *p = &s->player;
    int armed = m->weapon == 1 || m->weapon == 3;

    memcpy(t->to, m->look_wish, sizeof(t->to));
    if (t->to[0] || t->to[1] || t->to[2]) {
        p->look = PLAYER_LOOK_NONE;
        t->bone = BONE_LOOK;
        t->speed = 128;
    }
    if (t->to[0])
        return;
    if (t->to[1] || t->to[2] || !p->has_target || L->anim == anim_slots(0)->kept || L->anim == anim_slots(0)->custom) {
        if (t->at[2] == 0 && p->look == PLAYER_LOOK_AIM) {
            p->look = PLAYER_LOOK_NONE;
            t->bone = BONE_LOOK;
            t->speed = 128;
        }
        return;
    }
    aim(s, L, &s->logic[p->target], &t->to[0], &t->to[2]);
    t->to[2] = clamp(t->to[2], -1024, 1024);
    if (p->look == PLAYER_LOOK_NONE && t->at[2] == 0 && t->at[0] == 0)
        p->look = armed ? PLAYER_LOOK_AIM : PLAYER_LOOK_HEAD;
    if (p->look == (armed ? PLAYER_LOOK_HEAD : PLAYER_LOOK_AIM))
        p->look = PLAYER_LOOK_NONE;
    if (p->look == PLAYER_LOOK_HEAD) {
        t->to[2] = clamp(t->to[2], -512, 384);
        t->to[0] = clamp(t->to[0], -256, 256);
        t->to[0] = (int16_t)(t->to[0] - abs(t->to[2]) / 3);
        t->speed = 128;
        t->bone = BONE_LOOK;
    } else if (p->look == PLAYER_LOOK_AIM) {
        t->to[0] = clamp(t->to[0], -256, 256);
        t->to[1] = (int16_t)(t->to[0] * t->to[2] / 1024);
        t->speed = 256;
        t->bone = BONE_TORSO;
    } else {
        turn_to(t, 0, 0, 0);
        t->speed = 256;
    }
}

/* ICB 0x40cba0: the player's torso is thrown forward or back, by where
 * the shot came from, and to a random side. */
static void recoil(Session *s)
{
    const ObjectLogic *L = &s->logic[s->player_id], *it;
    BoneTurn *t = &s->recoil;
    float pan = L->turning ? L->draw_pan : L->pan;
    double dx, dz;
    int32_t angle;
    int16_t side;

    if (s->hit_by < 0 || (uint32_t)s->hit_by >= s->count)
        return;
    it = &s->logic[s->hit_by];
    dx = (it->mega ? (double)it->mega->x : (double)it->prop_x) - (double)L->mega->x;
    dz = (it->mega ? (double)it->mega->z : (double)it->prop_z) - (double)L->mega->z;
    angle = (int32_t)((direction_of((float)-dz, (float)-dx) - pan) * 4096.0);
    if (angle > 2047)
        angle -= 4096;
    if (angle < -2048)
        angle += 4096;
    side = msvc_rand() % 100 >= 50 ? -32 : 32;
    t->bone = BONE_TORSO;
    t->speed = 128;
    t->at[0] = abs(angle) >= 1024 ? -256 : 256;
    t->at[1] = t->at[2] = side;
    turn_to(t, 0, 0, 0);
}

void look_cycle(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    const Conversation *c = &s->speech.c;
    Mega *m = L->mega;
    int speaking = (int32_t)s->cur_id == c->speaker && c->count > 1 && c->state == SPEECH_LINE;

    if (s->game->el_dorado) {
        face(m, speaking);
        turn_cycle(&m->jaw);
        turn_cycle(&m->neck);
        turn_cycle(&m->brow_r);
        turn_cycle(&m->brow_l);
    } else {
        if (speaking) {
            speak(m);
        } else {
            turn_to(&m->neck, 0, 0, 0);
            turn_to(&m->jaw, 0, 0, 0);
        }
        turn_cycle(&m->jaw);
        turn_cycle(&m->neck);
    }
    turn_cycle(&m->look);
    if ((int32_t)s->cur_id != s->player_id)
        return;
    if (s->game->el_dorado) {
        player_look_ed(s, L, m);
        return;
    }
    turn_cycle(&s->recoil);
    if (s->hit == 3)
        recoil(s);
    if (s->hit)
        s->hit--;
    player_look(s, L, m);
}

static Mega *looker(Session *s, int32_t id)
{
    if (id < 0 || (uint32_t)id >= s->count || s->logic[id].mega == NULL) {
        fprintf(stderr, "fn_set_neck_vector called by non mega %s\n",
                id < 0 || (uint32_t)id >= s->count ? "(no object)" : object_name(&s->obj[id]));
        return NULL;
    }
    return s->logic[id].mega;
}

static int has_neck(Session *s, int32_t id, Mega *m)
{
    int jaw, head;

    if (s->game->el_dorado) {
        pose_bones(m, 0, &jaw, &head);
        m->look.bone = (int16_t)head;
    }
    if (m->look.bone == -1)
        fprintf(stderr, "fn_set_neck_vector called but no fn_set_neck_bone() has been called for object %s\n",
                object_name(&s->obj[id]));
    return m->look.bone != -1;
}

/* In Cold Blood only keeps the wish, which nobody but the player reads
 * (player_look): other characters do not look. El Dorado's do. */
void look_simple(Session *s, int32_t id, int32_t direction)
{
    Mega *m = looker(s, id);

    if (m == NULL)
        return;
    has_neck(s, id, m);
    if (direction < 0 || direction >= LOOK_DIRECTIONS) {
        fprintf(stderr, "%s: no look direction %d\n", object_name(&s->obj[id]), direction);
        return;   /* the original reads past its table */
    }
    m->look_wish[0] = directions[direction][2];
    m->look_wish[1] = directions[direction][1];
    m->look_wish[2] = directions[direction][0];
    m->look.speed = 128;
    if (s->game->el_dorado && id != s->player_id)
        memcpy(m->look.to, m->look_wish, sizeof(m->look.to));
}

void look_vector(Session *s, int32_t id, int32_t x, int32_t y, int32_t z, int32_t speed)
{
    Mega *m = looker(s, id);

    if (m == NULL)
        return;
    /* The original tests the object that runs, not the one that looks. */
    if (!s->game->el_dorado && (int32_t)s->cur_id == s->player_id)
        m->look.bone = BONE_LOOK;
    has_neck(s, id, m);
    m->look_wish[0] = (int16_t)x;
    m->look_wish[1] = (int16_t)y;
    m->look_wish[2] = (int16_t)z;
    m->look.speed = (int16_t)speed;
}
