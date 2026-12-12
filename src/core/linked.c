/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * linked.c
 *
 * Linked data files (pxLinked_data_file in the engine's messages), the same
 * in both games. The engine uses the file in place: an item is the file
 * start plus the offset in its table entry. Here the file stays a byte
 * buffer, and every field is read little-endian through its offset.
 */
#include "linked.h"
#include "hash.h"

#include <string.h>

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static const uint8_t *entry(const Linked *l, uint32_t i)
{
    return l->data + LINKED_TABLE + (size_t)i * LINKED_ENTRY_SIZE;
}

void rev_header_parse(RevHeader *h, const uint8_t *data)
{
    h->version = rd32(data);
    h->type = rd32(data + 4);
    h->unknown[0] = rd32(data + 8);
    h->unknown[1] = rd32(data + 12);
    h->unknown[2] = rd32(data + 16);
    memcpy(h->desc, data + 20, 32);
    h->desc[32] = '\0';
}

/* Checks the table: every item inside the file, hashes in ascending order
 * (the lookup is a binary search). */
int linked_parse(Linked *l, const uint8_t *data, size_t len)
{
    uint32_t i;

    memset(l, 0, sizeof(*l));
    if (len < LINKED_TABLE)
        return LINKED_ERR_SHORT;
    l->data = data;
    l->len = len;
    rev_header_parse(&l->header, data);
    l->count = rd32(data + REV_HEADER_SIZE);
    l->flags = data[REV_HEADER_SIZE + 4];
    if (l->count > (len - LINKED_TABLE) / LINKED_ENTRY_SIZE)
        return LINKED_ERR_TABLE;
    for (i = 0; i < l->count; i++) {
        const uint8_t *e = entry(l, i);
        uint32_t off = rd32(e + 4), size = rd32(e + 8);

        if (off > len || size > len - off)
            return LINKED_ERR_ITEM;
        if (i > 0 && rd32(e + 12) < rd32(e - LINKED_ENTRY_SIZE + 12))
            return LINKED_ERR_ORDER;
    }
    return LINKED_OK;
}

const char *linked_error(int err)
{
    switch (err) {
    case LINKED_OK:        return "ok";
    case LINKED_ERR_SHORT: return "shorter than the header";
    case LINKED_ERR_TABLE: return "item table runs past the end";
    case LINKED_ERR_ITEM:  return "item runs past the end";
    case LINKED_ERR_ORDER: return "hashes not in ascending order";
    }
    return "unknown error";
}

uint32_t linked_hash(const Linked *l, uint32_t i)
{
    return rd32(entry(l, i) + 12);
}

const uint8_t *linked_item(const Linked *l, uint32_t i, uint32_t *size)
{
    const uint8_t *e = entry(l, i);

    if (size)
        *size = rd32(e + 8);
    return l->data + rd32(e + 4);
}

/* The stored name, or NULL when the file keeps hashes only. */
const char *linked_name(const Linked *l, uint32_t i)
{
    uint32_t off = rd32(entry(l, i));

    if ((l->flags & LINKED_NO_NAMES) || off >= l->len || !memchr(l->data + off, 0, l->len - off))
        return NULL;
    return (const char *)l->data + off;
}

/* ICB 0x480710, ED 0x47a0d0: binary search on the sorted hashes; -1 when absent. The
 * probe order is the engine's, so a file with equal hashes (none seen)
 * resolves to the same item. */
int32_t linked_find_hash(const Linked *l, uint32_t hash)
{
    uint32_t lo = 0, hi, mid, h;

    if (l->count == 0)
        return -1;
    hi = l->count - 1;
    mid = hi >> 1;
    h = linked_hash(l, mid);
    if (hash == h)
        return (int32_t)mid;
    while (hi != lo) {
        if (hash <= h) {
            hi = mid;
            mid = (lo + mid) >> 1;
        } else {
            lo = mid + 1;
            mid = (mid + 1 + hi) >> 1;
        }
        h = linked_hash(l, mid);
        if (hash == h)
            return (int32_t)mid;
    }
    return -1;
}

/* ICB 0x47ebb0, ED 0x4788c0: pxLinked_data_file::Fetch_item_by_name. NULL when absent. */
const uint8_t *linked_find_name(const Linked *l, const char *name)
{
    int32_t i = linked_find_hash(l, hash_string(name));

    return i < 0 ? NULL : linked_item(l, (uint32_t)i, NULL);
}
