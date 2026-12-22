/*
 * icb - a reimplementation of the In Cold Blood and El Dorado engine
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Icon lists: what the player carries (the inventory and arms) and the
 * Remora's icons. See docs/engine/icons.md.
 */
#include "icons.h"

#include <stdio.h>
#include <string.h>

#include "../core/hash.h"

const char icon_list_remora[] = "icon_list_remora";
const char icon_list_inventory[] = "icon_list_inventory";
const char icon_list_arms[] = "icon_list_arms";

static const char deleted_list[] = "DELETED_LIST";   /* ICB 0x4b5b04 */

/* ICB 0x43b3d0: _icon_list's constructor. */
static void list_init(IconList *l)
{
    memset(l, 0, sizeof(*l));
    snprintf(l->name, sizeof(l->name), "%s", deleted_list);
    l->duplicates = 1;
}

void icons_init(IconLists *m)
{
    uint32_t i;

    for (i = 0; i < ICON_LISTS; i++)
        list_init(&m->list[i]);
}

/* ICB 0x43be10: the list called `name`, or -1. */
static int find_list(const IconLists *m, const char *name)
{
    int i;

    for (i = 0; i < ICON_LISTS; i++)
        if (strcmp(m->list[i].name, name) == 0)
            return i;
    return -1;
}

/* ICB 0x43b800: the icon's place in the list, or -1. */
static int find_icon(const IconList *l, uint32_t hash)
{
    int i;

    for (i = 0; i < l->icons; i++)
        if (l->hash[i] == hash)
            return i;
    return -1;
}

/* ICB 0x43b570: _icon_list::AddItem. A new icon goes at the end with a
 * count of 1; one already there counts one more (up to 99), unless the
 * list does not count or the icon is "return" or "goback". An "empty"
 * placeholder alone in the list goes first. */
static void add_item(IconList *l, const char *icon, uint32_t hash)
{
    int i;

    if (l->icons == 1 && strcmp(l->icon[0], "empty") == 0)
        l->icons = 0;
    if ((i = find_icon(l, hash)) < 0) {
        if (l->icons == ICON_LIST_ICONS) {
            fprintf(stderr, "_icon_list::AddItem(): Icon list %s full\n", l->name);
            return;
        }
        snprintf(l->icon[l->icons], sizeof(l->icon[0]), "%s", icon);
        l->hash[l->icons] = hash;
        l->count[l->icons] = 1;
        l->icons++;
    } else if (l->duplicates && strcmp(icon, "return") != 0 && strcmp(icon, "goback") != 0 &&
               l->count[i] < ICON_COUNT_MAX) {
        l->count[i]++;
    }
}

/* The list called `name`, made in the first free slot if there is none;
 * -1 when no slot is free. */
static int make_list(IconLists *m, const char *list)
{
    int i = find_list(m, list);

    if (i < 0) {
        for (i = 0; i < ICON_LISTS; i++)
            if (strcmp(m->list[i].name, deleted_list) == 0 || m->list[i].name[0] == '\0')
                break;
        if (i == ICON_LISTS) {
            fprintf(stderr, "Run out of list slots adding an icon to list %s\n", list);
            return -1;
        }
        list_init(&m->list[i]);
        snprintf(m->list[i].name, sizeof(m->list[i].name), "%s", list);
    }
    return i;
}

/* ICB 0x43bde0 and 0x43ba30: adds the icon to the list. */
void icons_add(IconLists *m, const char *list, const char *icon)
{
    int i = make_list(m, list);

    if (i >= 0)
        add_item(&m->list[i], icon, hash_string(icon));
}

/* ICB 0x43b420: _icon_list::GetDuplicateCount. */
static int duplicate_count(const IconList *l, const char *icon)
{
    int i = find_icon(l, hash_string(icon));

    if (i < 0)
        return 0;
    return l->duplicates ? l->count[i] : 1;
}

