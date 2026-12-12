/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * session.h
 *
 * A game session: one location of a mission, with its objects and their
 * scripts (the engine's _game_session). This part covers how objects are
 * set up and how their scripts run each game cycle. Characters, the
 * camera, routing, sound and drawing are not here yet.
 */
#ifndef ICB_GAME_SESSION_H
#define ICB_GAME_SESSION_H

#include <stdint.h>
#include <stdio.h>

#include "../core/linked.h"
#include "events.h"
#include "../script/globals.h"
#include "../script/object.h"
#include "../script/vm.h"

/* Object status. */
#define OBJ_STATUS_RUNNING 0
#define OBJ_STATUS_HELD    1   /* shut down: skipped by the cycle */

/* Object logic modes. */
#define LOGIC_MODE_SCRIPT 0    /* the object's scripts run */
#define LOGIC_MODE_NONE   1    /* frozen by fn_no_logic: nothing runs */
/* 2..4: a character far from the player waits; 5..7: built-in logic for
 * simple animators, button-operated doors and automatic doors. Not yet
 * reversed. */

/* What the engine keeps per object while it runs (its _logic record; the
 * offsets are those of the original structure). */
typedef struct {
    uint32_t       status;           /* +20 */
    uint32_t       mode;             /* +24 */
    uint32_t       level;            /* +92: 0 = LogicContext, 1 = chosen script */
    const uint8_t *pc[2];            /* +96, +100: where each level resumes */
    const uint8_t *chosen;           /* +112: script chosen for level 1 */
    uint32_t       image_type;       /* +120: 1 = character (mega) */
    uint8_t        context_request;  /* +199: rerun the context next cycle */
    uint8_t        speech_state;     /* +203 */
    /* Characters: set while this one interacts with another object. */
    uint8_t        interacting;      /* mega +1329 */
    uint32_t       interact_target;  /* mega +812 */
    /* +4: set while an opcode function that spans cycles (fn_pause, ...)
     * is in progress; +12 is its counter. +8 keeps +4 across an
     * interaction. A context switch clears +4 and +12. */
    int32_t        looping;          /* +4 */
    int32_t        saved_looping;    /* +8 */
    int32_t        loop_counter;     /* +12 */
} ObjectLogic;

/* Game-wide state that outlives a session. */
typedef struct {
    Globals          globals;
    int              player_globals_done;   /* "player::globals" ran */
    /* Global in the original, so it lasts from one session to the next. */
    EventManager     events;
    const ScriptFn  *fns;                   /* opcode table of the game */
    const char *const *fn_names;
    int              fn_count;
} GameState;

typedef struct Session Session;

/* Called for every opcode function call (tracing). */
typedef void (*SessionTrace)(Session *s, int fn, int argc, const ScriptValue *params);

struct Session {
    GameState   *game;
    uint8_t     *objects_data;   /* writable copy: variables live here */
    uint8_t     *scripts_data;
    uint32_t     objects_size, scripts_size;
    Linked       objects, scripts;
    uint32_t     count;
    ObjectLogic *logic;
    ScriptObject *obj;
    ScriptVM     vm;
    uint32_t     cur_id;
    int          initialising;   /* inside Initialise_objects */
    uint32_t     cycle;
    SessionTrace trace;
    void        *user;
};

int session_open(Session *s, GameState *game, const char *cluster_path);
void session_close(Session *s);
void session_init_objects(Session *s);
void session_cycle(Session *s);
void session_shut_down_object(Session *s, const char *why);
const uint8_t *session_script(const Session *s, uint32_t hash);

/* Calls on the current object, for opcode functions. */
int session_context_chosen_logic(Session *s, uint32_t script_hash);
int session_start_player_interaction(Session *s, uint32_t script_hash);

#endif
