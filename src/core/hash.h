/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * hash.h
 *
 * Name hashes. Every file and folder in the game data is found by the hash
 * of its name, and folders on disk are named after that hash.
 */
#ifndef ICB_HASH_H
#define ICB_HASH_H

#include <stdint.h>

/* Length of an encoded hash, without the terminator. */
#define HASH_NAME_LEN 7

uint32_t hash_string(const char *s);
void hash_encode(uint32_t hash, char out[HASH_NAME_LEN + 1]);
uint32_t hash_name(const char *s, char out[HASH_NAME_LEN + 1]);

/* The same hashed name? Folders on a disc can have them in lower case. */
int hash_name_same(const char *a, const char *b);

#endif
