/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * bink_audio.c
 *
 * The sound of Bink movies. Addresses are those of El Dorado's
 * binkw32.dll (0x10019db0 to 0x1001a500). The channels lie interleaved in
 * one signal, so stereo is a signal of twice the rate. A block holds the
 * spectrum of a stretch of it, rough in 25 bands; blocks overlap by a
 * sixteenth. There is another kind of sound (flag 0x1000) that the games
 * do not use.
 */
#include "bink.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SIZE_MAX_ 4096   /* 2048 a channel */
#define BANDS     25

struct BinkAudio {
    int      size;                 /* of a block, all channels: a power of 2 */
    int      overlap;              /* size / 16 */
    int      bands;
    int      edge[BANDS + 1];      /* in frequencies */
    int      first;                /* no block before this one */
    float    scale;                /* 1 / sqrt(size) */
    int16_t  tail[SIZE_MAX_ / 16];
    float    re[SIZE_MAX_], im[SIZE_MAX_];
    float    c[SIZE_MAX_ / 2], s[SIZE_MAX_ / 2];
};

/* 0x10019db0 */
BinkAudio *bink_audio_new(uint32_t rate, uint32_t channels)
{
    /* Where bands end, in Hz (0x1002e0a8). */
    static const uint16_t limit[BANDS - 1] = { 100,  200,  300,  400,  510,  630,  770,  920,  1080, 1270, 1480,  1720,
                                               2000, 2320, 2700, 3150, 3700, 4400, 5300, 6400, 7700, 9500, 12000, 15500 };
    BinkAudio *a = calloc(1, sizeof(*a));
    uint32_t half;
    int i;

    if (a == NULL)
        return NULL;
    a->size = (rate >= 44100 ? 2048 : rate >= 22050 ? 1024 : 512) * (int)channels;
    a->overlap = a->size / 16;
    a->first = 1;
    a->scale = (float)(1.0 / sqrt((double)a->size));
    half = (rate * channels + 1) / 2;
    a->bands = 1;
    for (i = 0; i < BANDS - 1 && limit[i] < half; i++)
        a->edge[a->bands++] = (int)((uint32_t)limit[i] * (uint32_t)(a->size / 2) / half);
    a->edge[a->bands] = a->size / 2;
    for (i = 0; i < a->size / 2; i++) {
        a->c[i] = (float)cos(6.283185307179586 * i / a->size);
        a->s[i] = (float)sin(6.283185307179586 * i / a->size);
    }
    return a;
}

void bink_audio_free(BinkAudio *a)
{
    free(a);
}

size_t bink_audio_block(const BinkAudio *a)
{
    return (size_t)(a->size - a->overlap);
}

/* 0x1001a3f0: 5 bits of exponent, 23 of fraction, the sign. */
static float get_float(BinkBits *in)
{
    int e = (int)bink_bits(in, 5);
    double v = ldexp((double)bink_bits(in, 23), e - 23);

    return (float)(bink_bits(in, 1) ? -v : v);
}

/* The signal of a spectrum of size / 2 frequencies, both halves filled in
 * (the original's is a transform of the same size, 0x10017db0). */
static void to_signal(BinkAudio *a)
{
    int n = a->size, i, j, k, step;

    for (i = 1, j = 0; i < n; i++) {
        for (k = n >> 1; j & k; k >>= 1)
            j ^= k;
        j ^= k;
        if (i < j) {
            float t = a->re[i];

            a->re[i] = a->re[j], a->re[j] = t;
            t = a->im[i];
            a->im[i] = a->im[j], a->im[j] = t;
        }
    }
    for (k = 1, step = n / 2; k < n; k *= 2, step /= 2)
        for (i = 0; i < n; i += 2 * k)
            for (j = 0; j < k; j++) {
                float c = a->c[j * step], s = a->s[j * step];
                float *r0 = &a->re[i + j], *i0 = &a->im[i + j], *r1 = r0 + k, *i1 = i0 + k;
                float r = *r1 * c - *i1 * s, m = *r1 * s + *i1 * c;

                *r1 = *r0 - r, *i1 = *i0 - m;
                *r0 += r, *i0 += m;
            }
}

/* 0x10019fd0: a block's spectrum. The two lowest numbers are whole
 * floats: the mean, and the highest frequency. */
static void read_spectrum(BinkAudio *a, BinkBits *in)
{
    static const uint8_t runs[16] = { 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 16, 32, 64 };   /* 0x1002e234 */
    float level[BANDS];
    int n = a->size, i, band, end;
    float *re = a->re, *im = a->im;

    memset(re, 0, (size_t)n * sizeof(*re));
    memset(im, 0, (size_t)n * sizeof(*im));
    re[0] = get_float(in);
    re[n / 2] = get_float(in);
    for (i = 0; i < a->bands; i++)
        level[i] = (float)pow(10.0, bink_bits(in, 8) * (double)0.0664f);
    for (i = 2, band = 0; i < n && !in->over;) {
        int bits;

        end = i + 8 * (bink_bits(in, 1) ? runs[bink_bits(in, 4)] : 1);
        if (end > n)
            end = n;
        bits = (int)bink_bits(in, 4);
        for (; i < end; i++) {
            float v = 0.0f;

            if (bits) {
                int c = (int)bink_bits(in, bits);

                if (c && bink_bits(in, 1))
                    c = -c;
                while (band + 1 < a->bands && i / 2 >= a->edge[band + 1])
                    band++;
                v = (float)c * level[band];
            }
            /* The upper half mirrors the lower one. */
            if (i & 1)
                im[i / 2] = -v, im[n - i / 2] = v;
            else
                re[i / 2] = v, re[n - i / 2] = v;
        }
    }
}

static int16_t cut(float v)
{
    long i = lrintf(v);

    return (int16_t)(i < -32768 ? -32768 : i > 32767 ? 32767 : i);
}

/* v / n, rounded down. */
static int32_t share(int32_t v, int32_t n)
{
    return (v + 32768 * n) / n - 32768;
}

size_t bink_audio_decode(BinkAudio *a, const uint8_t *data, size_t size, int16_t *out, size_t room)
{
    size_t made = 0;
    BinkBits in;

    bink_bits_init(&in, data, size);
    while (made < room && in.at < size) {
        int i, keep = a->size - a->overlap;

        read_spectrum(a, &in);
        bink_bits_align(&in);
        to_signal(a);
        /* The caller has room for a whole block more. */
        for (i = 0; i < keep; i++) {
            int16_t v = cut(a->re[i] * a->scale);

            /* 0x10019ed0: from the last block's end into this one. */
            if (i < a->overlap && !a->first) {
                v = (int16_t)(share(a->tail[i] * (a->overlap - i), a->overlap) + share(v * i, a->overlap));
            }
            out[made + (size_t)i] = v;
        }
        for (i = 0; i < a->overlap; i++)
            a->tail[i] = cut(a->re[keep + i] * a->scale);
        a->first = 0;
        made += (size_t)keep;
    }
    return made < room ? made : room;
}
