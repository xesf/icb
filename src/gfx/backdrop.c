/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * backdrop.c
 *
 * The camera background decoder (ICB 0x43e2e0 and the functions it
 * calls): baseline JPEG with little-endian segment lengths, no picture
 * size, no byte stuffing, one scan per component and the engine's own
 * integer inverse DCT. El Dorado's decoder is the same. See
 * docs/formats/backdrop.md.
 */
#include "backdrop.h"

#include <math.h>
#include <string.h>

#define BLOCKS_X (BACKDROP_W / 8)
#define BLOCKS_Y (BACKDROP_H / 8)
#define COMPONENTS 4

/* ICB 0x4a52d8: zigzag order to natural order. */
static const uint8_t zigzag[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

/* ICB 0x4a53d8, ED 0x49a3e0: natural order to zigzag order, for the quantisation
 * tables. Entry 41 is 21 where it should be 22, so the coefficient at
 * row 5, column 1 is scaled by the wrong quantiser; kept. */
static const uint8_t unzigzag[64] = {
    0,  1,  5,  6,  14, 15, 27, 28, 2,  4,  7,  13, 16, 26, 29, 42,
    3,  8,  12, 17, 25, 30, 41, 43, 9,  11, 18, 24, 31, 40, 44, 53,
    10, 19, 23, 32, 39, 45, 52, 54, 20, 21, 33, 38, 46, 51, 55, 60,
    21, 34, 37, 47, 50, 56, 59, 61, 35, 36, 48, 49, 57, 58, 62, 63,
};

/* ICB 0x4a54d8: the scale of each coefficient for the inverse DCT. */
static const double scale[64] = {
    0x1.0000000000000p-3, 0x1.7121a5527fe8cp-4, 0x1.87de2a6aea963p-4, 0x1.b36b92c91e7d0p-4,
    0x1.0000000000000p-3, 0x1.45d3819f43820p-3, 0x1.d906bcf328d46p-3, 0x1.cfefefc82ff28p-2,
    0x1.7121a5527fe8cp-4, 0x1.0a210181ef62bp-4, 0x1.1a855dec071b6p-4, 0x1.39eba4513c3f0p-4,
    0x1.7121a5527fe8cp-4, 0x1.d5d0b08498ed7p-4, 0x1.550870d950be0p-3, 0x1.4e7ae9144f0fbp-2,
    0x1.87de2a6aea963p-4, 0x1.1a855dec071b6p-4, 0x1.2bec333018867p-4, 0x1.4d41964ffbcc7p-4,
    0x1.87de2a6aea963p-4, 0x1.f2c0ce616fa26p-4, 0x1.6a09e667f3bcdp-3, 0x1.63150b15e8535p-2,
    0x1.b36b92c91e7d0p-4, 0x1.39eba4513c3f0p-4, 0x1.4d41964ffbcc7p-4, 0x1.724b6105c2f32p-4,
    0x1.b36b92c91e7d0p-4, 0x1.1517a7bdb3895p-3, 0x1.92469c0dcf32ep-3, 0x1.8a8bd3ded9c49p-2,
    0x1.0000000000000p-3, 0x1.7121a5527fe8cp-4, 0x1.87de2a6aea963p-4, 0x1.b36b92c91e7d0p-4,
    0x1.0000000000000p-3, 0x1.45d3819f43820p-3, 0x1.d906bcf328d46p-3, 0x1.cfefefc82ff28p-2,
    0x1.45d3819f43820p-3, 0x1.d5d0b08498ed7p-4, 0x1.f2c0ce616fa26p-4, 0x1.1517a7bdb3895p-3,
    0x1.45d3819f43820p-3, 0x1.9eb2b5dd4f934p-3, 0x1.2d062ef88e319p-2, 0x1.273d748a2787dp-1,
    0x1.d906bcf328d46p-3, 0x1.550870d950be0p-3, 0x1.6a09e667f3bcdp-3, 0x1.92469c0dcf32ep-3,
    0x1.d906bcf328d46p-3, 0x1.2d062ef88e319p-2, 0x1.b504f333f9de6p-2, 0x1.ac9f440aaf0f1p-1,
    0x1.cfefefc82ff28p-2, 0x1.4e7ae9144f0fbp-2, 0x1.63150b15e8535p-2, 0x1.8a8bd3ded9c49p-2,
    0x1.cfefefc82ff28p-2, 0x1.273d748a2787dp-1, 0x1.ac9f440aaf0f1p-1, 0x1.a462e31bdae81p+0,
};

typedef struct {
    uint16_t maxcode_set;   /* unused; keeps the layout readable */
    int32_t  maxcode[16];   /* last code of each length, -1 if none */
    int32_t  mincode[16];   /* first code of each length, 257 if none */
    uint8_t  valptr[16];
    uint8_t  values[256];
} Huffman;

typedef struct {
    uint32_t data;   /* 0x43e440: the bit reader, no byte stuffing */
    int      bits;
    const uint8_t *p, *end;
} Bits;

typedef struct {
    int32_t  quant[64];   /* 0x43e740: q * scale * 4096, natural order */
    int      present;
} Quant;

typedef struct {
    uint32_t quant;       /* table number */
    int32_t  dc;          /* the last DC value */
    uint8_t *plane;       /* BACKDROP_W x BACKDROP_H samples */
} Component;

typedef struct {
    Huffman    dc[4], ac[4];
    Quant      q[4];
    Component  comp[COMPONENTS];
    uint8_t    id[COMPONENTS];
    int        ncomp;
    int32_t    k_c4, k_c2, k_c6;   /* the IDCT's constants */
} Decoder;

static int asr(int32_t v, int n)
{
    return v >= 0 ? v >> n : -(int)((-(int64_t)v - 1) >> n) - 1;
}

static int32_t mul(int32_t a, int32_t b)
{
    return (int32_t)(uint32_t)((uint32_t)a * (uint32_t)b);
}

static int bit(Bits *b)
{
    if (b->bits == 0) {
        b->data = b->p < b->end ? *b->p : 0;
        b->p++;
        b->bits = 8;
    }
    b->bits--;
    return (b->data >> b->bits) & 1;
}

/* ICB 0x43e490 */
static uint32_t get_bits(Bits *b, int n)
{
    uint32_t v = 0;

    while (n-- > 0)
        v = v << 1 | (uint32_t)bit(b);
    return v;
}

/* ICB 0x43e560, ED 0x442da0: the canonical codes from the counts of each length. */
static void huffman_build(Huffman *h, const uint8_t counts[16])
{
    int code = 0, k = 0, len;

    for (len = 0; len < 16; len++) {
        if (counts[len]) {
            h->valptr[len] = (uint8_t)k;
            h->mincode[len] = code;
            code += counts[len];
            k += counts[len];
            h->maxcode[len] = code - 1;
        } else {
            h->valptr[len] = 0;
            h->maxcode[len] = -1;
            h->mincode[len] = 257;
        }
        code <<= 1;
    }
}

/* ICB 0x43e660, ED 0x442ea0 */
static int huffman_decode(const Huffman *h, Bits *b)
{
    int32_t code = bit(b);
    int k = 0;

    while (code > h->maxcode[k] && k < 15) {
        code = code << 1 | bit(b);
        k++;
    }
    return h->values[(uint8_t)(h->valptr[k] + code - h->mincode[k])];
}

static int32_t extend(uint32_t v, int n)
{
    if (n == 0)
        return 0;
    if (v < (1u << (n - 1)))
        return (int32_t)v - (1 << n) + 1;
    return (int32_t)v;
}

/* ICB 0x43e940, ED 0x443180: the inverse DCT of one block, with the coefficients
 * dequantised on the way, into 8 x 8 samples. */
static void idct(const Decoder *d, const int16_t c[64], const int32_t q[64], uint8_t *out, int stride)
{
    int32_t t[64];
    int r, i;

    for (r = 0; r < 8; r++) {
        const int16_t *e = c + 8 * r;
        const int32_t *k = q + 8 * r;
        int32_t *o = t + 8 * r;

        if ((e[1] | e[2] | e[3] | e[4] | e[5] | e[6] | e[7]) == 0) {
            int32_t v = mul(k[0], e[0]);

            for (i = 0; i < 8; i++)
                o[i] = v;
            continue;
        }
        {
            int32_t x0 = mul(k[0], e[0]), x4 = mul(e[4], k[4]), x2 = mul(e[2], k[2]), x6 = mul(e[6], k[6]);
            int32_t x1 = mul(e[1], k[1]), x5 = mul(e[5], k[5]), x3 = mul(e[3], k[3]), x7 = mul(e[7], k[7]);
            int32_t z13 = x5 + x3, z11 = x7 + x1;
            int32_t a = asr(mul(d->k_c6, x5 - x3), 6);
            int32_t b = asr(mul(d->k_c2, x1 - x7), 6);
            int32_t s10 = x4 + x0, s11 = x0 - x4;
            int32_t m = asr(mul(d->k_c4, a + b), 6);
            int32_t u = b + m - a;
            int32_t w = asr(mul(d->k_c4, x2 - x6), 6);
            int32_t z = asr(mul(d->k_c4, z11 - z13), 6);
            int32_t s13 = x2 + w + x6;
            int32_t v = z + m, y = u + z, s7 = z13 + u + z11;

            o[0] = s7 + s13 + s10;
            o[1] = w + s11 + y;
            o[2] = s11 - w + v;
            o[3] = m + s10 - s13;
            o[4] = s10 - s13 - m;
            o[5] = (s11 - w) - v;
            o[6] = (w + s11) - y;
            o[7] = s13 + s10 - s7;
        }
    }
    for (i = 0; i < 8; i++) {
        int32_t r0 = t[i], r1 = t[8 + i], r2 = t[16 + i], r3 = t[24 + i];
        int32_t r4 = t[32 + i], r5 = t[40 + i], r6 = t[48 + i], r7 = t[56 + i];
        int32_t z13 = r3 + r5, z11 = r7 + r1;
        int32_t b = asr(mul(d->k_c2, r1 - r7), 6);
        int32_t a = asr(mul(d->k_c6, r5 - r3), 6);
        int32_t m = asr(mul(d->k_c4, a + b), 6);
        int32_t z = asr(mul(d->k_c4, z11 - z13), 6);
        int32_t u = b + m - a;
        int32_t w = asr(mul(d->k_c4, r2 - r6), 6);
        int32_t s0 = r4 + r0 + 526336, s1 = r0 - r4 + 526336;   /* 128.5 * 4096 */
        int32_t s13 = r2 + w + r6;
        int32_t v = z + m, y = u + z, s7 = z13 + u + z11;
        int32_t o[8];

        o[0] = s7 + s0 + s13;
        o[1] = y + (s1 + w);
        o[2] = (s1 - w) + v;
        o[3] = (s0 - s13) + m;
        o[4] = (s0 - s13) - m;
        o[5] = (s1 - w) - v;
        o[6] = (s1 + w) - y;
        o[7] = (s0 + s13) - s7;
        for (r = 0; r < 8; r++) {
            int x = asr(o[r], 12);

            out[r * stride + i] = (uint8_t)(x < 0 ? 0 : x > 255 ? 255 : x);
        }
    }
}

/* ICB 0x43ef80, ED 0x4437c0: one block of a component. */
static void decode_block(Decoder *d, Component *c, const Huffman *dc, const Huffman *ac, Bits *b, int bx, int by)
{
    int16_t coef[64];
    int n, k;

    memset(coef, 0, sizeof(coef));
    n = huffman_decode(dc, b);
    c->dc += extend(get_bits(b, n), n);
    coef[0] = (int16_t)c->dc;
    for (k = 1; k < 64; k++) {
        int rs = huffman_decode(ac, b), s = rs & 15, r = rs >> 4;

        if (s == 0) {
            if (r != 15)
                break;
            k += 15;
            continue;
        }
        k += r;
        if (k > 63)
            break;
        coef[zigzag[k]] = (int16_t)extend(get_bits(b, s), s);
    }
    idct(d, coef, d->q[c->quant & 3].quant, c->plane + (by * 8) * BACKDROP_W + bx * 8, BACKDROP_W);
}

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static int find(const Decoder *d, uint8_t id)
{
    int i;

    for (i = 0; i < d->ncomp; i++)
        if (d->id[i] == id)
            return i;
    return -1;
}

/* ICB 0x43e2e0 and 0x43dd00 (ED 0x442520): the segments, read until EOI. Between
 * segments, bytes up to the next 0xff are skipped. */
int backdrop_decode(const uint8_t *data, uint32_t size, uint32_t *pixels)
{
    static uint8_t planes[COMPONENTS][BACKDROP_W * BACKDROP_H];
    static Decoder dec;
    Decoder *d = &dec;
    const uint8_t *p = data, *end = data + size;
    double pi = acos(-1.0);   /* ICB 0x43e800 */
    int i, ok = 0;

    memset(d, 0, sizeof(*d));
    /* ICB 0x43e830, 0x43e860, 0x43e890 */
    d->k_c4 = (int32_t)(cos(pi * 0.25) * 64.0);
    d->k_c2 = (int32_t)(32.0 / cos(pi * 0.125));
    d->k_c6 = (int32_t)(32.0 / cos(pi * 0.375));
    for (i = 0; i < COMPONENTS; i++) {
        d->comp[i].plane = planes[i];
        memset(planes[i], 0, sizeof(planes[i]));
    }
    while (p + 1 < end) {
        uint8_t m;

        if (*p++ != 0xff)
            continue;
        m = *p++;
        switch (m) {
        case 0xd8:   /* SOI */
            break;
        case 0xd9:   /* EOI */
            ok = 1;
            goto done;
        case 0xc0:
        case 0xc1:   /* SOF: length, precision, then no picture size */
            if (p + 4 > end)
                goto done;
            d->ncomp = p[3] < COMPONENTS ? p[3] : COMPONENTS;
            p += 4;
            for (i = 0; i < d->ncomp && p + 3 <= end; i++, p += 3) {
                d->id[i] = p[0];   /* p[1]: sampling, always 1 x 1 */
                d->comp[i].quant = p[2];
            }
            break;
        case 0xc4: case 0xc9: case 0xca: case 0xcb: case 0xcd: case 0xce: {   /* DHT */
            int len;

            if (p + 2 > end)
                goto done;
            len = le16(p) - 2;
            p += 2;
            while (len > 0 && p + 17 <= end) {
                uint8_t tc = *p++;
                Huffman *h = (tc & 0xf0) ? &d->ac[tc & 3] : &d->dc[tc & 3];
                int n = 0;

                for (i = 0; i < 16; i++)
                    n += p[i];
                if (n > 256 || p + 16 + n > end)
                    goto done;
                huffman_build(h, p);
                memcpy(h->values, p + 16, (size_t)n);
                p += 16 + n;
                len -= 17 + n;
            }
            break;
        }
        case 0xdb: {   /* DQT: 8-bit tables */
            int len;

            if (p + 2 > end)
                goto done;
            len = le16(p) - 2;
            p += 2;
            while (len > 0 && p + 65 <= end) {
                uint8_t pq = *p++;
                Quant *q = &d->q[pq & 3];

                len--;
                if ((pq >> 4) == 0)
                    len -= 64;
                else if ((pq >> 4) == 1)
                    len -= 128;
                for (i = 0; i < 64; i++)   /* ICB 0x43e740, ED 0x442f80 */
                    q->quant[i] = (int32_t)((double)p[unzigzag[i]] * scale[i] * 4096.0);
                q->present = 1;
                p += 64;
            }
            break;
        }
        case 0xda: {   /* SOS: one component a scan */
            int n, c = -1, x, y;
            uint8_t tables = 0;
            Bits b;

            if (p + 3 > end)
                goto done;
            n = p[2];
            p += 3;
            for (i = 0; i < n && p + 2 <= end; i++, p += 2) {
                if (i == 0) {
                    c = find(d, p[0]);
                    tables = p[1];
                }
            }
            p += 3;
            if (c < 0 || p > end)
                goto done;
            d->comp[c].dc = 0;
            memset(&b, 0, sizeof(b));
            b.p = p;
            b.end = end;
            for (y = 0; y < BLOCKS_Y; y++)
                for (x = 0; x < BLOCKS_X; x++)
                    decode_block(d, &d->comp[c], &d->dc[tables >> 4 & 3], &d->ac[tables & 3], &b, x, y);
            p = b.p;
            break;
        }
        default:   /* "unknown/unsupported marker" */
            goto done;
        }
    }
done:
    /* ICB 0x43f3f0, ED 0x443c30: YCbCr to RGB. */
    for (i = 0; i < BACKDROP_W * BACKDROP_H; i++) {
        int y = planes[0][i], cb = planes[1][i] - 128, cr = planes[2][i] - 128;
        int r = y + asr(5743 * cr + 2048, 12);
        int g = y - asr(2925 * cr + 1410 * cb + 2048, 12);
        int bl = y + asr(7258 * cb + 2048, 12);

        r = r < 0 ? 0 : r > 255 ? 255 : r;
        g = g < 0 ? 0 : g > 255 ? 255 : g;
        bl = bl < 0 ? 0 : bl > 255 ? 255 : bl;
        pixels[i] = 0xff000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)bl;
    }
    return ok;
}
