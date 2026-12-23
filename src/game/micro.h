/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Micro sessions: what the mission keeps of a session the player left,
 * restored when the player comes back (ICB mission +488..+77952; the
 * names are from the original's log, micro_session.txt).
 */
#ifndef ICB_GAME_MICRO_H
#define ICB_GAME_MICRO_H

#include <stdint.h>

#define MICRO_SLOTS    5     /* (77952 - 492) / 15492 */
#define MICRO_OBJECTS  116   /* 128 bytes each from +260 of a slot */
#define MICRO_VARS     30
#define MICRO_MEGAS    24    /* x, y, z, pan from +15108 of a slot */

typedef struct {
    char     name[32];       /* +0 (mission +492): the session, or its hashed file name */
    uint32_t objects;        /* +256 */
    struct {
        int32_t  var[MICRO_VARS];  /* the integer variables, in order */
        uint32_t vars;             /* +120 */
        int32_t  status;           /* +124: logic +20 */
    } obj[MICRO_OBJECTS];
    int32_t  coords[MICRO_MEGAS][4];  /* x, y, z, pan * 4096, truncated */
} MicroSession;

typedef struct {
    MicroSession slot[MICRO_SLOTS];
    uint32_t     count;      /* mission +488 */
} MicroSessions;

struct Session;

/* ICB 0x443730: keeps the session's objects' integer variables and
 * status, and its characters' places (or where op 303 saved them), in
 * the slot named `name`, or a new one. */
void micro_save(MicroSessions *ms, const char *name, const struct Session *s);
/* ICB 0x443bc0: before the init scripts, the variables and status. */
void micro_restore_vars(const MicroSessions *ms, const char *name, struct Session *s);
/* ICB 0x443dd0: after them, the status again and the characters'
 * places, except those the scripts place themselves
 * (fn_set_to_exclusive_coords), but chi when she does not follow; from a
 * saved game (all), every one. */
void micro_restore_coords(const MicroSessions *ms, const char *name, struct Session *s, int all);

#endif
