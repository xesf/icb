/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * bink.c
 *
 * The file and the pictures. Addresses are those of El Dorado's
 * binkw32.dll, whose _ExpandBink and _ExpandPlane this follows. A
 * picture is three planes of 8 x 8 blocks. Before each row of blocks come
 * the values the row needs, sorted by kind into nine "bundles" (our
 * name), each with its own Huffman tree; the blocks then take from them.
 */
#include "bink.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/files.h"

/* --- bits --------------------------------------------------------------- */

void bink_bits_init(BinkBits *b, const uint8_t *p, size_t size)
{
    memset(b, 0, sizeof(*b));
    b->p = p;
    b->size = size;
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void next_word(BinkBits *b)
{
    uint8_t last[4] = { 0 };

    b->word = 0;
    b->left = 32;
    if (b->at + 4 <= b->size) {
        b->word = rd32(b->p + b->at);
    } else if (b->at < b->size) {
        memcpy(last, b->p + b->at, b->size - b->at);
        b->word = rd32(last);
    } else {
        b->over = 1;
        return;
    }
    b->at += 4;
}

uint32_t bink_bits(BinkBits *b, int n)
{
    uint32_t v = 0;
    int got = 0;

    while (got < n) {
        int k;

        if (b->left == 0)
            next_word(b);
        k = n - got < b->left ? n - got : b->left;
        v |= (k == 32 ? b->word : b->word & ((1u << k) - 1)) << got;
        b->word = k == 32 ? 0 : b->word >> k;
        b->left -= k;
        got += k;
    }
    return v;
}

void bink_bits_align(BinkBits *b)
{
    b->left = 0;
}

static int bit(BinkBits *b)
{
    return (int)bink_bits(b, 1);
}

/* --- Huffman trees ------------------------------------------------------ */

/* 0x1002a030: 16 trees of 16 symbols. A code: its length, and its bits,
 * the first one lowest. */
static const uint16_t codes[16][16] = {
    { 0x400, 0x401, 0x402, 0x403, 0x404, 0x405, 0x406, 0x407, 0x408, 0x409, 0x40a, 0x40b, 0x40c, 0x40d, 0x40e, 0x40f },
    { 0x100, 0x401, 0x503, 0x505, 0x507, 0x509, 0x50b, 0x50d, 0x50f, 0x513, 0x515, 0x517, 0x519, 0x51b, 0x51d, 0x51f },
    { 0x200, 0x202, 0x401, 0x409, 0x505, 0x515, 0x50d, 0x51d, 0x503, 0x513, 0x50b, 0x51b, 0x507, 0x517, 0x50f, 0x51f },
    { 0x200, 0x302, 0x306, 0x401, 0x409, 0x405, 0x50d, 0x51d, 0x503, 0x513, 0x50b, 0x51b, 0x507, 0x517, 0x50f, 0x51f },
    { 0x300, 0x304, 0x302, 0x306, 0x401, 0x409, 0x405, 0x40d, 0x503, 0x513, 0x50b, 0x51b, 0x507, 0x517, 0x50f, 0x51f },
    { 0x300, 0x304, 0x402, 0x40a, 0x406, 0x40e, 0x401, 0x409, 0x405, 0x40d, 0x403, 0x40b, 0x507, 0x517, 0x50f, 0x51f },
    { 0x200, 0x402, 0x40a, 0x406, 0x40e, 0x401, 0x409, 0x405, 0x40d, 0x403, 0x50b, 0x51b, 0x507, 0x517, 0x50f, 0x51f },
    { 0x100, 0x301, 0x305, 0x503, 0x513, 0x50b, 0x61b, 0x63b, 0x607, 0x627, 0x617, 0x637, 0x60f, 0x62f, 0x61f, 0x63f },
    { 0x100, 0x201, 0x503, 0x513, 0x60b, 0x62b, 0x61b, 0x63b, 0x607, 0x627, 0x617, 0x637, 0x60f, 0x62f, 0x61f, 0x63f },
    { 0x100, 0x301, 0x405, 0x40d, 0x503, 0x513, 0x50b, 0x51b, 0x607, 0x627, 0x617, 0x637, 0x60f, 0x62f, 0x61f, 0x63f },
    { 0x200, 0x202, 0x301, 0x405, 0x40d, 0x503, 0x513, 0x50b, 0x51b, 0x507, 0x617, 0x637, 0x60f, 0x62f, 0x61f, 0x63f },
    { 0x100, 0x401, 0x409, 0x405, 0x40d, 0x503, 0x513, 0x50b, 0x51b, 0x507, 0x617, 0x637, 0x60f, 0x62f, 0x61f, 0x63f },
    { 0x200, 0x202, 0x201, 0x503, 0x513, 0x50b, 0x61b, 0x63b, 0x607, 0x627, 0x617, 0x637, 0x60f, 0x62f, 0x61f, 0x63f },
    { 0x100, 0x301, 0x305, 0x303, 0x607, 0x627, 0x617, 0x637, 0x70f, 0x74f, 0x72f, 0x76f, 0x71f, 0x75f, 0x73f, 0x77f },
    { 0x100, 0x301, 0x305, 0x303, 0x507, 0x617, 0x737, 0x777, 0x70f, 0x74f, 0x72f, 0x76f, 0x71f, 0x75f, 0x73f, 0x77f },
    { 0x200, 0x202, 0x301, 0x305, 0x303, 0x607, 0x627, 0x617, 0x637, 0x60f, 0x72f, 0x76f, 0x71f, 0x75f, 0x73f, 0x77f },
};

/* By the next 7 bits: the length and the symbol, as the original packs
 * them. */
static uint8_t lookup[16][128];

typedef struct {
    uint8_t shape;        /* which of the 16 */
    uint8_t value[16];    /* what each symbol stands for */
} Tree;

static int tree_get(BinkBits *b, const Tree *t)
{
    uint32_t bits = 0;
    int n;

    for (n = 0; n < 7; n++) {
        bits |= (uint32_t)bit(b) << n;
        if (lookup[t->shape][bits] >> 4 == n + 1)
            return t->value[lookup[t->shape][bits] & 15];
    }
    return 0;   /* not reached: every pattern is a code */
}

/* 0x10004130: two sorted halves into one, a bit for each choice. */
static void merge(BinkBits *b, uint8_t *out, const uint8_t *in, int half)
{
    const uint8_t *first = in, *second = in + half;
    int n1 = half, n2 = half;

    do {
        if (!bit(b)) {
            *out++ = *first++;
            n1--;
        } else {
            *out++ = *second++;
            n2--;
        }
    } while (n1 && n2);
    while (n1--)
        *out++ = *first++;
    while (n2-- > 0)
        *out++ = *second++;
}

/* 0x10003cb0 */
static void tree_read(BinkBits *b, Tree *t)
{
    uint8_t a[16], c[16];
    int i, k, n;

    t->shape = (uint8_t)bink_bits(b, 4);
    if (t->shape == 0) {
        for (i = 0; i < 16; i++)
            t->value[i] = (uint8_t)i;
        return;
    }
    if (bit(b)) {
        /* The first few are said; the others follow in order. */
        uint32_t seen = 0;

        n = (int)bink_bits(b, 3);
        for (i = 0; i <= n; i++) {
            t->value[i] = (uint8_t)bink_bits(b, 4);
            seen |= 1u << t->value[i];
        }
        for (k = 0; k < 16 && i < 16; k++)
            if (!(seen >> k & 1))
                t->value[i++] = (uint8_t)k;
        for (; i < 16; i++)   /* one was said twice */
            t->value[i] = 0;
        return;
    }
    /* Shuffled: pairs, then merged into fours, eights and sixteen. */
    n = (int)bink_bits(b, 2);
    for (i = 0; i < 16; i += 2) {
        k = bit(b);
        a[i] = (uint8_t)(i + k);
        a[i + 1] = (uint8_t)(i + 1 - k);
    }
    for (k = 2; n--; k *= 2) {
        for (i = 0; i < 16; i += 2 * k)
            merge(b, c + i, a + i, k);
        memcpy(a, c, 16);
    }
    memcpy(t->value, a, 16);
}

/* --- the bundles -------------------------------------------------------- */

enum {
    B_TYPES, B_SUB_TYPES, B_COLOURS, B_PATTERNS, B_X, B_Y, B_INTRA_DC, B_INTER_DC, B_RUNS, BUNDLES
};

typedef struct {
    int      bits;        /* of a count */
    Tree     tree;
    int16_t *value;
    int      room, n, at; /* n values, the next one at `at` */
    int      ended;       /* no more in this plane */
} Bundle;

typedef struct {
    uint32_t w, h;        /* whole blocks */
    uint8_t *now, *before;
} Plane;

struct Bink {
    BinkInfo   info;
    FILE      *f;
    uint32_t  base;            /* where in the file the movie starts */
    uint32_t  *offset;    /* of the frames, and the end */
    uint32_t   next;
    uint8_t   *packet;
    size_t     packet_size;
    Plane      plane[3];
    Bundle     bundle[BUNDLES];
    Tree       high[16];      /* the colours' high half, by the last one */
    int        last_high;
    BinkAudio *audio;
    int16_t   *sound;
    size_t     sound_room;
    int        bad;
};

/* What _ExpandPlane hands to 0x10003be0: how many values a block takes,
 * at the most; 512 more are allowed for. */
static int count_bits(uint32_t width, int each)
{
    uint32_t most = 512 + (width >> 3) * (uint32_t)each - 1;
    int n = 0;

    while (most) {
        most >>= 1;
        n++;
    }
    return n;
}

static int put(Bink *b, Bundle *u, int v)
{
    if (u->n >= u->room) {
        b->bad = 1;
        return 0;
    }
    u->value[u->n++] = (int16_t)v;
    return 1;
}

static int get(Bink *b, int k)
{
    Bundle *u = &b->bundle[k];

    if (u->at >= u->n) {
        b->bad = 1;   /* the original reads on */
        return 0;
    }
    return u->value[u->at++];
}

/* Every reader starts so: nothing while some are left; a count of 0 ends
 * the bundle for this plane. */
static int count(BinkBits *in, Bundle *u)
{
    int n;

    if (u->ended || u->at < u->n)
        return 0;
    u->at = u->n = 0;
    n = (int)bink_bits(in, u->bits);
    if (n == 0)
        u->ended = 1;
    return n;
}

/* 0x10004250: block types. The symbols 12 to 15 repeat the last one. */
static void read_types(Bink *b, BinkBits *in, Bundle *u)
{
    static const uint8_t repeat[4] = { 4, 8, 12, 32 };   /* 0x100279d8 */
    int n = count(in, u), last = 0, i, v;

    if (n == 0)
        return;
    if (bit(in)) {
        v = (int)bink_bits(in, 4);
        while (n-- && put(b, u, v))
            ;
        return;
    }
    while (n > 0 && !b->bad) {
        v = tree_get(in, &u->tree);
        if (v < 12) {
            put(b, u, last = v);
            n--;
        } else {
            for (i = 0; i < repeat[v - 12]; i++)
                put(b, u, last);
            n -= repeat[v - 12];
        }
    }
    if (n < 0)
        b->bad = 1;
}

/* 0x100044f0, 0x100047e0: a colour is two halves; the high one's tree is
 * chosen by the last high one. The older revisions keep it signed. */
static void read_colours(Bink *b, BinkBits *in, Bundle *u)
{
    int n = count(in, u), same, v = 0;

    if (n == 0)
        return;
    same = bit(in);
    do {
        int high = tree_get(in, &b->high[b->last_high]);

        b->last_high = high;
        v = high << 4 | tree_get(in, &u->tree);
        if (b->info.revision < 'i')
            v = ((v & 0x80 ? -(v & 0x7F) : v & 0x7F) + 0x80) & 0xFF;
        put(b, u, v);
        n--;
    } while (n > 0 && !same && !b->bad);
    while (n-- > 0 && put(b, u, v))
        ;
}

/* 0x10004cc0: the two halves of a byte. */
static void read_patterns(Bink *b, BinkBits *in, Bundle *u)
{
    int n = count(in, u);

    while (n-- > 0 && !b->bad) {
        int low = tree_get(in, &u->tree);

        put(b, u, tree_get(in, &u->tree) << 4 | low);
    }
}

/* 0x10004eb0: motion, a sign after each that is not 0. */
static void read_motion(Bink *b, BinkBits *in, Bundle *u)
{
    int n = count(in, u), v;

    if (n == 0)
        return;
    if (bit(in)) {
        v = (int)bink_bits(in, 4);
        if (v && bit(in))
            v = -v;
        while (n-- && put(b, u, v))
            ;
        return;
    }
    while (n-- && !b->bad) {
        v = tree_get(in, &u->tree);
        if (v && bit(in))
            v = -v;
        put(b, u, v);
    }
}

/* 0x10005110: the blocks' mean: the first whole, then groups of 8
 * differences of so many bits. */
static void read_means(Bink *b, BinkBits *in, Bundle *u, int has_sign)
{
    int n = count(in, u), v, i;

    if (n == 0)
        return;
    v = (int)bink_bits(in, has_sign ? 10 : 11);
    if (has_sign && v && bit(in))
        v = -v;
    put(b, u, v);
    n--;
    while (n > 0 && !b->bad) {
        int group = n < 8 ? n : 8, bits = (int)bink_bits(in, 4);

        for (i = 0; i < group; i++) {
            if (bits) {
                int d = (int)bink_bits(in, bits);

                if (d && bit(in))
                    d = -d;
                v = (int16_t)(v + d);
            }
            put(b, u, v);
        }
        n -= group;
    }
}

/* 0x10004ac0 */
static void read_runs(Bink *b, BinkBits *in, Bundle *u)
{
    int n = count(in, u), v;

    if (n == 0)
        return;
    if (bit(in)) {
        v = (int)bink_bits(in, 4);
        while (n-- && put(b, u, v))
            ;
        return;
    }
    while (n-- && put(b, u, tree_get(in, &u->tree)))
        ;
}

/* --- blocks ------------------------------------------------------------- */

/* 0x100271e8: ways through a block. */
static const uint8_t paths[16][64] = {
    {  0,  8, 16, 24, 32, 40, 48, 56, 57, 49, 41, 33, 25, 17,  9,  1,  2, 10, 18, 26, 34, 42, 50, 58, 59, 51, 43, 35, 27, 19, 11,  3,
       4, 12, 20, 28, 36, 44, 52, 60, 61, 53, 45, 37, 29, 21, 13,  5,  6, 14, 22, 30, 38, 46, 54, 62, 63, 55, 47, 39, 31, 23, 15,  7 },
    { 59, 58, 57, 56, 48, 49, 50, 51, 43, 42, 41, 40, 32, 33, 34, 35, 27, 26, 25, 24, 16, 17, 18, 19, 11, 10,  9,  8,  0,  1,  2,  3,
       4,  5,  6,  7, 15, 14, 13, 12, 20, 21, 22, 23, 31, 30, 29, 28, 36, 37, 38, 39, 47, 46, 45, 44, 52, 53, 54, 55, 63, 62, 61, 60 },
    { 25, 17, 18, 26, 27, 19, 11,  3,  2, 10,  9,  1,  0,  8, 16, 24, 32, 40, 48, 56, 57, 49, 41, 42, 50, 58, 59, 51, 43, 35, 34, 33,
      29, 21, 22, 30, 31, 23, 15,  7,  6, 14, 13,  5,  4, 12, 20, 28, 36, 44, 52, 60, 61, 53, 45, 46, 54, 62, 63, 55, 47, 39, 38, 37 },
    {  3, 11,  2, 10,  1,  9,  0,  8, 16, 24, 17, 25, 18, 26, 19, 27, 35, 43, 34, 42, 33, 41, 32, 40, 48, 56, 49, 57, 50, 58, 51, 59,
      60, 52, 61, 53, 62, 54, 63, 55, 47, 39, 46, 38, 45, 37, 44, 36, 28, 20, 29, 21, 30, 22, 31, 23, 15,  7, 14,  6, 13,  5, 12,  4 },
    { 24, 25, 16, 17,  8,  9,  0,  1,  2,  3, 10, 11, 18, 19, 26, 27, 28, 29, 20, 21, 12, 13,  4,  5,  6,  7, 14, 15, 22, 23, 30, 31,
      39, 38, 47, 46, 55, 54, 63, 62, 61, 60, 53, 52, 45, 44, 37, 36, 35, 34, 43, 42, 51, 50, 59, 58, 57, 56, 49, 48, 41, 40, 33, 32 },
    {  0,  1,  2,  3,  8,  9, 10, 11, 16, 17, 18, 19, 24, 25, 26, 27, 32, 33, 34, 35, 40, 41, 42, 43, 48, 49, 50, 51, 56, 57, 58, 59,
       4,  5,  6,  7, 12, 13, 14, 15, 20, 21, 22, 23, 28, 29, 30, 31, 36, 37, 38, 39, 44, 45, 46, 47, 52, 53, 54, 55, 60, 61, 62, 63 },
    {  6,  7, 15, 14, 13,  5, 12,  4,  3, 11,  2, 10,  9,  1,  0,  8, 16, 24, 17, 25, 18, 26, 19, 27, 20, 28, 21, 29, 22, 30, 23, 31,
      39, 47, 38, 46, 37, 45, 36, 44, 35, 43, 34, 42, 33, 41, 32, 40, 49, 48, 56, 57, 58, 50, 59, 51, 60, 52, 61, 53, 54, 55, 63, 62 },
    {  0,  1,  2,  3,  4,  5,  6,  7, 15, 14, 13, 12, 11, 10,  9,  8, 16, 17, 18, 19, 20, 21, 22, 23, 31, 30, 29, 28, 27, 26, 25, 24,
      32, 33, 34, 35, 36, 37, 38, 39, 47, 46, 45, 44, 43, 42, 41, 40, 48, 49, 50, 51, 52, 53, 54, 55, 63, 62, 61, 60, 59, 58, 57, 56 },
    {  0,  8,  9,  1,  2,  3, 11, 10, 18, 19, 27, 26, 25, 17, 16, 24, 32, 40, 41, 33, 34, 35, 43, 42, 50, 49, 48, 56, 57, 58, 59, 51,
      52, 60, 61, 62, 63, 55, 54, 53, 45, 44, 36, 37, 38, 46, 47, 39, 31, 23, 22, 30, 29, 28, 20, 21, 13, 12,  4,  5,  6, 14, 15,  7 },
    { 24, 25, 16, 17,  8,  9,  0,  1,  2,  3, 10, 11, 18, 19, 26, 27, 28, 29, 20, 21, 12, 13,  4,  5,  6,  7, 14, 15, 22, 23, 30, 31,
      38, 39, 46, 47, 54, 55, 62, 63, 60, 61, 52, 53, 44, 45, 36, 37, 34, 35, 42, 43, 50, 51, 58, 59, 56, 57, 48, 49, 40, 41, 32, 33 },
    {  0,  8,  1,  9,  2, 10,  3, 11, 19, 27, 18, 26, 17, 25, 16, 24, 32, 40, 33, 41, 34, 42, 35, 43, 51, 59, 50, 58, 49, 57, 48, 56,
      60, 52, 61, 53, 62, 54, 63, 55, 47, 39, 46, 38, 45, 37, 44, 36, 31, 23, 30, 22, 29, 21, 28, 20, 12,  4, 13,  5, 14,  6, 15,  7 },
    {  0,  8, 16, 24, 25, 26, 27, 19, 11,  3,  2,  1,  9, 17, 18, 10,  4, 12, 20, 28, 29, 30, 31, 23, 15,  7,  6,  5, 13, 21, 22, 14,
      36, 44, 52, 60, 61, 62, 63, 55, 47, 39, 38, 37, 45, 53, 54, 46, 32, 40, 48, 56, 57, 58, 59, 51, 43, 35, 34, 33, 41, 49, 50, 42 },
    {  0,  8,  9,  1,  2,  3, 11, 10, 19, 27, 26, 18, 17, 16, 24, 25, 33, 32, 40, 41, 42, 34, 35, 43, 51, 59, 58, 50, 49, 57, 56, 48,
      52, 60, 61, 53, 54, 62, 63, 55, 47, 39, 38, 46, 45, 44, 36, 37, 29, 28, 20, 21, 22, 30, 31, 23, 14, 15,  7,  6,  5, 13, 12,  4 },
    { 24, 16,  8,  0,  1,  2,  3, 11, 19, 27, 26, 25, 17, 10,  9, 18, 28, 20, 12,  4,  5,  6,  7, 15, 23, 31, 30, 29, 21, 14, 13, 22,
      60, 52, 44, 36, 37, 38, 39, 47, 55, 63, 62, 61, 53, 46, 45, 54, 56, 48, 40, 32, 33, 34, 35, 43, 51, 59, 58, 57, 49, 42, 41, 50 },
    {  0,  8,  9,  1,  2, 10, 18, 17, 16, 24, 25, 26, 27, 19, 11,  3,  7,  6, 14, 15, 23, 22, 21, 13,  5,  4, 12, 20, 28, 29, 30, 31,
      63, 62, 54, 55, 47, 46, 45, 53, 61, 60, 52, 44, 36, 37, 38, 39, 56, 48, 49, 57, 58, 50, 42, 41, 40, 32, 33, 34, 35, 43, 51, 59 },
    {  0,  1,  8,  9, 16, 17, 24, 25, 32, 33, 40, 41, 48, 49, 56, 57, 58, 59, 50, 51, 42, 43, 34, 35, 26, 27, 18, 19, 10, 11,  2,  3,
       4,  5, 12, 13, 20, 21, 28, 29, 36, 37, 44, 45, 52, 53, 60, 61, 62, 63, 54, 55, 46, 47, 38, 39, 30, 31, 22, 23, 14, 15,  6,  7 }
};

/* The place of each coefficient, from how 0x1001abc0 puts them away. */
static const uint8_t place[64] = {
     0,  1,  8,  9,  2,  3, 10, 11,  4,  5, 12, 13,  6,  7, 14, 15, 20, 21, 28, 29, 22, 23, 30, 31, 16, 17, 24, 25, 32, 33, 40, 41,
    34, 35, 42, 43, 48, 49, 56, 57, 50, 51, 58, 59, 18, 19, 26, 27, 36, 37, 44, 45, 38, 39, 46, 47, 52, 53, 60, 61, 54, 55, 62, 63
};

/* The quantisers (0x100231dc, 0x100251dc) are each of these, in
 * sixteenths, by 16 scales and the transform's own factors, times 65536. */
static const uint8_t weight[2][64] = {
    { 16, 16, 16, 19, 16, 19, 22, 22, 22, 22, 26, 24, 26, 22, 22, 27, 27, 27, 26, 26, 26, 29, 29, 29, 27, 27, 27, 26, 34, 34, 34, 29,
      29, 29, 27, 27, 37, 34, 34, 32, 32, 29, 29, 38, 37, 35, 35, 34, 35, 40, 40, 40, 38, 38, 48, 48, 46, 46, 58, 56, 56, 69, 69, 83 },
    { 16, 17, 17, 18, 18, 18, 19, 19, 19, 19, 20, 20, 20, 20, 20, 21, 21, 21, 21, 21, 21, 22, 22, 22, 22, 22, 22, 22, 23, 23, 23, 23,
      23, 23, 23, 23, 24, 24, 24, 25, 24, 24, 24, 25, 26, 26, 26, 26, 25, 27, 27, 27, 27, 27, 28, 28, 28, 28, 30, 30, 30, 31, 31, 33 }
};
static int32_t quant[2][16][64];

static void tables(void)
{
    static const double scale[16] = { 1, 4 / 3.0, 5 / 3.0, 2, 8 / 3.0, 3.5, 4, 5, 6, 8, 12, 17, 22, 28, 34, 44 };
    /* 1, and cos(k pi / 16) sqrt(2) */
    static const double factor[8] = { 1.0, 1.3870398453221475, 1.3065629648763766, 1.1758756024193588, 1.0,
                                      0.7856949583871022, 0.5411961001461971, 0.2758993792829431 };
    /* Where the original's last digit is one more than this arithmetic
     * gives: kind << 10 | scale << 6 | place. */
    static const uint16_t one_more[] = {
        0x161, 0x1b0, 0x1b5, 0x1ca, 0x1d5, 0x1ea, 0x248, 0x258, 0x263, 0x299, 0x2b0, 0x2c2, 0x2c6, 0x2d4,
        0x2d8, 0x2dc, 0x2e1, 0x2e3, 0x325, 0x328, 0x333, 0x33b, 0x342, 0x34b, 0x34c, 0x354, 0x35d, 0x35f,
        0x370, 0x37c, 0x381, 0x38a, 0x38b, 0x391, 0x392, 0x393, 0x395, 0x399, 0x39a, 0x39d, 0x3aa, 0x3d5,
        0x3ea, 0x3ec, 0x3ee, 0x3f0, 0x412, 0x45b, 0x4e1, 0x522, 0x5d2, 0x621, 0x662, 0x67d, 0x683, 0x6a5,
        0x6a8, 0x6cd, 0x6d0, 0x6d2, 0x6d4, 0x6d9, 0x6eb, 0x70e, 0x713, 0x71a, 0x71e, 0x721, 0x76b, 0x770,
        0x771, 0x78a, 0x793, 0x796, 0x79a, 0x7a1, 0x7b6, 0x7cc, 0x7d1, 0x7d6, 0x7d9, 0x7db, 0x7e9, 0x7f7
    };
    static int made;
    int i, k, q;

    if (made)
        return;
    for (i = 0; i < 16; i++)
        for (k = 0; k < 16; k++) {
            int n = codes[i][k] >> 8, v = codes[i][k] & 0xFF;

            for (; v < 128; v += 1 << n)
                lookup[i][v] = (uint8_t)(n << 4 | k);
        }
    for (k = 0; k < 2; k++)
        for (q = 0; q < 16; q++)
            for (i = 0; i < 64; i++)
                quant[k][q][i] =
                    (int32_t)(weight[k][i] / 16.0 * factor[i & 7] * factor[i >> 3] * scale[q] * 65536 + 0.5);
    for (i = 0; i < (int)(sizeof(one_more) / sizeof(one_more[0])); i++)
        quant[one_more[i] >> 10][one_more[i] >> 6 & 15][one_more[i] & 63]++;
    made = 1;
}

/* 0x1001abc0: the coefficients after the first, the high bits first. The
 * list holds where to look: a group of 16, 4 groups or 4 coefficients,
 * or a single one. */
enum { L_SPLIT16, L_SPLIT4, L_FOUR, L_ONE };

typedef struct {
    int16_t item[192];    /* place << 2 | kind, 0 when done with */
    int     first, end;
} List;

static void list_start(List *l)
{
    l->first = l->end = 64;
    l->item[l->end++] = 4 << 2 | L_SPLIT16;
    l->item[l->end++] = 24 << 2 | L_SPLIT16;
    l->item[l->end++] = 44 << 2 | L_SPLIT16;
}

static void list_front(List *l, int at)
{
    if (l->first > 0)
        l->item[--l->first] = (int16_t)(at << 2 | L_ONE);
}

static void list_back(List *l, int item)
{
    if (l->end < 192)
        l->item[l->end++] = (int16_t)item;
}

static void read_coefficients(BinkBits *in, int16_t block[64])
{
    int bits = (int)bink_bits(in, 4), i, k;
    List l;

    list_start(&l);
    list_back(&l, 1 << 2 | L_ONE);
    list_back(&l, 2 << 2 | L_ONE);
    list_back(&l, 3 << 2 | L_ONE);
    while (bits-- > 0) {
        for (i = l.first; i < l.end;) {
            int at = l.item[i] >> 2, kind = l.item[i] & 3, v;

            if (l.item[i] == 0 || !bit(in)) {
                i++;
                continue;
            }
            if (kind == L_SPLIT4) {
                l.item[i] = (int16_t)(at << 2 | L_FOUR);
                for (k = 4; k < 16; k += 4)
                    list_back(&l, (at + k) << 2 | L_FOUR);
                continue;   /* this one is looked at again */
            }
            if (kind == L_ONE) {
                l.item[i++] = 0;
                v = (int)bink_bits(in, bits) | 1 << bits;
                block[place[at]] = (int16_t)(bit(in) ? -v : v);
                continue;
            }
            if (kind == L_SPLIT16)
                l.item[i] = (int16_t)((at + 4) << 2 | L_SPLIT4);
            else
                l.item[i++] = 0;
            for (k = 0; k < 4; k++, at++) {
                if (bit(in)) {
                    list_front(&l, at);
                } else {
                    v = (int)bink_bits(in, bits) | 1 << bits;
                    block[place[at]] = (int16_t)(bit(in) ? -v : v);
                }
            }
        }
    }
}

/* 0x1001b590: differences to add, a bit of them at a time, until `most`
 * steps are done. */
static void read_residue(BinkBits *in, int8_t block[64], int most)
{
    int bits = (int)bink_bits(in, 3), i, k, n = 0;
    uint8_t set[64];
    List l;

    list_start(&l);
    list_back(&l, 0 << 2 | L_FOUR);
    for (; bits >= 0; bits--) {
        int step = 1 << bits;

        for (i = 0; i < n; i++)
            if (bit(in)) {
                int8_t *v = &block[place[set[i]]];

                *v = (int8_t)(*v < 0 ? *v - step : *v + step);
                if (most-- == 0)
                    return;
            }
        for (i = l.first; i < l.end;) {
            int at = l.item[i] >> 2, kind = l.item[i] & 3, four;

            if (l.item[i] == 0 || !bit(in)) {
                i++;
                continue;
            }
            if (kind == L_SPLIT4) {
                l.item[i] = (int16_t)(at << 2 | L_FOUR);
                for (k = 4; k < 16; k += 4)
                    list_back(&l, (at + k) << 2 | L_FOUR);
                continue;
            }
            four = kind != L_ONE;
            if (kind == L_SPLIT16)
                l.item[i] = (int16_t)((at + 4) << 2 | L_SPLIT4);
            else
                l.item[i++] = 0;
            for (k = 0; k < (four ? 4 : 1); k++, at++) {
                if (four && bit(in)) {
                    list_front(&l, at);
                    continue;
                }
                if (n < 64)
                    set[n++] = (uint8_t)at;
                block[place[at]] = (int8_t)(bit(in) ? -step : step);
                if (most-- == 0)
                    return;
            }
        }
    }
}

/* The transform's two passes (0x10001860) are the same but for the end. */
#define MUL(a, k) ((int32_t)((uint32_t)(a) * (uint32_t)(k)) >> 11)
#define TRANSFORM(in, out, step, END) do { \
        int32_t a0 = in(0) + in(4), a1 = in(0) - in(4), a2 = in(2) + in(6), a3 = MUL(in(2) - in(6), 2896) - a2; \
        int32_t b0 = in(5) + in(3), b1 = in(5) - in(3), b2 = in(1) + in(7), b3 = in(1) - in(7); \
        int32_t d0 = b2 + b0, m = MUL(b3 + b1, 3784); \
        int32_t d1 = MUL(b1, -5352) - d0 + m, d2 = MUL(b2 - b0, 2896) - d1, d3 = MUL(b3, 2217) + d2 - m; \
        (out)[0] = END(a0 + a2 + d0); (out)[7 * (step)] = END(a0 + a2 - d0); \
        (out)[1 * (step)] = END(a1 + a3 + d1); (out)[6 * (step)] = END(a1 + a3 - d1); \
        (out)[2 * (step)] = END(a1 - a3 + d2); (out)[5 * (step)] = END(a1 - a3 - d2); \
        (out)[4 * (step)] = END(a0 - a2 + d3); (out)[3 * (step)] = END(a0 - a2 - d3); \
    } while (0)
