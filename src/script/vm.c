/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * vm.c
 *
 * Script interpreter, ICB 0x480790 and ED 0x47a1a0. The two are the same
 * apart from the size of the opcode table.
 *
 * A stack machine with a 10-value stack shared by all objects. Offsets in
 * jump and switch operands are relative to the operand itself. All
 * operands are little-endian and unaligned.
 *
 * Where the original would read or write outside its stack, the object or
 * the opcode table after reporting an error, this version reports the same
 * error and skips the access: the release builds ignore the error and go
 * on, so their result there is undefined anyway.
 */
#include "vm.h"

#include <stddef.h>
#include <string.h>

/* The stack array keeps 2 slots below index 0: the binary operators read
 * the two values under the top, and the original reads below the stack
 * when it is short. */
#define ST(i) vm->stack[(i) + 2]

static int32_t rd32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

static int16_t rd16(const uint8_t *p)
{
    return (int16_t)(uint16_t)(p[0] | p[1] << 8);
}

static void wr32(uint8_t *p, int32_t v)
{
    uint32_t u = (uint32_t)v;

    p[0] = (uint8_t)u;
    p[1] = (uint8_t)(u >> 8);
    p[2] = (uint8_t)(u >> 16);
    p[3] = (uint8_t)(u >> 24);
}

/* Object item fields used by the interpreter. */
#define OBJ_SCRIPTS      12   /* offset of the script table, 8 bytes a script */
#define OBJ_VARS         16   /* offset of the variables, 4 bytes each */
#define OBJ_NAME         20   /* offset of the name */
#define OBJ_VAR_COUNT    24
#define OBJ_SCRIPT_COUNT 28

static int32_t obj_field(const ScriptObject *obj, uint32_t at)
{
    return at + 4 <= obj->size ? rd32(obj->data + at) : 0;
}

const char *script_object_name(const ScriptObject *obj)
{
    uint32_t at = (uint32_t)obj_field(obj, OBJ_NAME);

    if (at >= obj->size || !memchr(obj->data + at, 0, obj->size - at))
        return "?";
    return (const char *)obj->data + at;
}

/* Address of local variable i, or NULL outside the object. */
static uint8_t *obj_var(const ScriptObject *obj, int32_t i)
{
    uint32_t at = (uint32_t)obj_field(obj, OBJ_VARS) + 4u * (uint32_t)i;

    return i >= 0 && at + 4 <= obj->size ? obj->data + at : NULL;
}

static void error(ScriptVM *vm, const ScriptObject *obj, const char *msg)
{
    if (vm->host.error)
        vm->host.error(vm->host.ctx, script_object_name(obj), msg);
}

/* After a push or pop: the original reports a stack outside 0..9 and goes
 * on; here sp is also brought back into the array. */
static void check_stack(ScriptVM *vm, const ScriptObject *obj)
{
    if (vm->sp < 0 || vm->sp >= SCRIPT_STACK_SIZE) {
        error(vm, obj, "out of stack");
        if (vm->sp < 0)
            vm->sp = 0;
        if (vm->sp > SCRIPT_STACK_SIZE)
            vm->sp = SCRIPT_STACK_SIZE;
    }
}

static void push(ScriptVM *vm, const ScriptObject *obj, ScriptValue v)
{
    ST(vm->sp) = v;
    vm->sp++;
    check_stack(vm, obj);
}

static ScriptValue pop(ScriptVM *vm, const ScriptObject *obj)
{
    ScriptValue v = ST(vm->sp - 1);

    vm->sp--;
    check_stack(vm, obj);
    return v;
}

/* Binary operator on the two top values; the result replaces them. */
static void binop(ScriptVM *vm, const ScriptObject *obj, int op)
{
    int32_t a = (int32_t)ST(vm->sp - 2), b = (int32_t)ST(vm->sp - 1), r = 0;

    switch (op) {
    case SC_EQ:  r = a == b; break;
    case SC_ADD: r = (int32_t)((uint32_t)a + (uint32_t)b); break;
    case SC_MUL: r = (int32_t)((uint32_t)a * (uint32_t)b); break;
    case SC_SUB: r = (int32_t)((uint32_t)a - (uint32_t)b); break;
    case SC_DIV:
        if (b == 0 || (a == INT32_MIN && b == -1))
            error(vm, obj, "division by zero");   /* the original faults */
        else
            r = a / b;
        break;
    case SC_LT:  r = a < b; break;
    case SC_NE:  r = a != b; break;
    case SC_AND: r = a && b; break;
    case SC_OR:  r = a || b; break;
    case SC_GT:  r = a > b; break;
    case SC_GE:  r = a >= b; break;
    case SC_LE:  r = a <= b; break;
    }
    ST(vm->sp - 2) = r;
    vm->sp--;
    check_stack(vm, obj);
}

