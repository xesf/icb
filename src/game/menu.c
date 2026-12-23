/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * menu.c
 *
 * See menu.h. Positions, colours and texts are the original's.
 */
#include "menu.h"

#include <stdio.h>
#include <string.h>

#include "../core/hash.h"
#include "../movie/bink.h"
#include "actor_view.h"

/* The items of the pages with a plain list, and where each is. */
typedef struct { const char *text; int y; } Item;

static const Item pause_items[] = {
    { "opt_continue", 130 }, { "opt_savegame", 150 }, { "opt_loadgame", 170 }, { "opt_options", 190 }, { "opt_quit", 210 }
};
static const Item title_items[] = {
    { "opt_newgame", 120 }, { "opt_loadgame", 140 }, { "opt_options", 160 }, { "opt_extras", 180 }, { "opt_exitgame", 220 }
};
/* ED 0x44d030: no extras; what it has of them is here. */
static const Item title_items_ed[] = {
    { "opt_newgame", 180 }, { "opt_loadgame", 200 }, { "opt_options", 220 }, { "opt_movies", 240 }, { "opt_credits", 260 },
    { "opt_exitgame", 280 }
};
static const Item title_items_ed_play[] = {
    { "opt_newgame", 180 }, { "opt_loadgame", 200 }, { "opt_options", 220 }, { "opt_movies", 240 }, { "opt_playselect", 260 },
    { "opt_exitgame", 280 }
};
static const Item options_items[] = {   /* 0x450ca0 */
    { "opt_videosettings", 130 }, { "opt_audiosettings", 150 }, { "opt_controls", 170 }, { "opt_back", 205 }
};
static const Item extras_items[] = {    /* 0x44dcb0 */
    { "opt_movies", 130 }, { "opt_slideshow", 150 }, { "opt_playselect", 170 }, { "opt_profiles", 190 },
    { "opt_credits", 210 }, { "opt_back", 240 }
};
static const Item play_items[] = {      /* 0x44dee0 */
    { "opt_investigatemine", 130 }, { "opt_securityhq", 150 }, { "opt_landtrain", 170 }, { "opt_containment", 190 },
    { "opt_refinery", 210 }, { "opt_mainlandbase", 230 }, { "opt_islandbase", 250 }, { "opt_escape", 270 },
    { "opt_submarine", 290 }, { "opt_back", 330 }
};
static const Item play_items_ed[] = {   /* ED 0x451280 */
    { "opt_spain", 130 }, { "opt_ship", 150 }, { "opt_jungle", 170 }, { "opt_eldorado", 190 }, { "opt_back", 230 }
};
static const Item profile_items[] = {   /* 0x44e360: the names are not of the texts */
    { "Cord", 130 }, { "Chi", 150 }, { "Gregor", 170 }, { "Nagarov", 190 }, { "Lukyan", 210 }, { "Keiffer", 230 },
    { "Tolstov", 250 }, { "Alexandra", 270 }, { "Oliakov", 290 }, { "Spectre", 310 }, { "opt_back", 350 }
};
/* The bookmarks of the game script they go to. */
static const char *const bookmarks[] = {
    "m01_investigate_mine", "m02_security_hq", "m03_land_train", "m04_raid_on_containment", "m05_sabotage_refinery",
    "m07_mainland_base", "m08_entering_island_base", "m09_escape_island_base", "m10_submarine"
};
static const char *const bookmarks_ed[] = { "m01_spain", "m02_ship", "m03_jungle", "m04_in_el_dorado" };

enum { PAUSE_CONTINUE, PAUSE_SAVE, PAUSE_LOAD, PAUSE_OPTIONS, PAUSE_QUIT };
enum { TITLE_NEW, TITLE_LOAD, TITLE_OPTIONS, TITLE_EXTRAS, TITLE_EXIT };
enum { TITLE_ED_MOVIES = 3, TITLE_ED_CREDITS, TITLE_ED_EXIT };
enum { OPTIONS_VIDEO, OPTIONS_AUDIO, OPTIONS_CONTROLS, OPTIONS_BACK };
enum { EXTRAS_MOVIES, EXTRAS_SLIDES, EXTRAS_PLAY, EXTRAS_PROFILES, EXTRAS_CREDITS, EXTRAS_BACK };
enum { AUDIO_MUSIC, AUDIO_SPEECH, AUDIO_EFFECTS, AUDIO_BACK, AUDIO_ITEMS };
/* The original has two more, the shadows and the most frames a second,
 * after a secret word. */
enum { VIDEO_SUBTITLES, VIDEO_TINTS, VIDEO_BACK, VIDEO_ITEMS };
enum { CONTROLS_DEVICE, CONTROLS_METHOD, CONTROLS_FIRST };   /* the controls, defaults and back follow */

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

/* The items of a page that is only a list of them; NULL for the others. */
static const Item *items_of(const Menu *m, int *n)
{
    switch (m->page) {
    case MENU_PAUSE:   *n = COUNT(pause_items);   return pause_items;
    case MENU_OPTIONS: *n = COUNT(options_items); return options_items;
    case MENU_EXTRAS:  *n = COUNT(extras_items);  return extras_items;
    case MENU_PLAY:
        *n = m->el_dorado ? COUNT(play_items_ed) : COUNT(play_items);
        return m->el_dorado ? play_items_ed : play_items;
    case MENU_PROFILES: *n = COUNT(profile_items); return profile_items;
    case MENU_TITLE:
        *n = m->el_dorado ? COUNT(title_items_ed) : COUNT(title_items);
        return !m->el_dorado ? title_items : m->g->options.play_mission ? title_items_ed_play : title_items_ed;
    default:
        return NULL;
    }
}

/* The controls page has them in two halves (0x450340, ED 0x451fb0). */
static const uint8_t half_icb[2][7] = {
    { PCTRL_UP, PCTRL_DOWN, PCTRL_LEFT, PCTRL_RIGHT, PCTRL_RUN, PCTRL_SIDESTEP, OPTION_CONTROLS },
    { PCTRL_CROUCH, PCTRL_INTERACT, PCTRL_ARM, PCTRL_ATTACK, PCTRL_INVENTORY, PCTRL_REMORA, OPTION_PAUSE }
};
static const uint8_t half_ed[2][5] = {
    { PCTRL_UP, PCTRL_DOWN, PCTRL_LEFT, PCTRL_RIGHT, PCTRL_RUN },
    { PCTRL_SIDESTEP, PCTRL_CROUCH, PCTRL_INTERACT, PCTRL_INVENTORY, OPTION_PAUSE }
};

static int halves(const Menu *m) { return m->el_dorado ? 5 : 7; }

/* The control of the page's row, or OPTION_CONTROLS. */
static int control_at(const Menu *m, int row)
{
    if (row < 0 || row >= halves(m))
        return OPTION_CONTROLS;
    return m->el_dorado ? half_ed[m->second][row] : half_icb[m->second][row];
}

static int can_choose(const Menu *m, int item)
{
    if (m->page == MENU_PAUSE)
        return item != PAUSE_SAVE || m->can_save;
    if (m->page == MENU_EXTRAS && (item == EXTRAS_SLIDES || item == EXTRAS_PLAY || item == EXTRAS_PROFILES))
        return m->g->options.completed;
    if (m->page == MENU_CONTROLS && item >= CONTROLS_FIRST && item < CONTROLS_FIRST + halves(m))
        return control_at(m, item - CONTROLS_FIRST) != OPTION_CONTROLS;
    return 1;
}

/* How many items up and down go round. */
static int items_on(const Menu *m)
{
    int n;

    if (items_of(m, &n) != NULL)
        return n;
    switch (m->page) {
    case MENU_AUDIO:    return AUDIO_ITEMS;
    case MENU_VIDEO:    return VIDEO_ITEMS;
    case MENU_CONTROLS: return CONTROLS_FIRST + halves(m) + 2;
    case MENU_SAVE: case MENU_LOAD: return MENU_ROWS + 1;
    default:            return 2;
    }
}

/* The character of a page; there is one at a time. */
static ActorView view;

void menu_close(Menu *m)
{
    actor_view_close(&view);
    m->up = 0;
}

