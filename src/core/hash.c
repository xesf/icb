/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * hash.c
 *
 * Name hashes, the same in both games.
 *
 * A name hashes to h = h * 131 + c over its bytes, with c read as a signed
 * char. The hash becomes a 7-character name of 5-bit digits from
 * "A-Z0-5": six digits for bits 31..2, then one for bits 1..0. The files on
 * the GOG and CD releases carry these names in lower case.
 */
#include "hash.h"

#include <ctype.h>

#include <stddef.h>

static const char hash_digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ012345";

/* ICB 0x4802d0, ED 0x479c90 */
uint32_t hash_string(const char *s)
{
    uint32_t h = 0;

    if (s == NULL)
        return 0;
    for (; *s; s++)
        h = h * 131u + (uint32_t)(int32_t)(signed char)*s;
    return h;
}

/* ICB 0x4803a0, ED 0x479d60 */
void hash_encode(uint32_t hash, char out[HASH_NAME_LEN + 1])
{
    out[0] = hash_digits[hash >> 27];
    out[1] = hash_digits[(hash >> 22) & 31];
    out[2] = hash_digits[(hash >> 17) & 31];
    out[3] = hash_digits[(hash >> 12) & 31];
    out[4] = hash_digits[(hash >> 7) & 31];
    out[5] = hash_digits[(hash >> 2) & 31];
    out[6] = hash_digits[hash & 3];
    out[7] = '\0';
}

/* ICB 0x480300, ED 0x479cc0 */
uint32_t hash_name(const char *s, char out[HASH_NAME_LEN + 1])
{
    uint32_t h = hash_string(s);

    hash_encode(h, out);
    return h;
}

int hash_name_same(const char *a, const char *b)
{
    for (; *a && tolower((unsigned char)*a) == tolower((unsigned char)*b); a++, b++)
        ;
    return *a == *b;
}
