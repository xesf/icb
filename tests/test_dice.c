/* SPDX-License-Identifier: GPL-3.0-or-later */
/* El Dorado's dice game, without the scripts: nobody speaks, so it runs
 * straight through. Played at random it keeps its sums and its rules. */
#include "../src/core/random.h"
#include "../src/game/session.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static Session s;
static GameState g;

/* A whole game; the player presses at random. Returns the rounds. */
static int play(uint32_t seed)
{
    Dice *d = &s.dice;
    uint32_t mine = seed;
    int i, rounds = 0, was = 0;

    msvc_srand(seed);
    dice_open(&s);
    CHECK(d->up == DICE_OPENING && d->his == 5 && d->mine == 5 && d->y == 475);
    for (i = 0; i < 2000000 && d->up != DICE_CLOSING; i++) {
        int32_t turn = 0, mode = d->tulio, had = d->mine;
        uint32_t buttons = 0;

        mine = mine * 1103515245u + 12345u;
        if (mine >> 16 & 1) {
            if (mine >> 17 & 1)
                buttons = PLAYER_BUTTON_INTERACT;
            else
                turn = mine >> 18 & 1 ? PLAYER_TURN_LEFT : PLAYER_TURN_RIGHT;
        }
        dice_cycle(&s, turn, buttons);
        if (d->up == DICE_UP)
            dice_move(&s);
        if (d->his + d->mine + d->pot != 10 || d->his < 0 || d->mine < 0 || d->pot < 0) {
            CHECK(!"the pesetas add up");
            break;
        }
        if (mode == 6 && d->tulio == 7)   /* never all he has, but the last */
            CHECK(d->mine > 0 || had == 1);
        CHECK(d->die[0] >= 1 && d->die[0] <= 6 && d->die[1] >= 1 && d->die[1] <= 6);
        if (d->zaragoza == 1 && was != 1)
            rounds++;
        was = d->zaragoza;
    }
    CHECK(d->up == DICE_CLOSING);
    CHECK(d->last_round && d->his == 0 && d->pot > 0);   /* Tulio never loses it */
    dice_cycle(&s, 0, 0);
    CHECK(d->up == DICE_OFF);
    return rounds;
}

int main(void)
{
    uint32_t seed;

    s.game = &g;
    g.el_dorado = 1;
    for (seed = 1; seed <= 20; seed++)
        CHECK(play(seed) >= 1);
    printf(failures ? "%d failures\n" : "ok\n", failures);
    return failures != 0;
}
