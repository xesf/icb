/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * menu.c
 *
 * See menu.h. Positions, colours and texts are the original's. The
 * options, the extras and typing a save's name are not done.
 */
#include "menu.h"

#include <stdio.h>
#include <string.h>

#include "../core/hash.h"

/* The items of the pages with a plain list, and where each is. */
typedef struct { const char *text; int y; } Item;

static const Item pause_items[] = {
    { "opt_continue", 130 }, { "opt_savegame", 150 }, { "opt_loadgame", 170 }, { "opt_options", 190 }, { "opt_quit", 210 }
};
static const Item title_items[] = {
    { "opt_newgame", 120 }, { "opt_loadgame", 140 }, { "opt_options", 160 }, { "opt_extras", 180 }, { "opt_exitgame", 220 }
};
enum { PAUSE_CONTINUE, PAUSE_SAVE, PAUSE_LOAD, PAUSE_OPTIONS, PAUSE_QUIT };
enum { TITLE_NEW, TITLE_LOAD, TITLE_OPTIONS, TITLE_EXTRAS, TITLE_EXIT };

static int can_choose(const Menu *m, int item)
{
    if (m->page == MENU_PAUSE)
        return item != PAUSE_OPTIONS && (item != PAUSE_SAVE || m->can_save);
    if (m->page == MENU_TITLE)
        return item != TITLE_OPTIONS && item != TITLE_EXTRAS;
    return 1;
}

static void open_page(Menu *m, MenuPage page, int item)
{
    m->page = page;
    m->item = item;
}

/* 0x44afd0 */
static void read_thumbs(Menu *m)
{
    int i;

    for (i = 0; i < MENU_ROWS; i++) {
        char path[700];

        save_path(path, sizeof(path), m->root, m->el_dorado, m->first + i, 1);
        m->has_thumb[i] = (uint8_t)(m->header[m->first + i].used && thumb_read(path, m->thumb[i]));
    }
}

static void open_list(Menu *m, MenuPage page)
{
    open_page(m, page, m->latest % MENU_ROWS);
    m->first = m->latest / MENU_ROWS * MENU_ROWS;
    read_thumbs(m);
}

/* 0x4524f0: the picture behind the menu is 80 darker. */
static void open_menu(Menu *m, const GameState *g, const char *root, const uint32_t *screen, MenuPage page)
{
    int i, k;

    memset(m, 0, sizeof(*m));
    m->up = 1;
    m->home = page;
    m->held = 1;
    m->el_dorado = g->el_dorado;
    snprintf(m->root, sizeof(m->root), "%s", root);
    for (i = 0; i < 640 * 480; i++) {
        uint32_t c = 0;

        for (k = 0; screen && k < 24; k += 8) {
            uint32_t v = screen[i] >> k & 0xFF;

            c |= (v > 0x50 ? v - 0x50 : 0) << k;
        }
        m->behind[i] = 0xFF000000u | c;
    }
    m->latest = save_list(root, g->el_dorado, m->header);
    open_page(m, page, 0);
}

/* The mission's name in the menus, which a new save takes. */
static const char *mission_text(GameState *g, const GameScript *gs)
{
    static const struct { const char *number, *text; } icb[] = {
        { "10", "opt_submarine" }, { "01", "opt_investigatemine" }, { "02", "opt_securityhq" }, { "03", "opt_landtrain" },
        { "04", "opt_containment" }, { "05", "opt_refinery" }, { "07", "opt_mainlandbase" }
    };
    /* El Dorado's are matched by what they say. */
    static const struct { const char *number, *text; } ed[] = {
        { "01", "opt_spain" }, { "02", "opt_ship" }, { "03", "opt_jungle" }, { "04", "opt_eldorado" }
    };
    size_t i;

    if (g->el_dorado) {
        for (i = 0; i < sizeof(ed) / sizeof(ed[0]); i++)
            if (strcmp(g->mission_number, ed[i].number) == 0)
                return ed[i].text;
        return gs->mission;
    }
    if (strcmp(g->mission_number, "08") == 0)
        return globals_get(&g->globals, hash_string("mission9"), "mission9", 1) ? "opt_escape" : "opt_islandbase";
    for (i = 0; i < sizeof(icb) / sizeof(icb[0]); i++)
        if (strcmp(g->mission_number, icb[i].number) == 0)
            return icb[i].text;
    return gs->mission;
}