#define KEEP(x)  (x)
#define ROUND(x) (((x) + 0x7F) >> 8)

/* Sums outside 0..255 are not cut: the caller keeps their low byte, as the
 * original does. */
static void transform(const int16_t block[64], const int32_t q[64], int32_t out[64])
{
    int32_t t[64];
    int i;

    for (i = 0; i < 8; i++) {
#define COLUMN(k) MUL(block[8 * (k) + i], q[8 * (k) + i])
        TRANSFORM(COLUMN, t + i, 8, KEEP);
    }
    for (i = 0; i < 8; i++) {
#define ROW(k) t[8 * i + (k)]
        TRANSFORM(ROW, out + 8 * i, 1, ROUND);
    }
}

/* The block types, in the order of the jump table 0x10003b9c. */
enum { T_SKIP, T_SCALED, T_MOTION, T_RUN, T_RESIDUE, T_INTRA, T_FILL, T_INTER, T_PATTERN, T_RAW };

/* The 64 points of the types that do not look at the last picture. */
static void draw_block(Bink *b, BinkBits *in, int type, uint8_t p[64])
{
    int i, k;

    switch (type) {
    case T_RUN: {
        const uint8_t *way = paths[bink_bits(in, 4)];

        for (i = 0; i < 63 && !b->bad;) {
            int one = bit(in), v = one ? get(b, B_COLOURS) : 0, n = get(b, B_RUNS) + 1;

            if (i + n > 64) {
                b->bad = 1;
                return;
            }
            while (n--)
                p[way[i++]] = (uint8_t)(one ? v : get(b, B_COLOURS));
        }
        if (i == 63)
            p[way[63]] = (uint8_t)get(b, B_COLOURS);
        break;
    }
    case T_INTRA: {
        int16_t block[64] = { 0 };
        int32_t out[64];

        block[0] = (int16_t)get(b, B_INTRA_DC);
        read_coefficients(in, block);
        transform(block, quant[0][bink_bits(in, 4)], out);
        for (i = 0; i < 64; i++)
            p[i] = (uint8_t)out[i];
        break;
    }
    case T_FILL:
        memset(p, get(b, B_COLOURS), 64);
        break;
    case T_PATTERN: {
        uint8_t c[2];

        c[0] = (uint8_t)get(b, B_COLOURS);
        c[1] = (uint8_t)get(b, B_COLOURS);
        for (i = 0; i < 8; i++) {
            int v = get(b, B_PATTERNS);

            for (k = 0; k < 8; k++)
                p[8 * i + k] = c[v >> k & 1];
        }
        break;
    }
    case T_RAW:
        for (i = 0; i < 64; i++)
            p[i] = (uint8_t)get(b, B_COLOURS);
        break;
    default:
        b->bad = 1;
    }
}