/* ICB 0x43bc20: _icon_list_manager::Carrying. */
int icons_carrying(const IconLists *m, const char *list, const char *icon)
{
    int i = find_list(m, list);

    if (i < 0) {
        fprintf(stderr, "_icon_list_manager::Carrying(): list %s not found.\n", list);
        return 0;
    }
    return duplicate_count(&m->list[i], icon) != 0;
}

/* ICB 0x43bc70: _icon_list_manager::CarryingHowMany. */
int icons_how_many(const IconLists *m, const char *list, const char *icon)
{
    int i = find_list(m, list);

    if (i < 0) {
        fprintf(stderr, "_icon_list_manager::CarryingHowMany(): list %s not found.\n", list);
        return 0;
    }
    return duplicate_count(&m->list[i], icon);
}

/* ICB 0x43bcf0 and 0x43b6e0: _icon_list_manager::RemoveIconFromList. One
 * fewer, or none left if `all`; at none the icon leaves the list and the
 * rest move up. */
static void remove_icon(IconLists *m, const char *list, const char *icon, int all)
{
    int i = find_list(m, list), j;
    IconList *l;

    if (i < 0) {
        fprintf(stderr, "_icon_list_manager::RemoveIconFromList(): list %s not found.\n", list);
        return;
    }
    l = &m->list[i];
    if ((j = find_icon(l, hash_string(icon))) < 0 || l->count[j] == 0)
        return;
    l->count[j] = all ? 0 : (uint8_t)(l->count[j] - 1);
    if (l->count[j])
        return;
    for (; j + 1 < l->icons; j++) {
        memcpy(l->icon[j], l->icon[j + 1], sizeof(l->icon[0]));
        l->hash[j] = l->hash[j + 1];
        l->count[j] = l->count[j + 1];
    }
    l->icons--;
}

void icons_remove(IconLists *m, const char *list, const char *icon)
{
    remove_icon(m, list, icon, 0);
}

void icons_remove_all(IconLists *m, const char *list, const char *icon)
{
    remove_icon(m, list, icon, 1);
}

IconList *icons_list(IconLists *m, const char *list)
{
    int i = make_list(m, list);

    return i < 0 ? NULL : &m->list[i];
}

int icons_find(const IconList *l, const char *icon)
{
    return find_icon(l, hash_string(icon));
}

/* ICB 0x43b4a0: _icon_list::SetAbsoluteIconCount. The icon is there even
 * with a count of 0. */
void icons_set_count(IconList *l, const char *icon, uint32_t count)
{
    int i = icons_find(l, icon);

    if (count > ICON_COUNT_MAX)
        count = ICON_COUNT_MAX;
    if (i < 0) {
        if (l->icons == ICON_LIST_ICONS) {
            fprintf(stderr, "_icon_list::SetAbsoluteIconCount(): Icon list %s full\n", l->name);
            return;
        }
        i = l->icons++;
        snprintf(l->icon[i], sizeof(l->icon[0]), "%s", icon);
        l->hash[i] = hash_string(icon);
    }
    l->count[i] = (uint8_t)count;
}

/* ICB 0x43bd40: _icon_list_manager::DestroyList. Frees the slot; the
 * icons stay until it is used again. */
void icons_destroy(IconLists *m, const char *list)
{
    int i = find_list(m, list);

    if (i < 0) {
        fprintf(stderr, "_icon_list_manager::DestroyList(): list %s not found.\n", list);
        return;
    }
    snprintf(m->list[i].name, sizeof(m->list[i].name), "%s", deleted_list);
}

/* ICB 0x43bd80: empties the list, if there is one of that name. */
void icons_reset(IconLists *m, const char *list)
{
    int i = find_list(m, list);
    IconList *l;

    if (i < 0)
        return;
    l = &m->list[i];
    memset(l->hash, 0, sizeof(l->hash));
    memset(l->count, 0, sizeof(l->count));
    memset(l->icon, 0, sizeof(l->icon));
    l->icons = 0;
}
