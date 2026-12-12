/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * test_vm.c
 *
 * Runs hand-assembled scripts through the interpreter.
 */
#include "script/vm.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond) do { if (!(cond)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static ScriptValue last_args[4];
static int calls;

static int fn_record(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    last_args[0] = params[0];
    last_args[1] = params[1];
    *result = 77;
    calls++;
    return SCRIPT_FN_CONTINUE;
}

static int fn_pause(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)params;
    *result = 0;
    calls++;
    return SCRIPT_FN_PAUSE;
}

static int fn_repeat(void *ctx, ScriptValue *result, ScriptValue *params)
{
    (void)ctx;
    (void)params;
    *result = 0;
    calls++;
    return SCRIPT_FN_REPEAT;
}

static const ScriptFn fns[] = { fn_record, fn_pause, fn_repeat };

static int32_t globals[2];

static int32_t global_get(void *ctx, uint32_t hash)
{
    (void)ctx;
    return globals[hash & 1];
}

static void global_set(void *ctx, uint32_t hash, int32_t v)
{
    (void)ctx;
    globals[hash & 1] = v;
}

/* An object item with 2 variables: header (32 bytes), vars at 32, name at 40. */
static uint8_t obj_data[48];

static ScriptObject make_object(void)
{
    ScriptObject o = { obj_data, sizeof(obj_data) };

    memset(obj_data, 0, sizeof(obj_data));
    obj_data[16] = 32;           /* vars */
    obj_data[20] = 40;           /* name */
    obj_data[24] = 2;            /* var count */
    memcpy(obj_data + 40, "tester", 7);
    return o;
}

static ScriptVM make_vm(void)
{
    ScriptHost h;
    ScriptVM vm;

    memset(&h, 0, sizeof(h));
    h.fns = fns;
    h.fn_count = 3;
    h.global_get = global_get;
    h.global_set = global_set;
    script_vm_init(&vm, &h);
    return vm;
}

static void test_arithmetic(void)
{
    /* return (7 - 3) * -2 / 4  -> -2 */
    static const uint8_t code[] = {
        'S', 'D', 'S', '>',
        SC_PUSH_INT8, 7, SC_PUSH_INT8, 3, SC_SUB,
        SC_PUSH_INT16, 0xfe, 0xff, SC_MUL,
        SC_PUSH_INT32, 4, 0, 0, 0, SC_DIV,
        SC_RETURN_VALUE, SC_END
    };
    ScriptVM vm = make_vm();
    ScriptObject o = make_object();
    const uint8_t *pc = code;
    int32_t ret = 0;

    CHECK(script_run(&vm, &pc, &o, &ret, 0) == SCRIPT_PAUSED);
    CHECK(ret == -2);
    CHECK(vm.sp == 0);
    CHECK(pc == code + 4);       /* return does not save the position */
}

static void test_locals_and_jumps(void)
{
    /* var0 = 3; do { var1 += 2; var0 -= 1 } while (var0) ; global1 = var1 */
    static const uint8_t code[] = {
        SC_PUSH_INT8, 3, SC_POP_LOCAL, 0,                         /* 00 */
        SC_PUSH_LOCAL, 1, SC_PUSH_INT8, 2, SC_ADD, SC_POP_LOCAL, 1, /* 04 */
        SC_PUSH_LOCAL, 0, SC_PUSH_1, SC_SUB, SC_POP_LOCAL, 0,     /* 0b */
        SC_PUSH_LOCAL, 0,                                         /* 11 */
        SC_JUMP_BACK_IF_TRUE, 0x10, 0, 0, 0,                      /* 13: back to 04 */
        SC_PUSH_LOCAL, 1, SC_POP_GLOBAL, 1, 0, 0, 0,              /* 18 */
        SC_PUSH_0, SC_JUMP_IF_FALSE, 5, 0, 0, 0,                  /* 1f: 21 + 5 = 26, skips push_1 */
        SC_PUSH_1, SC_END                                         /* 25 */
    };
    ScriptVM vm = make_vm();
    ScriptObject o = make_object();
    const uint8_t *pc = code;

    globals[1] = 0;
    CHECK(script_run(&vm, &pc, &o, NULL, 0) == SCRIPT_FINISHED);
    CHECK(globals[1] == 6);
    CHECK(obj_data[32] == 0 && obj_data[36] == 6);
    CHECK(vm.sp == 0);
}

