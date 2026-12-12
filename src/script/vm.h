/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * vm.h
 *
 * Script interpreter. Scripts are bytecode compiled from Revolution's script
 * language; a game object runs them one at a time, and a script can pause
 * and resume at a saved position. See docs/formats/scripts.md.
 */
#ifndef ICB_SCRIPT_VM_H
#define ICB_SCRIPT_VM_H

#include <stdint.h>

#include "object.h"

/* Stack values. The original keeps 32-bit values and 32-bit pointers in the
 * same stack; here a value is wide enough for a host pointer. Numbers are
 * computed as 32-bit signed values. */
typedef intptr_t ScriptValue;

#define SCRIPT_STACK_SIZE 10
#define SCRIPT_MAX_STEPS  10000

/* Tokens. Names are ours. */
enum {
    SC_END              = 0,
    SC_PUSH_INT32       = 1,
    SC_PUSH_LOCAL_ADDR  = 2,
    SC_JUMP_IF_FALSE    = 4,
    SC_JUMP             = 5,
    SC_JUMP_BACK_IF_TRUE = 6,
    SC_RETURN_VALUE     = 7,
    SC_PUSH_GLOBAL      = 8,
    SC_POP_GLOBAL       = 9,
    SC_CALL             = 10,
    SC_PAUSE            = 11,
    SC_PUSH_STRING      = 12,
    SC_VIRTUAL_SCRIPT   = 14,
    SC_SAVE_POSITION    = 15,
    SC_PUSH_LOCAL       = 16,
    SC_POP_LOCAL        = 17,
    SC_PUSH_LOCAL_STRING = 18,
    SC_SKIP_BYTE        = 19,
    SC_INIT_ERROR       = 20,
    SC_SWITCH           = 21,
    SC_PUSH_0           = 22,
    SC_PUSH_1           = 23,
    SC_PUSH_INT16       = 26,
    SC_PUSH_INT8        = 27,
    SC_PUSH_STRING_AT   = 28,
    SC_EQ               = 30,
    SC_ADD              = 31,
    SC_MUL              = 32,
    SC_SUB              = 33,
    SC_DIV              = 34,
    SC_LT               = 35,
    SC_NE               = 36,
    SC_AND              = 37,
    SC_OR               = 38,
    SC_GT               = 39,
    SC_GE               = 41,
    SC_LE               = 42,
    SC_NOT              = 50,
    SC_NEG              = 51,
    SC_PUSH_PLAYER      = 52,
    SC_CALL_VALUE       = 53
};

/* What an opcode function returns to the interpreter (SC_CALL only). */
enum {
    SCRIPT_FN_PAUSE        = 0,  /* stop; resume after the call */
    SCRIPT_FN_CONTINUE     = 1,
    SCRIPT_FN_TERMINATE    = 2,  /* stop with 2; the position is not saved */
    SCRIPT_FN_REPEAT       = 3,  /* stop; the call runs again next time */
    SCRIPT_FN_PAUSE_TOO    = 4   /* same as SCRIPT_FN_PAUSE */
};

/* What script_run() returns. */
enum {
    SCRIPT_PAUSED   = 0,
    SCRIPT_FINISHED = 1,
    SCRIPT_CHANGED  = 2   /* the object switched script */
};

/* An opcode function. ctx is ScriptHost.ctx (the original reaches its game
 * session through a global instead). params points at the arguments, the
 * first pushed first. */
typedef int (*ScriptFn)(void *ctx, ScriptValue *result, ScriptValue *params);

typedef struct {
    const ScriptFn *fns;     /* opcode table: 419 entries for ICB, 357 for ED */
    int             fn_count;
    void           *ctx;
    int32_t (*global_get)(void *ctx, uint32_t hash);
    void    (*global_set)(void *ctx, uint32_t hash, int32_t value);
    /* SC_VIRTUAL_SCRIPT: run the object's script with this hash. The
     * original calls fn_context_chosen (variant 0) or another opcode
     * function (variant 1) of the game session. */
    void    (*virtual_script)(void *ctx, uint32_t hash, int variant);
    /* The original's error calls are empty in the release builds; the
     * interpreter goes on after each. NULL ignores them. */
    void    (*error)(void *ctx, const char *object, const char *message);
    /* Called before every opcode function call, for tracing. May be NULL. */
    void    (*on_call)(void *ctx, int fn, int argc, const ScriptValue *params);
    /* After the call: its return code, and its result when the script
     * uses it (has_result). */
    void    (*on_return)(void *ctx, int fn, int rc, ScriptValue result, int has_result);
} ScriptHost;

/* The text token push_player pushes. */
extern const char script_player_name[];

typedef struct {
    ScriptHost  host;
    ScriptValue stack[SCRIPT_STACK_SIZE + 3];  /* 2 slots below, 1 above */
    int         sp;          /* number of values on the stack */
    /* Not in the original: end a run (as paused) once it passes
     * SCRIPT_MAX_STEPS tokens, instead of only reporting it. For tools
     * that must not hang on a script the original would loop in. */
    int         stop_runaway;
} ScriptVM;

void script_vm_init(ScriptVM *vm, const ScriptHost *host);
int script_run(ScriptVM *vm, const uint8_t **pc, ScriptObject *obj, int32_t *ret, int32_t script_id);


#endif
