/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Icon lists: adding, counting, removing, resetting. */
#include "../src/game/session.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static IconLists m;
static Session s;
static GameState g;
static ObjectLogic logic[1];
static Mega me;

/* A cycle of the open menu with these controls held. */
static int press(int control, int held)
{
    int open;

    memset(g.controls, 0, sizeof(g.controls));
    if (control >= 0)
        g.controls[control] = (uint8_t)held;
    player_read_controls(&s);
    open = icon_menu_cycle(&s);
    icon_menu_move(&s);
    return open;
}

/* The menu: the cursor, the choice, the ways out. */
static void test_menu(void)
{
    IconMenu *n = &g.menu;
    int i;

    s.game = &g;
    s.logic = logic;
    logic[0].mega = &me;
    icons_init(&g.icons);
    icons_add(&g.icons, "l", "a");
    icons_add(&g.icons, "l", "b");
    icons_add(&g.icons, "l", "b");
    icon_menu_open(&s, "l", 1, 0);
    CHECK(n->active && n->cursor == 0 && n->count[1] == 2 && !n->arrows);
    /* The buttons that opened it must be let go first. */
    CHECK(press(PCTRL_INTERACT, 1) && !n->chosen);
    CHECK(press(-1, 0));
    /* Left from the first is the last; the row slides there. */
    CHECK(press(PCTRL_LEFT, 1) && n->cursor == 1 && n->moving && n->shown_x == -60);
    for (i = 0; i < 3; i++)
        press(PCTRL_LEFT, 1);
    CHECK(n->cursor == 1 && n->shown_x == -15);
    press(-1, 0);
    CHECK(!n->moving && n->y == 420);
    CHECK(!press(PCTRL_INTERACT, 1) && !n->active && n->chosen);
    CHECK(icon_menu_chose(n, "b") && !icon_menu_chose(n, "a"));
    /* The choice is forgotten when there is nothing to use it on. */
    icon_menu_new_cycle(&s);
    CHECK(!n->chosen);

    /* The inventory button closes it, with no choice. */
    icon_menu_open(&s, "l", 1, 0);
    press(-1, 0);
    CHECK(!press(PCTRL_INVENTORY, 1) && !n->active && !n->chosen);
    press(-1, 0);

    /* Or, in a menu without that, takes the way back when let go. */
    icons_add(&g.icons, "l", "goback");
    n->was_inventory = 0;
    icon_menu_open(&s, "l", 0, 0);
    press(-1, 0);
    CHECK(press(PCTRL_INVENTORY, 1) && n->cursor == 2);
    CHECK(!press(-1, 0) && icon_menu_chose(n, "goback"));

    /* An empty list has an icon that cannot be chosen. The supplies are
     * always there. */
    icon_menu_open(&s, "none", 1, 0);
    press(-1, 0);
    CHECK(strcmp(n->list->icon[0], "empty") == 0);
    CHECK(!press(PCTRL_INTERACT, 1) && !n->chosen);
    g.clips = 3;
    icon_menu_open(&s, icon_list_inventory, 1, 1);
    CHECK(n->list->icons == 2 && n->count[0] == 3 && n->cursor == 1);
}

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

    test_menu();

    if (failures)
        return 1;
    printf("icons: ok\n");
    return 0;
}
