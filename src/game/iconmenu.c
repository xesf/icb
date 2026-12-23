/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * iconmenu.c
 *
 * The icon menu. See iconmenu.h and docs/engine/icons.md. Addresses are
 * In Cold Blood's.
 */
#include "iconmenu.h"

#include <stdio.h>
#include <string.h>

#include "../core/hash.h"
#include "session.h"

#define REST_Y      420
#define REST_Y_ED   410
#define START_Y     490
#define RISE        15     /* a cycle */
#define SCROLL_END  60

static uint32_t hash_at(const IconMenu *m, uint32_t i)
{
    if (i >= m->list->icons) {
        fprintf(stderr, "_icon_list::GetIconHash( %u ) called - list has %u items\n", i, m->list->icons);
        return 0;
    }
    return m->list->hash[i];
}

void icon_menu_open(Session *s, const char *name, int escape, int supplies)
{
    GameState *g = s->game;
    IconMenu *m = &g->menu;
    IconList *l = icons_list(&g->icons, name);
    int i, at = 0;

    if (l == NULL)
        return;
    if (!g->el_dorado) {
        if (supplies) {
            icons_set_count(l, "ammo", (uint32_t)g->clips);
            icons_set_count(l, "health_pack", (uint32_t)g->health_packs);
            at = icons_find(l, "health_pack");
            if (at < 0)
                at = 0;
        } else {
            icons_remove(&g->icons, name, "ammo");
            icons_remove(&g->icons, name, "health_pack");
        }
    }
    if (l->icons == 0)
        icons_add(&g->icons, name, "empty");
    /* 0x43c5b0, ED 0x441290 */
    m->active = 1;
    m->list = l;
    m->cursor = (uint32_t)at;
    m->first = (uint8_t)at;
    for (i = 0; i < l->icons; i++)
        m->count[i] = l->duplicates ? l->count[i] : 1;   /* 0x43b7d0 */
    m->y = s->remora.up ? REST_Y : s->map == MAP_UP ? REST_Y_ED : START_Y;
    m->latch = 1;
    m->chosen = 0;
    m->escape = (uint8_t)escape;
    m->scroll = 0;
    m->scrolling = 0;
    m->across = !g->el_dorado && m->mail ? ICON_MENU_ACROSS - 1 : ICON_MENU_ACROSS;
    m->arrows = l->icons > m->across;
    if (!g->el_dorado)
        icon_menu_move(s);   /* In Cold Blood draws it at once */
}

void icon_menu_close(IconMenu *m)
{
    m->active = 0;
}

uint32_t icon_menu_choice(const IconMenu *m)
{
    if (!m->chosen || m->list == NULL || m->list->icons == 0)
        return 0;
    return hash_at(m, m->choice);
}

int icon_menu_chose(const IconMenu *m, const char *icon)
{
    return icon_menu_choice(m) == hash_string(icon);
}

/* The menu closes; the buttons that closed it do nothing more. */
static void shut(IconMenu *m)
{
    icon_menu_close(m);
    m->latch = 1;
}

static void move_cursor(IconMenu *m, int by)
{
    uint32_t n = m->list->icons;

    if (n < 2)
        return;
    m->cursor = (m->cursor + n + (uint32_t)by) % n;
    m->latch = 1;
    m->scrolling = by > 0 ? 1 : 2;
}

/* The buttons; 0 when the menu closed. */
static int press(Session *s, uint32_t buttons)
{
    IconMenu *m = &s->game->menu;
    Player *p = &s->player;
    int ed = s->game->el_dorado, remora = s->remora.up != REMORA_OFF;
    int inventory = (buttons & PLAYER_BUTTON_INVENTORY) != 0;
    int back = icons_find(m->list, "return"), other = icons_find(m->list, "goback");

    if (back < 0 || (other >= 0 && other < back))
        back = other;
    /* The inventory button goes to the way back, and takes it when it is
     * let go; in a menu that it closes it does that at once. The Remora's
     * menus are not closed by it. */
    if (back >= 0 && inventory && !m->scrolling)
        m->cursor = (uint32_t)back;
    if (m->latch)
        return 1;
    if (m->escape && inventory && !m->was_inventory && !remora) {
        shut(m);
        p->state = PLAYER_STOOD;
        return 0;
    }
    if (back >= 0 && !inventory && m->was_inventory && (ed || !m->escape || remora)) {
        m->choice = (uint32_t)back;
        m->chosen = 1;
        m->was_inventory = 0;
        shut(m);
        return 0;
    }
    if (buttons & PLAYER_BUTTON_INTERACT) {
        if (hash_at(m, m->cursor) != hash_string("empty")) {
            m->choice = m->cursor;
            m->chosen = 1;
        } else if (ed) {
            p->state = p->previous;
        }
        if (!ed && !remora)
            p->state = PLAYER_STOOD;
        shut(m);
        return 0;
    }
    if (p->turn && !m->scrolling && (ed || !(buttons & PLAYER_BUTTON_SIDESTEP)))
        move_cursor(m, p->turn == PLAYER_TURN_LEFT ? -1 : 1);
    return 1;
}