/* 0x10002610: _ExpandPlane. */
static void read_plane(Bink *b, BinkBits *in, Plane *pl)
{
    static const uint8_t bits_each[BUNDLES] = { 1, 1, 64, 8, 1, 1, 1, 1, 48 };
    uint32_t x, y, w = pl->w;
    int i, k;

    for (i = 0; i < BUNDLES; i++) {
        Bundle *u = &b->bundle[i];

        u->bits = count_bits(i == B_SUB_TYPES ? w >> 1 : w, bits_each[i]);
        u->n = u->at = u->ended = 0;
    }
    tree_read(in, &b->bundle[B_TYPES].tree);
    tree_read(in, &b->bundle[B_SUB_TYPES].tree);
    for (i = 0; i < 16; i++)
        tree_read(in, &b->high[i]);
    tree_read(in, &b->bundle[B_COLOURS].tree);
    b->last_high = 0;
    tree_read(in, &b->bundle[B_PATTERNS].tree);
    tree_read(in, &b->bundle[B_X].tree);
    tree_read(in, &b->bundle[B_Y].tree);
    tree_read(in, &b->bundle[B_RUNS].tree);

    for (y = 0; y < pl->h && !b->bad; y += 8) {
        read_types(b, in, &b->bundle[B_TYPES]);
        read_types(b, in, &b->bundle[B_SUB_TYPES]);
        read_colours(b, in, &b->bundle[B_COLOURS]);
        read_patterns(b, in, &b->bundle[B_PATTERNS]);
        read_motion(b, in, &b->bundle[B_X]);
        read_motion(b, in, &b->bundle[B_Y]);
        read_means(b, in, &b->bundle[B_INTRA_DC], 0);
        read_means(b, in, &b->bundle[B_INTER_DC], 1);
        read_runs(b, in, &b->bundle[B_RUNS]);
        for (x = 0; x < w && !b->bad; x += 8) {
            uint8_t *to = pl->now + y * w + x, p[64];
            const uint8_t *from = pl->before + y * w + x;
            int type = get(b, B_TYPES);

            if (type == T_SCALED) {
                /* Two rows and two columns; the second row finds it done. */
                if (!(y & 8)) {
                    type = get(b, B_SUB_TYPES);
                    if (type != T_RUN && type != T_INTRA && type != T_FILL && type != T_PATTERN && type != T_RAW)
                        b->bad = 1;
                    if (!b->bad)
                        draw_block(b, in, type, p);
                    if (b->bad || x + 16 > w || y + 16 > pl->h) {
                        b->bad = 1;
                        return;
                    }
                    for (i = 0; i < 16; i++)
                        for (k = 0; k < 16; k++)
                            to[(uint32_t)i * w + (uint32_t)k] = p[(i >> 1) * 8 + (k >> 1)];
                }
                x += 8;
                continue;
            }
            if (type == T_MOTION || type == T_RESIDUE || type == T_INTER) {
                int64_t at = (int64_t)(from - pl->before) + get(b, B_X);

                at += (int64_t)get(b, B_Y) * w;
                if (b->bad || at < 0 || at + 7 * (int64_t)w + 8 > (int64_t)w * pl->h) {
                    b->bad = 1;
                    return;
                }
                from = pl->before + at;
            }
            switch (type) {
            case T_SKIP:
            case T_MOTION:
                for (i = 0; i < 8; i++)
                    memcpy(p + 8 * i, from + (uint32_t)i * w, 8);
                break;
            case T_RESIDUE: {
                int8_t d[64] = { 0 };

                read_residue(in, d, (int)bink_bits(in, 7));
                for (i = 0; i < 64; i++)
                    p[i] = (uint8_t)(from[(uint32_t)(i >> 3) * w + (uint32_t)(i & 7)] + d[i]);
                break;
            }
            case T_INTER: {
                int16_t block[64] = { 0 };
                int32_t out[64];

                block[0] = (int16_t)get(b, B_INTER_DC);
                read_coefficients(in, block);
                transform(block, quant[1][bink_bits(in, 4)], out);
                for (i = 0; i < 64; i++)
                    p[i] = (uint8_t)(from[(uint32_t)(i >> 3) * w + (uint32_t)(i & 7)] + out[i]);
                break;
            }
            default:
                draw_block(b, in, type, p);
            }
            for (i = 0; i < 8; i++)
                memcpy(to + (uint32_t)i * w, p + 8 * i, 8);
        }
    }
    bink_bits_align(in);
    if (in->over)
        b->bad = 1;
}

