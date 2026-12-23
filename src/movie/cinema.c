/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * cinema.c
 *
 * See cinema.h.
 */
#include "cinema.h"

#include <stdio.h>
#include <string.h>

#include "../core/files.h"

#define FADE_STEPS 62     /* 0x445d20: 1 to 0xff / 4 */
#define FADE_BY    4      /* off each colour a step */
#define FADE_MS    16     /* our choice: the original's is a loop of its window */

int cinema_open(Cinema *c, Mixer *mixer, const char *root, const char *name, int fade, int loop)
{
    const char *const folder[2] = { "movies", "gmovies" };
    const BinkInfo *info;
    FILE *f;
    int i;

    memset(c, 0, sizeof(*c));
    for (i = 0; i < 2; i++) {
        snprintf(c->path, sizeof(c->path), "%s/%s/%s.bik", root, folder[i], name);
        if ((f = file_open(c->path)) != NULL) {
            fclose(f);
            break;
        }
    }
    if ((c->bink = bink_open(c->path)) == NULL)
        return 0;
    c->loop = loop;
    c->fade = fade ? FADE_STEPS : 0;
    info = bink_info(c->bink);
    if (mixer) {
        c->mixer = mixer;
        mixer_stream_open(mixer, info->rate ? info->rate : 44100, info->rate ? info->channels : 1);
    }
    return 1;
}

void cinema_close(Cinema *c)
{
    if (c->mixer)
        mixer_stream_close(c->mixer);
    bink_close(c->bink);
    memset(c, 0, sizeof(*c));
}

/* 0x446020 */
static void darken(uint32_t *screen)
{
    int i, k;

    for (i = 0; i < 640 * 480; i++) {
        uint32_t c = 0;

        for (k = 0; k < 24; k += 8) {
            uint32_t v = screen[i] >> k & 0xFF;

            c |= (v > FADE_BY ? v - FADE_BY : 0) << k;
        }
        screen[i] = 0xFF000000u | c;
    }
}

CinemaState cinema_step(Cinema *c, uint32_t now, uint32_t *screen)
{
    const BinkInfo *info;
    const int16_t *sound;
    size_t samples;
    uint32_t due;
    int i;

    if (c->bink == NULL)
        return CINEMA_END;
    if (!c->started) {
        c->started = 1;
        c->start = now;
    }
    if (c->fade) {
        CinemaState s = CINEMA_SAME;

        while (c->fade && now - c->start >= FADE_MS) {
            darken(screen);
            c->start += FADE_MS;
            c->fade--;
            s = CINEMA_NEW;
        }
        if (c->fade)
            return s;
        c->start = now;
    }
    info = bink_info(c->bink);
    due = (uint32_t)((uint64_t)c->frame * 1000 * info->fps_den / info->fps_num);
    if ((int32_t)(now - c->start - due) < 0)
        return CINEMA_SAME;
    if (now - c->start - due > 1000)
        c->start = now - due;   /* the program stood still: go on from here */
    if (!bink_next(c->bink, &sound, &samples)) {
        if (!c->loop || c->frame == 0)
            return CINEMA_END;
        /* From its start again (_BinkGoto). */
        bink_close(c->bink);
        if ((c->bink = bink_open(c->path)) == NULL)
            return CINEMA_END;
        c->frame = 0;
        c->start = now;
        if (!bink_next(c->bink, &sound, &samples))
            return CINEMA_END;
        info = bink_info(c->bink);
    }
    if (c->frame++ == 0)
        for (i = 0; i < 640 * 480; i++)
            screen[i] = 0xFF000000u;
    if (c->mixer && samples)
        mixer_stream_push(c->mixer, sound, samples);
    bink_draw(c->bink, screen, 640, 480, 320 - (int)(info->width >> 1), 240 - (int)(info->height >> 1));
    return CINEMA_NEW;
}

CinemaState cinema_still(Cinema *c, uint32_t now, uint32_t *screen)
{
    const BinkInfo *info = c->bink ? bink_info(c->bink) : NULL;

    if (info == NULL)
        return CINEMA_END;
    if ((int32_t)(now - c->start - (uint32_t)((uint64_t)c->frame * 1000 * info->fps_den / info->fps_num)) < 0)
        return CINEMA_SAME;
    c->frame++;
    bink_draw(c->bink, screen, 640, 480, 320 - (int)(info->width >> 1), 240 - (int)(info->height >> 1));
    return CINEMA_NEW;
}
