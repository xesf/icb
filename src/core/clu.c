/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * clu.c
 *
 * CLU cluster container, the same in both games. The engine reads the
 * first 16 bytes to learn the header size (res_man::OpenFile), then the
 * whole header, and finds a file by walking the table for its hash
 * (res_man::GetFileHeader). All fields are little-endian.
 */
#include "clu.h"

#include <stdlib.h>
#include <string.h>

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Parses a header already in memory; the header is copied. */
int clu_parse(Clu *clu, const uint8_t *header, size_t len)
{
    uint32_t i;

    memset(clu, 0, sizeof(*clu));
    if (len < CLU_FIXED_SIZE)
        return CLU_ERR_SIZE;
    /* ICB 0x4669c0, ED 0x460040: the engine checks "CLU" and schema 2. */
    if (memcmp(header, "CLU", 4) != 0)
        return CLU_ERR_MAGIC;
    clu->schema = rd32(header + 4);
    if (clu->schema != CLU_SCHEMA)
        return CLU_ERR_SCHEMA;
    clu->header_size = rd32(header + 8);
    clu->count = rd32(header + 12);
    clu->cluster_hash = rd32(header + 16);
    clu->unknown_14 = (int32_t)rd32(header + 20);
    if (clu->header_size > len || clu->count > (clu->header_size - CLU_FIXED_SIZE) / CLU_ENTRY_SIZE)
        return CLU_ERR_SIZE;
    memcpy(clu->name, header + 0x18, CLU_NAME_SIZE);
    clu->name[CLU_NAME_SIZE] = '\0';

    clu->header = malloc(clu->header_size);
    clu->entries = calloc(clu->count ? clu->count : 1, sizeof(CluEntry));
    if (clu->header == NULL || clu->entries == NULL) {
        clu_free(clu);
        return CLU_ERR_MEMORY;
    }
    memcpy(clu->header, header, clu->header_size);

    for (i = 0; i < clu->count; i++) {
        const uint8_t *e = clu->header + CLU_FIXED_SIZE + i * CLU_ENTRY_SIZE;
        CluEntry *ce = &clu->entries[i];

        ce->name_offset = rd32(e);
        ce->size = rd32(e + 4);
        ce->offset = rd32(e + 8);
        ce->hash = rd32(e + 12);
        if (ce->name_offset < clu->header_size &&
            memchr(clu->header + ce->name_offset, 0, clu->header_size - ce->name_offset))
            ce->name = (const char *)clu->header + ce->name_offset;
    }
    return CLU_OK;
}

/* ICB 0x466810, ED 0x45fe60: res_man::OpenFile reads 16 bytes, then the header. */
int clu_read(Clu *clu, FILE *f)
{
    uint8_t fixed[16];
    uint8_t *buf;
    uint32_t size;
    int err;

    memset(clu, 0, sizeof(*clu));
    if (fread(fixed, 1, sizeof(fixed), f) != sizeof(fixed))
        return CLU_ERR_IO;
    if (memcmp(fixed, "CLU", 4) != 0)
        return CLU_ERR_MAGIC;
    size = rd32(fixed + 8);
    if (size < CLU_FIXED_SIZE || size > (64u << 20))
        return CLU_ERR_SIZE;
    buf = malloc(size);
    if (buf == NULL)
        return CLU_ERR_MEMORY;
    memcpy(buf, fixed, sizeof(fixed));
    if (fread(buf + sizeof(fixed), 1, size - sizeof(fixed), f) != size - sizeof(fixed)) {
        free(buf);
        return CLU_ERR_IO;
    }
    err = clu_parse(clu, buf, size);
    free(buf);
    return err;
}

void clu_free(Clu *clu)
{
    free(clu->header);
    free(clu->entries);
    memset(clu, 0, sizeof(*clu));
}

/* ICB 0x4669c0, ED 0x460040: the table walk of res_man::GetFileHeader. */
const CluEntry *clu_find(const Clu *clu, uint32_t hash)
{
    uint32_t i;

    for (i = 0; i < clu->count; i++)
        if (clu->entries[i].hash == hash)
            return &clu->entries[i];
    return NULL;
}

const char *clu_error(int err)
{
    switch (err) {
    case CLU_OK:         return "ok";
    case CLU_ERR_IO:     return "read error";
    case CLU_ERR_MAGIC:  return "not a CLU file";
    case CLU_ERR_SCHEMA: return "unknown schema";
    case CLU_ERR_SIZE:   return "bad header size or count";
    case CLU_ERR_NAME:   return "bad name";
    case CLU_ERR_MEMORY: return "out of memory";
    }
    return "unknown error";
}