static void open_page(Menu *m, MenuPage page, int item)
{
    static const char *const title[MENU_SLIDES + 1] = {
        [MENU_OPTIONS] = "opt_options", [MENU_SAVE] = "opt_savegame", [MENU_LOAD] = "opt_loadgame",
        [MENU_QUIT] = "opt_quit", [MENU_EXTRAS] = "opt_extras", [MENU_MOVIES] = "opt_movies",
        [MENU_PLAY] = "opt_playselect", [MENU_EXIT] = "opt_exitgame"
    };

    if (page != m->page)
        actor_view_close(&view);
    m->turning = 0;
    if (page != m->page && m->page == m->home && title[page]) {   /* 0x451b00 */
        m->box = BOX_LEAVES;
        m->box_since = m->clock;
        m->box_title = title[page];
    } else if (page != m->page && page == m->home && m->box_title) {
        m->box = BOX_RETURNS;
        m->box_since = m->clock;
    }
    m->moved = m->clock;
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
static void open_menu(Menu *m, GameState *g, const char *root, const uint32_t *screen, MenuPage page)
{
    int i, k;

    memset(m, 0, sizeof(*m));
    m->up = 1;
    m->home = m->page = page;
    m->quiet_most = 60000;
    m->box = page == MENU_PAUSE ? BOX_OPENS : BOX_RESTS;
    m->held = 1;
    m->g = g;
    m->button = m->axis = -1;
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

void menu_open_title(Menu *m, GameState *g, const char *root)
{
    open_menu(m, g, root, NULL, MENU_TITLE);
}

void menu_open_load(Menu *m, GameState *g, const char *root, const uint32_t *screen)
{
    open_menu(m, g, root, screen, MENU_LOAD);
    m->over = 1;
    open_list(m, MENU_LOAD);
}

#define NAME_LETTERS 22

/* 0x44c930, ED 0x44fe50. El Dorado's names can have the Spanish n too. */
void menu_type(Menu *m, int c)
{
    size_t n = strlen(m->typed_name);

    if (!m->naming)
        return;
    if (c == 13) {
        m->enter = n != 0;
    } else if (c == 8) {
        if (n)
            m->typed_name[n - 1] = '\0';
        m->fresh = 0;
    } else if ((c >= 32 && c <= 122) || (m->el_dorado && (c == 0xF1 || c == 0xD1))) {
        if (m->fresh)
            n = 0;
        m->fresh = 0;
        if (n < NAME_LETTERS) {
            m->typed_name[n] = (char)c;
            m->typed_name[n + 1] = '\0';
        }
    }
}

static void write_slot(Menu *m, GameScript *gs, GameState *g, Session *s)
{
    char path[700];

    save_path(path, sizeof(path), m->root, m->el_dorado, m->slot, 0);
    if (save_write(path, m->typed_name, m->seconds, gs, g, s)) {
        save_path(path, sizeof(path), m->root, m->el_dorado, m->slot, 1);
        thumb_write(path, m->now);
        m->latest = m->slot;
        m->header[m->slot].used = 1;
        snprintf(m->header[m->slot].name, sizeof(m->header[0].name), "%s", m->typed_name);
        m->header[m->slot].seconds = m->seconds;
    }
    read_thumbs(m);
    open_page(m, MENU_SAVE, MENU_BACK);
}

/* What the character does on the controls page: up to five animations for
 * each control, one after the other (0x446680, ED 0x44ab90). set NULL:
 * "unarmed". */
typedef struct { const char *set, *anim; uint8_t back, loops; } Act;
#define ACTS 5
static const Act acts_icb[OPTION_CONTROLS][ACTS] = {
    { { NULL, "stand_to_walk", 0, 0 }, { NULL, "walk", 0, 3 }, { NULL, "walk_to_stand", 0, 0 }, { NULL, "stand", 0, 20 } },
    { { NULL, "stand_to_walk", 0, 0 }, { NULL, "walk", 0, 3 }, { NULL, "walk_to_stand", 0, 0 },
      { NULL, "step_backward", 0, 3 }, { NULL, "stand", 0, 20 } },
    { { NULL, "stand_to_walk", 0, 0 }, { NULL, "walk", 0, 3 }, { NULL, "walk_to_stand", 0, 0 },
      { NULL, "sidestep_left", 0, 3 }, { NULL, "stand", 0, 20 } },
    { { NULL, "stand_to_walk", 0, 0 }, { NULL, "walk", 0, 3 }, { NULL, "walk_to_stand", 0, 0 },
      { NULL, "sidestep_left", 1, 3 }, { NULL, "stand", 0, 20 } },
    { { NULL, "sidestep_left", 0, 3 }, { NULL, "stand", 0, 10 }, { NULL, "step_backward", 0, 3 },
      { NULL, "sidestep_left", 1, 3 }, { NULL, "stand", 0, 30 } },
    { { NULL, "stand_to_run", 0, 0 }, { NULL, "run", 0, 5 }, { NULL, "run_to_stand", 0, 0 } },
    { { NULL, "stand", 0, 0 }, { "crouched", "stand_crouch_to_stand", 1, 0 }, { "crouched", "stand", 0, 20 },
      { "crouched", "stand_crouch_to_stand", 0, 0 } },
    { { NULL, "pick_up_object_from_table", 0, 0 }, { NULL, "use_card_on_slot", 0, 0 } },
    { { "gun", "pull_out_weapon", 0, 0 }, { "gun", "stand", 0, 30 }, { "gun", "put_away_weapon", 0, 0 } },
    { { NULL, "low_strike", 0, 0 }, { "gun", "pull_out_weapon", 0, 0 }, { "gun", "stand_and_shoot", 0, 3 },
      { "gun", "put_away_weapon", 0, 0 }, { NULL, "stand", 0, 12 } },
    { { NULL, "stand", 0, 0 } },
    { { NULL, "use_remora", 0, 0 }, { NULL, "use_remora", 1, 0 } },
    { { NULL, "shrug", 0, 0 }, { NULL, "stand", 0, 15 } }
};
#define WALKS { { NULL, "walk_left", 0, 0 }, { NULL, "walk_right", 0, 0 } }
static const Act acts_ed[OPTION_CONTROLS][ACTS] = {
    WALKS, WALKS, WALKS, WALKS,
    { { NULL, "sidestep_right", 0, 1 }, { NULL, "stand", 0, 5 }, { NULL, "step_backward", 0, 1 },
      { NULL, "sidestep_right", 1, 1 }, { NULL, "stand", 0, 20 } },
    { { NULL, "run_right", 0, 0 }, { NULL, "run_left", 0, 0 } },
    { { "crouched", "stand_crouch_to_stand", 1, 0 }, { "crouched", "stand", 0, 10 },
      { "crouched", "stand_crouch_to_stand", 0, 0 }, { NULL, "stand", 0, 10 } },
    { { "common", "thinking", 0, 0 }, { "common", "pick_up_object_from_table", 0, 0 }, { "common", "manipulate", 0, 0 } },
    { { NULL, NULL, 0, 0 } }, { { NULL, NULL, 0, 0 } },
    { { "common", "put_in_pocket", 0, 0 }, { "common", "put_in_pocket", 1, 0 } },
    { { NULL, NULL, 0, 0 } },
    { { "common", "shrug", 0, 0 } }
};

static void act(Menu *m, int n)
{
    int c = control_at(m, m->item - CONTROLS_FIRST);
    const Act *a = c < OPTION_CONTROLS ? (m->el_dorado ? acts_ed : acts_icb)[c] : NULL;

    if (a == NULL) {
        actor_view_play(&view, NULL, "stand", 1, 0);
        return;
    }
    m->act = n < ACTS && a[n].anim ? n : 0;
    a += m->act;
    actor_view_play(&view, a->set, a->anim, !a->back, a->loops);
}

/* 0x44fbd0, ED 0x451870: there the player is drawn as lines, green or
 * orange. */
static void open_controls(Menu *m)
{
    static const uint8_t green[3] = { 3, 204, 0 }, orange[3] = { 250, 124, 0 };
    static const int32_t offset[3] = { -20, -15, -100 };

    open_page(m, MENU_CONTROLS, 0);
    m->second = 0;
    if (m->el_dorado)
        actor_view_open(&view, 1, m->root, "tulio", "standard", "stand", offset);
    else
        actor_view_open(&view, 0, m->root, "cord", "flack_jacket", "stand", offset);
    view.outline = 1;
    memcpy(view.outline_colour, m->el_dorado ? orange : green, sizeof(view.outline_colour));
}

/* 0x44e5a0. Two have more outfits, for who holds a digit. */
static void open_profile(Menu *m)
{
    static const struct { const char *who, *outfit[5]; int32_t offset[3]; } actor[] = {
        { "cord", { "casual_wear", "flack_jacket", "arctic_wear", "tech_suit", "vest" }, { -55, -23, -348 } },
        { "chi", { "arctic_wear", "casual_wear", "menial_wear", NULL, NULL }, { -55, -26, -348 } },
        { "gregor", { "combats", NULL, NULL, NULL, NULL }, { -55, -18, -210 } },
        { "nagarov", { "uniform", NULL, NULL, NULL, NULL }, { -55, -20, -308 } },
        { "lukyan", { "uniform", NULL, NULL, NULL, NULL }, { -55, -17, -210 } },
        { "keiffer", { "outfit", NULL, NULL, NULL, NULL }, { -55, -23, -348 } },
        { "scientist_contact", { "labcoat", NULL, NULL, NULL, NULL }, { -55, -20, -338 } },
        { "scientists_daughter", { "outfit", NULL, NULL, NULL, NULL }, { -55, -30, -368 } },
        { "oliakov", { "outfit", NULL, NULL, NULL, NULL }, { -55, -17, -280 } },
        { "spectre", { "outfit", NULL, NULL, NULL, NULL }, { -28, -10, 0 } }
    };
    int who = m->item, d = m->digit;

    m->who = who;
    m->scrolled = m->text_ends = 0;
    open_page(m, MENU_PROFILE, 0);
    actor_view_open(&view, 0, m->root, actor[who].who, actor[who].outfit[d >= 0 && d < 5 && actor[who].outfit[d] ? d : 0],
                    "walk", actor[who].offset);
}

/* The original's profiles show a picture each 40 ms; how often its
 * controls page did is not known: here as often as the game. */
static void move_view(Menu *m)
{
    uint32_t each = m->page == MENU_PROFILE ? 40 : FRAME_MS;
    int n;

    for (n = 0; m->clock - m->moved >= each && n < 4; n++) {
        m->moved += each;
        if (actor_view_step(&view) && m->page == MENU_CONTROLS)
            act(m, m->act + 1);
    }
    if (n == 4)
        m->moved = m->clock;
}

/* Back from the options: they are kept. */
static void options_over(Menu *m)
{
    options_write(&m->g->options, &m->g->sound, m->root, m->el_dorado);
    open_page(m, m->home, m->home == MENU_TITLE ? (int)TITLE_OPTIONS : (int)PAUSE_OPTIONS);
}

/* 0x44a760 for what is on or off. */
static void turn_over(Menu *m)
{
    Options *o = &m->g->options;

    if (m->page == MENU_VIDEO) {
        if (m->item == VIDEO_SUBTITLES)
            o->subtitles = !o->subtitles;
        else if (m->item == VIDEO_TINTS)
            o->see_through = !o->see_through;
        return;
    }
    if (m->item == CONTROLS_DEVICE) {
        if (!o->joystick && m->g->stick.there) {
            options_default_pad(o);
            o->joystick = 1;
        } else {
            options_default_keys(o);
            o->joystick = o->screen_relative = 0;
        }
    } else if (m->item == CONTROLS_METHOD) {
        o->screen_relative = o->joystick && !o->screen_relative;
    } else if (m->item < CONTROLS_FIRST + halves(m)) {
        m->second = !m->second;
        if (!can_choose(m, m->item))
            m->item--;
    }
}

/* The controls page. A control loses its key, and waits for another. */
static void choose_control(Menu *m)
{
    Options *o = &m->g->options;
    int c = control_at(m, m->item - CONTROLS_FIRST);

    if (c < OPTION_CONTROLS) {
        o->key[c] = 0;
        o->pad[c] = PAD_NONE;
        m->waiting = 1;
        m->blink = 0;
        m->held = 1;
    } else if (m->item == CONTROLS_FIRST + halves(m)) {
        if (o->joystick)
            options_default_pad(o);
        else
            options_default_keys(o);
    } else if (m->item > CONTROLS_FIRST + halves(m)) {
        open_page(m, MENU_OPTIONS, OPTIONS_CONTROLS);
    }
}

/* 0x44f6a0, ED 0x451410: the key or button pressed is the control's, and
 * no other's. The key of the pause cannot be taken. */
static void take_control(Menu *m)
{
    Options *o = &m->g->options;
    int c = control_at(m, m->item - CONTROLS_FIRST), i;
    int way = c <= PCTRL_RIGHT;

    if (m->held) {   /* until what chose it is let go */
        m->held = m->key || m->button >= 0;
        return;
    }
    if (o->joystick && (way ? m->axis >= 0 : m->button >= 0)) {
        int first = way ? 0 : PCTRL_RIGHT + 1, last = way ? (int)PCTRL_RIGHT : OPTION_CONTROLS - 1;
        int v = way ? m->axis : m->button;

        for (i = first; i <= last; i++)
            if (o->pad[i] == v)
                o->pad[i] = PAD_NONE;
        o->pad[c] = (uint8_t)v;
    } else if (options_key_name(m->key) && !(o->joystick && way) && m->key != o->key[OPTION_PAUSE]) {
        for (i = 0; i < OPTION_CONTROLS; i++)
            if (o->key[i] == m->key)
                o->key[i] = 0;
        o->key[c] = (uint8_t)m->key;
    } else {
        m->blink = (m->blink + 1) % 10;
        return;
    }
    m->waiting = m->blink = 0;
    m->held = 1;
}

/* The first movie of the next page, or of this one if there is no more. */
static int next_films(const Menu *m)
{
    return m->film + MENU_FILMS < options_movie_count(m->el_dorado) ? m->film + MENU_FILMS : m->film;
}

static void open_films(Menu *m)
{
    open_page(m, MENU_MOVIES, 0);
    if (m->el_dorado)   /* ED 0x44bea0: the introduction is there from the start */
        m->g->options.seen[0] = 1;
}

/* 0x4514e0 starts. */
static void turn_page(Menu *m, int from, int on)
{
    if (m->clock == 0)
        return;
    m->turning = on ? 1 : -1;
    m->turning_since = m->clock;
    m->old_first = from;
}

static MenuAnswer choose_film(Menu *m)
{
    if (m->item == MENU_FILM_BACK) {
        if (m->el_dorado)
            open_page(m, MENU_TITLE, TITLE_ED_MOVIES);
        else
            open_page(m, MENU_EXTRAS, EXTRAS_MOVIES);
    } else if (m->item == MENU_FILM_LEFT) {
        m->film -= m->film ? MENU_FILMS : 0;
    } else if (m->item == MENU_FILM_MORE) {
        m->film = next_films(m);
    } else if (m->g->options.seen[m->film + m->item]) {
        m->wanted = options_movie(m->el_dorado, m->film + m->item);
        return MENU_MOVIE;
    }
    return MENU_NOTHING;
}

/* 0x449ff0 and 0x44a760, page 16. */
static void move_film(Menu *m, int up, int down, int left, int right)
{
    int i = m->item, to = i;

    if (up || down) {
        if (i > MENU_FILM_BACK)
            return;
        if (down)
            to = i > 7 ? MENU_FILM_BACK : i + 4;
        else if (i >= 4)
            to = i == MENU_FILM_BACK ? 9 : i - 4;
    } else if (i == MENU_FILM_BACK) {
        return;
    } else if (right) {
        if (i == MENU_FILM_MORE || (i != MENU_FILM_LEFT && (i & 3) == 3)) {
            if (next_films(m) != m->film) {
                m->item = MENU_FILM_MORE;
                m->film = next_films(m);
            }
            return;
        }
        to = i == MENU_FILM_LEFT ? 4 : i + 1;
    } else if (left) {
        if (i == MENU_FILM_LEFT || (i != MENU_FILM_MORE && (i & 3) == 0)) {
            if (m->film) {
                m->item = MENU_FILM_LEFT;
                m->film -= MENU_FILMS;
            }
            return;
        }
        to = i == MENU_FILM_MORE ? 7 : i - 1;
    }
    if (to >= MENU_FILM_BACK || m->film + to < options_movie_count(m->el_dorado))
        m->item = to;
}

static MenuAnswer play_mission(Menu *m)
{
    if (m->item < (m->el_dorado ? COUNT(bookmarks_ed) : COUNT(bookmarks))) {
        m->wanted = m->el_dorado ? bookmarks_ed[m->item] : bookmarks[m->item];
        return MENU_MISSION;
    }
    if (m->el_dorado)
        open_page(m, MENU_TITLE, TITLE_ED_CREDITS);
    else
        open_page(m, MENU_EXTRAS, EXTRAS_PLAY);
    return MENU_NOTHING;
}

static MenuAnswer choose_on_title(Menu *m)
{
    switch (m->item) {
    case TITLE_NEW:     return MENU_NEW_GAME;
    case TITLE_LOAD:    open_list(m, MENU_LOAD); return MENU_NOTHING;
    case TITLE_OPTIONS: open_page(m, MENU_OPTIONS, OPTIONS_VIDEO); return MENU_NOTHING;
    }
    if (!m->el_dorado) {
        if (m->item == TITLE_EXTRAS)
            open_page(m, MENU_EXTRAS, EXTRAS_MOVIES);
        else
            open_page(m, MENU_EXIT, 1);
    } else if (m->item == TITLE_ED_MOVIES) {
        open_films(m);
    } else if (m->item == TITLE_ED_EXIT) {
        open_page(m, MENU_EXIT, 1);
    } else if (m->g->options.play_mission) {
        open_page(m, MENU_PLAY, 0);
    } else {
        return MENU_CREDITS;
    }
    return MENU_NOTHING;
}

/* The name is typed: saved, or first the question. */
static void name_slot(Menu *m, GameScript *gs, GameState *g, Session *s)
{
    if (m->button != 0)
        m->held = 0;
    else if (!m->held && m->g->stick.on)   /* its first button is as Return */
        m->enter = m->typed_name[0] != '\0';
    m->cursor = (m->cursor + 1) % 14;
    if (!m->enter)
        return;
    m->naming = 0;
    m->held = 1;
    if (m->header[m->slot].used)
        open_page(m, MENU_OVERWRITE, 1);
    else
        write_slot(m, gs, g, s);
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
        case PAUSE_OPTIONS:  open_page(m, MENU_OPTIONS, OPTIONS_VIDEO); break;
        case PAUSE_QUIT:     open_page(m, MENU_QUIT, 1); break;
        }
        break;
    case MENU_TITLE:
        return choose_on_title(m);
    case MENU_OPTIONS:
        switch (m->item) {
        case OPTIONS_VIDEO:    open_page(m, MENU_VIDEO, 0); break;
        case OPTIONS_AUDIO:    open_page(m, MENU_AUDIO, 0); break;
        case OPTIONS_CONTROLS: open_controls(m); break;
        default:               options_over(m);
        }
        break;
    case MENU_AUDIO:
        if (m->item == AUDIO_BACK)
            open_page(m, MENU_OPTIONS, OPTIONS_AUDIO);
        break;
    case MENU_VIDEO:
        if (m->item == VIDEO_BACK)
            open_page(m, MENU_OPTIONS, OPTIONS_VIDEO);
        break;
    case MENU_CONTROLS:
        choose_control(m);
        break;
    case MENU_EXTRAS:
        switch (m->item) {
        case EXTRAS_MOVIES:  open_films(m); break;
        case EXTRAS_SLIDES:  open_page(m, MENU_SLIDES, 0); m->slide = m->slide_step = m->slide_shown = 0; break;
        case EXTRAS_PLAY:    open_page(m, MENU_PLAY, 0); break;
        case EXTRAS_PROFILES: open_page(m, MENU_PROFILES, 0); break;
        case EXTRAS_CREDITS: return MENU_CREDITS;
        case EXTRAS_BACK:    open_page(m, MENU_TITLE, TITLE_EXTRAS); break;
        }
        break;
    case MENU_PROFILES:
        if (m->item == COUNT(profile_items) - 1)
            open_page(m, MENU_EXTRAS, EXTRAS_PROFILES);
        else
            open_profile(m);
        break;
    case MENU_PROFILE:
        open_page(m, MENU_PROFILES, m->who);
        break;
    case MENU_MOVIES:
        return choose_film(m);
    case MENU_PLAY:
        return play_mission(m);
    case MENU_SLIDES:
        break;
    case MENU_SAVE:
        if (m->item == MENU_BACK) {
            open_page(m, MENU_PAUSE, PAUSE_CONTINUE);
            break;
        }
        /* The name it has can be changed; another comes in place of the
         * mission's. */
        m->slot = m->latest = m->first + m->item;
        m->fresh = !m->header[m->slot].used;
        snprintf(m->typed_name, sizeof(m->typed_name), "%.*s", NAME_LETTERS,
                 m->fresh ? m->name : m->header[m->slot].name);
        m->naming = 1;
        m->enter = m->cursor = 0;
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
        open_page(m, MENU_TITLE, m->el_dorado ? (int)TITLE_ED_EXIT : (int)TITLE_EXIT);
        break;
    }
    return MENU_NOTHING;
}

