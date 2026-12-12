/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * object.c
 *
 * Game object records, the same in both games. The engine reads them with
 * inline code at each use; the functions here give those reads one place.
 * Every read is bounds-checked against the record.
 */
#include "object.h"

#include <string.h>

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t field(const ScriptObject *obj, uint32_t at)
{
    return at <= obj->size && obj->size - at >= 4 ? rd32(obj->data + at) : 0;
}

static const char *text_at(const ScriptObject *obj, uint32_t at)
{
    if (at >= obj->size || !memchr(obj->data + at, 0, obj->size - at))
        return NULL;
    return (const char *)obj->data + at;
}

/* Checks that the tables fit in the record, as laid out by the script
 * compiler: header, scripts, values, variable table, name, variable names.
 * Returns 0 when the record is sound. */
int object_check(const ScriptObject *obj)
{
    uint32_t vars, scripts, info, n_vars, n_scripts, i;

    if (obj->size < OBJ_HEADER_SIZE || field(obj, OBJ_SIZE) != obj->size)
        return 1;
    vars = field(obj, OBJ_VARS);
    scripts = field(obj, OBJ_SCRIPTS);
    info = field(obj, OBJ_VAR_INFO);
    n_vars = field(obj, OBJ_VAR_COUNT);
    n_scripts = field(obj, OBJ_SCRIPT_COUNT);
    if (n_vars > obj->size / 4 || n_scripts > obj->size / 8)
        return 2;
    if (scripts > obj->size || obj->size - scripts < 8 * n_scripts ||
        vars > obj->size || obj->size - vars < 4 * n_vars ||
        info > obj->size || obj->size - info < 8 * n_vars)
        return 2;
    if (text_at(obj, field(obj, OBJ_NAME)) == NULL)
        return 3;
    for (i = 0; i < n_vars; i++) {
        if (object_var_name(obj, i) == NULL)
            return 4;
        if (object_var_type(obj, i) == OBJ_VAR_STRING &&
            text_at(obj, (uint32_t)object_var_get(obj, (int32_t)i)) == NULL)
            return 5;
    }
    return 0;
}

const char *object_name(const ScriptObject *obj)
{
    const char *s = text_at(obj, field(obj, OBJ_NAME));

    return s ? s : "?";
}

uint32_t object_var_count(const ScriptObject *obj)
{
    return field(obj, OBJ_VAR_COUNT);
}

const char *object_var_name(const ScriptObject *obj, uint32_t i)
{
    return text_at(obj, field(obj, field(obj, OBJ_VAR_INFO) + 8 * i));
}

uint32_t object_var_type(const ScriptObject *obj, uint32_t i)
{
    return field(obj, field(obj, OBJ_VAR_INFO) + 8 * i + 4);
}

/* The engine's inline lookup by name (for example "hits" in ICB 0x425420):
 * the first variable with that name, or -1. */
int32_t object_var_find(const ScriptObject *obj, const char *name)
{
    uint32_t i, n = object_var_count(obj);

    for (i = 0; i < n; i++) {
        const char *v = object_var_name(obj, i);

        if (v && strcmp(name, v) == 0)
            return (int32_t)i;
    }
    return -1;
}

/* Address of variable i in the record, or NULL. */
uint8_t *object_var(const ScriptObject *obj, int32_t i)
{
    uint32_t at = field(obj, OBJ_VARS) + 4u * (uint32_t)i;

    return i >= 0 && at <= obj->size && obj->size - at >= 4 ? obj->data + at : NULL;
}

int32_t object_var_get(const ScriptObject *obj, int32_t i)
{
    const uint8_t *v = object_var(obj, i);

    return v ? (int32_t)rd32(v) : 0;
}

void object_var_set(ScriptObject *obj, int32_t i, int32_t value)
{
    uint8_t *v = object_var(obj, i);
    uint32_t u = (uint32_t)value;

    if (v) {
        v[0] = (uint8_t)u;
        v[1] = (uint8_t)(u >> 8);
        v[2] = (uint8_t)(u >> 16);
        v[3] = (uint8_t)(u >> 24);
    }
}

uint32_t object_script_count(const ScriptObject *obj)
{
    return field(obj, OBJ_SCRIPT_COUNT);
}

/* Hash of script i in the session's `scripts` file. */
uint32_t object_script_hash(const ScriptObject *obj, uint32_t i)
{
    return field(obj, field(obj, OBJ_SCRIPTS) + 8 * i);
}

/* Hash of the name script i is filed under ("logic" = 0x76c3bf1e). */
uint32_t object_script_name_hash(const ScriptObject *obj, uint32_t i)
{
    return field(obj, field(obj, OBJ_SCRIPTS) + 8 * i + 4);
}

/* The script filed under a name hash, or -1: the linear search of
 * fn_call_socket (ICB 0x42d2c0). */
int32_t object_script_find(const ScriptObject *obj, uint32_t name_hash)
{
    uint32_t i, n = object_script_count(obj);

    for (i = 0; i < n; i++)
        if (object_script_name_hash(obj, i) == name_hash)
            return (int32_t)i;
    return -1;
}
