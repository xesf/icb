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

/* ICB 0x426420: is an event waiting for the current object? (params[0]:
 * event name). The event manager is not reversed yet: never. */
static int fn_is_event_waiting(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)params;
    *result = 0;
    return SCRIPT_FN_CONTINUE;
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

static const struct {
    const char *name;
    ScriptFn    fn;
} reversed[] = {
    { "fn_is_event_waiting",    fn_is_event_waiting },
    { "fn_check_speech_invite", fn_check_speech_invite },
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