/* 0x449ff0: up and down go round, past what cannot be chosen. */
static void move(Menu *m, int down)
{
    int n = items_on(m);

    do
        m->item = (m->item + (down ? 1 : n - 1)) % n;
    while (!can_choose(m, m->item));
}

void menu_escape(Menu *m)
{
    if (m->waiting)
        return;
    if (m->naming) {
        m->naming = 0;
        m->held = 1;
        return;
    }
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
    case MENU_MOVIES:
        m->item = MENU_FILM_BACK;
        break;
    case MENU_SLIDES:
        open_page(m, MENU_EXTRAS, EXTRAS_SLIDES);
        return;
    default:   /* Exit Game, or Back */
        m->item = items_on(m) - 1;
        break;
    }
    m->escape = 1;
}

/* Parts of 0x452e30: words typed on two pages, for who knows them. */
static void secret_word(Menu *m)
{
    static const uint8_t test_breakdown[] = { 0x14, 0x12, 0x1F, 0x14, 0x30, 0x13, 0x12, 0x1E, 0x25, 0x20, 0x18, 0x11, 0x31 };
    static const uint8_t ca5248[] = { 0x2E, 0x1E, 0x06, 0x03, 0x05, 0x09 };
    static const uint8_t real_deal[] = { 0x13, 0x12, 0x1E, 0x26, 0x20, 0x12, 0x1E, 0x26 };
    const uint8_t *word = NULL;
    int n = 0;

    if (m->page == (m->el_dorado ? MENU_MOVIES : MENU_TITLE))
        word = test_breakdown, n = COUNT(test_breakdown);
    else if (m->el_dorado && m->page == MENU_TITLE)
        word = real_deal, n = COUNT(real_deal);
    else if (m->page == MENU_EXTRAS)
        word = ca5248, n = COUNT(ca5248);
    if (m->notice_left && --m->notice_left == 0)
        m->notice = NULL;
    if (word != m->word || ++m->idle == 20)
        m->typed = m->idle = 0;
    m->word = word;
    if (word == NULL || m->key != word[m->typed])
        return;
    m->idle = 0;
    if (++m->typed < n)
        return;
    m->typed = 0;
    m->notice_left = 14;
    if (word == test_breakdown) {
        memset(m->g->options.seen, 1, sizeof(m->g->options.seen));
        m->notice = "Movies visible";
    } else if (word == real_deal) {
        m->g->options.play_mission ^= 1;
        m->notice = "OK";
        return;
    } else {
        m->g->options.completed = 1;
        m->notice = "Extras unlocked";
    }
    m->g->options.changed = 1;
}

