/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * disasm.h
 *
 * Script disassembler and checker, for icbtool and debugging. Follows the
 * control flow from the start, so switch tables are not read as code.
 */
#ifndef ICB_SCRIPT_DISASM_H
#define ICB_SCRIPT_DISASM_H

#include <stdint.h>
#include <stdio.h>

typedef struct {
    unsigned tokens;        /* decoded */
    unsigned bad_tokens;    /* unknown token values */
    unsigned bad_targets;   /* jumps or operands outside the script */
    unsigned calls;
    unsigned max_fn;        /* highest opcode function number used */
} ScriptStats;

/* Disassembles one script item (with or without "SDS>"). out may be NULL
 * to only check. fn_names, when given, has fn_count entries (NULL ones
 * allowed). Returns the number of problems. */
unsigned script_disasm(const uint8_t *code, uint32_t size, FILE *out,
                       const char *const *fn_names, int fn_count, ScriptStats *stats);

#endif
