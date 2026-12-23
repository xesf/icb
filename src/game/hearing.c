/* hearing.c - which characters hear which sounds
 *
 * Copyright (C) 2026 xesf
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * From the original's sound logic (ICB 0x4715a0..0x471f20, the same in
 * El Dorado at ED 0x46af70..). See docs/engine/hearing.md.
 */
#include "hearing.h"

#include <string.h>

#include "../core/hash.h"
#include "session.h"

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* The volumes are those of the original: 32-bit signed integers that wrap. */
static int32_t mul32(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a * (uint32_t)b);
}

/* ICB 0x4715a0: no hearers, no sounds made, no floor links. Called when a
 * session starts (ICB 0x469e20). */
void hearing_reset(Hearing *h, int el_dorado)
{
    uint32_t i;

    h->count = 0;
    h->subtitle_time = 0;
    h->subtitle = NULL;
    h->link_count = 0;
    for (i = 0; i < HEARING_RECENT; i++) {
        h->recent[i].name = 0;
        h->recent[i].age = 0xFFFFFFFFu;
    }
    h->max_hearers = el_dorado ? 16 : 24;
    h->max_links = el_dorado ? 11 : 10;
}

/* ICB 0x4716a0, every cycle after the line of sight: the sounds age. The
 * never-made ones wrap from -1 to 0 on the first cycle and age with the
 * rest. */
void hearing_cycle(Hearing *h)
{
    uint32_t i;

    if (h->subtitle_time >= 1)
        h->subtitle_time--;
    for (i = 0; i < HEARING_RECENT; i++)
        h->recent[i].age++;
}

/* ICB 0x471ae0: the hearer of an object, or count. */
static uint32_t find(const Hearing *h, int32_t id)
{
    uint32_t i;

    for (i = 0; i < h->count; i++)
        if (h->hearer[i].id == id)
            break;
    return i;
}

/* ICB 0x471f00: sensitivity 0 hears only the loudest sounds (126), 9 any
 * (0). Byte arithmetic, as the original. */
static void set_threshold(Hearer *r, uint32_t level)
{
    r->threshold = (uint8_t)(126 - 14 * (uint8_t)level);
}

/* ICB 0x471de0: a new hearer listens for nothing, at sensitivity 5. */
static void create(Hearer *r, int32_t id)
{
    memset(r, 0, sizeof(*r));
    r->id = id;
    set_threshold(r, 5);
}

/* Find or add a hearer. The original adds past its table when full. */
static Hearer *find_or_add(Hearing *h, int32_t id)
{
    uint32_t i = find(h, id);

    if (i == h->count) {
        if (h->count >= h->max_hearers)
            return NULL;
        create(&h->hearer[h->count++], id);
    }
    return &h->hearer[i];
}

/* ICB 0x4716d0, fn_sound_new_entry: listen for a sound name too. 0 if
 * the hearer already has 10. */
int hearing_listen(Hearing *h, int32_t id, const char *name)
{
    Hearer *r = find_or_add(h, id);
    uint32_t hash = hash_string(name), i;

    if (r == NULL)
        return 0;
    for (i = 0; i < HEARING_LISTEN_MAX; i++)
        if (r->listen[i] == hash)
            return 1;
    for (i = 0; i < HEARING_LISTEN_MAX; i++)
        if (r->listen[i] == 0) {
            r->listen[i] = hash;
            return 1;
        }
    return 0;
}

/* ICB 0x471730, fn_sound_remove_entry. The original stops with an error
 * if the object is no hearer. */
void hearing_unlisten(Hearing *h, int32_t id, const char *name)
{
    uint32_t i = find(h, id), k, hash = hash_string(name);

    if (i == h->count)
        return;
    for (k = 0; k < HEARING_LISTEN_MAX; k++)
        if (h->hearer[i].listen[k] == hash) {
            h->hearer[i].listen[k] = 0;
            return;
        }
}

/* ICB 0x471770, fn_sound_set_hearing_sensitivity(0..9). */
void hearing_set_sensitivity(Hearing *h, int32_t id, uint32_t level)
{
    Hearer *r = find_or_add(h, id);

    if (r)
        set_threshold(r, level);
}

/* ICB 0x4717e0 (fn_sound_heard_something) and 0x471a20 (the cycle's
 * check): has it heard anything it listens for? */
int hearing_heard_something(const Hearing *h, int32_t id)
{
    uint32_t i = find(h, id);

    return i < h->count ? h->hearer[i].has_heard : 0;
}

/* ICB 0x471810 -> 0x471e20, fn_sound_heard_this(name). Asking forgets
 * what was heard, even when it was another sound. */
