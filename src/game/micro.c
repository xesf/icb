/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Micro sessions. See micro.h.
 */
#include "micro.h"

#include <stdio.h>
#include <string.h>

#include "../core/hash.h"
#include "../script/object.h"
#include "session.h"

/* The same session? One of them can be the hashed file name. */
static int same(const char *a, const char *b)
{
    char hashed[HASH_NAME_LEN + 1];

    if (strcmp(a, b) == 0)
        return 1;
    hash_name(a, hashed);
    if (hash_name_same(hashed, b))
        return 1;
    hash_name(b, hashed);
    return hash_name_same(hashed, a);
}

static int find(const MicroSessions *ms, const char *name)
{
    uint32_t i;

    for (i = 0; i < ms->count; i++)
        if (same(ms->slot[i].name, name))
            return (int)i;
    return -1;
}

void micro_save(MicroSessions *ms, const char *name, const Session *s)
{
    MicroSession *m;
    uint32_t i, mega = 0;
    int n = find(ms, name);

    if (n < 0) {
        if (ms->count == MICRO_SLOTS) {
            fprintf(stderr, "micro session: no slot left for %s\n", name);
            return;
        }
        n = (int)ms->count++;
    }
    m = &ms->slot[n];
    snprintf(m->name, sizeof(m->name), "%s", name);
    m->objects = s->count < MICRO_OBJECTS ? s->count : MICRO_OBJECTS;
    for (i = 0; i < m->objects; i++) {
        const ScriptObject *obj = &s->obj[i];
        const ObjectLogic *L = &s->logic[i];
        uint32_t v, nv = object_var_count(obj);

        m->obj[i].status = L->status;
        if (L->image_type == 1 && L->mega != NULL && mega < MICRO_MEGAS) {
            const Mega *g = L->mega;
            int32_t *c = m->coords[mega++];

            if (g->coords_saved) {
                c[0] = (int32_t)g->saved_x;
                c[1] = (int32_t)g->saved_y;
                c[2] = (int32_t)g->saved_z;
            } else {
                c[0] = (int32_t)g->x;
                c[1] = (int32_t)g->y;
                c[2] = (int32_t)g->z;
            }
            c[3] = (int32_t)(L->pan * 4096.0f);
        }
        if (nv > MICRO_VARS)
            fprintf(stderr, "object %s has too many lvars %u (max %d)\n", object_name(obj), nv, MICRO_VARS);
        m->obj[i].vars = 0;
        for (v = 0; v < nv && m->obj[i].vars < MICRO_VARS; v++) {
            int32_t value;

            if (object_var_type(obj, v) != OBJ_VAR_INTEGER)
                continue;
            value = object_var_get(obj, (int32_t)v);
            if (value < -8192 || value > 8191)
                fprintf(stderr, "object %s lvar %u %s is %d, out of %d..%d\n", object_name(obj), v,
                        object_var_name(obj, v), value, -8192, 8191);
            m->obj[i].var[m->obj[i].vars++] = value;
        }
    }
}

void micro_restore_vars(const MicroSessions *ms, const char *name, Session *s)
{
    const MicroSession *m;
    uint32_t i;
    int n = find(ms, name);

    if (n < 0)
        return;
    m = &ms->slot[n];
    for (i = 0; i < s->count && i < m->objects; i++) {
        ScriptObject *obj = &s->obj[i];
        uint32_t v, k = 0, nv = object_var_count(obj);

        s->logic[i].status = m->obj[i].status;
        for (v = 0; v < nv && k < m->obj[i].vars; v++)
            if (object_var_type(obj, v) == OBJ_VAR_INTEGER)
                object_var_set(obj, (int32_t)v, m->obj[i].var[k++]);
    }
}

void micro_restore_coords(const MicroSessions *ms, const char *name, Session *s, int all)
{
    const MicroSession *m;
    uint32_t i, mega = 0;
    int n = find(ms, name);

    if (n < 0)
        return;
    m = &ms->slot[n];
    for (i = 0; i < s->count && i < m->objects; i++) {
        ObjectLogic *L = &s->logic[i];
        const int32_t *c;

        L->status = m->obj[i].status;
        if (L->image_type != 1 || L->mega == NULL || mega >= MICRO_MEGAS)
            continue;
        c = m->coords[mega++];
        if (!all && L->mega->exclusive_coords &&
            !(s->chi_id == (int32_t)i && s->chi.mode != CHI_FOLLOWING))
            continue;
        L->mega->x = (float)c[0];
        L->mega->y = (float)c[1];
        L->mega->z = (float)c[2];
        L->pan = (float)c[3] * 0.00024414062f;
    }
}