void menu_open_pause(Menu *m, const Hud *h, GameState *g, const Session *s, const GameScript *gs,
                     const uint32_t *screen)
{
    const char *name = mission_text(g, gs), *text = hud_text(h, name);

    open_menu(m, g, gs->root, screen, MENU_PAUSE);
    thumb_make(screen, m->now);
    snprintf(m->name, sizeof(m->name), "%s", text ? text : name);
    /* missionelapsedtime counts frames, taken here as 12 a second. */
    m->seconds = (uint32_t)(globals_get(&g->globals, hash_string("missionelapsedtime"), "missionelapsedtime", 1) *
                            (double)0.083333336f);
    m->can_save = s->player.moved && gs->mission[0];
}

void menu_open_title(Menu *m, const GameState *g, const char *root)
{
    open_menu(m, g, root, NULL, MENU_TITLE);
}

void menu_open_load(Menu *m, const GameState *g, const char *root, const uint32_t *screen)
{
    open_menu(m, g, root, screen, MENU_LOAD);
    m->over = 1;
    open_list(m, MENU_LOAD);
}

static void write_slot(Menu *m, GameScript *gs, GameState *g, Session *s)
{
    char path[700];

    save_path(path, sizeof(path), m->root, m->el_dorado, m->slot, 0);
    if (save_write(path, m->name, m->seconds, gs, g, s)) {
        save_path(path, sizeof(path), m->root, m->el_dorado, m->slot, 1);
        thumb_write(path, m->now);
        m->latest = m->slot;
        m->header[m->slot].used = 1;
        snprintf(m->header[m->slot].name, sizeof(m->header[0].name), "%s", m->name);
        m->header[m->slot].seconds = m->seconds;
    }
    read_thumbs(m);
    open_page(m, MENU_SAVE, MENU_BACK);
}

/* 0x44b6f0: an item is chosen. */
static MenuAnswer choose(Menu *m, GameScript *gs, GameState *g, Session *s)
{
    char path[700];

    switch (m->page) {
    case MENU_PAUSE:
        switch (m->item) {
        case PAUSE_CONTINUE: return MENU_CONTINUE;
        case PAUSE_SAVE:     open_list(m, MENU_SAVE); break;
        case PAUSE_LOAD:     open_list(m, MENU_LOAD); break;
        case PAUSE_QUIT:     open_page(m, MENU_QUIT, 1); break;
        }
        break;
    case MENU_TITLE:
        switch (m->item) {
        case TITLE_NEW:  return MENU_NEW_GAME;
        case TITLE_LOAD: open_list(m, MENU_LOAD); break;
        case TITLE_EXIT: open_page(m, MENU_EXIT, 1); break;
        }
        break;
    case MENU_SAVE:
        if (m->item == MENU_BACK) {
            open_page(m, MENU_PAUSE, PAUSE_CONTINUE);
            break;
        }
        m->slot = m->first + m->item;
        if (m->header[m->slot].used)
            open_page(m, MENU_OVERWRITE, 1);
        else
            write_slot(m, gs, g, s);
        break;
    case MENU_OVERWRITE:
        if (m->item == 0)
            write_slot(m, gs, g, s);
        else
            open_page(m, MENU_SAVE, m->slot - m->first);
        break;
    case MENU_LOAD:
        if (m->item == MENU_BACK) {
            if (m->over)
                return MENU_LEAVE;
            open_page(m, m->home, m->home == MENU_TITLE ? (int)TITLE_LOAD : (int)PAUSE_LOAD);
            break;
        }
        if (!m->header[m->first + m->item].used)
            break;
        save_path(path, sizeof(path), m->root, m->el_dorado, m->first + m->item, 0);
        switch (save_read(path, gs, g, s)) {
        case LOAD_DONE:       return MENU_LOADED;
        case LOAD_NO_SESSION: return MENU_BROKEN;
        default:              fprintf(stderr, "load game failed\n");
        }
        break;
    case MENU_QUIT:
        if (m->item == 0)
            return MENU_TO_TITLE;
        open_page(m, MENU_PAUSE, PAUSE_QUIT);
        break;
    case MENU_EXIT:
        if (m->item == 0)
            return MENU_LEAVE;
        open_page(m, MENU_TITLE, TITLE_EXIT);
        break;
    }
    return MENU_NOTHING;
}