/* 0x4535c0: 30 steps from one slide to the next. */
static void turn_slides(Menu *m, int left, int right)
{
    if (m->slide_step == 0) {
        if (!left && !right)
            m->held = 0;
        else if (!m->held)
            m->slide_step = left ? -30 : 30;
        if (m->slide_step)
            m->held = 1;
        return;
    }
    if (m->slide_step == 1)
        m->slide++;   /* menu_draw goes round when there is no such slide */
    else if (m->slide_step == -1)
        m->slide--;
    m->slide_step += m->slide_step < 0 ? 1 : -1;
}

static void change_volume(Menu *m, int up)
{
    Sound *snd = &m->g->sound;
    int32_t *v = m->item == AUDIO_MUSIC ? &snd->music_volume
               : m->item == AUDIO_SPEECH ? &snd->speech_volume : &snd->effects_volume;

    if (up ? *v < 128 : *v > 0)
        *v += up ? 1 : -1;
    sound_volumes_changed(snd);
}

/* What the keys do; the answer. */
static MenuAnswer pressed(Menu *m, GameScript *gs, Session *s)
{
    const uint8_t *c = m->g->controls;
    int list = m->page == MENU_SAVE || m->page == MENU_LOAD;
    int ask = m->page == MENU_OVERWRITE || m->page == MENU_QUIT || m->page == MENU_EXIT;
    int up = c[PCTRL_UP], down = c[PCTRL_DOWN], left = c[PCTRL_LEFT], right = c[PCTRL_RIGHT];
    int chosen = c[PCTRL_INTERACT] || c[PCTRL_INVENTORY];

    if (m->escape) {
        m->escape = 0;
        return choose(m, gs, m->g, s);
    }
    if (m->page == MENU_SLIDES) {
        turn_slides(m, left, right);
        return MENU_NOTHING;
    }
    if (m->page == MENU_PROFILE && (up || down)) {   /* 0x449ff0: 2 at a time */
        if (up)
            m->scrolled -= m->scrolled ? 2 : 0;
        else if (!m->text_ends)
            m->scrolled += 2;
        return MENU_NOTHING;
    }
    if (m->page == MENU_AUDIO && m->item != AUDIO_BACK && !up && !down && !chosen && (left || right)) {
        change_volume(m, right);   /* for as long as it is held */
        return MENU_NOTHING;
    }
    if (!up && !down && !left && !right && !chosen) {
        m->held = 0;
        return MENU_NOTHING;
    }
    if (m->held)
        return MENU_NOTHING;
    m->held = 1;
    if (chosen)
        return choose(m, gs, m->g, s);
    if (m->page == MENU_MOVIES) {
        move_film(m, up, down, left, right);
    } else if (list && (left || right)) {
        int first = m->first + (right ? MENU_ROWS : -MENU_ROWS);

        if (!m->turning && first >= 0 && first + MENU_ROWS <= SAVE_SLOTS) {
            memcpy(m->old_has, m->has_thumb, sizeof(m->old_has));
            memcpy(m->old_thumb, m->thumb, sizeof(m->old_thumb));
            turn_page(m, m->first, right);
            m->first = first;
            read_thumbs(m);
        }
    } else if (up || down) {
        move(m, down);
    } else if (ask) {
        move(m, right);
    } else if (m->page == MENU_VIDEO || m->page == MENU_CONTROLS) {
        turn_over(m);
    }
    return MENU_NOTHING;
}

