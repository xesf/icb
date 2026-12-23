/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Bink movies: the bits, a small movie made here (blocks of one colour,
 * then nothing changes), damaged files, the pace, and a stream of sound in
 * the mixer. The games' own movies are compared with another decoder by
 * hand (docs/formats/bink.md). */
#include "../src/movie/bink.h"
#include "../src/movie/cinema.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static uint8_t file[4096];
static size_t bits_at;   /* where the next bit goes, from byte 0 of file */

static void put(uint32_t v, int n)
{
    for (; n > 0; n--, v >>= 1, bits_at++)
        if (v & 1)
            file[bits_at / 8] |= (uint8_t)(1 << bits_at % 8);
}

static void put32(size_t at, uint32_t v)
{
    file[at] = (uint8_t)v, file[at + 1] = (uint8_t)(v >> 8), file[at + 2] = (uint8_t)(v >> 16), file[at + 3] = (uint8_t)(v >> 24);
}

/* A plane of w x h of one type of block; for T_FILL, one colour. */
static void plane(int w, int h, int type, int colour)
{
    int i, blocks = w * h / 64, count = 10, x;

    /* The trees: all of the plain shape, 4 bits a symbol. */
    for (i = 0; i < 2 + 16 + 5; i++)
        put(0, 4);
    /* The first row: the types for all rows, all the same. */
    put((uint32_t)blocks, count);
    put(1, 1);
    put((uint32_t)type, 4);
    put(0, w == 8 ? 9 : 10);          /* no sub types: they are half as many */
    if (type == 6) {
        put((uint32_t)blocks, count);
        put(1, 1);
        put((uint32_t)colour >> 4, 4);
        put((uint32_t)colour & 15, 4);
    } else {
        put(0, count);
    }
    put(0, count);                    /* patterns */
    for (x = 0; x < 4; x++)
        put(0, count);                /* motion, means */
    put(0, count);                    /* runs */
    while (bits_at % 32)
        bits_at++;
}

/* Two frames of 16 x 16: grey 126 (Y 126), then the same again. */
static size_t make(void)
{
    size_t from = 44 + 3 * 4, f1, end;

    memset(file, 0, sizeof(file));
    memcpy(file, "BIKi", 4);
    put32(8, 2);
    put32(16, 2);
    put32(20, 16);
    put32(24, 16);
    put32(28, 25);
    put32(32, 1);
    bits_at = from * 8 + 32;
    plane(16, 16, 6, 126);
    plane(8, 8, 6, 128);
    plane(8, 8, 6, 128);
    f1 = bits_at / 8;
    bits_at += 32;
    plane(16, 16, 0, 0);
    plane(8, 8, 0, 0);
    plane(8, 8, 0, 0);
    end = bits_at / 8;
    put32(4, (uint32_t)end - 8);
    put32(44, (uint32_t)from | 1);
    put32(48, (uint32_t)f1);
    put32(52, (uint32_t)end);
    return end;
}

static const char *save(const char *path, size_t n)
{
    FILE *f = fopen(path, "wb");

    if (f) {
        fwrite(file, 1, n, f);
        fclose(f);
    }
    return path;
}

static void bits(void)
{
    static const uint8_t b[6] = { 0x21, 0x43, 0x65, 0x87, 0xA9, 0xCB };
    BinkBits in;

    bink_bits_init(&in, b, 6);
    CHECK(bink_bits(&in, 4) == 1 && bink_bits(&in, 8) == 0x32 && bink_bits(&in, 0) == 0);
    CHECK(bink_bits(&in, 24) == 0x987654 && !in.over);   /* over the word's end */
    bink_bits_align(&in);
    CHECK(bink_bits(&in, 1) == 0 && in.over);
}