void script_vm_init(ScriptVM *vm, const ScriptHost *host)
{
    memset(vm, 0, sizeof(*vm));
    vm->host = *host;
}

/* Runs a script from *pc until it pauses, ends or changes script.
 * *pc is moved where the script resumes; ret receives SC_RETURN_VALUE.
 * script_id is only used in error messages, as in the original. */
int script_run(ScriptVM *vm, const uint8_t **pc, ScriptObject *obj, int32_t *ret, int32_t script_id)
{
    const uint8_t *p;
    unsigned steps = 0;

    (void)script_id;
    if (ret)
        *ret = 0;
    if (memcmp(*pc, "SDS>", 4) == 0)
        *pc += 4;
    p = *pc;
    if (*p == SC_END)
        return SCRIPT_FINISHED;

    do {
        int token, push_result = 0;

        if (++steps > SCRIPT_MAX_STEPS)
            error(vm, obj, "internal script loop");
        token = *p++;
        switch (token) {
        case SC_PUSH_INT32:
            push(vm, obj, rd32(p));
            p += 4;
            break;
        case SC_PUSH_LOCAL_ADDR: {
            int32_t i = (signed char)*p++;
            uint8_t *v;

            if (i < 0 || i >= obj_field(obj, OBJ_VAR_COUNT))
                error(vm, obj, "local variable out of range");
            v = obj_var(obj, i);
            push(vm, obj, (ScriptValue)v);
            break;
        }
        case SC_JUMP_IF_FALSE: {
            ScriptValue c = pop(vm, obj);

            p += c ? 4 : rd32(p);
            break;
        }
        case SC_JUMP:
            p += rd32(p);
            break;
        case SC_JUMP_BACK_IF_TRUE: {
            ScriptValue c = pop(vm, obj);

            p = c ? p - rd32(p) : p + 4;
            break;
        }
        case SC_RETURN_VALUE:
            if (ret == NULL)
                error(vm, obj, "no return value");
            else
                *ret = (int32_t)ST(vm->sp - 1);
            vm->sp--;
            check_stack(vm, obj);
            return SCRIPT_PAUSED;
        case SC_PUSH_GLOBAL:
            push(vm, obj, vm->host.global_get ? vm->host.global_get(vm->host.ctx, (uint32_t)rd32(p)) : 0);
            p += 4;
            break;
        case SC_POP_GLOBAL: {
            uint32_t hash = (uint32_t)rd32(p);
            ScriptValue v;

            p += 4;
            v = pop(vm, obj);
            if (vm->host.global_set)
                vm->host.global_set(vm->host.ctx, hash, (int32_t)v);
            break;
        }
        case SC_CALL_VALUE:
            push_result = 1;
            /* fall through */
        case SC_CALL: {
            int fn = rd16(p), argc = (signed char)p[2];
            ScriptValue result = 0;
            int rc = SCRIPT_FN_CONTINUE;

            p += 3;
            if (fn < 0 || fn >= vm->host.fn_count || vm->host.fns[fn] == NULL)
                error(vm, obj, "fn_number out of range");
            else if (vm->sp - argc < 0)
                error(vm, obj, "out of stack");
            else
                rc = vm->host.fns[fn](&result, &ST(vm->sp - argc));
            vm->sp -= argc;
            if (push_result) {
                push(vm, obj, result);
                break;
            }
            if (vm->sp < 0)          /* not checked by the original */
                vm->sp = 0;
            switch (rc) {
            case SCRIPT_FN_PAUSE:
            case SCRIPT_FN_PAUSE_TOO:
                *pc = p;
                return SCRIPT_PAUSED;
            case SCRIPT_FN_TERMINATE:
                return SCRIPT_CHANGED;
            case SCRIPT_FN_REPEAT:
                return SCRIPT_PAUSED;
            }
            break;
        }
        case SC_PAUSE:
            *pc = p;
            return SCRIPT_PAUSED;
        case SC_PUSH_STRING: {
            int len = (signed char)*p++;

            push(vm, obj, (ScriptValue)p);
            p += len;
            break;
        }
        case SC_VIRTUAL_SCRIPT: {
            ScriptValue c = pop(vm, obj);
            int32_t i = rd32(p);
            int variant = p[4];

            p += 5;
            if (i < 0 || i >= obj_field(obj, OBJ_SCRIPT_COUNT))
                error(vm, obj, "virtual script call out of range");
            if (!c)
                break;
            i &= 0xffff;
            if (vm->host.virtual_script)
                vm->host.virtual_script(vm->host.ctx,
                                        (uint32_t)obj_field(obj, (uint32_t)obj_field(obj, OBJ_SCRIPTS) + 8u * (uint32_t)i),
                                        variant ? 1 : 0);
            *pc = p;
            return SCRIPT_CHANGED;
        }
        case SC_SAVE_POSITION:
            *pc = p;
            break;
        case SC_PUSH_LOCAL: {
            int32_t i = (signed char)*p++;
            uint8_t *v;

            if (i < 0 || i >= obj_field(obj, OBJ_VAR_COUNT))
                error(vm, obj, "unknown variable");
            v = obj_var(obj, i);
            push(vm, obj, v ? rd32(v) : 0);
            break;
        }
        case SC_POP_LOCAL: {
            int32_t i = (signed char)*p++;
            uint8_t *v = obj_var(obj, i);

            /* The original's check here can never fire (i < 0 && i < count). */
            if (v)
                wr32(v, (int32_t)ST(vm->sp - 1));
            vm->sp--;
            check_stack(vm, obj);
            break;
        }
        case SC_PUSH_LOCAL_STRING: {
            int32_t i = (signed char)*p++;
            uint8_t *v;
            uint32_t at;

            if (i < 0 || i >= obj_field(obj, OBJ_VAR_COUNT))
                error(vm, obj, "unknown variable");
            v = obj_var(obj, i);
            at = v ? (uint32_t)rd32(v) : obj->size;
            push(vm, obj, at < obj->size ? (ScriptValue)(obj->data + at) : (ScriptValue)0);
            break;
        }
        case SC_SKIP_BYTE:
            p++;
            break;
        case SC_INIT_ERROR:
            error(vm, obj, "can't initialise");
            break;
        case SC_SWITCH: {
            int32_t value = (int32_t)pop(vm, obj);
            const uint8_t *t = p + rd32(p);
            int cases = (signed char)*t++ - 1, n;

            /* Each case is (value, offset); the last entry is the default,
             * an offset only. Offsets are relative to themselves. */
            for (n = 0;; n++) {
                if (n == cases) {
                    p = t + rd32(t);
                    break;
                }
                if (rd32(t) == value) {
                    p = t + 4 + rd32(t + 4);
                    break;
                }
                t += 8;
                if (n > 255) {               /* the original loops on */
                    error(vm, obj, "bad switch table");
                    return SCRIPT_FINISHED;
                }
            }
            break;
        }
        case SC_PUSH_0:
            push(vm, obj, 0);
            break;
        case SC_PUSH_1:
            push(vm, obj, 1);
            break;
        case SC_PUSH_INT16:
            push(vm, obj, rd16(p));
            p += 2;
            break;
        case SC_PUSH_INT8:
            push(vm, obj, (signed char)*p++);
            break;
        case SC_PUSH_STRING_AT:
            push(vm, obj, (ScriptValue)(p + rd32(p)));
            p += 4;
            break;
        case SC_EQ: case SC_ADD: case SC_MUL: case SC_SUB: case SC_DIV: case SC_LT:
        case SC_NE: case SC_AND: case SC_OR: case SC_GT: case SC_GE: case SC_LE:
            binop(vm, obj, token);
            break;
        case SC_NOT:
            ST(vm->sp - 1) = (int32_t)ST(vm->sp - 1) == 0;
            break;
        case SC_NEG:
            ST(vm->sp - 1) = (int32_t)(0u - (uint32_t)(int32_t)ST(vm->sp - 1));
            break;
        case SC_PUSH_PLAYER:
            push(vm, obj, (ScriptValue)"player");
            break;
        default:
            error(vm, obj, "invalid script token");
            break;
        }
    } while (*p != SC_END);
    return SCRIPT_FINISHED;
}