MenuAnswer menu_cycle(Menu *m, GameScript *gs, GameState *g, Session *s)
{
    MenuPage page = m->page;
    int item = m->item, first = m->first, film = m->film, second = m->second, waited = m->waiting, naming = m->naming;
    Options before = g->options;
    MenuAnswer a = MENU_NOTHING;

    m->g = g;
    if (m->quiet_since == 0)
        m->quiet_since = m->clock;
    if (!m->el_dorado && m->home == MENU_TITLE && m->clock - m->quiet_since >= m->quiet_most) {
        /* 0x4498a0: nobody is there. The next time it waits half as long. */
        m->quiet_most = m->quiet_most < 10000 ? 5000 : m->quiet_most / 2000 * 1000;
        m->quiet_since = 0;
        m->waiting = m->escape = 0;
        open_page(m, MENU_TITLE, TITLE_NEW);
        m->box = BOX_RESTS;
        m->wanted = "demo";
        return MENU_MOVIE;
    }
    m->arrows = (m->arrows + 1) % 14;
    secret_word(m);
    if (m->waiting)
        take_control(m);
    else if (m->naming)
        name_slot(m, gs, g, s);
    else
        a = pressed(m, gs, s);
    if (m->page == MENU_CONTROLS && page == MENU_CONTROLS && (m->item != item || m->second != second))
        act(m, 0);
    if (a != MENU_NOTHING || m->page != page || m->first != first || m->film != film || m->second != second ||
        m->waiting != waited || m->naming != naming || memcmp(&before, &g->options, sizeof(before)) != 0)
        sound_menu(&g->sound, m->root, 1);
    else if (m->item != item)
        sound_menu(&g->sound, m->root, 0);
    if (m->film != film && page == MENU_MOVIES && m->page == page) {
        if (m->turning) {   /* one turn at a time */
            m->film = film;
            m->item = item;
        } else {
            turn_page(m, film, m->film > film);
        }
    }
    if (a != MENU_NOTHING || m->page != page || m->item != item || m->first != first || m->film != film ||
        m->second != second || memcmp(&before, &g->options, sizeof(before)) != 0) {
        m->quiet_since = 0;   /* 0x446a20 */
        m->quiet_most = 60000;
    }
    return a;
}

/* --- drawing ---------------------------------------------------------- */

static void draw_items(const Menu *m, const Hud *h, uint32_t *screen, const Item *item, int n)
{
    int i;

    for (i = 0; i < n; i++)
        hud_menu_text(h, screen, item[i].text[3] == '_' ? hud_text(h, item[i].text) : item[i].text, -1, item[i].y,
                      m->item == i ? HUD_RED : can_choose(m, i) ? HUD_WHITE : HUD_GREY);
}

/* The box round the first page. leg: how much of its sides there is, from
 * each corner. */
typedef struct { int x0, y0, x1, y1, leg; } Frame;

#define BOX_MS     15
#define OPEN_STEPS 20

/* 0x447f60: about (320, 180), El Dorado's title about (320, 240); as wide
 * as the widest item and 30. */
static Frame frame_of(const Hud *h, const Item *item, int n, int middle)
{
    int i, w = 0, high = 5 * (hud_menu_height(h) + 10);
    Frame f;

    for (i = 0; i < n; i++) {
        int t = hud_menu_width(h, hud_text(h, item[i].text));

        if (t > w)
            w = t;
    }
    w += 30;
    f.x0 = 320 - w / 2;
    f.x1 = 320 + w / 2;
    f.y0 = middle - high / 2;
    f.y1 = middle + high / 2;
    f.leg = 10;
    return f;
}

static void fill(uint32_t *screen, int x0, int y0, int x1, int y1, uint32_t colour)
{
    int x, y;

    x0 = x0 < 0 ? 0 : x0, y0 = y0 < 0 ? 0 : y0, x1 = x1 > 640 ? 640 : x1, y1 = y1 > 480 ? 480 : y1;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++)
            screen[y * 640 + x] = colour;
}

static void put_frame(uint32_t *screen, Frame f, int two)
{
    const uint32_t light = 0xFF2E579Cu, dark = 0xFF162A4Cu;

    if (two) {
        fill(screen, f.x0, f.y0, f.x0 + 1, f.y0 + f.leg, dark);
        fill(screen, f.x1, f.y0, f.x1 + 1, f.y0 + f.leg, dark);
        fill(screen, f.x0, f.y0, f.x1, f.y0 + 1, dark);
        fill(screen, f.x0, f.y1 - f.leg, f.x0 + 1, f.y1, dark);
        fill(screen, f.x1, f.y1 - f.leg, f.x1 + 1, f.y1 + 1, dark);
        fill(screen, f.x0, f.y1, f.x1, f.y1 + 1, dark);
    }
    fill(screen, f.x0 - 1, f.y0 - 1, f.x0, f.y0 + f.leg, light);
    fill(screen, f.x1 + 1, f.y0 - 1, f.x1 + 2, f.y0 + f.leg, light);
    fill(screen, f.x0 - 1, f.y0 - 1, f.x1 + 1, f.y0, light);
    fill(screen, f.x0 - 1, f.y1 - f.leg, f.x0, f.y1 + 2, light);
    fill(screen, f.x1 + 1, f.y1 - f.leg, f.x1 + 2, f.y1 + 2, light);
    fill(screen, f.x0, f.y1 + 1, f.x1 + 1, f.y1 + 2, light);
}

/* 0x451fb0: how the box is after so many steps of opening: a line that
 * grows to both sides, which then parts in two. */
static Frame opened(const Frame *full, int steps)
{
    Frame f = { 320, 180, 320, 180, 0 };
    int k, first = OPEN_STEPS / 3, by;

    f.y0 = f.y1 = (full->y0 + full->y1) / 2;
    for (k = 0; k < steps && k <= OPEN_STEPS; k++) {
        if (k < first) {
            by = k == 0 ? 1 : k == first - 1 ? 15 : k <= first - 3 ? (317 - full->x0) / (first - 4) : 0;
            f.x0 = f.x0 - by < full->x0 ? full->x0 : f.x0 - by;
            f.x1 = f.x1 + by > full->x1 ? full->x1 : f.x1 + by;
            continue;
        }
        if (k == first)
            by = 1;
        else if (k == OPEN_STEPS - 1)
            by = 15;
        else if (k <= OPEN_STEPS - 3)
            by = (237 - full->y0) / (OPEN_STEPS - first - 4) + (k % 2 == 0);
        else
            by = 2;
        f.y0 = f.y0 - by < full->y0 ? full->y0 : f.y0 - by;
        f.y1 = f.y1 + by > full->y1 ? full->y1 : f.y1 + by;
        f.leg = f.y1 - f.y0 < 10 ? f.y1 - f.y0 : 10;
    }
    return f;
}

static int step_to(int from, int to, int steps, int k)
{
    int by = (to - from) / steps;

    if (by == 0)
        by = to >= from ? 1 : -1;
    return k >= steps ? to : from + by * k;
}

/* 0x451b90: k steps on the way from the first page's box to the title of
 * another page. */
