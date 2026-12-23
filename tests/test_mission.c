/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The game script, the game over screen and the timer. */
#include "../src/core/hash.h"
#include "../src/game/hud.h"
#include "../src/game/mission.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static GameState g;
static Session s;
static char seen[256];

static void movie(void *user, const char *name, int fade, const char *credits, int from)
{
    (void)user;
    if (credits)
        CHECK(strcmp(credits, "english.crd") == 0 && from == 1460);
    strcat(seen, name);
    strcat(seen, fade ? "* " : " ");
}

static int32_t global(const char *name)
{
    return globals_get(&g.globals, hash_string(name), name, 0);
}

static void script(void)
{
    char text[] = "G demo 7\r\n\r\nS logo 0\r\nX\r\n\r\nB m01_one\r\nC 1\r\n\r\nG tale 3\r\nS intro 1\r\nP\r\nS outro 0\r\n\r\n"
                  "L m02_two first\r\nS two 0\r\nP\r\nG tale 9\r\nL m02_two second\r\nP\r\nT english.crd credits 1460\r\nZ";
    char mission[HASH_NAME_LEN + 1], session[HASH_NAME_LEN + 1];
    GameScript gs;

    memset(&gs, 0, sizeof(gs));
    gs.text = text;
    strcpy(gs.root, "no/such/folder");
    globals_declare(&g.globals, hash_string("demo"), 0);
    globals_declare(&g.globals, hash_string("tale"), 0);
    globals_sort(&g.globals);
    CHECK(gamescript_run(&gs, &g, &s, movie, NULL) == MISSION_TITLE);
    CHECK(global("demo") == 7 && global("tale") == 0);
    CHECK(gamescript_run(&gs, &g, &s, movie, NULL) == MISSION_PLAY);
    CHECK(global("tale") == 3);
    CHECK(strcmp(seen, "logo intro* ") == 0);
    /* The mission after it has no files. */
    CHECK(gamescript_run(&gs, &g, &s, movie, NULL) == MISSION_ERROR);
    CHECK(strcmp(gs.mission, "m02_two") == 0 && strcmp(gs.session, "first") == 0);

    /* Into the middle: the line with the session itself is better. */
    hash_name("m02_two", mission);
    hash_name("second", session);
    CHECK(gamescript_seek(&gs, &g, mission, session));
    CHECK(strcmp(gs.session, "second") == 0 && global("tale") == 9);
    CHECK(strcmp(g.mission_number, "02") == 0);
    seen[0] = '\0';
    CHECK(gamescript_run(&gs, &g, &s, movie, NULL) == MISSION_END);
    CHECK(strcmp(seen, "credits ") == 0);
    hash_name("third", session);
    globals_set(&g.globals, hash_string("tale"), 0);
    CHECK(gamescript_seek(&gs, &g, mission, session));
    CHECK(strcmp(gs.session, "first") == 0 && global("tale") == 3);
    hash_name("m03_three", mission);
    CHECK(!gamescript_seek(&gs, &g, mission, session));
}

static void over(void)
{
    g.over.item = GAME_OVER_RESTART;
    g.over.held = 1;
    g.controls[PCTRL_INTERACT] = 1;
    CHECK(game_over_cycle(&g) == GAME_OVER_NOTHING);   /* held since before */
    g.controls[PCTRL_INTERACT] = 0;
    CHECK(game_over_cycle(&g) == GAME_OVER_NOTHING);
    g.controls[PCTRL_DOWN] = 1;
    game_over_cycle(&g);
    game_over_cycle(&g);   /* once for a press */
    CHECK(g.over.item == GAME_OVER_QUIT);
    g.controls[PCTRL_DOWN] = 0;
    game_over_cycle(&g);
    g.controls[PCTRL_DOWN] = 1;
    game_over_cycle(&g);
    CHECK(g.over.item == GAME_OVER_LOAD);   /* round */
    g.controls[PCTRL_DOWN] = 0;
    game_over_cycle(&g);
    g.controls[PCTRL_UP] = 1;
    game_over_cycle(&g);
    CHECK(g.over.item == GAME_OVER_QUIT);
    g.controls[PCTRL_UP] = 0;
    game_over_cycle(&g);
    g.controls[PCTRL_INTERACT] = 1;
    CHECK(game_over_cycle(&g) == GAME_OVER_QUIT);
}

static void timer(void)
{
    static uint32_t px[640 * 480];
    uint32_t green = 0xFF40FF40, red = 0xFFFF4040;
    Hud h;

    memset(&h, 0, sizeof(h));
    s.game = &g;
    s.player_id = -1;
    globals_declare(&g.globals, hash_string("counter"), 0);
    globals_sort(&g.globals);
    g.timer.on = 1;
    g.timer.global = hash_string("counter");
    g.timer.per_second = 12;
    g.timer.low = 720;
    globals_set(&g.globals, g.timer.global, 12 * (12 * 60 + 38));
    hud_draw(&h, &s, px);
    /* 1 is moved 5 to the right; 2 has its top; 8 has all its strokes. */
    CHECK(px[461 * 640 + 575] == green && px[460 * 640 + 571] == 0);
    CHECK(px[460 * 640 + 583] == green);
    CHECK(px[474 * 640 + 619] == green && px[467 * 640 + 619] == green);
    CHECK(px[462 * 640 + 599] == green);   /* the colon, in the first half of a second */
    CHECK(px[461 * 640 + 574] == 0xFF000000u);
    memset(px, 0, sizeof(px));
    globals_set(&g.globals, g.timer.global, 719);
    hud_draw(&h, &s, px);
    CHECK(px[460 * 640 + 571] == red && px[462 * 640 + 599] == 0);
}

int main(void)
{
    script();
    over();
    timer();
    if (failures == 0)
        printf("mission: ok\n");
    return failures != 0;
}
