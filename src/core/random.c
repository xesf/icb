/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * random.c
 *
 * Microsoft Visual C++ rand(): a linear congruential generator, x = x *
 * 214013 + 2531011, returning bits 16..30. The seed starts at 1. In Cold
 * Blood never calls srand(), so its sequence is the same on every run; El
 * Dorado seeds it with time(NULL) at start-up.
 */
#include "random.h"

static uint32_t holdrand = 1;

void msvc_srand(uint32_t seed)
{
    holdrand = seed;
}

int msvc_rand(void)
{
    holdrand = holdrand * 214013u + 2531011u;
    return (int)((holdrand >> 16) & MSVC_RAND_MAX);
}

uint32_t msvc_seed(void)
{
    return holdrand;
}
