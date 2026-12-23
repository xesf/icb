/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * dice.c
 *
 * El Dorado's dice game. See dice.h and docs/engine/dice.md. The talking
 * is the scripts': the engine puts the number of a line in Zaragoza's
 * variable "dice_speech", and goes on when his script has set it to 0.
 */
#include "dice.h"

#include <stdio.h>
#include <string.h>

#include "../core/hash.h"
#include "../core/random.h"
#include "session.h"

#define REST_Y     410
#define START_Y    490
#define FACES      8     /* a die shows, the last one stays */
#define PESETAS    5     /* each has at first */

/* Zaragoza's lines, by their number in his script. A total is its own
 * number less 1, and a pot of Tulio's 1 to 4 pesetas is 33 more. */
enum {
    LINE_HIS_CALL = 12, LINE_HIGHER = 13,   /* 14: lower */
    LINE_HE_WINS = 15, LINE_HE_LOSES = 17, LINE_HIS_STAKE = 19,
    LINE_WON_FOUR = 24, LINE_LOST_FOUR = 25, LINE_HAND_OVER = 26, LINE_AGAIN = 27, LINE_SAME = 28,
    LINE_BROKE = 29, LINE_BROKE_AGAIN = 30, LINE_CALLED_HIGHER = 31,   /* 32: lower */
    LINE_YOUR_STAKE = 33, LINE_TULIO_WINS = 38, LINE_TULIO_LOSES = 40, LINE_TOO_MUCH = 42,
    LINE_REMARK = 44, LINE_REMARK_LOST = 46, LINE_THE_END = 48, LINE_YOUR_CALL = 49, LINE_THEN_STAKE = 50,
    LINE_MATCHES = 51, LINE_YOU_MATCH = 52, LINE_THROWS = 53
};

static void set_var(Session *s, const char *who, const char *var, int32_t value)
{
    int32_t id = linked_find_hash(&s->objects, hash_string(who)), v;

    if (id >= 0 && (v = object_var_find(&s->obj[id], var)) >= 0)
        object_var_set(&s->obj[id], v, value);
}

static int32_t get_var(const Session *s, const char *who, const char *var)
{
    int32_t id = linked_find_hash(&s->objects, hash_string(who)), v;

    return id >= 0 && (v = object_var_find(&s->obj[id], var)) >= 0 ? object_var_get(&s->obj[id], v) : 0;
}

static void say(Session *s, int32_t line)
{
    set_var(s, "zaragoza", "dice_speech", line);
}

/* One of two lines. */
static void say_either(Session *s, int32_t line)
{
    say(s, msvc_rand() % 2 ? line : line + 1);
}

static int32_t die(void)
{
    return msvc_rand() % 6 + 1;
}

/* Does this throw go Tulio's way? On Zaragoza's turn that is when he is
 * wrong, or cannot be. */
static int suits_tulio(const Dice *d)
{
    if (d->zaragoza && (d->lower ? d->last == 12 || d->total > d->last : d->last == 2 || d->total < d->last))
        return 1;
    return d->tulio && (d->lower ? d->total <= d->last : d->total >= d->last);
}

/* All the game's sounds are Zaragoza's. */
static void dice_sound(Session *s, const char *sfx)
{
    sound_from_object(s, linked_find_hash(&s->objects, hash_string("zaragoza")), 0, sfx, "dice", NULL, 0, 127);
}

/* The dice show 8 faces, each a cycle longer than the one before. */
static void roll(Session *s)
{
    Dice *d = &s->dice;
    int i;

    for (i = 0; i < 2; i++)
        if (d->timer[i] == 0 && d->rolls[i]) {
            dice_sound(s, "spain\\dice_rattle");
            d->die[i] = die();
            d->rolls[i]--;
            d->timer[i] = FACES + 1 - d->rolls[i];
        }
    d->timer[0]--;
    d->timer[1]--;
    if (d->rolls[0] != 1 || d->rolls[1] != 1)
        return;
    d->throwing = 0;
    while (d->loaded) {
        d->die[0] = die();
        d->die[1] = die();
        d->total = d->die[0] + d->die[1];
        if (suits_tulio(d) || (!d->zaragoza && !d->tulio))
            d->loaded = 0;
    }
    /* Tulio's last peseta: a first throw that either call can lose. */
    if (d->zaragoza == 4 && d->mine == 1)
        do {
            d->die[0] = die();
            d->die[1] = die();
            d->total = d->die[0] + d->die[1];
        } while (d->total < 3 || d->total > 11);
    d->total = d->die[0] + d->die[1];
}

void dice_move(Session *s)
{
    Dice *d = &s->dice;

    if (d->y != REST_Y)
        d->y -= 15;
    if (d->y < REST_Y) {
        d->sliding = 0;
        d->y = REST_Y;
    }
    if (!d->sliding && d->throwing && !get_var(s, "zaragoza", "dice_speech") && !get_var(s, "tulio", "dice_speech"))
        roll(s);
}