/* --- the file ----------------------------------------------------------- */

static Bink *refuse(Bink *b, const char *path, const char *why)
{
    fprintf(stderr, "%s: %s\n", path, why);
    bink_close(b);
    return NULL;
}

Bink *bink_open(const char *path) { return bink_open_at(path, 0); }

Bink *bink_open_at(const char *path, uint32_t base)
{
    uint8_t h[44], t[12];
    uint32_t i, tracks, w, hh;
    Bink *b = calloc(1, sizeof(*b));

    if (b == NULL)
        return NULL;
    if ((b->f = file_open(path)) == NULL)
        return refuse(b, path, "not there");
    b->base = base;
    if (fseek(b->f, (long)base, SEEK_SET) != 0)
        return refuse(b, path, "damaged");
    if (fread(h, 1, 44, b->f) != 44 || memcmp(h, "BIK", 3) != 0)
        return refuse(b, path, "not a Bink movie");
    b->info.revision = h[3];
    b->info.frames = rd32(h + 8);
    b->info.width = w = rd32(h + 20);
    b->info.height = hh = rd32(h + 24);
    b->info.fps_num = rd32(h + 28);
    b->info.fps_den = rd32(h + 32);
    tracks = rd32(h + 40);
    if (h[3] != 'f' && h[3] != 'g' && h[3] != 'i')
        return refuse(b, path, "a Bink revision the games do not use");
    if (rd32(h + 36) != 0 || tracks > 1)
        return refuse(b, path, "a kind of Bink movie the games do not have");
    if (w == 0 || hh == 0 || w > 4096 || hh > 4096 || b->info.frames == 0 || b->info.frames > 1000000 ||
        b->info.fps_num == 0 || b->info.fps_den == 0)
        return refuse(b, path, "damaged");
    if (tracks) {
        /* The most samples a frame has, the rate and the flags, the id. */
        if (fread(t, 1, 12, b->f) != 12)
            return refuse(b, path, "damaged");
        b->info.rate = (uint32_t)t[4] | (uint32_t)t[5] << 8;
        b->info.channels = t[7] & 0x20 ? 2 : 1;
        if (t[7] & 0x10 || b->info.rate == 0)
            return refuse(b, path, "a kind of Bink sound the games do not have");
        if ((b->audio = bink_audio_new(b->info.rate, b->info.channels)) == NULL)
            return refuse(b, path, "no memory");
    }
    if ((b->offset = malloc((b->info.frames + 1) * sizeof(*b->offset))) == NULL)
        return refuse(b, path, "no memory");
    for (i = 0; i <= b->info.frames; i++) {
        if (fread(t, 1, 4, b->f) != 4)
            return refuse(b, path, "damaged");
        b->offset[i] = rd32(t) & ~1u;   /* bit 0: it needs no other */
        if (i && (b->offset[i] < b->offset[i - 1] || b->offset[i] - b->offset[i - 1] > 1u << 26))
            return refuse(b, path, "damaged");
    }
    for (i = 0; i < 3; i++) {
        Plane *p = &b->plane[i];

        p->w = ((i ? (w + 1) >> 1 : w) + 7) & ~7u;
        p->h = ((i ? (hh + 1) >> 1 : hh) + 7) & ~7u;
        /* The first picture is over black. */
        p->now = malloc((size_t)p->w * p->h);
        p->before = malloc((size_t)p->w * p->h);
        if (p->now == NULL || p->before == NULL)
            return refuse(b, path, "no memory");
        memset(p->now, i ? 128 : 16, (size_t)p->w * p->h);
        memset(p->before, i ? 128 : 16, (size_t)p->w * p->h);
    }
    for (i = 0; i < BUNDLES; i++) {
        /* As many as its count can say, and a repeat of 32. */
        b->bundle[i].room = (1 << count_bits(b->plane[0].w, i == B_COLOURS ? 64 : i == B_PATTERNS ? 8 : i == B_RUNS ? 48 : 1)) + 32;
        if ((b->bundle[i].value = malloc((size_t)b->bundle[i].room * sizeof(int16_t))) == NULL)
            return refuse(b, path, "no memory");
    }
    tables();
    return b;
}

