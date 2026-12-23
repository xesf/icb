/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * sparkle.c
 *
 * The sparkles on things to notice (ICB 0x46d140; docs/engine/render.md,
 * "Sparkles"). Their pictures are in the game's executable, so they are
 * read from the player's own copy; without it there are no sparkles.
 */
#include "hud.h"

#include <stdio.h>
#include <stdlib.h>

#include "../core/files.h"

#include "session.h"

#define SIZE     32
#define FRAMES   6
#define BYTES    (4 * SIZE * SIZE * FRAMES)
#define ADDRESS  0x4BBD40u

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Where an address of a Windows executable is in its file; 0 if nowhere. */
static uint32_t file_offset(const uint8_t *head, uint32_t size, uint32_t address)
{
    uint32_t pe, at, base, i, n;

    if (size < 0x40 || (pe = get32(head + 0x3C)) > size - 0x40 || get32(head + pe) != 0x4550)
        return 0;
    n = head[pe + 6] | (uint32_t)head[pe + 7] << 8;
    base = get32(head + pe + 52);
    at = pe + 24 + (head[pe + 20] | (uint32_t)head[pe + 21] << 8);
    for (i = 0; i < n && at + 40 <= size; i++, at += 40) {
        uint32_t start = base + get32(head + at + 12), length = get32(head + at + 16);

        if (address >= start && address - start < length && length - (address - start) >= BYTES)
            return get32(head + at + 20) + address - start;
    }
    return 0;
}

uint8_t *sparkles_load(const char *root)
{
    uint8_t head[1024], *px;
    char path[1024];
    uint32_t at;
    FILE *f;

    snprintf(path, sizeof(path), "%s/engine/linc/engine.exe", root);
    if ((f = file_open(path)) == NULL)
        return NULL;
    px = malloc(BYTES);
    at = file_offset(head, (uint32_t)fread(head, 1, sizeof(head), f), ADDRESS);
    /* Another build has them elsewhere: check a middle pixel. */
    if (px != NULL && (at == 0 || fseek(f, (long)at, SEEK_SET) != 0 || fread(px, 1, BYTES, f) != BYTES ||
                       get32(px + 4 * (3 * SIZE * SIZE + 16 * SIZE + 16)) != 0xF1F1F1F1u)) {
        free(px);
        px = NULL;
    }
    fclose(f);
    return px;
}

void sparkles_draw(const Hud *h, struct Session *s, uint32_t *screen)
{
    /* 0x4c1d40: the picture of each frame of the first 12 */
    static const uint8_t picture[12] = { 0, 1, 2, 3, 4, 5, 2, 3, 4, 5, 1, 0 };
    static int said;
    uint32_t i;

    /* El Dorado has none. */
    if (h->sparkles == NULL && !s->game->el_dorado && !said) {
        fprintf(stderr, "engine.exe is not there or not the known build: no sparkles\n");
        said = 1;
    }
    if (h->sparkles == NULL || s->game->el_dorado || s->game->sparkle_count >= 12 || !s->cameras.set.loaded)
        return;
    for (i = 0; i < s->count; i++) {
        const ObjectLogic *L = &s->logic[i];
        const uint8_t *px = h->sparkles + 4 * SIZE * SIZE * picture[s->game->sparkle_count];
        float at[3], film[3];
        int x0, y0, x, y, k;

        if (!L->sparkle || !cameras_object_in_view(s, i))
            continue;
        at[0] = (L->mega ? L->mega->x : L->prop_x) + L->sparkle_offset[0];
        at[1] = (L->mega ? L->mega->y : L->prop_y) + L->sparkle_offset[1];
        at[2] = (L->mega ? L->mega->z : L->prop_z) + L->sparkle_offset[2];
        if (!camera_world_to_film(&s->cameras.set, at, film))
            continue;
        x0 = (int)film[0] + 305;
        y0 = 225 - (int)film[1];
        for (y = y0; y < y0 + SIZE; y++)
            for (x = x0; x < x0 + SIZE; x++, px += 4) {
                uint32_t *p = &screen[y * 640 + x], out = 0;

                if (x < 0 || x >= 640 || y < 0 || y >= 480)
                    continue;
                for (k = 2; k >= 0; k--) {
                    uint32_t v = (*p >> (8 * k) & 255) + px[k];

                    out = out << 8 | (v > 255 ? 255 : v);
                }
                *p = 0xFF000000u | out;
            }
    }
}