void dice_open(Session *s)
{
    Dice *d = &s->dice;

    memset(d, 0, sizeof(*d));
    d->latch = 1;
    d->cursor = DICE_ICON_HIGHER;
    d->his = d->mine = PESETAS;
    d->die[0] = die();
    d->die[1] = die();
    d->zaragoza = 1;
    d->first = 1;
    d->sliding = 1;   /* in the original, only the first time */
    d->y = START_Y;
    dice_move(s);
    d->up = DICE_OPENING;
}

/* 0x412680 */
static void throw_dice(Session *s)
{
    Dice *d = &s->dice;

    d->throwing = 1;
    d->last = d->die[0] + d->die[1];
    d->rolls[0] = d->rolls[1] = FACES;
    d->timer[0] = d->timer[1] = 0;
    d->wait = 40;
    dice_move(s);
}

/* Zaragoza has nothing left. */
static void broke(Session *s)
{
    Dice *d = &s->dice;

    say(s, d->was_broke ? LINE_BROKE_AGAIN : LINE_BROKE);
    d->was_broke = 1;
    d->last_round = 1;
}

/* Was the guess right? The same total again is. */
static int right(const Dice *d)
{
    return d->lower ? d->total <= d->last : d->total >= d->last;
}

/* The pot goes to one of them. */
static void take_pot(Session *s, int32_t *who)
{
    Dice *d = &s->dice;

    dice_sound(s, who == &d->his ? "spain\\coins1" : "spain\\coins2");
    *who += d->pot;
    d->pot = 0;
}

static void zaragozas_turn(Session *s)
{
    Dice *d = &s->dice;

    switch (d->zaragoza) {
    case 1:
        d->loaded = 0;
        d->last_round = 0;
        d->stake = 0;
        if (!d->first) {
            say(s, LINE_AGAIN);
            d->loaded = 1;
        }
        d->zaragoza = 2;
        set_var(s, "zaragoza", "talking", 1);
        break;
    case 2:
        say(s, LINE_THROWS);
        /* fall through */
    case 3:
        throw_dice(s);
        d->zaragoza = 4;
        break;
    case 4:
        if (d->his == 0)
            broke(s);
        d->zaragoza = 5;
        break;
    case 5:
        say(s, LINE_HIS_CALL);
        d->zaragoza = 6;
        break;
    case 6:
        d->lower = msvc_rand() % 2;
        if (d->total == 2)
            d->lower = 0;
        if (d->total == 12)
            d->lower = 1;
        say(s, LINE_HIGHER + d->lower);
        d->zaragoza = 7;
        break;
    case 7:
        if (!d->last_round)
            say(s, LINE_HIS_STAKE);
        d->zaragoza = d->last_round ? 9 : 8;
        break;
    case 8:
        d->stake = msvc_rand() % 4 + 1;
        if (d->stake > d->his)
            d->stake = d->his;
        /* Never all that Tulio has, unless it is the last one; then he
         * cannot lose it. */
        if (d->stake >= d->mine) {
            d->stake = d->mine == 1 ? 1 : d->mine - 1;
            if (d->mine == 1)
                d->loaded = 1;
        }
        say(s, LINE_HIS_STAKE + d->stake);
        dice_sound(s, "spain\\coins1");
        d->his -= d->stake;
        d->pot += d->stake;
        d->wait = 20;
        d->zaragoza = 9;
        break;
    case 9:
        dice_sound(s, "spain\\coins2");
        d->mine -= d->stake;
        d->pot += d->stake;
        d->wait = 20;
        say(s, LINE_YOU_MATCH);
        d->zaragoza = 10;
        break;
    case 10:
        say(s, LINE_THROWS);
        throw_dice(s);
        d->zaragoza = 11;
        break;
    case 11:
        say(s, d->total - 1);
        d->zaragoza = 12;
        break;
    case 12:
        d->zaragoza_won = right(d);
        d->zaragoza = 13;
        if (d->zaragoza_won) {
            if (d->total == d->last)
                say(s, LINE_SAME);
            else
                say_either(s, LINE_HE_WINS);
            take_pot(s, &d->his);
        } else if (d->last_round) {
            say(s, LINE_THE_END);
            d->zaragoza = 16;
        } else {
            say_either(s, LINE_HE_LOSES);
            take_pot(s, &d->mine);
        }
        break;
    case 13:
        if (d->stake == 4)
            say(s, d->zaragoza_won ? LINE_WON_FOUR : LINE_LOST_FOUR);
        d->zaragoza = 14;
        break;
    case 14:
        say(s, LINE_HAND_OVER);
        set_var(s, "tulio", "dice_speech", 1);
        throw_dice(s);
        d->zaragoza = 15;
        break;
    case 15:
        d->zaragoza = 0;
        d->tulio = 1;
        break;
    case 16:
        d->up = DICE_CLOSING;
        d->zaragoza = d->tulio = 0;
        say(s, -1);
        break;
    default:
        fprintf(stderr, "Invalid zaragozas turn\n");
        break;
    }
}