int hearing_heard_this(Hearing *h, int32_t id, const char *name)
{
    uint32_t i = find(h, id);
    Hearer *r;
    uint8_t had;

    if (i >= h->count)
        return 0;
    r = &h->hearer[i];
    had = r->has_heard;
    r->has_heard = 0;
    if (!had || hash_string(name) != r->heard)
        return 0;
    r->heard = 0;
    return 1;
}

/* ICB 0x471680: forget what was heard (fn_clear_all_events, and when a
 * character wakes). */
void hearing_clear_heard(Hearing *h, int32_t id)
{
    uint32_t i = find(h, id);

    if (i < h->count)
        h->hearer[i].has_heard = 0;
}

/* ICB 0x471650: fn_sound_suspend, fn_sound_unsuspend and fn_(un)suspend_events. */
void hearing_suspend(Hearing *h, int32_t id, int flag)
{
    uint32_t i = find(h, id);

    if (i < h->count) {
        h->hearer[i].suspended = (uint8_t)flag;
        h->hearer[i].has_heard = 0;
    }
}

/* ICB 0x471a60, fn_sound_link_floors(a, b): sounds on one floor reach a
 * character on the other at full volume. Unknown floors are ignored. */
void hearing_link_floors(Session *s, const char *a, const char *b)
{
    Hearing *h = &s->game->hearing;
    int32_t fa, fb;

    if (h->link_count == h->max_links)
        return;
    fa = linked_find_hash(&s->floors.file, hash_string(a));
    fb = linked_find_hash(&s->floors.file, hash_string(b));
    if (fa != -1 && fb != -1) {
        h->link[h->link_count][0] = fa;
        h->link[h->link_count][1] = fb;
        h->link_count++;
    }
}

/* ICB 0x4719a0 and 0x4719e0: where the sound was last made. 0 if it was
 * not (the original returns 1000000 for both). */
int hearing_last_place(const Hearing *h, const char *name, int32_t *x, int32_t *z)
{
    uint32_t hash = hash_string(name), i;

    for (i = 0; i < HEARING_RECENT; i++)
        if (h->recent[i].name == hash) {
            *x = h->recent[i].x;
            *z = h->recent[i].z;
            return 1;
        }
    return 0;
}

/* ICB 0x471d80: did a script link these floors, either way round? */
static int floors_linked(const Hearing *h, int32_t a, int32_t b)
{
    uint32_t i;

    for (i = 0; i < h->link_count; i++)
        if ((h->link[i][0] == a && h->link[i][1] == b) || (h->link[i][1] == a && h->link[i][0] == b))
            return 1;
    return 0;
}

/* ICB 0x471c70: is the point (x, y, z) where the hearer can hear it well?
 * On (or within 40 of) the hearer's floor, or on a floor its camera
 * shows: the same camera, a camera link, or a floor link. */
static int same_area(const Session *s, int32_t id, float x, float y, float z)
{
    const FloorWorld *fw = &s->floors;
    int32_t floor = s->logic[id].floor, cam = cameras_of_floor(&s->cameras, floor), other;
    float level = floors_level_below(fw, y);

    if (floor >= 0 && floors_holds(fw, (uint32_t)floor, x, z, level, 40))
        return 1;
    other = floors_find(fw, x, z, level, 0);
    if (other == -1)
        return 0;
    if (cameras_of_floor(&s->cameras, other) == cam)
        return 1;
    if (floors_linked(&s->game->hearing, other, floor))
        return 1;
    return cam >= 0 && cameras_shows_floor(&s->cameras, cam, other);
}

/* ICB 0x471b00: how loud (0..127) a sound at (x, y, z) is where the hearer
 * stands. Full volume within the sfx's near range (+48), none beyond its
 * far range (+52), between them falling with the square of the distance
 * (the largest of dx, dy, dz). Without an sfx: 1000 and 15000.
 * `across` halves it when the sound is not in the hearer's area; without
 * it, such a sound is not heard at all. */
static int volume(const Session *s, int across, int32_t id, int32_t x, int32_t y, int32_t z, const uint8_t *sfx)
{
    const Mega *m;
    int32_t dx, dy, dz, d, d2, near2, far2, v;

    if (id == HEARING_NOBODY)
        return 127;
    if (!across && !same_area(s, id, (float)x, (float)y, (float)z))
        return 0;
    m = s->logic[id].mega;
    if (m == NULL)
        return 0;   /* the original reads through a null pointer */
    dx = (int32_t)(int64_t)m->x - x;
    dy = (int32_t)(int64_t)m->y - y;
    dz = (int32_t)(int64_t)m->z - z;
    dx = dx < 0 ? -dx : dx;
    dy = dy < 0 ? -dy : dy;
    dz = dz < 0 ? -dz : dz;
    d = dy > dz ? dy : dz;
    if (dx > d)
        d = dx;
    d2 = mul32(d, d);
    if (sfx) {
        int32_t n = (int32_t)rd32(sfx + 48), f = (int32_t)rd32(sfx + 52);

        near2 = mul32(n, n);
        far2 = mul32(f, f);
    } else {
        near2 = 1000000;
        far2 = 225000000;
    }
    if (d2 <= near2)
        v = 127;
    else if (d2 < far2)
        v = mul32(127, (far2 >> 4) - (d2 >> 4)) / ((far2 >> 4) - (near2 >> 4));
    else
        v = 0;
    if (across && !same_area(s, id, (float)x, (float)y, (float)z))
        v /= 2;
    return (uint8_t)v;
}