int icon_menu_cycle(Session *s)
{
    IconMenu *m = &s->game->menu;
    int ed = s->game->el_dorado, open;
    uint32_t buttons = s->player.buttons;
    uint32_t all = PLAYER_BUTTON_INTERACT | PLAYER_BUTTON_INVENTORY | (ed ? PLAYER_BUTTON_ATTACK : 0);

    if (!m->active || m->list == NULL)
        return 0;
    if (++m->flash_count == (ed ? 3u : 5u)) {
        m->flash_count = 0;
        m->flash = !m->flash;
    }
    open = press(s, buttons);
    if (!(buttons & all))
        m->latch = 0;
    if (open)
        m->was_inventory = (buttons & PLAYER_BUTTON_INVENTORY) != 0;
    return open;
}

/* 0x43c330: each flash is 5 cycles on and 5 off; a mail's lasts 21 times
 * as long, and its icon shows for the first part of it. The first cycle
 * of each has a sound. */
static void pickups(Session *s)
{
    static const char *const sound[4][2] = {
        { NULL, NULL }, { "add_medi", "adding medipack" }, { "add_clip", "adding clip" },
        { "remora_enter", "email arriving" }
    };
    IconMenu *m = &s->game->menu;

    if (!m->packs && !m->clips && !m->mail)
        return;
    if (m->pickup_count++ < 4)
        return;
    m->pickup_count = 0;
    switch (m->pickup) {
    case 0:
        m->pickup = m->packs ? 1 : m->clips ? 2 : 3;
        sound_flat(s, sound[m->pickup][0], sound[m->pickup][1], 127, 0);
        break;
    case 1:
        m->pickup = 0;
        if (m->packs)
            m->packs--;
        break;
    case 2:
        m->pickup = 0;
        if (m->clips)
            m->clips--;
        break;
    default:
        if (++m->pickup == 24)
            m->pickup = 0;
    }
}

void icon_menu_new_cycle(Session *s)
{
    IconMenu *m = &s->game->menu;

    if (m->chosen && !s->player.has_target)
        m->chosen = 0;
    if (!s->game->el_dorado)
        pickups(s);
}

void icon_menu_move(Session *s)
{
    IconMenu *m = &s->game->menu;
    int32_t rest = s->game->el_dorado ? REST_Y_ED : REST_Y;

    if (!m->active)
        return;
    m->y = m->y - RISE < rest ? rest : m->y - RISE;
    m->shown_first = m->cursor;
    m->shown_x = 0;
    if (m->scrolling && m->scroll < SCROLL_END) {   /* 0x43c520 */
        if (m->scrolling == 2) {
            m->shown_x = m->scroll - SCROLL_END;
        } else {
            m->shown_x = -m->scroll;
            m->shown_first = m->first;
        }
        m->scroll += 15;
    } else if (m->scrolling) {
        m->scroll = 0;
        m->scrolling = 0;
        m->first = (uint8_t)m->cursor;
    }
    m->moving = m->shown_x != 0 || m->shown_first != m->cursor;
}

void icon_menu_got_clips(IconMenu *m, int count)
{
    m->clips = (uint8_t)count;
    m->pickup_count = 0;
}

void icon_menu_got_packs(IconMenu *m, int count)
{
    m->packs = (uint8_t)count;
    m->pickup_count = 0;
}

void icon_menu_got_mail(IconMenu *m)
{
    /* The mail's icon takes the last place of the row. */
    if (m->active && m->list && m->list->icons >= ICON_MENU_ACROSS)
        icon_menu_close(m);
    m->mail = 1;
    m->pickup_count = 0;
}