/* Tulio's stake: up to 4, but not his last peseta unless it is all he
 * has. */
static void choose_stake(Session *s, int32_t turn)
{
    Dice *d = &s->dice;
    int32_t n = d->cursor - DICE_ICON_GOLD;

    if (turn == PLAYER_TURN_LEFT && d->cursor > DICE_ICON_ONE)
        d->cursor--;
    else if (turn == PLAYER_TURN_RIGHT && d->cursor < DICE_ICON_FOUR && d->mine > n)
        d->cursor++;
    else if (turn == 0) {
        if (n >= d->mine && d->mine > 1) {
            say_either(s, LINE_TOO_MUCH);
            return;
        }
        if (d->mine == 1)
            d->loaded = 1;
        dice_sound(s, "spain\\coins2");
        d->wait = 20;
        d->tulio = 7;
        d->pot += n;
        d->mine -= n;
    }
}

static void tulios_turn(Session *s, int32_t turn, uint32_t buttons)
{
    Dice *d = &s->dice;

    switch (d->tulio) {
    case 1:
        d->cursor = DICE_ICON_HIGHER;
        if (d->first)
            say(s, LINE_YOUR_CALL);
        d->nervous = 0;
        d->loaded = 0;
        d->tulio = 2;
        set_var(s, "zaragoza", "talking", 0);
        break;
    case 2:
    case 6:
        if (!d->latch && (buttons & PLAYER_BUTTON_INTERACT || turn)) {
            d->latch = 1;
            if (buttons & PLAYER_BUTTON_INTERACT)
                turn = 0;
            if (d->tulio == 6) {
                choose_stake(s, turn);
            } else if (turn) {
                d->cursor = turn == PLAYER_TURN_LEFT ? DICE_ICON_HIGHER : DICE_ICON_LOWER;
            } else {
                d->lower = d->cursor == DICE_ICON_LOWER;
                d->cursor = DICE_ICON_ONE;
                d->tulio = 3;
            }
        }
        if (!(buttons & (PLAYER_BUTTON_INTERACT | PLAYER_BUTTON_INVENTORY)) && !turn)
            d->latch = 0;
        break;
    case 3:
        say(s, LINE_CALLED_HIGHER + d->lower);
        d->tulio = 4;
        break;
    case 4:
        if (d->first)
            say(s, LINE_THEN_STAKE);
        d->first = 0;
        d->tulio = 5;
        break;
    case 5:
        say(s, LINE_YOUR_STAKE);
        d->tulio = 6;
        break;
    case 7:
        say(s, LINE_YOUR_STAKE + d->pot);
        d->tulio = 8;
        break;
    case 8:
        if (d->pot < d->his) {
            dice_sound(s, "spain\\coins1");
            d->his -= d->pot;
            d->pot *= 2;
            say(s, LINE_MATCHES);
        } else {
            d->pot += d->his;
            d->his = 0;
            broke(s);
        }
        d->tulio = 9;
        break;
    case 9:
        set_var(s, "tulio", "dice_speech", 1);
        throw_dice(s);
        d->tulio = 10;
        break;
    case 10:
        say(s, d->total - 1);
        d->tulio = 11;
        break;
    case 11:
        if (d->mine > 4 && msvc_rand() % 3 == 0) {
            say_either(s, LINE_REMARK);
            d->nervous = 1;
        }
        d->tulio = 12;
        /* fall through: what is said next takes that line's place */
    case 12:
        if (!right(d)) {
            say_either(s, LINE_TULIO_LOSES);
            take_pot(s, &d->his);
            d->tulio = 14;
        } else if (d->last_round) {
            say(s, LINE_THE_END);
            d->zaragoza = 16;
            d->tulio = 0;
        } else {
            say_either(s, LINE_TULIO_WINS);
            take_pot(s, &d->mine);
            d->tulio = 13;
        }
        break;
    case 14:
        if (d->nervous)
            say_either(s, LINE_REMARK_LOST);
        /* fall through */
    case 13:
        d->tulio = 0;
        d->zaragoza = 1;
        break;
    default:
        fprintf(stderr, "Invalid Tulio's turn\n");
        break;
    }
}

void dice_cycle(Session *s, int32_t turn, uint32_t buttons)
{
    Dice *d = &s->dice;

    if (d->up != DICE_UP) {
        d->up = d->up == DICE_OPENING ? DICE_UP : DICE_OFF;
        return;
    }
    if (d->sliding || d->throwing || get_var(s, "zaragoza", "dice_speech"))
        return;
    if (d->wait)
        d->wait--;
    else if (d->zaragoza)
        zaragozas_turn(s);
    else if (d->tulio)
        tulios_turn(s, turn, buttons);
}
