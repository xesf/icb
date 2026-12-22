/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * dice.h
 *
 * El Dorado's dice game, Tulio against Zaragoza (ED 0x4cabb8). Whoever
 * throws first says whether the next throw will be higher or lower, and
 * bets on it. The dice are Tulio's. See docs/engine/dice.md.
 */
#ifndef ICB_GAME_DICE_H
#define ICB_GAME_DICE_H

#include <stdint.h>

#define DICE_OFF     0
#define DICE_OPENING 1
#define DICE_UP      2
#define DICE_CLOSING 3

/* The icons, in the order of the original's table (+248). */
enum {
    DICE_ICON_POT, DICE_ICON_ROLL_1, DICE_ICON_ROLL_6 = 6, DICE_ICON_HIGHER, DICE_ICON_LOWER, DICE_ICON_GOLD,
    DICE_ICON_ONE, DICE_ICON_TWO, DICE_ICON_THREE, DICE_ICON_FOUR, DICE_ICONS
};

typedef struct {
    uint32_t up;             /* +0 */
    int32_t  cursor;         /* +4: the icon Tulio is on */
    int32_t  zaragoza;       /* +160: the step of Zaragoza's turn, 0 when not his */
    int32_t  tulio;          /* +164: of Tulio's; 2 and 6 wait for the player */
    int32_t  stake;          /* +168: Zaragoza's */
    int32_t  lower;          /* +172: the guess */
    int32_t  zaragoza_won;   /* +176 */
    int32_t  die[2];         /* +180 */
    int32_t  last, total;    /* +188, +192: the throw before, and this one */
    int32_t  his, mine;      /* +196, +200: pesetas; Tulio's are "mine" */
    int32_t  pot;            /* +204 */
    int32_t  rolls[2];       /* +208: faces still to show, down to 1 */
    int32_t  timer[2];       /* +216 */
    int32_t  wait;           /* +224 */
    uint8_t  loaded;         /* +228: this throw goes Tulio's way */
    uint8_t  last_round;     /* +229: Zaragoza has bet all he has */
    uint8_t  was_broke;      /* +230: and it was not the first time */
    uint8_t  first;          /* +231: the first round */
    uint8_t  throwing;       /* +232 */
    uint8_t  nervous;        /* +233: a remark about losing it all */
    uint8_t  latch;          /* +241 */
    uint8_t  sliding;        /* +244: the row comes up */
    int32_t  y;              /* +824 */
} Dice;

struct Session;

/* ED 0x4125c0 */
void dice_open(struct Session *s);
/* ED 0x4126d0: a cycle with the player's controls. */
void dice_cycle(struct Session *s, int32_t turn, uint32_t buttons);
/* ED 0x4148e0, what it moves as it draws: the row, and the dice. */
void dice_move(struct Session *s);

#endif