void bink_close(Bink *b)
{
    int i;

    if (b == NULL)
        return;
    if (b->f)
        fclose(b->f);
    for (i = 0; i < 3; i++) {
        free(b->plane[i].now);
        free(b->plane[i].before);
    }
    for (i = 0; i < BUNDLES; i++)
        free(b->bundle[i].value);
    bink_audio_free(b->audio);
    free(b->offset);
    free(b->packet);
    free(b->sound);
    free(b);
}

const BinkInfo *bink_info(const Bink *b)
{
    return &b->info;
}

/* The sound of a frame: its size, how many bytes it makes, the blocks. */
static size_t read_sound(Bink *b, const uint8_t *p, size_t size, size_t *samples)
{
    size_t n, bytes;

    *samples = 0;
    if (size < 4 || (n = rd32(p)) > size - 4) {
        b->bad = 1;
        return 0;
    }
    if (n >= 4) {
        bytes = rd32(p + 4);
        if (bytes > 1u << 24) {
            b->bad = 1;
            return 0;
        }
        if (bytes / 2 + bink_audio_block(b->audio) > b->sound_room) {
            size_t room = bytes / 2 + bink_audio_block(b->audio);
            int16_t *s = realloc(b->sound, room * sizeof(*s));

            if (s == NULL) {
                b->bad = 1;
                return 0;
            }
            b->sound = s;
            b->sound_room = room;
        }
        *samples = bink_audio_decode(b->audio, p + 8, n - 4, b->sound, bytes / 2);
    }
    return 4 + n;
}

