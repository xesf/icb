/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * linked.h
 *
 * Linked data files: a file header, then a table of items sorted by name
 * hash. Text, objects, scripts, sound lists and the world files (floors,
 * barriers, features, routing...) all use it. See docs/formats/linked.md.
 */
#ifndef ICB_LINKED_H
#define ICB_LINKED_H

#include <stddef.h>
#include <stdint.h>

#define REV_HEADER_SIZE    0x34
#define LINKED_TABLE       0x3C   /* first item entry */
#define LINKED_ENTRY_SIZE  16

/* Flags byte at 0x38. */
#define LINKED_NOT_BY_NAME  0x01  /* the engine warns when fetched by name */
#define LINKED_NO_NAMES     0x02  /* items are known by hash only */

typedef struct {
    uint32_t version;       /* per file type; a build number for scripts */
    uint32_t type;          /* 4-byte tag ("LNKT", "LOBJ") or a number */
    uint32_t unknown[3];
    char     desc[33];      /* "Linked text", ... */
} RevHeader;

typedef struct {
    const uint8_t *data;    /* the whole file, not owned */
    size_t         len;
    RevHeader      header;
    uint32_t       count;
    uint8_t        flags;
} Linked;

enum {
    LINKED_OK = 0,
    LINKED_ERR_SHORT,
    LINKED_ERR_TABLE,
    LINKED_ERR_ITEM,
    LINKED_ERR_ORDER
};

void rev_header_parse(RevHeader *h, const uint8_t *data);
int linked_parse(Linked *l, const uint8_t *data, size_t len);
const char *linked_error(int err);

uint32_t linked_hash(const Linked *l, uint32_t i);
const uint8_t *linked_item(const Linked *l, uint32_t i, uint32_t *size);
const char *linked_name(const Linked *l, uint32_t i);
int32_t linked_find_hash(const Linked *l, uint32_t hash);
const uint8_t *linked_find_name(const Linked *l, const char *name);

#endif
