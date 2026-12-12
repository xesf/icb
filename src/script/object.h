/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * object.h
 *
 * Game objects: the items of a session's `objects` file. An object has
 * scripts, each filed under a name ("logic", "interact", "shot"...), and
 * local variables that its scripts read and write. The engine works on
 * the loaded file in place, so the variables live inside the item.
 * See docs/formats/objects.md.
 */
#ifndef ICB_SCRIPT_OBJECT_H
#define ICB_SCRIPT_OBJECT_H

#include <stdint.h>

/* Record header, 32 bytes, little-endian. */
#define OBJ_SIZE          0   /* size of the record */
#define OBJ_VAR_INFO      4   /* offset of the variable table: (name offset, type) */
#define OBJ_RESERVED      8   /* 0 in every record */
#define OBJ_SCRIPTS      12   /* offset of the script table: (script hash, name hash) */
#define OBJ_VARS         16   /* offset of the variable values */
#define OBJ_NAME         20   /* offset of the object name */
#define OBJ_VAR_COUNT    24
#define OBJ_SCRIPT_COUNT 28
#define OBJ_HEADER_SIZE  32

/* The first three scripts of every object, in this order. */
#define OBJ_SCRIPT_INIT             0  /* "InitScript" */
#define OBJ_SCRIPT_LOGIC_CONTEXT    1  /* "LogicContext": picks the logic script to run */
#define OBJ_SCRIPT_INTERACT_CONTEXT 2  /* "InteractContext" */

/* Variable types. */
#define OBJ_VAR_INTEGER 0
#define OBJ_VAR_STRING  1   /* the value is an offset of a text in the record */

typedef struct {
    uint8_t *data;   /* writable: variables are stored in the record */
    uint32_t size;
} ScriptObject;

int object_check(const ScriptObject *obj);
const char *object_name(const ScriptObject *obj);

uint32_t object_var_count(const ScriptObject *obj);
const char *object_var_name(const ScriptObject *obj, uint32_t i);
uint32_t object_var_type(const ScriptObject *obj, uint32_t i);
int32_t object_var_find(const ScriptObject *obj, const char *name);
uint8_t *object_var(const ScriptObject *obj, int32_t i);
int32_t object_var_get(const ScriptObject *obj, int32_t i);
void object_var_set(ScriptObject *obj, int32_t i, int32_t value);

uint32_t object_script_count(const ScriptObject *obj);
uint32_t object_script_hash(const ScriptObject *obj, uint32_t i);
uint32_t object_script_name_hash(const ScriptObject *obj, uint32_t i);
int32_t object_script_find(const ScriptObject *obj, uint32_t name_hash);

#endif
