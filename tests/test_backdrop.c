/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The camera background decoder, on a hand-made picture: one Huffman
 * code for "no change" and one for a DC step of 8; every AC is an
 * end-of-block. DC values are differences: the first luma block steps
 * up by 8 and comes out 129, the second steps back and the rest are 128. */
#include "../src/gfx/backdrop.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static uint8_t buf[16384];
static uint32_t px[BACKDROP_W * BACKDROP_H];
static size_t n;
static uint32_t acc;
static int nbits;

static void byte(uint8_t b) { buf[n++] = b; }
static void le16(uint32_t v) { byte((uint8_t)v), byte((uint8_t)(v >> 8)); }

static void bits(uint32_t v, int count)
{
    while (count-- > 0) {
        acc = acc << 1 | ((v >> count) & 1);
        if (++nbits == 8) {
            byte((uint8_t)acc);
            acc = 0;
            nbits = 0;
        }
    }
}

static void flush(void)
{
    if (nbits)
        bits(0, 8 - nbits);
}

static void scan(uint8_t id, int first_dc)
{
    int i;

    byte(0xff), byte(0xda), le16(8), byte(1), byte(id), byte(0x00);
    byte(0), byte(63), byte(0);
    for (i = 0; i < (BACKDROP_W / 8) * (BACKDROP_H / 8); i++) {
        if (i == 0 && first_dc)
            bits(1, 1), bits(8, 4);   /* category 4, +8 */
        else if (i == 1 && first_dc)
            bits(1, 1), bits(7, 4);   /* category 4, -8: back to 0 */
        else
            bits(0, 1);               /* category 0 */
        bits(0, 1);                   /* end of block */
    }
    flush();
}

int main(void)
{
    int i;

    byte(0xff), byte(0xd8);
    /* SOF: length, precision, no size, 3 components of 1 x 1, table 0. */
    byte(0xff), byte(0xc0), le16(17), byte(8), byte(3);
    for (i = 1; i <= 3; i++)
        byte((uint8_t)i), byte(0x11), byte(0);
    /* DQT: table 0, all ones. */
    byte(0xff), byte(0xdb), le16(67), byte(0);
    for (i = 0; i < 64; i++)
        byte(1);
    /* DHT: DC table 0, two codes of length 1 (categories 0 and 4). */
    byte(0xff), byte(0xc4), le16(2 + 17 + 2), byte(0x00), byte(2);
    for (i = 1; i < 16; i++)
        byte(0);
    byte(0), byte(4);
    /* DHT: AC table 0, one code of length 1 (end of block). */
    byte(0xff), byte(0xc4), le16(2 + 17 + 1), byte(0x10), byte(1);
    for (i = 1; i < 16; i++)
        byte(0);
    byte(0x00);
    scan(1, 1);
    scan(2, 0);
    scan(3, 0);
    byte(0xff), byte(0xd9);

    CHECK(backdrop_decode(buf, (uint32_t)n, px) == 1);
    CHECK(px[0] == 0xff818181u && px[7 * BACKDROP_W + 7] == 0xff818181u);
    CHECK(px[8] == 0xff808080u && px[BACKDROP_W * BACKDROP_H - 1] == 0xff808080u);
    CHECK(backdrop_decode(buf, (uint32_t)n - 2, px) == 0);   /* no EOI */
    if (failures == 0)
        printf("backdrop: all tests passed\n");
    return failures != 0;
}
