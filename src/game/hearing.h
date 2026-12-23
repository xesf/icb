/* hearing.h - which characters hear which sounds
 *
 * Copyright (C) 2026 xesf
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A character listens for up to 10 sound names ("gunshot", "open", ...).
 * When an object makes a sound loud enough where the character stands,
 * the character has heard it: fn_sound_heard_this tells its script, and
 * its logic re-runs its context, as for an event. The original keeps
 * this in a global at ICB 0x8bd060 (ED 0x59ca00); see
 * docs/engine/hearing.md.
 */
#ifndef ICB_GAME_HEARING_H
#define ICB_GAME_HEARING_H

#include <stdint.h>

#define HEARING_MAX        24   /* hearers: 24, El Dorado 16 */
#define HEARING_LISTEN_MAX 10   /* sound names per hearer */
#define HEARING_RECENT     24   /* sounds remembered with their place */
#define HEARING_LINK_MAX   11   /* floor pairs: 10, El Dorado 11 */
#define HEARING_NOBODY     0xFFFFFF   /* "no object": always heard at full volume */

/* One hearer, 52 bytes in the original. */
typedef struct {
    int32_t  id;                          /* +0 */
    uint32_t listen[HEARING_LISTEN_MAX];  /* +4: hashes of the names, 0 free */
    uint32_t heard;                       /* +44: hash of the sound heard */
    uint8_t  has_heard;                   /* +48 */
    uint8_t  threshold;                   /* +49: least volume it hears */
    uint8_t  suspended;                   /* +50 */
} Hearer;

typedef struct {
    uint32_t count;                 /* +0 */
    int32_t  subtitle_time;         /* +4: cycles the last sound's subtitle stays */
    const char *subtitle;           /* +8: a text of the Hud, or NULL */
    Hearer   hearer[HEARING_MAX];   /* +12 */
    /* +1260: the last sounds made, with where; scripts can walk to them. */
    struct {
        uint32_t name;
        int32_t  x, z;
        uint32_t age;               /* cycles since; -1 (unsigned) never */
    } recent[HEARING_RECENT];
    int32_t  link[HEARING_LINK_MAX][2];   /* +1644: floors that hear each other */
    uint32_t link_count;            /* +1724 */
    /* ours: the game's limits */
    uint32_t max_hearers, max_links;
} Hearing;

struct Session;

void hearing_reset(Hearing *h, int el_dorado);
void hearing_cycle(Hearing *h);
int  hearing_listen(Hearing *h, int32_t id, const char *name);
void hearing_unlisten(Hearing *h, int32_t id, const char *name);
void hearing_set_sensitivity(Hearing *h, int32_t id, uint32_t level);
int  hearing_heard_something(const Hearing *h, int32_t id);
int  hearing_heard_this(Hearing *h, int32_t id, const char *name);
void hearing_clear_heard(Hearing *h, int32_t id);
void hearing_suspend(Hearing *h, int32_t id, int flag);
void hearing_link_floors(struct Session *s, const char *a, const char *b);
int  hearing_last_place(const Hearing *h, const char *name, int32_t *x, int32_t *z);
void hearing_object_sound(struct Session *s, int32_t id, uint32_t sfx_hash, const char *sfx, const char *name);
/* How loud a sound is to someone in its area; 0 to anyone else. */
int  hearing_volume(const struct Session *s, int32_t id, int32_t x, int32_t y, int32_t z, const uint8_t *sfx);
const uint8_t *hearing_find_sfx(const struct Session *s, uint32_t hash);

#endif
