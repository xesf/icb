/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * globals.c
 *
 * Global script variables, the same in both games.
 *
 * The table is an array of (hash, value) kept sorted by hash. Declaring a
 * variable appends it and marks the table unsorted; the next lookup sorts
 * it again. That lookup still answers "not found": the original returns
 * -1 after sorting, and declare() relies on it, so a variable declared
 * twice in a row is stored twice. The behaviour is kept as it is.
 */
#include "globals.h"
#include "../core/hash.h"

#include <stdlib.h>
#include <string.h>

static void glog(Globals *g, const char *msg, uint32_t hash, int32_t value)
{
    if (g->log)
        g->log(g->log_ctx, msg, hash, value);
}

void globals_reset(Globals *g)
{
    void (*log)(void *, const char *, uint32_t, int32_t) = g->log;
    void *ctx = g->log_ctx;

    memset(g, 0, sizeof(*g));
    g->log = log;
    g->log_ctx = ctx;
}

/* ICB 0x480660, ED 0x47a020: exchange sort by hash (unsigned); the "set"
 * flags move with their variables. */
void globals_sort(Globals *g)
{
    uint32_t i, j;

    for (i = 0; i < g->count; i++)
        for (j = i + 1; j < g->count; j++)
            if (g->vars[i].hash > g->vars[j].hash) {
                GlobalVar t = g->vars[i];
                uint8_t s = g->set[i];

                g->vars[i] = g->vars[j];
                g->vars[j] = t;
                g->set[i] = g->set[j];
                g->set[j] = s;
            }
    g->sorted = 1;
}

/* ICB 0x480480, ED 0x479e40: binary search; -1 if absent. An unsorted
 * table is sorted and the answer is -1 (see the top of the file). The
 * probes are the original's, including the read of the slot after the
 * last variable. */
int32_t globals_find(Globals *g, uint32_t hash)
{
    uint32_t lo = 0, hi, mid, h;

    if (!g->sorted) {
        globals_sort(g);
        return -1;
    }
    hi = g->count;
    mid = g->count >> 1;
    h = g->vars[mid].hash;
    if (h == hash)
        return (int32_t)mid;
    while (mid != lo && mid != hi) {
        if (hash <= h) {
            hi = mid;
            mid = lo + ((mid - lo) >> 1);
        } else {
            lo = mid;
            mid = hi - ((hi - mid) >> 1);
        }
        if (hi == lo)
            glog(g, "GlobalVars binary search failed max==min", hi, (int32_t)g->count);
        h = g->vars[mid].hash;
        if (h == hash)
            return (int32_t)mid;
    }
    return -1;
}

/* ICB 0x480520, ED 0x479ee0: InitVariable. Adds the variable, or sets the
 * value if it is already there. Returns the new count after an add, the
 * index otherwise, as the original. */
int32_t globals_declare(Globals *g, uint32_t hash, int32_t value)
{
    int32_t i = globals_find(g, hash);

    if (i != -1) {
        g->vars[i].value = value;
        return i;
    }
    if (g->count >= GLOBALS_MAX) {        /* the original has no limit check */
        glog(g, "too many global variables", hash, value);
        return (int32_t)g->count;
    }
    g->vars[g->count].hash = hash;
    g->vars[g->count].value = value;
    g->sorted = 0;
    return (int32_t)++g->count;
}

/* ICB 0x480590, ED 0x479f50: SetVariable. The variable must be declared. */
void globals_set(Globals *g, uint32_t hash, int32_t value)
{
    int32_t i = globals_find(g, hash);

    if (i == -1) {
        glog(g, "SetVariable: global accessed before it was initialised", hash, value);
        return;
    }
    g->set[i] = 1;
    g->vars[i].value = value;
}

/* ICB 0x4805d0, ED 0x479f90: GetVariable. With warn set, the first read of
 * a variable no script has written yet is logged (and then marked, so it
 * is logged once). The interpreter reads with warn = 1. */
int32_t globals_get(Globals *g, uint32_t hash, const char *name, int warn)
{
    int32_t i = globals_find(g, hash);

    (void)name;
    if (i == -1) {
        glog(g, "GetVariable: global accessed before it was initialised", hash, 0);
        return 0;
    }
    if (warn == 1 && !g->set[i]) {
        g->set[i] = 1;
        glog(g, "GetVariable: global accessed before it was set", hash, g->vars[i].value);
    }
    return g->vars[i].value;
}

static int is_name_char(unsigned char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

/* ICB 0x439010, ED 0x43e9d0: reads the `globals` text file. It is a list
 * of "name value" pairs; anything that is not a name character separates
 * them. Only digits are read as a value, so a '-' is a separator and a
 * name with no number after it gets 0 (and the next name is read next).
 * A file that starts with a line break declares a variable with an empty
 * name, as the original does. Returns the number of variables read. */
int globals_load(Globals *g, const char *text, size_t len)
{
    const unsigned char *t = (const unsigned char *)text;
    size_t i = 0;
    int n = 0;

    if (len == 0) {
        globals_sort(g);
        return 0;
    }
    do {
        char name[256], digits[256];
        size_t k = 0;

        while (i < len && is_name_char(t[i]) && k < sizeof(name) - 1)
            name[k++] = (char)t[i++];
        name[k] = '\0';
        while (i < len && !is_name_char(t[i]))
            i++;
        k = 0;
        while (i < len && t[i] >= '0' && t[i] <= '9' && k < sizeof(digits) - 1)
            digits[k++] = (char)t[i++];
        digits[k] = '\0';
        while (i < len && !is_name_char(t[i]))
            i++;
        globals_declare(g, hash_string(name), atoi(digits));
        n++;
    } while (i < len - 1);
    globals_sort(g);
    return n;
}