static void movie(void)
{
    static uint32_t screen[16 * 16];
    size_t n = make(), i;
    Bink *b = bink_open(save("test_bink.bik", n));
    int frame;

    CHECK(b != NULL);
    if (b == NULL)
        return;
    CHECK(bink_info(b)->frames == 2 && bink_info(b)->width == 16 && bink_info(b)->rate == 0);
    for (frame = 0; frame < 2; frame++) {
        const int16_t *sound;
        size_t samples = 1;

        CHECK(bink_next(b, &sound, &samples) && samples == 0);
        memset(screen, 0, sizeof(screen));
        bink_draw(b, screen, 16, 16, 0, 0);
        /* (126 - 16) * 1.164 */
        CHECK(screen[0] == 0xFF808080u && screen[255] == 0xFF808080u);
        memset(screen, 0, sizeof(screen));
        bink_draw(b, screen, 16, 16, -8, 12);   /* partly outside */
        CHECK(screen[0] == 0 && screen[12 * 16] == 0xFF808080u && screen[12 * 16 + 8] == 0);
    }
    CHECK(!bink_next(b, NULL, NULL));
    bink_close(b);

    /* Damaged: it must refuse or stop, not fail. */
    for (i = 0; i < n; i++) {
        int k;

        make();
        file[i] ^= 0x55;
        if ((b = bink_open(save("test_bink.bik", n))) != NULL) {
            for (k = 0; k < 3 && bink_next(b, NULL, NULL); k++)
                ;
            bink_close(b);
        }
        make();
        if ((b = bink_open(save("test_bink.bik", i))) != NULL) {
            for (k = 0; k < 3 && bink_next(b, NULL, NULL); k++)
                ;
            CHECK(k < 2);
            bink_close(b);
        }
    }
}

static void pace(void)
{
    static uint32_t screen[640 * 480];
    Cinema c;

    make();
    save("gmovies/two.bik", make());
    CHECK(!cinema_open(&c, NULL, ".", "none", 0, 0));
    CHECK(cinema_open(&c, NULL, ".", "two", 0, 0));
    CHECK(cinema_step(&c, 1000, screen) == CINEMA_NEW && screen[240 * 640 + 320] == 0xFF808080u);
    CHECK(screen[0] == 0xFF000000u);
    CHECK(cinema_step(&c, 1039, screen) == CINEMA_SAME);
    CHECK(cinema_step(&c, 1040, screen) == CINEMA_NEW);
    CHECK(cinema_step(&c, 1080, screen) == CINEMA_END);
    CHECK(cinema_still(&c, 1080, screen) == CINEMA_NEW && cinema_still(&c, 1081, screen) == CINEMA_SAME);
    cinema_close(&c);
    /* What was there goes first: 62 steps of 16 ms. */
    memset(screen, 0xFF, sizeof(screen));
    CHECK(cinema_open(&c, NULL, ".", "two", 1, 1));
    CHECK(cinema_step(&c, 5000, screen) == CINEMA_SAME);
    CHECK(cinema_step(&c, 5016, screen) == CINEMA_NEW && screen[0] == 0xFFFBFBFBu);
    CHECK(cinema_step(&c, 5000 + 62 * 16, screen) == CINEMA_NEW && screen[240 * 640 + 320] == 0xFF808080u);
    /* Round and round. */
    CHECK(cinema_step(&c, 5000 + 62 * 16 + 40, screen) == CINEMA_NEW);
    CHECK(cinema_step(&c, 5000 + 62 * 16 + 80, screen) == CINEMA_NEW && c.frame == 1);
    cinema_close(&c);
    remove("gmovies/two.bik");
}

static void stream(void)
{
    static Mixer m;
    static float out[2 * 64];
    int16_t s[8] = { 16384, -16384, 16384, -16384, 0, 0, 0, 0 };
    int i;

    mixer_stream_open(&m, 100, 2);
    mixer_stream_push(&m, s, 4);
    mixer_stream_push(&m, s + 4, 4);
    mixer_render(&m, out, 8, 200);   /* twice as fine */
    CHECK(out[0] == 0.5f && out[1] == -0.5f && out[4] == 0.5f);
    CHECK(fabsf(out[6] - 0.25f) < 1e-6f && out[8] == 0.0f);
    for (i = 0; i < 40; i++) {       /* the ring goes round */
        mixer_stream_push(&m, s, 4);
        mixer_render(&m, out, 4, 200);
    }
    CHECK(m.stream.count <= 8 && out[2] == 0.5f);
    mixer_stream_close(&m);
    mixer_close(&m);
}

int main(void)
{
#ifdef _WIN32
    system("mkdir gmovies");
#else
    if (system("mkdir -p gmovies"))
        return 1;
#endif
    bits();
    movie();
    pace();
    stream();
    remove("test_bink.bik");
    remove("gmovies");
    return failures != 0;
}
