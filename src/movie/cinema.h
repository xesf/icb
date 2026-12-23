/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * cinema.h
 *
 * Shows a movie on the game's screen, at its pace, with its sound (the
 * original's sequence manager, ICB 0x445b30 to 0x446140).
 */
#ifndef ICB_MOVIE_CINEMA_H
#define ICB_MOVIE_CINEMA_H

#include "../core/mixer.h"
#include "bink.h"

typedef struct {
    Bink    *bink;
    Mixer   *mixer;        /* NULL: without sound */
    char     path[700];
    int      loop;
    int      fade;         /* steps left of the last picture's going */
    int      started;
    uint32_t start;        /* when frame 0 was shown, in ms */
    uint32_t frame;        /* how many were shown */
} Cinema;

typedef enum { CINEMA_SAME, CINEMA_NEW, CINEMA_END } CinemaState;

/* <root>/movies/<name>.bik or, if it is not there, <root>/gmovies/. fade:
 * what is on the screen goes to black first. loop: over and over.
 * mixer: NULL without sound. 0 if there is no such movie. */
int  cinema_open(Cinema *c, Mixer *mixer, const char *root, const char *name, int fade, int loop);
/* Brings the 640 x 480 screen up to this time. */
CinemaState cinema_step(Cinema *c, uint32_t now, uint32_t *screen);
/* After the end: the last picture again, at the same pace. */
CinemaState cinema_still(Cinema *c, uint32_t now, uint32_t *screen);
void cinema_close(Cinema *c);

#endif
