/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Icon lists: adding, counting, removing, resetting. */
#include "../src/game/icons.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static IconLists m;

int main(void)
{
    icons_init(&m);

    /* A list is made by its first icon. */
    icons_add(&m, icon_list_inventory, "lighter");
    CHECK(icons_carrying(&m, icon_list_inventory, "lighter"));
    CHECK(!icons_carrying(&m, icon_list_inventory, "bomb"));

    /* Duplicates are counted, up to 99; "return" is not. */
    icons_add(&m, icon_list_inventory, "ammo");
    icons_add(&m, icon_list_inventory, "ammo");
    CHECK(icons_how_many(&m, icon_list_inventory, "ammo") == 2);
    icons_add(&m, icon_list_inventory, "return");
    icons_add(&m, icon_list_inventory, "return");
    CHECK(icons_how_many(&m, icon_list_inventory, "return") == 1);

    /* Removing counts down; at none the rest move up. */
    icons_remove(&m, icon_list_inventory, "ammo");
    CHECK(icons_how_many(&m, icon_list_inventory, "ammo") == 1);
    icons_remove(&m, icon_list_inventory, "lighter");
    CHECK(!icons_carrying(&m, icon_list_inventory, "lighter"));
    CHECK(m.list[0].icons == 2 && strcmp(m.list[0].icon[0], "ammo") == 0);

    /* An "empty" placeholder alone goes when an icon comes. */
    icons_add(&m, icon_list_remora, "empty");
    icons_add(&m, icon_list_remora, "map");
    CHECK(m.list[1].icons == 1 && strcmp(m.list[1].icon[0], "map") == 0);

    /* Reset empties; destroy frees the slot for the next new list. */
    icons_reset(&m, icon_list_remora);
    CHECK(m.list[1].icons == 0);
    icons_destroy(&m, icon_list_remora);
    icons_add(&m, icon_list_arms, "gun");
    CHECK(strcmp(m.list[1].name, icon_list_arms) == 0);

    if (failures)
        return 1;
    printf("icons: ok\n");
    return 0;
}
