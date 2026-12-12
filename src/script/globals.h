/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * globals.h
 *
 * Global script variables. The `globals` file of the global cluster
 * declares every variable with its starting value; scripts then read and
 * write them by name hash (tokens push_global and pop_global).
 */
#ifndef ICB_SCRIPT_GLOBALS_H
#define ICB_SCRIPT_GLOBALS_H

#include <stddef.h>
#include <stdint.h>

#define GLOBALS_MAX 256

typedef struct {
    uint32_t hash;
    int32_t  value;
} GlobalVar;

typedef struct {
    /* One spare slot: the search can read the entry after the last one. */
    GlobalVar vars[GLOBALS_MAX + 1];
    uint8_t   set[GLOBALS_MAX];   /* written by a script since start-up */
    uint32_t  count;
    int       sorted;
    void    (*log)(void *ctx, const char *msg, uint32_t hash, int32_t value);
    void     *log_ctx;
} Globals;

void globals_reset(Globals *g);
int32_t globals_find(Globals *g, uint32_t hash);
int32_t globals_declare(Globals *g, uint32_t hash, int32_t value);
void globals_set(Globals *g, uint32_t hash, int32_t value);
int32_t globals_get(Globals *g, uint32_t hash, const char *name, int warn);
void globals_sort(Globals *g);
int globals_load(Globals *g, const char *text, size_t len);

#endif
