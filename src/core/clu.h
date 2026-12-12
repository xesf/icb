/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * clu.h
 *
 * CLU cluster container: a header with a table of files, then the files.
 * See docs/formats/clu.md.
 */
#ifndef ICB_CLU_H
#define ICB_CLU_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define CLU_SCHEMA      2
#define CLU_FIXED_SIZE  0x54   /* header up to the file table */
#define CLU_ENTRY_SIZE  16
#define CLU_NAME_SIZE   (CLU_FIXED_SIZE - 0x18)

typedef struct {
    uint32_t    name_offset;  /* into the header; the name text is optional */
    uint32_t    size;
    uint32_t    offset;       /* from the start of the cluster file */
    uint32_t    hash;         /* hash_string() of the file name */
    const char *name;         /* NULL when the header holds no name */
} CluEntry;

typedef struct {
    uint32_t  schema;
    uint32_t  header_size;
    uint32_t  count;
    uint32_t  cluster_hash;
    int32_t   unknown_14;     /* -1 in every cluster seen so far */
    char      name[CLU_NAME_SIZE + 1];
    CluEntry *entries;
    uint8_t  *header;         /* the whole header, owned */
} Clu;

/* Error codes from clu_parse() and clu_read(). */
enum {
    CLU_OK = 0,
    CLU_ERR_IO,
    CLU_ERR_MAGIC,
    CLU_ERR_SCHEMA,
    CLU_ERR_SIZE,
    CLU_ERR_NAME,
    CLU_ERR_MEMORY
};

int clu_parse(Clu *clu, const uint8_t *header, size_t len);
int clu_read(Clu *clu, FILE *f);
void clu_free(Clu *clu);
const CluEntry *clu_find(const Clu *clu, uint32_t hash);
const char *clu_error(int err);

#endif
