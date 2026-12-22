/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The Remora: up and away, modes, zoom, pages, scrolling, lines, static. */
#include "../src/game/session.h"
#include "../src/core/random.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static Session s;
static GameState g;
static ObjectLogic logic[1];
static Mega me;
static ScriptObject obj[1];
static uint32_t px[640 * 480];

static void cycle(int n, int32_t momentum, int32_t turn, uint32_t buttons)
{
    while (n--)
        remora_cycle(&s, momentum, turn, buttons);
}

int main(void)
{
    static const Hud no_art;
    Remora *r = &s.remora;
    uint32_t seed;
    int i;

    s.game = &g;
    s.logic = logic;
    s.obj = obj;
    logic[0].mega = &me;
    logic[0].pan = 0.25f;
    me.x = 100.5f;
    me.z = -7.0f;
    icons_init(&g.icons);
    remora_reset(r);

    /* Nothing happens while it is away. */
    remora_set_mode(r, REMORA_DATABASE);
    remora_add_text(&s, "no", REMORA_HEADING, 0, 0);
    CHECK(r->mode == REMORA_MOTION_SCAN && r->rows == 0);

    remora_open(&s, REMORA_MOTION_SCAN);
    CHECK(r->up == REMORA_OPENING && r->x == 100 && r->z == -7 && r->pan == 0.25f && r->slices == 0);
    cycle(1, 0, 0, 0);
    CHECK(r->up == REMORA_UP);

    /* The map: zoom within the limits, turning with sidestep, the hand. */
    cycle(1, PLAYER_FORWARD, 0, 0);
    CHECK(r->zoom == 207 && r->sweep == 4);
    cycle(100, PLAYER_FORWARD, 0, 0);
    CHECK(r->zoom == 512);
    cycle(100, PLAYER_BACK, 0, 0);
    CHECK(r->zoom == 100);
    cycle(1, PLAYER_FORWARD, PLAYER_TURN_LEFT, 0);
    CHECK(r->pan == 0.25f);
    cycle(60, PLAYER_FORWARD, PLAYER_TURN_RIGHT, PLAYER_BUTTON_SIDESTEP);
    CHECK(r->pan < -0.44f && r->pan > -0.46f && r->zoom == 107);
    cycle(4, 0, 0, PLAYER_BUTTON_ATTACK);
    CHECK(g.remora_colours == 1);

    /* Static takes 15000 random numbers a cycle. */
    for (i = 0; i < 6; i++)
        CHECK(remora_noise(r) && r->noise == 6 - i);
    msvc_srand(1);
    remora_move(&s);
    seed = 1;
    for (i = 0; i < 15000; i++)
        seed = seed * 214013u + 2531011u;
    CHECK(r->shown_noise && r->noise_seed == 1 && msvc_seed() == seed);
    CHECK(!remora_noise(r));
    remora_move(&s);
    CHECK(!r->shown_noise && msvc_seed() == seed);

    /* The old mode is shown once more. */
    remora_set_mode(r, REMORA_DATABASE);
    remora_move(&s);
    CHECK(r->shown_mode == REMORA_MOTION_SCAN && r->mode_changed);
    cycle(1, 0, 0, 0);
    remora_move(&s);
    CHECK(r->shown_mode == REMORA_DATABASE);

    /* A page: a heading starts it, and it scrolls a row in 4 cycles. */
    remora_add_text(&s, "*Title", REMORA_HEADING, 0, 0);
    CHECK(r->rows == 1 && r->has_heading && strcmp(r->row[0].text, "Title") == 0);
    for (i = 0; i < 12; i++)
        remora_add_text(&s, "text", REMORA_PARAGRAPH, 1, 5);
    CHECK(r->rows == 13 && r->first == 1);
    cycle(10, PLAYER_BACK, 0, 0);
    CHECK(r->first == 1);   /* all of it shows */
    remora_add_text(&s, "", 0, 0, 0);
    remora_add_text(&s, "end", REMORA_WARNING, 0, 0);
    cycle(4, PLAYER_BACK, 0, 0);
    CHECK(r->first == 1 && r->moving);
    cycle(1, 0, 0, 0);
    CHECK(r->first == 2 && !r->moving && r->scroll == 0);
    cycle(20, PLAYER_BACK, 0, 0);
    CHECK(r->first == 3);
    cycle(30, PLAYER_FORWARD, 0, 0);
    CHECK(r->first == 1);
    for (i = 0; i < 60; i++)
        remora_add_text(&s, "more", REMORA_OPTION, 0, 5);
    CHECK(r->rows == REMORA_ROWS);

    /* A line lasts 36 cycles, or until attack. */
    remora_speak(&s, 1);
    cycle(35, 0, 0, 0);
    CHECK(r->speech_cycles == 1);
    remora_speak(&s, 1);
    cycle(1, 0, 0, PLAYER_BUTTON_ATTACK);
    CHECK(r->speech_cycles == 0);

    /* Without art and data it still draws, and changes nothing. */
    s.player_id = -1;
    remora_move(&s);
    for (i = REMORA_MOTION_SCAN; i <= REMORA_LOCATOR; i++) {
        Remora before;

        if (i == 5)
            continue;
        r->shown_mode = i;
        before = *r;
        remora_draw(&no_art, &s, px);
        CHECK(memcmp(&before, r, sizeof(before)) == 0);
        CHECK((px[300 * 640 + 300] & 0xFFFFFF) != 0);
    }
    s.player_id = 0;

    /* The player's button puts it away only while icons are offered. */
    remora_close(&s, 0);
    CHECK(r->up == REMORA_UP);
    icons_add(&g.icons, "icon_list_remora", "goback");
    icon_menu_open(&s, "icon_list_remora", 1, 0);
    CHECK(g.menu.y == 420);
    remora_close(&s, 0);
    cycle(1, 0, 0, 0);
    remora_move(&s);
    CHECK(r->up == REMORA_OFF && !r->shown && !g.menu.active);

    printf(failures ? "%d failures\n" : "ok\n", failures);
    return failures != 0;
}
