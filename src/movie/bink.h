/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * bink.h
 *
 * Bink movies (.bik), as far as the two games use them: revisions f, g
 * and i, with one sound track or none. Read from the games' own
 * binkw32.dll. See docs/formats/bink.md.
 */
#ifndef ICB_MOVIE_BINK_H
#define ICB_MOVIE_BINK_H

#include <stddef.h>
#include <stdint.h>

typedef struct Bink Bink;

typedef struct {
    int      revision;            /* the letter after "BIK" */
    uint32_t width, height;
    uint32_t frames;
    uint32_t fps_num, fps_den;    /* frames a second */
    uint32_t rate;                /* of the sound; 0 without any */
    uint32_t channels;
} BinkInfo;

/* NULL, with a line on stderr, when it is not such a file. */
Bink *bink_open(const char *path);
Bink *bink_open_at(const char *path, uint32_t base);   /* one inside another file */
void  bink_close(Bink *b);
const BinkInfo *bink_info(const Bink *b);
/* Decodes the next frame. 0 at the end, or when the file is damaged.
 * *sound: its samples, channels interleaved, until the next call. */
int   bink_next(Bink *b, const int16_t **sound, size_t *samples);
/* The frame decoded last, onto a picture `stride` points wide, at
 * (x, y): 0xFFRRGGBB. What does not fit is left out. */
void  bink_draw(const Bink *b, uint32_t *screen, int stride, int lines, int x, int y);

/* bink_audio.c */
typedef struct BinkAudio BinkAudio;
BinkAudio *bink_audio_new(uint32_t rate, uint32_t channels);
void       bink_audio_free(BinkAudio *a);
/* Decodes a frame's sound into out, `room` samples (counting each
 * channel); returns how many there are. */
size_t     bink_audio_decode(BinkAudio *a, const uint8_t *data, size_t size, int16_t *out, size_t room);
size_t     bink_audio_block(const BinkAudio *a);   /* the most a block gives */

/* Bits come from the low end of 32-bit little endian words. Past the
 * end there are zeros, and `over` is set. */
typedef struct {
    const uint8_t *p;
    size_t   size, at;    /* bytes; at is the next word */
    uint32_t word;
    int      left;        /* bits of word not taken yet */
    int      over;
} BinkBits;

void     bink_bits_init(BinkBits *b, const uint8_t *p, size_t size);
uint32_t bink_bits(BinkBits *b, int n);   /* 0 to 32 of them */
void     bink_bits_align(BinkBits *b);    /* to the next word */

#endif