static Frame moved(const Hud *h, const Frame *full, const char *title, int steps, int k)
{
    const char *text = hud_text(h, title);
    int w = hud_menu_width(h, text ? text : "missing text");
    Frame f = *full, to;

    to.x0 = 270 - w / 2;
    to.x1 = to.x0 + w + 100;
    to.y0 = 77;
    to.y1 = 83 + hud_menu_height(h);
    f.x0 = step_to(full->x0, to.x0, steps, k);
    f.x1 = step_to(full->x1, to.x1, steps, k);
    f.y0 = step_to(full->y0, to.y0, steps, k);
    f.y1 = step_to(full->y1, to.y1, steps, k);
    if (f.y0 < to.y0)
        f.y0 = to.y0;
    if (f.y1 < to.y1)
        f.y1 = to.y1;
    if (f.leg > f.y1 - f.y0)
        f.leg = f.y1 - f.y0;
    return f;
}

static Frame home_frame(const Menu *m, const Hud *h)
{
    Menu *at = (Menu *)(uintptr_t)m;
    MenuPage page = m->page;
    const Item *item;
    Frame f;
    int n = 0;

    at->page = m->home;
    item = items_of(m, &n);
    at->page = page;
    f = frame_of(h, item, n < 5 ? n : m->el_dorado && m->home == MENU_TITLE ? n : 5,
                 m->el_dorado && m->home == MENU_TITLE ? 240 : 180);
    return f;
}

/* The box on its way, drawn instead of the page; 0 when it is there. */
static int draw_box(Menu *m, const Hud *h, uint32_t *screen)
{
    int k = (int)((m->clock - m->box_since) / BOX_MS), steps;
    Frame full;

    if (m->box == BOX_RESTS || m->clock == 0 || (m->home != MENU_PAUSE && m->home != MENU_TITLE)) {
        m->box = BOX_RESTS;
        return 0;
    }
    full = home_frame(m, h);
    steps = m->box == BOX_OPENS ? OPEN_STEPS
          : strcmp(m->box_title, "opt_options") == 0 || (m->el_dorado && strcmp(m->box_title, "opt_movies") == 0) ? 8 : 7;
    if (k > steps) {
        m->box = BOX_RESTS;
        return 0;
    }
    if (m->box == BOX_OPENS)
        put_frame(screen, opened(&full, k), 0);
    else
        put_frame(screen, moved(h, &full, m->box_title, steps, m->box == BOX_LEAVES ? k : steps - k), 0);
    return 1;
}

int menu_draw_closing(Menu *m, const Hud *h, uint32_t *screen)
{
    int k = (int)((m->clock - m->box_since) / BOX_MS);
    Frame full = home_frame(m, h);

    if (m->clock == 0 || k > OPEN_STEPS)
        return 0;
    memcpy(screen, m->behind, sizeof(m->behind));
    put_frame(screen, opened(&full, OPEN_STEPS + 1 - k), 0);
    return 1;
}

/* 0x4514e0: where the two pages of a list are, k steps after it turned:
 * the new one comes 50 points a step, and the old one goes faster and
 * faster. 0 when the new one is there. */
static int page_places(const Menu *m, int *coming, int *going)
{
    int k = (int)((m->clock - m->turning_since) / BOX_MS), i, at;

    if (m->turning == 0)
        return 0;
    for (i = 0, at = 639 - 86; i <= k && at > 0; i++)
        at = at >= 10 ? at - 50 : at - 1;
    if (at <= 0)
        return 0;
    *coming = m->turning * at;
    *going = -m->turning * 25 * k * (k + 1);
    return 1;
}

/* What is drawn on m->picture, moved to the side, where the lists are. */
static void put_page(Menu *m, uint32_t *screen, int by)
{
    int x, y;

    for (y = 128; y < 376; y++)
        for (x = 86; x < 554; x++)
            if (x + by >= 0 && x + by < 640 && (m->picture[y * 640 + x] & 0xFFFFFF))
                screen[y * 640 + x + by] = m->picture[y * 640 + x];
    memset(m->picture, 0, sizeof(m->picture));
    m->slide_shown = 0;
}

/* 0x44ce60: the rows; 0x44d8a0 and 0x4488f0: what is round them. */
static void draw_rows(const Menu *m, const Hud *h, uint32_t *screen, int first, const uint8_t *has,
                      const uint32_t (*thumb)[THUMB_W * THUMB_H])
{
    char line[40];
    int i, y;

    for (i = 0; i < MENU_ROWS; i++) {
        const SaveHeader *e = &m->header[first + i];
        int shade = m->item == i ? HUD_RED : HUD_WHITE, py;
        int naming = m->naming && m->item == i;
        uint32_t t = naming ? m->seconds : e->seconds;

        y = 130 + 62 * i;
        snprintf(line, sizeof(line), "%d", first + i + 1);
        hud_menu_text(h, screen, line, 150 - hud_menu_width(h, line), y, shade);
        hud_menu_box(screen, 159, y - 1, 65, 49, m->item == i);
        if (has[i] && !naming)
            for (py = 0; py < THUMB_H; py++)
                memcpy(screen + (y + py) * 640 + 160, thumb[i] + py * THUMB_W, THUMB_W * sizeof(uint32_t));
        if (naming) {
            snprintf(line, sizeof(line), "%s%s", m->typed_name, m->cursor < 7 ? "_" : " ");
            hud_menu_text(h, screen, line, 240, y, shade);
        } else {
            hud_menu_text(h, screen, e->used ? e->name : hud_text(h, "opt_empty"), 240, y, shade);
        }
        snprintf(line, sizeof(line), "%02u:%02u:%02u", t / 3600 % 100, t / 60 % 60, t % 60);
        hud_menu_text(h, screen, line, 240, y + 18, shade);
    }
}