int bink_next(Bink *b, const int16_t **sound, size_t *samples)
{
    size_t size, at = 0, n = 0;
    BinkBits in;
    int i;

    if (sound)
        *sound = NULL;
    if (samples)
        *samples = 0;
    if (b->bad || b->next >= b->info.frames)
        return 0;
    size = b->offset[b->next + 1] - b->offset[b->next];
    if (size > b->packet_size) {
        uint8_t *p = realloc(b->packet, size);

        if (p == NULL)
            return 0;
        b->packet = p;
        b->packet_size = size;
    }
    if (fseek(b->f, (long)b->base + (long)b->offset[b->next], SEEK_SET) != 0 || fread(b->packet, 1, size, b->f) != size)
        return 0;
    b->next++;
    if (b->audio) {
        at = read_sound(b, b->packet, size, &n);
        if (sound)
            *sound = b->sound;
        if (samples)
            *samples = n;
    }
    for (i = 0; i < 3; i++) {
        uint8_t *t = b->plane[i].now;

        b->plane[i].now = b->plane[i].before;
        b->plane[i].before = t;
    }
    /* 0x10005440: _ExpandBink. Since revision i the first plane's size
     * goes before it. */
    if (size > at) {
        bink_bits_init(&in, b->packet + at, size - at);
        if (b->info.revision >= 'i')
            bink_bits(&in, 32);
        for (i = 0; i < 3 && !b->bad; i++)
            read_plane(b, &in, &b->plane[i]);
    }
    if (b->bad)
        fprintf(stderr, "Bink movie: frame %u is damaged\n", b->next - 1);
    return !b->bad;
}

