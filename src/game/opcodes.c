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
#include "../core/random.h"
#include "../core/hash.h"

#include <string.h>

static int fn_not_reversed(void *ctx, ScriptValue *result, ScriptValue *params)
{
    Session *s = ctx;

    (void)params;
    *result = 0;
    return s->initialising ? SCRIPT_FN_CONTINUE : SCRIPT_FN_PAUSE;
}

/* ICB 0x473240: has another object invited this one to a conversation?
 * Conversations are not reversed yet: never. */
static int fn_check_speech_invite(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)params;
    *result = 0;
    return SCRIPT_FN_CONTINUE;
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

/* ICB 0x4263f0. The original also clears the object's speech invitations
 * (ICB 0x471680, not yet reversed). */
static int fn_clear_all_events(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    events_clear_all(EVENTS(ctx), CUR(ctx));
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

/* ICB 0x426630 and 0x426670. The original also (un)suspends the object's
 * speech (ICB 0x471650, not yet reversed). */
static int fn_suspend_events(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    events_set_suspended(EVENTS(ctx), CUR(ctx), 1);
    return SCRIPT_FN_CONTINUE;
}

static int fn_unsuspend_events(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)result;
    (void)params;
    events_set_suspended(EVENTS(ctx), CUR(ctx), 0);
    return SCRIPT_FN_CONTINUE;
}

static const struct {
    const char *name;
    ScriptFn    fn;
} reversed[] = {
    { "fn_check_speech_invite", fn_check_speech_invite },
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