static void draw_list(Menu *m, const Hud *h, uint32_t *screen)
{
    int x, y0 = 240 - hud_menu_height(h) / 2, tall = hud_menu_height(h) - 2, w, coming, going;

    if (page_places(m, &coming, &going)) {
        memset(m->picture, 0, sizeof(m->picture));
        draw_rows(m, h, m->picture, m->first, m->has_thumb, (const uint32_t (*)[THUMB_W * THUMB_H])m->thumb);
        put_page(m, screen, coming);
        draw_rows(m, h, m->picture, m->old_first, m->old_has, (const uint32_t (*)[THUMB_W * THUMB_H])m->old_thumb);
        put_page(m, screen, going);
    } else {
        m->turning = 0;
        draw_rows(m, h, screen, m->first, m->has_thumb, (const uint32_t (*)[THUMB_W * THUMB_H])m->thumb);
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

/* A label that ends at x, and what it is set to after it. */
static void draw_pair(const Hud *h, uint32_t *screen, int x, int y, const char *label, HudShade shade, const char *value,
                      HudShade value_shade)
{
    hud_menu_text(h, screen, label, x - hud_menu_width(h, label), y, shade);
    if (value)
        hud_menu_text(h, screen, value, x + (x == 310 ? 10 : 5), y, value_shade);
}

/* 0x450df0 */
static void draw_audio(const Menu *m, const Hud *h, uint32_t *screen)
{
    static const char *const label[3] = { "opt_musicvolume", "opt_speechvolume", "opt_sfxvolume" };
    const Sound *snd = &m->g->sound;
    int32_t volume[3];
    int i;

    volume[0] = snd->music_volume;
    volume[1] = snd->speech_volume;
    volume[2] = snd->effects_volume;
    hud_menu_title(h, screen, "opt_audiosettings", 80);
    for (i = 0; i < 3; i++) {
        int y = 140 + 35 * i;

        fill(screen, 323, y + 3, 447, y + 17, 0xFF172B4Eu);
        if (volume[i] > 2)
            fill(screen, 322, y + 2, volume[i] + 320, y + 18, 0xFFFEFEFEu);
        hud_menu_box(screen, 320, y, 129, 19, m->item == i);
        draw_pair(h, screen, 310, y, hud_text(h, label[i]), m->item == i ? HUD_RED : HUD_WHITE, NULL, HUD_WHITE);
    }
    hud_menu_text(h, screen, hud_text(h, "opt_back"), -1, 255, m->item == AUDIO_BACK ? HUD_RED : HUD_WHITE);
}

/* 0x451170 */
static void draw_video(const Menu *m, const Hud *h, uint32_t *screen)
{
    const Options *o = &m->g->options;

    hud_menu_title(h, screen, "opt_videosettings", 80);
    draw_pair(h, screen, 310, 130, hud_text(h, "opt_subtitles"), m->item == VIDEO_SUBTITLES ? HUD_RED : HUD_WHITE,
              hud_text(h, o->subtitles ? "opt_on" : "opt_off"), HUD_WHITE);
    draw_pair(h, screen, 310, 150, hud_text(h, "opt_semitransparency"), m->item == VIDEO_TINTS ? HUD_RED : HUD_WHITE,
              hud_text(h, o->see_through ? "opt_on" : "opt_off"), HUD_WHITE);
    hud_menu_text(h, screen, hud_text(h, "opt_back"), -1, 195, m->item == VIDEO_BACK ? HUD_RED : HUD_WHITE);
}

/* What the control is for, its words put in lines 170 wide. */
static void draw_control_info(const Hud *h, uint32_t *screen, const char *control, int x, int y)
{
    char name[40], word[64];
    const char *text;
    int at = x;

    hud_menu_text(h, screen, hud_text(h, "opt_info"), x, y, HUD_GREY);
    y += 20;
    snprintf(name, sizeof(name), "opt_%sinfo", control);
    if ((text = hud_text(h, name)) == NULL)
        return;
    while (*text && y <= 430) {
        size_t n = strcspn(text, " ");

        snprintf(word, sizeof(word), "%.*s", (int)(n < sizeof(word) ? n : sizeof(word) - 1), text);
        if (at > x && at + hud_menu_width(h, word) > x + 170) {
            at = x;
            y += 20;
        }
        if (word[0]) {
            hud_menu_text(h, screen, word, at, y, HUD_GREY);
            at += hud_menu_width(h, word) + 5;
        }
        text += n;
        text += strspn(text, " ");
    }
}

/* 0x44fcc0 and 0x450340, ED 0x451960 and 0x451fb0: at the right the
 * player does it. */
static void draw_controls(const Menu *m, const Hud *h, uint32_t *screen)
{
    static const struct { const char *text, *to_screen, *info; } label[OPTION_CONTROLS] = {
        { "opt_forwards", "opt_up", "up" },        { "opt_backwards", "opt_down", "down" },
        { "opt_turnleft", "opt_left", "left" },    { "opt_turnright", "opt_right", "right" },
        { "opt_sidestep", NULL, "sidestep" },      { "opt_run", NULL, "run" },
        { "opt_crouch", NULL, "crouch" },          { "opt_interact", NULL, "interact" },
        { "opt_arm", NULL, "arm" },                { "opt_attack", NULL, "attack" },
        { "opt_inventory", NULL, "inventory" },    { "opt_remora", NULL, "remora" },
        { "opt_pause", NULL, "pause" }
    };
    const Options *o = &m->g->options;
    int a = hud_menu_width(h, hud_text(h, "opt_controlmethod")), b = hud_menu_width(h, hud_text(h, "opt_turnright"));
    int x = (a > b ? a : b) + 15, y0 = m->el_dorado ? 205 : 192, n = halves(m), i;
    int step = m->el_dorado || !m->second ? 24 : 21, c = control_at(m, m->item - CONTROLS_FIRST);

    actor_view_draw(&view, screen);
    hud_menu_title(h, screen, "opt_controls", 80);
    draw_pair(h, screen, x, 130, hud_text(h, "opt_device"), m->item == CONTROLS_DEVICE ? HUD_RED : HUD_WHITE,
              o->joystick ? "Joystick" : hud_text(h, "opt_keyboard"), HUD_WHITE);
    draw_pair(h, screen, x, 155, hud_text(h, "opt_controlmethod"), m->item == CONTROLS_METHOD ? HUD_RED : HUD_WHITE,
              hud_text(h, o->screen_relative ? "opt_screenrelative" : "opt_actorrelative"), HUD_WHITE);
    if (m->arrows < 7)
        hud_menu_text(h, screen, "<>", 10, y0 == 205 ? 187 : 177, HUD_WHITE);
    for (i = 0; i < n; i++) {
        int k = control_at(m, i), here = m->item == CONTROLS_FIRST + i;
        const char *value;

        if (k == OPTION_CONTROLS)
            continue;
        if (o->joystick && k <= PCTRL_RIGHT)
            value = options_axis_name(o->pad[k]);
        else if (o->joystick && o->pad[k] != PAD_NONE)
            value = options_button_name(o->pad[k]);
        else
            value = options_key_name(o->key[k]);
        draw_pair(h, screen, x, y0 + step * i,
                  hud_text(h, o->screen_relative && label[k].to_screen ? label[k].to_screen : label[k].text),
                  here ? HUD_RED : HUD_GREY, value ? value : "???", here && m->blink < 5 ? HUD_RED : HUD_WHITE);
    }
    if (c < OPTION_CONTROLS)
        draw_control_info(h, screen, label[c].info, x + 130, y0);
    hud_menu_text(h, screen, hud_text(h, "opt_defaults"), x + 5, 356,
                  m->item == CONTROLS_FIRST + n ? HUD_RED : HUD_WHITE);
    hud_menu_text(h, screen, hud_text(h, "opt_back"), x + 5, 385,
                  m->item == CONTROLS_FIRST + n + 1 ? HUD_RED : HUD_WHITE);
}

static void draw_arrow(const Hud *h, uint32_t *screen, const char *text, int x, int red)
{
    int y = 240 - hud_menu_height(h) / 2;

    hud_menu_box(screen, x, y, hud_menu_width(h, text) + 18, hud_menu_height(h) - 2, red);
    hud_menu_text(h, screen, text, x + 10, y - 2, red ? HUD_RED : HUD_WHITE);
}

/* 0x44dae0 and 0x44d360, ED 0x451070 and 0x4508b0: the movies seen, each
 * a picture of 100 x 56, without its colours unless it is the one. */
static void draw_film_rows(const Menu *m, const Hud *h, uint32_t *screen, int film)
{
    const Options *o = &m->g->options;
    int count = options_movie_count(m->el_dorado), i;
    char name[40];

    for (i = 0; i < MENU_FILMS && film + i < count; i++) {
        int x0 = 89 + 120 * (i & 3), y0 = 130 + 75 * (i >> 2), x, y;
        const uint8_t *p;
        uint32_t size, at;

        hud_menu_box(screen, x0, y0, 101, 57, m->item == i);
        snprintf(name, sizeof(name), "images\\pc\\movie%02d.thb", film + i);
        if (!o->seen[film + i] || (p = hud_art_item(h, name, &size, &at)) == NULL || size < 100 * 56 * 4)
            continue;
        for (y = 0; y < 56; y++)
            for (x = 0; x < 100; x++, p += 4) {
                uint32_t grey = ((uint32_t)p[0] + p[1] + p[2]) / 3;

                screen[(y0 + 1 + y) * 640 + x0 + 1 + x] =
                    0xFF000000u | (m->item == i ? (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0] : grey * 0x010101u);
            }
    }
}

static void draw_films(Menu *m, const Hud *h, uint32_t *screen)
{
    const Options *o = &m->g->options;
    int coming, going;
    char name[40];

    if (page_places(m, &coming, &going)) {
        memset(m->picture, 0, sizeof(m->picture));
        draw_film_rows(m, h, m->picture, m->film);
        put_page(m, screen, coming);
        draw_film_rows(m, h, m->picture, m->old_first);
        put_page(m, screen, going);
    } else {
        m->turning = 0;
        draw_film_rows(m, h, screen, m->film);
    }
    hud_menu_title(h, screen, "opt_movies", 80);
    if (m->item < MENU_FILM_BACK) {
        const char *text;

        snprintf(name, sizeof(name), "opt_movie%02d", m->film + m->item);
        text = o->seen[m->film + m->item] ? hud_text(h, name) : NULL;
        hud_menu_text(h, screen, text ? text : "???", -1, 355, HUD_GREY);
    }
    if (m->film)
        draw_arrow(h, screen, "<", 40, m->item == MENU_FILM_LEFT);
    if (next_films(m) != m->film)
        draw_arrow(h, screen, ">", 582 - hud_menu_width(h, ">"), m->item == MENU_FILM_MORE);
    hud_menu_text(h, screen, hud_text(h, "opt_back"), -1, 385, m->item == MENU_FILM_BACK ? HUD_RED : HUD_WHITE);
}

#define PROFILE_W 285
#define PROFILE_H 240

/* 0x44f3f0: the text goes away at the top and the bottom. */
static void fade_line(uint32_t *line, int by)
{
    int x, k;

    for (x = 0; x < PROFILE_W; x++) {
        uint32_t c = 0;

        for (k = 0; k < 24; k += 8) {
            int v = (int)(line[x] >> k & 0xFF) - by;

            c |= (uint32_t)(v > 0 ? v : 0) << k;
        }
        line[x] = c;
    }
}

/* 0x44f4f0 */
static void draw_triangle(uint32_t *screen, int x, int y, int up, int red)
{
    int i;

    for (i = 0; i < 7; i++) {
        int row = up ? i : 6 - i;

        fill(screen, x + 7 - i, y + row, x + 8 + i, y + row + 1, red ? 0xFFCA0000u : 0xFFFEFEFEu);
    }
}

/* 0x44e960. The text is put on a page of its own, 40 down, and what is
 * between 28 and 212 of it is shown. */
static void draw_profile(Menu *m, const Hud *h, uint32_t *screen)
{
    static const char *const who[] = { "cord", "chi", "gregor", "nagarov", "lukyan",
                                       "keiffer", "tolstov", "alexandra", "oliakov", "spectre" };
    static const struct { const char *label, *value; int y; } fact[] = {
        { "prf_name", "name", 90 }, { "prf_age", "age", 110 }, { "prf_height", "height", 130 },
        { "prf_weight", "weight", 150 }, { "prf_profile", NULL, 200 }
    };
    char name[48], word[64];
    const char *text;
    int i, wide = 0, x = 0, y = 40 - m->scrolled, k;

    actor_view_draw(&view, screen);
    for (i = 0; i < COUNT(fact); i++) {
        int w = hud_menu_width(h, hud_text(h, fact[i].label));

        wide = w > wide ? w : wide;
    }
    for (i = 0; i < COUNT(fact); i++) {
        const char *label = hud_text(h, fact[i].label);

        hud_menu_text(h, screen, label, wide + 20 - hud_menu_width(h, label), fact[i].y, HUD_GREY);
        if (fact[i].value) {
            snprintf(name, sizeof(name), "prf_%s_%s", who[m->who], fact[i].value);
            hud_menu_text(h, screen, hud_text(h, name), wide + 30, fact[i].y, HUD_WHITE);
        }
    }
    snprintf(name, sizeof(name), "prf_%s_info", who[m->who]);
    text = hud_text(h, name);
    memset(m->picture, 0, sizeof(m->picture));
    m->slide_shown = 0;
    m->text_ends = 1;
    while (text && *text) {
        size_t n = strcspn(text, " ");
        int w;

        snprintf(word, sizeof(word), "%.*s", (int)(n < sizeof(word) ? n : sizeof(word) - 1), text);
        w = hud_menu_width(h, word);
        if (x && x + w > PROFILE_W) {
            x = 0;
            y += 20;
        }
        if (y > PROFILE_H - 20) {
            m->text_ends = 0;
            break;
        }
        if (y > 0)
            hud_menu_text(h, m->picture, word, x, y, HUD_WHITE);
        x += w + 5;
        text += n;
        text += strspn(text, " ");
    }
    if (y >= PROFILE_H - 59)
        m->text_ends = 0;
    for (i = 0; i < 15; i++) {
        k = 15 * (i ? i - 1 : 0);
        fade_line(m->picture + (28 + i) * 640, 230 - k);
        fade_line(m->picture + (PROFILE_H - 43 + i) * 640, 5 + k);
    }
    for (y = 28; y < 212; y++)
        for (x = 0; x < PROFILE_W; x++)
            if (m->picture[y * 640 + x] & 0xFFFFFF)
                screen[(y + 160) * 640 + wide + 30 + x] = 0xFF000000u | m->picture[y * 640 + x];
    if (m->scrolled)
        draw_triangle(screen, wide + 5, 338, 1, m->g->controls[PCTRL_UP]);
    if (!m->text_ends)
        draw_triangle(screen, wide + 5, 350, 0, m->g->controls[PCTRL_DOWN]);
    hud_menu_text(h, screen, hud_text(h, "opt_back"), -1, 390, HUD_RED);
}

/* A Bink movie of one picture among the art, in the middle, with its first
 * point's colour round it. */
static void read_still(const Menu *m, uint32_t at, uint32_t *out)
{
    const int16_t *sound;
    size_t samples;
    char path[600];
    Bink *b;

    memset(out, 0, 640 * 480 * sizeof(*out));
    snprintf(path, sizeof(path), "%s/a/2dart", m->root);
    if ((b = bink_open_at(path, at)) != NULL) {
        const BinkInfo *info = bink_info(b);

        if (info->width <= 640 && info->height <= 480 && bink_next(b, &sound, &samples)) {
            int left = 320 - (int)info->width / 2, top = 240 - (int)info->height / 2;

            bink_draw(b, out, 640, 480, left, top);
            fill(out, 0, 0, 640, top, out[top * 640 + left]);
            fill(out, 0, 480 - top, 640, 480, out[top * 640 + left]);
            fill(out, 0, top, left, 480 - top, out[top * 640 + left]);
            fill(out, 640 - left, top, 640, 480 - top, out[top * 640 + left]);
        }
        bink_close(b);
    }
}

/* ED 0x44bb80: a picture behind the title screen, and one without the
 * game's name behind the pages that come from it. */
static void draw_title_still(Menu *m, const Hud *h)
{
    int page = m->page != MENU_TITLE || m->box == BOX_RETURNS;
    uint32_t size, at;

    if (m->still == page + 1)
        return;
    m->still = page + 1;
    if (hud_art_item(h, page ? "images\\pc\\title_screen_basic.bink" : "images\\pc\\title_screen.bink", &size, &at))
        read_still(m, at, m->behind);
}

/* 0x453470 */
static int slide_there(const Hud *h, int i, uint32_t *at)
{
    char name[40];
    uint32_t size;

    snprintf(name, sizeof(name), "images\\pc\\slide_%02d.bink", i);
    return i >= 0 && hud_art_item(h, name, &size, at) != NULL;
}

/* 0x4535c0: a movie of one picture, in the middle, and its first point's
 * colour round it. While it turns the last one is pressed to a side. */
static void draw_slides(Menu *m, const Hud *h, uint32_t *screen)
{
    uint32_t at = 0;
    int x, y, x0 = 0, x1 = 640;

    if (!slide_there(h, m->slide, &at)) {
        if (m->slide < 0)   /* the last of at most 31 */
            for (m->slide = 30; m->slide > 0 && !slide_there(h, m->slide, &at);)
                m->slide--;
        else
            m->slide = 0;
        slide_there(h, m->slide, &at);
    }
    if (m->slide_step == 0 && m->slide_shown != m->slide + 1) {
        m->slide_shown = m->slide + 1;
        read_still(m, at, m->picture);
    }
    if (m->slide_step > 0)
        x1 = 20 * (m->slide_step + 2);
    else if (m->slide_step < 0)
        x0 = 20 * (m->slide_step + 30);
    x1 = x1 > 640 ? 640 : x1;
    fill(screen, 0, 0, 640, 480, 0xFF000000u);
    for (y = 0; y < 480; y++)
        for (x = x0; x < x1; x++)
            screen[y * 640 + x] = m->picture[y * 640 + (x - x0) * 640 / (x1 - x0)];
    hud_menu_text(h, screen, hud_text(h, "opt_slideshowmessage"), 10, 470 - hud_menu_height(h), HUD_GREY);
}

void menu_draw(Menu *m, const Hud *h, uint32_t *screen)
{
    const Item *item;
    int n;

    move_view(m);
    if (m->el_dorado && m->home == MENU_TITLE)
        draw_title_still(m, h);
    memcpy(screen, m->behind, sizeof(m->behind));
    if (draw_box(m, h, screen))
        return;
    if ((item = items_of(m, &n)) != NULL)
        draw_items(m, h, screen, item, n);
    switch (m->page) {
    case MENU_PAUSE:
        put_frame(screen, home_frame(m, h), 1);
        break;
    case MENU_TITLE:
        put_frame(screen, home_frame(m, h), 1);
        if (m->el_dorado) {
            hud_menu_text(h, screen, "Copyright (c) 2000 DreamWorks SKG", -1, 360, HUD_GREY);
            hud_menu_text(h, screen, "Copyright (c) 2000 Revolution Software Ltd", -1, 380, HUD_GREY);
        } else {
            hud_menu_text(h, screen, "Copyright 2000 Revolution Software", -1, 380, HUD_GREY);
        }
        break;
    case MENU_OPTIONS:
        hud_menu_title(h, screen, "opt_options", 80);
        break;
    case MENU_EXTRAS:
        hud_menu_title(h, screen, "opt_extras", 80);
        break;
    case MENU_PLAY:
        hud_menu_title(h, screen, "opt_playselect", 80);
        break;
    case MENU_PROFILES:
        hud_menu_title(h, screen, "opt_profiles", 80);
        break;
    case MENU_PROFILE:
        draw_profile(m, h, screen);
        break;
    case MENU_AUDIO:
        draw_audio(m, h, screen);
        break;
    case MENU_VIDEO:
        draw_video(m, h, screen);
        break;
    case MENU_CONTROLS:
        draw_controls(m, h, screen);
        break;
    case MENU_MOVIES:
        draw_films(m, h, screen);
        break;
    case MENU_SLIDES:
        draw_slides(m, h, screen);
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
    if (m->notice)
        hud_menu_text(h, screen, m->notice, -1, 450, HUD_RED);
}