static void test_switch(void)
{
    /* switch (var0) { case 5: return 50; case 9: return 90; default: return 1 } */
    static const uint8_t code[] = {
        SC_PUSH_LOCAL, 0,                       /* 00 */
        SC_SWITCH, 0x0a, 0, 0, 0,               /* 02: table at 0d */
        SC_PUSH_INT8, 50, SC_RETURN_VALUE,      /* 07 */
        SC_PUSH_INT8, 90, SC_RETURN_VALUE,      /* 0a */
        3,                                      /* 0d: 3 entries */
        5, 0, 0, 0, 0xf5, 0xff, 0xff, 0xff,     /* 0e: 5 -> 12 - 11 = 07 */
        9, 0, 0, 0, 0xf0, 0xff, 0xff, 0xff,     /* 16: 9 -> 1a - 16 = 0a */
        0x0a, 0, 0, 0,                          /* 1e: default -> 1e + 10 = 28 */
        0, 0,                                   /* 22 */
        0, 0, 0, 0,                             /* 24 */
        SC_PUSH_1, SC_RETURN_VALUE, SC_END      /* 28 */
    };
    ScriptVM vm = make_vm();
    ScriptObject o = make_object();
    const uint8_t *pc;
    int32_t ret;

    obj_data[32] = 5;
    pc = code;
    script_run(&vm, &pc, &o, &ret, 0);
    CHECK(ret == 50);
    obj_data[32] = 9;
    pc = code;
    script_run(&vm, &pc, &o, &ret, 0);
    CHECK(ret == 90);
    obj_data[32] = 4;
    pc = code;
    script_run(&vm, &pc, &o, &ret, 0);
    CHECK(ret == 1);
}

static void test_calls(void)
{
    static const uint8_t code[] = {
        SC_PUSH_STRING, 3, 'h', 'i', 0,         /* 00 */
        SC_PUSH_INT8, 4,                        /* 05 */
        SC_CALL_VALUE, 0, 0, 2,                 /* 07: fn0("hi", 4) -> pushes 77 */
        SC_POP_LOCAL, 0,                        /* 0b */
        SC_CALL, 1, 0, 0,                       /* 0d: pause */
        SC_SAVE_POSITION,                       /* 11 */
        SC_CALL, 2, 0, 0,                       /* 12: repeat */
        SC_END
    };
    ScriptVM vm = make_vm();
    ScriptObject o = make_object();
    const uint8_t *pc = code;

    calls = 0;
    CHECK(script_run(&vm, &pc, &o, NULL, 0) == SCRIPT_PAUSED);
    CHECK(calls == 2);
    CHECK(strcmp((const char *)last_args[0], "hi") == 0 && last_args[1] == 4);
    CHECK(obj_data[32] == 77);
    CHECK(pc == code + 0x11);    /* resumes after the pausing call */
    CHECK(script_run(&vm, &pc, &o, NULL, 0) == SCRIPT_PAUSED);
    CHECK(pc == code + 0x12);    /* repeat: saved position is before the call */
    CHECK(script_run(&vm, &pc, &o, NULL, 0) == SCRIPT_PAUSED);
    CHECK(pc == code + 0x12 && calls == 4);
    CHECK(vm.sp == 0);
}

int main(void)
{
    test_arithmetic();
    test_locals_and_jumps();
    test_switch();
    test_calls();
    if (failures == 0)
        puts("test_vm: ok");
    return failures != 0;
}
