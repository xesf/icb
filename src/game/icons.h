/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Icon lists: the inventory, the arms and the Remora's icons. See
 * docs/engine/icons.md.
 */
#ifndef ICB_GAME_ICONS_H
#define ICB_GAME_ICONS_H

#include <stdint.h>

#define ICON_LISTS      8
#define ICON_LIST_ICONS 16
#define ICON_COUNT_MAX  99

/* _icon_list (604 bytes). */
typedef struct {
    /* +0: a pointer to the name in the original; a copy here, as the
     * lists outlive the session's scripts. "DELETED_LIST" when free. */
    char        name[32];
    uint32_t    hash[ICON_LIST_ICONS];     /* +8 */
    uint8_t     count[ICON_LIST_ICONS];    /* +72: how many of each */
    char        icon[ICON_LIST_ICONS][32]; /* +88 */
    uint8_t     icons;                     /* +600 */
    uint8_t     duplicates;                /* +601: counts more than one of an icon */
} IconList;

/* _icon_list_manager (ICB 0x8d7988): global, so it outlives a session. */
typedef struct {
    IconList list[ICON_LISTS];
} IconLists;

/* The lists the scripts name (ICB 0x4b5ccc). */
extern const char icon_list_remora[], icon_list_inventory[], icon_list_arms[];

void icons_init(IconLists *m);
void icons_add(IconLists *m, const char *list, const char *icon);
int  icons_carrying(const IconLists *m, const char *list, const char *icon);
int  icons_how_many(const IconLists *m, const char *list, const char *icon);
void icons_remove(IconLists *m, const char *list, const char *icon);
void icons_destroy(IconLists *m, const char *list);
void icons_reset(IconLists *m, const char *list);
/* For the icon menu: the list of that name (made if there is none), an
 * icon's place in it or -1, a count set at once (ICB 0x43b4a0), and an
 * icon taken off however many there are. */
IconList *icons_list(IconLists *m, const char *list);
int  icons_find(const IconList *l, const char *icon);
void icons_set_count(IconList *l, const char *icon, uint32_t count);
void icons_remove_all(IconLists *m, const char *list, const char *icon);

#endif
