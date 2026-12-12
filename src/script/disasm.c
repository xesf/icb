/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * disasm.c
 *
 * Script disassembler. Operand layouts follow the interpreter (vm.c).
 */
#include "disasm.h"
#include "vm.h"

#include <stdlib.h>
#include <string.h>

static int32_t rd32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

static int16_t rd16(const uint8_t *p)
{
    return (int16_t)(uint16_t)(p[0] | p[1] << 8);
}

static const char *token_name(int t)
{
    switch (t) {
    case SC_END:              return "end";
    case SC_PUSH_INT32:       return "push";
    case SC_PUSH_LOCAL_ADDR:  return "push_local_addr";
    case SC_JUMP_IF_FALSE:    return "jump_if_false";
    case SC_JUMP:             return "jump";
    case SC_JUMP_BACK_IF_TRUE: return "jump_back_if_true";
    case SC_RETURN_VALUE:     return "return_value";
    case SC_PUSH_GLOBAL:      return "push_global";
    case SC_POP_GLOBAL:       return "pop_global";
    case SC_CALL:             return "call";
    case SC_PAUSE:            return "pause";
    case SC_PUSH_STRING:      return "push_string";
    case SC_VIRTUAL_SCRIPT:   return "virtual_script";
    case SC_SAVE_POSITION:    return "save_position";
    case SC_PUSH_LOCAL:       return "push_local";
    case SC_POP_LOCAL:        return "pop_local";
    case SC_PUSH_LOCAL_STRING: return "push_local_string";
    case SC_SKIP_BYTE:        return "skip_byte";
    case SC_INIT_ERROR:       return "init_error";
    case SC_SWITCH:           return "switch";
    case SC_PUSH_0:           return "push_0";
    case SC_PUSH_1:           return "push_1";
    case SC_PUSH_INT16:       return "push16";
    case SC_PUSH_INT8:        return "push8";
    case SC_PUSH_STRING_AT:   return "push_string_at";
    case SC_EQ:  return "eq";
    case SC_ADD: return "add";
    case SC_MUL: return "mul";
    case SC_SUB: return "sub";
    case SC_DIV: return "div";
    case SC_LT:  return "lt";
    case SC_NE:  return "ne";
    case SC_AND: return "and";
    case SC_OR:  return "or";
    case SC_GT:  return "gt";
    case SC_GE:  return "ge";
    case SC_LE:  return "le";
    case SC_NOT: return "not";
    case SC_NEG: return "neg";
    case SC_PUSH_PLAYER:      return "push_player";
    case SC_CALL_VALUE:       return "call_value";
    }
    return NULL;
}

/* Operand bytes after the token; -1 for unknown tokens. */
static int operand_size(int t)
{
    switch (t) {
    case SC_PUSH_INT32: case SC_JUMP_IF_FALSE: case SC_JUMP: case SC_JUMP_BACK_IF_TRUE:
    case SC_PUSH_GLOBAL: case SC_POP_GLOBAL: case SC_SWITCH: case SC_PUSH_STRING_AT:
        return 4;
    case SC_PUSH_LOCAL_ADDR: case SC_PUSH_LOCAL: case SC_POP_LOCAL: case SC_PUSH_LOCAL_STRING:
    case SC_SKIP_BYTE: case SC_PUSH_INT8: case SC_PUSH_STRING:
        return 1;
    case SC_PUSH_INT16:
        return 2;
    case SC_CALL: case SC_CALL_VALUE:
        return 3;
    case SC_VIRTUAL_SCRIPT:
        return 5;
    }
    return token_name(t) ? 0 : -1;
}

typedef struct {
    const uint8_t *code;
    uint32_t       size;
    uint8_t       *mark;    /* 1 = start of a decoded token, 2 = inside one */
    uint32_t      *work;
    uint32_t       nwork;
    unsigned       problems;
    ScriptStats   *st;
    FILE          *out;
} Dis;

static void add(Dis *d, int64_t at, uint32_t from)
{
    if (at < 0 || at >= d->size) {
        if (d->out)
            fprintf(d->out, "  ; %04x: target %lld outside the script\n", from, (long long)at);
        d->st->bad_targets++;
        d->problems++;
        return;
    }
    if (d->mark[at] == 0 && d->nwork < d->size)
        d->work[d->nwork++] = (uint32_t)at;
}