/* 0x1000ab20 (_YUV_init): 15-bit fractions, cut toward 0. Brightness is
 * from 16 to 235; blue comes before red in the file. */
void bink_draw(const Bink *b, uint32_t *screen, int stride, int lines, int x, int y)
{
    static int32_t luma[256], red_v[256], green_v[256], green_u[256], blue_u[256];
    static int made;
    const Plane *l = &b->plane[0];
    const Plane *u = &b->plane[b->info.revision >= 'h' ? 2 : 1], *v = &b->plane[b->info.revision >= 'h' ? 1 : 2];
    int i, k;

    if (!made) {
        for (i = 0; i < 256; i++) {
            luma[i] = (i < 16 ? 0 : i > 235 ? 219 : i - 16) * 0x950A / 32768;
            red_v[i] = (i - 128) * 0xCC4B / 32768;
            green_v[i] = (i - 128) * 0x680F / 32768;
            green_u[i] = (i - 128) * 0x3225 / 32768;
            blue_u[i] = (i - 128) * 0x10235 / 32768;
        }
        made = 1;
    }
    for (i = 0; i < (int)b->info.height; i++) {
        const uint8_t *ly = l->now + (uint32_t)i * l->w, *uy = u->now + (uint32_t)(i >> 1) * u->w,
                      *vy = v->now + (uint32_t)(i >> 1) * v->w;

        if (y + i < 0 || y + i >= lines)
            continue;
        for (k = 0; k < (int)b->info.width; k++) {
            int c = luma[ly[k]], cu = uy[k >> 1], cv = vy[k >> 1];
            int r = c + red_v[cv], g = c - green_v[cv] - green_u[cu], bl = c + blue_u[cu];

            if (x + k < 0 || x + k >= stride)
                continue;
#define CUT(a) ((uint32_t)((a) < 0 ? 0 : (a) > 255 ? 255 : (a)))
            screen[(y + i) * stride + x + k] = 0xFF000000u | CUT(r) << 16 | CUT(g) << 8 | CUT(bl);
        }
    }
}