int hearing_volume(const Session *s, int32_t id, int32_t x, int32_t y, int32_t z, const uint8_t *sfx)
{
    return volume(s, 0, id, x, y, z, sfx);
}

/* ICB 0x471f20: the hearer hears a sound at some volume. It takes it if
 * it listens for the name and the volume reaches its threshold. The
 * character the player is interacting with ignores gunshots. */
static void hear(const Session *s, Hearer *r, uint32_t name, int vol)
{
    uint32_t i;

    if (r->suspended)
        return;
    if (s->player.has_target && s->player.target == r->id && name == hash_string("gunshot"))
        return;
    for (i = 0; i < HEARING_LISTEN_MAX; i++)
        if (r->listen[i] == name)
            break;
    if (i < HEARING_LISTEN_MAX && (uint32_t)vol >= r->threshold) {
        r->heard = name;
        r->has_heard = 1;
    }
}

/* ICB 0x471840: a sound named `name` is made at (x, y, z) by `source`.
 * Remembered (the slot of the same name, else the oldest), then every
 * other hearer may hear it. If the game has a text of that name it is the
 * sound's subtitle, for 12 cycles and 2 more for each space. */
static void sound_made(Session *s, int32_t source, int32_t x, int32_t y, int32_t z, const uint8_t *sfx, uint32_t name)
{
    Hearing *h = &s->game->hearing;
    uint32_t i, slot, oldest = 0;

    for (slot = 0; slot < HEARING_RECENT; slot++)
        if (h->recent[slot].name == name)
            break;
    if (slot == HEARING_RECENT)
        for (i = 0, slot = 0; i < HEARING_RECENT; i++)
            if (h->recent[i].age > oldest) {
                oldest = h->recent[i].age;
                slot = i;
            }
    if (h->subtitle_time == 0 && s->game->hud) {
        const char *c = h->subtitle = hud_text_of(s->game->hud, name);

        for (h->subtitle_time = c ? 12 : 0; c && *c; c++)   /* 0x4747d0 */
            h->subtitle_time += *c == ' ' ? 2 : 0;
    }
    h->recent[slot].age = 0;
    h->recent[slot].x = x;
    h->recent[slot].z = z;
    h->recent[slot].name = name;
    for (i = 0; i < h->count; i++) {
        Hearer *r = &h->hearer[i];
        int vol;

        if (r->id == source || r->id < 0 || (uint32_t)r->id >= s->count)
            continue;
        vol = volume(s, 1, r->id, x, y, z, sfx);
        if (vol)
            hear(s, r, name, vol);
    }
}

/* ICB 0x470190 and 0x4701b0: an sfx by hash, from the mission's list,
 * else the session's. NULL if neither has it (the original goes on with
 * a bad record). */
const uint8_t *hearing_find_sfx(const Session *s, uint32_t hash)
{
    int k;

    for (k = 0; k < 2; k++) {
        int32_t i = linked_find_hash(&s->sfx[k], hash);

        if (i >= 0)
            return linked_item(&s->sfx[k], (uint32_t)i, NULL);
    }
    return NULL;
}

/* ICB 0x4708a0, through 0x4710c0: object `id` starts the sfx (by hash, or
 * if 0 by name) as the sound `name`. The sound is made where the object
 * is, once, when it starts. Playing it is sound.c's part. */
void hearing_object_sound(Session *s, int32_t id, uint32_t sfx_hash, const char *sfx, const char *name)
{
    const ObjectLogic *L;
    float x, y, z;

    if (id < 0 || (uint32_t)id >= s->count)
        return;
    L = &s->logic[id];
    if (L->image_type == 1 && L->mega) {
        x = L->mega->x;
        y = L->mega->y;
        z = L->mega->z;
    } else {
        x = L->prop_x;
        y = L->prop_y;
        z = L->prop_z;
    }
    sound_made(s, id, (int32_t)(int64_t)x, (int32_t)(int64_t)y, (int32_t)(int64_t)z,
               hearing_find_sfx(s, sfx_hash ? sfx_hash : hash_string(sfx)), hash_string(name));
}