/* 0x449ff0: up and down go round, past what cannot be chosen. */
static void move(Menu *m, int down)
{
    int n = m->page == MENU_OVERWRITE || m->page == MENU_QUIT || m->page == MENU_EXIT ? 2 : 5;

    do
        m->item = (m->item + (down ? 1 : n - 1)) % n;
    while (!can_choose(m, m->item));
}

void menu_escape(Menu *m)
{
    switch (m->page) {
    case MENU_PAUSE:
        m->item = PAUSE_CONTINUE;
        break;
    case MENU_SAVE: case MENU_LOAD:
        m->item = MENU_BACK;
        break;
    case MENU_OVERWRITE: case MENU_QUIT: case MENU_EXIT:
        m->item = 1;
        break;
    case MENU_TITLE:
        m->item = TITLE_EXIT;
        break;
    }
    m->escape = 1;
}

MenuAnswer menu_cycle(Menu *m, GameScript *gs, GameState *g, Session *s)
{
    const uint8_t *c = g->controls;
    int list = m->page == MENU_SAVE || m->page == MENU_LOAD;
    int ask = m->page == MENU_OVERWRITE || m->page == MENU_QUIT || m->page == MENU_EXIT;
    int up = c[PCTRL_UP], down = c[PCTRL_DOWN], left = c[PCTRL_LEFT], right = c[PCTRL_RIGHT];
    int chosen = c[PCTRL_INTERACT] || c[PCTRL_INVENTORY];

    if (m->escape) {
        m->escape = 0;
        return choose(m, gs, g, s);
    }
    if (!up && !down && !left && !right && !chosen) {
        m->held = 0;
        return MENU_NOTHING;
    }
    if (m->held)
        return MENU_NOTHING;
    m->held = 1;
    if (chosen)
        return choose(m, gs, g, s);
    if (list && (left || right)) {
        int first = m->first + (right ? MENU_ROWS : -MENU_ROWS);

        if (first >= 0 && first + MENU_ROWS <= SAVE_SLOTS) {
            m->first = first;
            read_thumbs(m);
        }
    } else if (up || down) {
        move(m, down);
    } else if (ask) {
        move(m, right);
    }
    return MENU_NOTHING;
}

/* --- drawing ---------------------------------------------------------- */

static void draw_items(const Menu *m, const Hud *h, uint32_t *screen, const Item *item, int n)
{
    int i;

    for (i = 0; i < n; i++)
        hud_menu_text(h, screen, hud_text(h, item[i].text), -1, item[i].y,
                      m->item == i ? HUD_RED : can_choose(m, i) ? HUD_WHITE : HUD_GREY);
}

/* 0x447f60: the box round a list, about (320, 180): two lines, as wide as
 * the widest item and 30. */
static void draw_frame(const Hud *h, uint32_t *screen, const Item *item, int n)
{
    int i, w = 0, high = 5 * (hud_menu_height(h) + 10), x0, x1, y0, y1;

    for (i = 0; i < n; i++) {
        int t = hud_menu_width(h, hud_text(h, item[i].text));

        if (t > w)
            w = t;
    }
    w += 30;
    x0 = 320 - w / 2, x1 = 320 + w / 2, y0 = 180 - high / 2, y1 = 180 + high / 2;
    hud_menu_box(screen, x0, y0, x1 - x0, y1 - y0, 0);
}

