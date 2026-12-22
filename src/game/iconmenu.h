/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * iconmenu.h
 *
 * The icon menu (the original's _icon_menu, ICB 0x914540, ED 0x5e6f50): a
 * row of icons at the foot of the screen, to choose one from. The
 * inventory, the scripts' choices (fn_interact_choose) and the choices in
 * conversations all use it. See docs/engine/icons.md.
 */
#ifndef ICB_GAME_ICONMENU_H
#define ICB_GAME_ICONMENU_H

#include <stdint.h>

#include "icons.h"

/* What a row holds at once (+477), or one less with a mail waiting. */
#define ICON_MENU_ACROSS 10
#define ICON_MENU_STEP   64   /* from one icon to the next */

typedef struct {
    uint32_t  active;         /* +0 */
    IconList *list;           /* +4 */
    uint32_t  choice;         /* +8: which icon was chosen */
    uint32_t  cursor;         /* +12: always the first icon shown */
    uint32_t  flash_count;    /* +16 */
    uint8_t   count[ICON_LIST_ICONS];   /* +32: how many of each, when it opened */
    int32_t   y;              /* +200: slides up as it opens */
    uint8_t   chosen;         /* +464 (ED +452): an icon was chosen */
    uint8_t   latch;          /* +465: wait until the buttons are let go */
    uint8_t   flash;          /* +466: an arrow flashes (ED only) */
    uint8_t   escape;         /* +467: the inventory button closes it */
    uint8_t   arrows;         /* +468: more icons than fit */
    uint8_t   scroll;         /* +469: how far, up to 60 */
    uint8_t   first;          /* +470: the first icon before it scrolled */
    uint8_t   scrolling;      /* +471: 1 to the next icon, 2 to the one before */
    uint8_t   across;         /* +477 */
    uint8_t   was_inventory;  /* ICB 0x92238c: the button was held last cycle */
    /* As it is drawn this cycle (ICB 0x43cc00 works it out as it draws). */
    int32_t   shown_x;        /* the first icon, less an arrow's room */
    uint32_t  shown_first;
    uint8_t   moving;         /* it scrolls: no icon is lit */
    /* What was picked up flashes in the corner. */
    uint8_t   packs, clips;   /* +472, +473: flashes to go */
    uint8_t   pickup;         /* +474: 0 none, 1 health pack, 2 clip, 3 and up mail */
    uint8_t   pickup_count;   /* +475 */
    uint8_t   mail;           /* +476: a mail waits */
} IconMenu;

struct Session;

/* ICB 0x43b890, ED 0x440780: opens the list of that name. `escape`: the
 * inventory button closes it. `supplies` (ICB): it shows the clips and
 * health packs. */
void icon_menu_open(struct Session *s, const char *list, int escape, int supplies);
/* ICB 0x43c4d0, ED 0x4411e0 */
void icon_menu_close(IconMenu *m);
/* ICB 0x43bf30, ED 0x440d20: one cycle with the player's controls.
 * Returns 0 once it closes. */
int  icon_menu_cycle(struct Session *s);
/* ICB 0x43bcc0, ED 0x440ab0: is this the icon chosen? */
int  icon_menu_chose(const IconMenu *m, const char *icon);
/* ICB 0x43c480: its hash; 0 when none was chosen. */
uint32_t icon_menu_choice(const IconMenu *m);
/* ICB 0x43c310, ED 0x441100 and ICB 0x43c330: before a cycle's logic. */
void icon_menu_new_cycle(struct Session *s);
/* After it: moves the row (part of ICB 0x43cc00, ED 0x4418e0). */
void icon_menu_move(struct Session *s);
/* ICB 0x43d450, 0x43d480 and 0x43d4b0: flash what was picked up. */
void icon_menu_got_clips(IconMenu *m, int count);
void icon_menu_got_packs(IconMenu *m, int count);
void icon_menu_got_mail(IconMenu *m);

#endif