/* Decodes from pc until the path ends; records every token start. */
static void walk(Dis *d, uint32_t pc)
{
    while (pc < d->size && d->mark[pc] == 0) {
        int t = d->code[pc], n = operand_size(t);
        uint32_t i, op = pc + 1;

        if (n < 0) {
            d->mark[pc] = 1;
            d->st->bad_tokens++;
            d->problems++;
            return;
        }
        if (t == SC_PUSH_STRING && op < d->size)
            n += (signed char)d->code[op];
        if (n < 0 || op + (uint32_t)n > d->size) {
            d->mark[pc] = 1;
            d->st->bad_targets++;
            d->problems++;
            return;
        }
        d->mark[pc] = 1;
        for (i = 1; i <= (uint32_t)n; i++)
            d->mark[pc + i] = 2;
        d->st->tokens++;
        switch (t) {
        case SC_END:
            return;
        case SC_JUMP:
            add(d, (int64_t)op + rd32(d->code + op), pc);
            return;
        case SC_JUMP_IF_FALSE:
            add(d, (int64_t)op + rd32(d->code + op), pc);
            break;
        case SC_JUMP_BACK_IF_TRUE:
            add(d, (int64_t)op - rd32(d->code + op), pc);
            break;
        case SC_PUSH_STRING_AT:
            if ((int64_t)op + rd32(d->code + op) < 0 || (int64_t)op + rd32(d->code + op) >= d->size) {
                d->st->bad_targets++;
                d->problems++;
            }
            break;
        case SC_CALL: case SC_CALL_VALUE: {
            int fn = rd16(d->code + op);

            d->st->calls++;
            if (fn >= 0 && (unsigned)fn > d->st->max_fn)
                d->st->max_fn = (unsigned)fn;
            break;
        }
        case SC_SWITCH: {
            int64_t t0 = (int64_t)op + rd32(d->code + op);
            int cases, k;

            if (t0 < 0 || t0 >= d->size) {
                add(d, t0, pc);
                return;
            }
            cases = (signed char)d->code[t0];
            for (k = 0; k < cases; k++) {
                int64_t e = t0 + 1 + 8 * k;

                if (e + (k == cases - 1 ? 4 : 8) > d->size) {
                    d->st->bad_targets++;
                    d->problems++;
                    break;
                }
                if (k == cases - 1)
                    add(d, e + rd32(d->code + e), pc);
                else
                    add(d, e + 4 + rd32(d->code + e + 4), pc);
            }
            return;
        }
        }
        pc = op + (uint32_t)n;
    }
}

static void print_token(Dis *d, uint32_t pc, const char *const *fn_names, int fn_count)
{
    int t = d->code[pc];
    uint32_t op = pc + 1;
    const char *name = token_name(t);

    fprintf(d->out, "  %04x: ", pc);
    if (name == NULL) {
        fprintf(d->out, "?? %02x\n", t);
        return;
    }
    fprintf(d->out, "%s", name);
    switch (t) {
    case SC_PUSH_INT32:
        fprintf(d->out, " %d", rd32(d->code + op));
        break;
    case SC_PUSH_GLOBAL: case SC_POP_GLOBAL:
        fprintf(d->out, " %08x", (uint32_t)rd32(d->code + op));
        break;
    case SC_JUMP: case SC_JUMP_IF_FALSE:
        fprintf(d->out, " %04x", (unsigned)(op + rd32(d->code + op)));
        break;
    case SC_JUMP_BACK_IF_TRUE:
        fprintf(d->out, " %04x", (unsigned)(op - rd32(d->code + op)));
        break;
    case SC_SWITCH: case SC_PUSH_STRING_AT:
        fprintf(d->out, " @%04x", (unsigned)(op + rd32(d->code + op)));
        break;
    case SC_PUSH_LOCAL_ADDR: case SC_PUSH_LOCAL: case SC_POP_LOCAL: case SC_PUSH_LOCAL_STRING:
    case SC_SKIP_BYTE: case SC_PUSH_INT8:
        fprintf(d->out, " %d", (signed char)d->code[op]);
        break;
    case SC_PUSH_INT16:
        fprintf(d->out, " %d", rd16(d->code + op));
        break;
    case SC_PUSH_STRING:
        fprintf(d->out, " \"%.*s\"", (signed char)d->code[op] > 0 ? (signed char)d->code[op] - 1 : 0,
                (const char *)d->code + op + 1);
        break;
    case SC_CALL: case SC_CALL_VALUE: {
        int fn = rd16(d->code + op);

        if (fn_names && fn >= 0 && fn < fn_count && fn_names[fn])
            fprintf(d->out, " %s", fn_names[fn]);
        else
            fprintf(d->out, " fn#%d", fn);
        fprintf(d->out, " args %d", (signed char)d->code[op + 2]);
        break;
    }
    case SC_VIRTUAL_SCRIPT:
        fprintf(d->out, " %d variant %d", rd32(d->code + op), d->code[op + 4]);
        break;
    }
    fputc('\n', d->out);
}

unsigned script_disasm(const uint8_t *code, uint32_t size, FILE *out,
                       const char *const *fn_names, int fn_count, ScriptStats *stats)
{
    Dis d;
    ScriptStats local;
    uint32_t pc, start = 0;

    memset(&d, 0, sizeof(d));
    if (stats == NULL) {
        memset(&local, 0, sizeof(local));
        stats = &local;
    }
    if (size >= 4 && memcmp(code, "SDS>", 4) == 0)
        start = 4;
    d.code = code;
    d.size = size;
    d.st = stats;
    d.out = out;
    d.mark = calloc(size ? size : 1, 1);
    d.work = malloc(sizeof(uint32_t) * (size ? size : 1));
    if (d.mark == NULL || d.work == NULL) {
        free(d.mark);
        free(d.work);
        return 1;
    }
    if (start < size)
        d.work[d.nwork++] = start;
    while (d.nwork > 0)
        walk(&d, d.work[--d.nwork]);
    if (out)
        for (pc = 0; pc < size; pc++)
            if (d.mark[pc] == 1)
                print_token(&d, pc, fn_names, fn_count);
    free(d.mark);
    free(d.work);
    return d.problems;
}
