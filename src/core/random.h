/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * random.h
 *
 * The C library random numbers of the original builds (Microsoft Visual
 * C++ rand/srand), so that scripts see the same sequences.
 */
#ifndef ICB_RANDOM_H
#define ICB_RANDOM_H

#include <stdint.h>

#define MSVC_RAND_MAX 0x7fff

void msvc_srand(uint32_t seed);
int msvc_rand(void);
/* The state, to repeat a sequence from a copy of it. */
uint32_t msvc_seed(void);

#endif