/* 0x44ce60: the rows; 0x44d8a0 and 0x4488f0: what is round them. */
static void draw_list(const Menu *m, const Hud *h, uint32_t *screen)
{
    char line[40];
    int i, x, y, y0 = 240 - hud_menu_height(h) / 2, tall = hud_menu_height(h) - 2, w;

    for (i = 0; i < MENU_ROWS; i++) {
        const SaveHeader *e = &m->header[m->first + i];
        int shade = m->item == i ? HUD_RED : HUD_WHITE, py;
        uint32_t t = e->seconds;

        y = 130 + 62 * i;
        snprintf(line, sizeof(line), "%d", m->first + i + 1);
        hud_menu_text(h, screen, line, 150 - hud_menu_width(h, line), y, shade);
        hud_menu_box(screen, 159, y - 1, 65, 49, m->item == i);
        if (m->has_thumb[i])
            for (py = 0; py < THUMB_H; py++)
                memcpy(screen + (y + py) * 640 + 160, m->thumb[i] + py * THUMB_W, THUMB_W * sizeof(uint32_t));
        hud_menu_text(h, screen, e->used ? e->name : hud_text(h, "opt_empty"), 240, y, shade);
        snprintf(line, sizeof(line), "%02u:%02u:%02u", t / 3600 % 100, t / 60 % 60, t % 60);
        hud_menu_text(h, screen, line, 240, y + 18, shade);
    }
    x = m->home == MENU_PAUSE ? 40 : 60;
    if (m->first) {
        w = hud_menu_width(h, "<") + 18;
        hud_menu_box(screen, x, y0, w, tall, 0);
        hud_menu_text(h, screen, "<", x + 10, y0 - 2, HUD_WHITE);
    }
    if (m->first < SAVE_SLOTS - MENU_ROWS) {
        w = hud_menu_width(h, ">") + 18;
        x = 640 - x - w;
        hud_menu_box(screen, x, y0, w, tall, 0);
        hud_menu_text(h, screen, ">", x + 10, y0 - 2, HUD_WHITE);
    }
    hud_menu_title(h, screen, m->page == MENU_SAVE ? "opt_savegame" : "opt_loadgame", 80);
    hud_menu_text(h, screen, hud_text(h, "opt_back"), -1, 378, m->item == MENU_BACK ? HUD_RED : HUD_WHITE);
}

/* 0x449230 and 0x449380: a question. */
static void draw_question(const Menu *m, const Hud *h, uint32_t *screen, const char *title, const char *question)
{
    const char *yes = hud_text(h, "opt_yes");

    hud_menu_title(h, screen, title, 80);
    hud_menu_text(h, screen, hud_text(h, question), -1, 140, HUD_WHITE);
    hud_menu_text(h, screen, yes, 310 - hud_menu_width(h, yes), 172, m->item == 0 ? HUD_RED : HUD_WHITE);
    hud_menu_text(h, screen, "/", -1, 172, HUD_WHITE);
    hud_menu_text(h, screen, hud_text(h, "opt_no"), 330, 172, m->item == 1 ? HUD_RED : HUD_WHITE);
}

void menu_draw(const Menu *m, const Hud *h, uint32_t *screen)
{
    memcpy(screen, m->behind, sizeof(m->behind));
    switch (m->page) {
    case MENU_PAUSE:
        draw_items(m, h, screen, pause_items, 5);
        draw_frame(h, screen, pause_items, 5);
        break;
    case MENU_TITLE:
        draw_items(m, h, screen, title_items, 5);
        break;
    case MENU_SAVE:
    case MENU_LOAD:
        draw_list(m, h, screen);
        break;
    case MENU_OVERWRITE:
        draw_question(m, h, screen, "questttl", "okoverquest");
        break;
    case MENU_QUIT:
        draw_question(m, h, screen, "opt_quit", "opt_confirm");
        break;
    case MENU_EXIT:
        draw_question(m, h, screen, "opt_exitgame", "opt_confirm");
        break;
    }
    if (m->home == MENU_PAUSE)
        hud_menu_text(h, screen, hud_text(h, "opt_gamepaused"), -1, 430, HUD_WHITE);
}
