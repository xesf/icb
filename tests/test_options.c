/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The options: their file, the pages that change them, and what a
 * joystick makes the player do. */
#include "../src/game/menu.h"
#include "../src/game/player_moves.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

#define ROOT "options_root"

static GameState g;
static Session s;
static GameScript gs;
static Menu menu;
static ObjectLogic logic;
static Mega mega;

static void write_ini(const char *text)
{
    FILE *f;

    save_folder(ROOT);
    if ((f = fopen(ROOT "/saves/icb.ini", "w")) != NULL) {
        fputs(text, f);
        fclose(f);
    }
}

static void file(void)
{
    Options o;
    Sound snd;

    memset(&snd, 0, sizeof(snd));
    options_read(&o, &snd, "nowhere");
    CHECK(o.subtitles && o.see_through && !o.joystick && !o.completed && o.key[PCTRL_REMORA] == 211);
    CHECK(o.key[OPTION_PAUSE] == 1 && o.pad[PCTRL_UP] == PAD_NONE);

    write_ini("junk\n[Option Settings]\r\nMusicVolume=300\r\nSpeechVolume=-4\r\nSfxVolume=7\r\n"
              "[Video Settings]\nSubtitles=0\n[Controller Settings]\nDevice=1\nMethod=1\n"
              "[Keyboard Mappings]\nUp=17\nDown=250\nLeft=0\nRight\nNothing=3\n"
              "[Joystick Mappings]\nUp=9\nDown=1\nRun=99\nArm=5\n"
              "[Extras]\nFFFFFFFF=1\n[Movie Library]\n83294475=1\nzz=1\n1E1E290E=0\n");
    options_read(&o, &snd, ROOT);
    CHECK(snd.music_volume == 128 && snd.speech_volume == 0 && snd.effects_volume == 7);
    CHECK(!o.subtitles && o.see_through && o.joystick && o.screen_relative && !o.completed);
    CHECK(o.key[PCTRL_UP] == 17 && o.key[PCTRL_DOWN] == 208 && o.key[PCTRL_LEFT] == 0 && o.key[PCTRL_RIGHT] == 205);
    CHECK(o.pad[PCTRL_UP] == PAD_NONE && o.pad[PCTRL_DOWN] == 1);
    CHECK(o.pad[PCTRL_RUN] == PAD_NONE && o.pad[PCTRL_ARM] == 5);
    CHECK(o.seen[0] && !o.seen[1]);   /* m01int2, m01intro */

    /* A handheld has its pad on, but the player's own file is the last word. */
    options_handheld = 1;
    options_read(&o, &snd, "nowhere");
    CHECK(o.joystick && o.screen_relative && o.pad[PCTRL_UP] == AXIS_UP && o.pad[PCTRL_INTERACT] == 0 && o.pad[OPTION_PAUSE] == 9);
    options_read(&o, &snd, ROOT);
    CHECK(o.joystick && o.pad[PCTRL_ARM] == 5 && o.pad[PCTRL_RUN] == 1);
    options_handheld = 0;
    options_read(&o, &snd, ROOT);

    options_saw_movie(&o, 0, "m10outro");
    CHECK(o.seen[46] && o.changed);
    options_saw_movie(&o, 0, "nosuch");
    o.completed = 1;
    CHECK(options_write(&o, &snd, ROOT, 0) && !o.changed);
    {
        Options again;

        options_read(&again, &snd, ROOT);
        CHECK(memcmp(&again, &o, sizeof(o)) == 0);
        CHECK(snd.music_volume == 128 && snd.effects_volume == 7);
    }
    CHECK(options_movie_count(1) == 20 && options_movie(1, 20) == NULL && options_movie(0, -1) == NULL);
    remove(ROOT "/saves/icb.ini");
}

static MenuAnswer cycle(void) { return menu_cycle(&menu, &gs, &g, &s); }

static MenuAnswer key(int k)
{
    memset(g.controls, 0, sizeof(g.controls));
    cycle();
    g.controls[k] = 1;
    return cycle();
}

static void choose(int item)
{
    menu.item = item;
    key(PCTRL_INTERACT);
}

static void pages(void)
{
    int i;

    options_defaults(&g.options);
    menu_open_title(&menu, &g, ROOT);
    choose(2);
    CHECK(menu.page == MENU_OPTIONS && menu.item == 0);
    choose(0);
    CHECK(menu.page == MENU_VIDEO);
    key(PCTRL_LEFT);
    CHECK(!g.options.subtitles);
    choose(2);
    CHECK(menu.page == MENU_OPTIONS && menu.item == 0);

    choose(1);
    g.sound.music_volume = 126;
    memset(g.controls, 0, sizeof(g.controls));
    g.controls[PCTRL_RIGHT] = 1;
    for (i = 0; i < 5; i++)
        cycle();
    CHECK(g.sound.music_volume == 128);    /* held, and no further */
    menu_escape(&menu);
    cycle();

    choose(2);
    CHECK(menu.page == MENU_CONTROLS && menu.item == 0);
    key(PCTRL_RIGHT);
    CHECK(!g.options.joystick);            /* there is none */
    menu.item = 1;
    key(PCTRL_RIGHT);
    CHECK(!g.options.screen_relative);     /* only with one */

    /* Forwards on the key the arm has, which loses it. */
    choose(2);
    CHECK(menu.waiting && g.options.key[PCTRL_UP] == 0);
    menu.key = 28;
    cycle();
    CHECK(menu.waiting);                   /* what chose it is still down */
    memset(g.controls, 0, sizeof(g.controls));
    menu.key = 0;
    cycle();
    menu.key = 1;
    cycle();
    CHECK(menu.waiting);                   /* the pause's own key */
    menu_escape(&menu);
    CHECK(!menu.escape);
    menu.key = 56;
    cycle();
    CHECK(!menu.waiting && g.options.key[PCTRL_UP] == 56 && g.options.key[PCTRL_ARM] == 0);
    menu.key = 0;

    /* The other half has one control more, the pause. */
    menu.item = 8;
    menu.second = 1;
    key(PCTRL_LEFT);
    CHECK(!menu.second && menu.item == 7);
    key(PCTRL_DOWN);
    CHECK(menu.item == 9);
    choose(9);
    CHECK(g.options.key[PCTRL_UP] == 200 && g.options.key[PCTRL_ARM] == 56);

    g.stick.there = 1;
    menu.item = 0;
    key(PCTRL_RIGHT);
    CHECK(g.options.joystick && g.options.pad[PCTRL_LEFT] == AXIS_LEFT);
    choose(2);
    cycle();
    memset(g.controls, 0, sizeof(g.controls));
    cycle();
    menu.axis = AXIS_LEFT;
    cycle();
    CHECK(!menu.waiting && g.options.pad[PCTRL_UP] == AXIS_LEFT && g.options.pad[PCTRL_LEFT] == PAD_NONE);
    menu.axis = -1;
    menu_escape(&menu);
    cycle();
    menu_escape(&menu);
    cycle();
    CHECK(menu.page == MENU_TITLE && menu.item == 2);
    remove(ROOT "/saves/icb.ini");
}

static void extras(void)
{
    static const uint8_t word[] = { 0x2E, 0x1E, 0x06, 0x03, 0x05, 0x09 };
    size_t i;

    options_defaults(&g.options);
    menu_open_title(&menu, &g, ROOT);
    choose(3);
    CHECK(menu.page == MENU_EXTRAS && menu.item == 0);
    key(PCTRL_DOWN);
    CHECK(menu.item == 4);                 /* the rest once the game is completed */
    CHECK(key(PCTRL_INTERACT) == MENU_CREDITS);
    memset(g.controls, 0, sizeof(g.controls));
    for (i = 0; i < sizeof(word); i++) {
        menu.key = word[i];
        cycle();
    }
    menu.key = 0;
    CHECK(g.options.completed);

    choose(0);
    CHECK(menu.page == MENU_MOVIES);
    CHECK(key(PCTRL_INTERACT) == MENU_NOTHING);   /* not seen yet */
    g.options.seen[13] = 1;
    menu.item = 3;
    key(PCTRL_RIGHT);
    CHECK(menu.film == 12 && menu.item == MENU_FILM_MORE);
    key(PCTRL_LEFT);
    CHECK(menu.item == 7);
    menu.item = 1;
    CHECK(key(PCTRL_INTERACT) == MENU_MOVIE && strcmp(menu.wanted, "m03tortu") == 0);
    menu.item = MENU_FILM_MORE;
    key(PCTRL_INTERACT);
    key(PCTRL_INTERACT);
    key(PCTRL_INTERACT);
    CHECK(menu.film == 36);
    menu.item = 10;
    key(PCTRL_RIGHT);
    CHECK(menu.item == 10);                /* the 47th is the last */
    menu_escape(&menu);
    cycle();
    choose(2);
    CHECK(menu.page == MENU_PLAY);
    menu.item = 8;
    CHECK(key(PCTRL_INTERACT) == MENU_MISSION && strcmp(menu.wanted, "m10_submarine") == 0);
}

static void push(int x, int y)
{
    g.stick.x = x;
    g.stick.y = y;
    s.player.momentum = s.player.turn = 0;
    pm_read_ways(&s, STICK_FLOOR, 0);
}

static void stick(void)
{
    Player *p = &s.player;

    s.game = &g;
    s.player_id = 0;
    s.logic = &logic;
    logic.mega = &mega;
    s.cameras.set.loaded = 1;
    g.stick.on = 1;

    /* To the player's own sides. */
    push(0, -127);
    CHECK(p->momentum == PLAYER_FORWARD && p->turn == 0);
    push(0, 60);
    CHECK(p->momentum == PLAYER_BACK && p->turn == 0);
    push(-60, 0);
    CHECK(p->momentum == PLAYER_STOP && p->turn == PLAYER_TURN_LEFT);
    push(120, 0);
    CHECK(p->turn == PLAYER_TURN_FAST_RIGHT);
    p->momentum = PLAYER_FORWARD;          /* walking: not fast */
    pm_read_ways(&s, STICK_FLOOR, 0);
    CHECK(p->turn == PLAYER_TURN_RIGHT);

    /* On the screen: with the camera at pan 0, down is pan 0. */
    p->by_screen = 1;
    push(0, 127);
    CHECK(p->momentum == PLAYER_FORWARD && p->turn == 0);
    push(0, -127);
    CHECK(p->momentum == PLAYER_STOP && p->turn >= PLAYER_TURN_FAST_LEFT);
    push(127, 0);
    CHECK(p->turn == PLAYER_TURN_FAST_LEFT);
    logic.pan = 0.25f;
    push(127, 0);
    CHECK(p->momentum == PLAYER_FORWARD && p->turn == 0);
    s.cameras.set.facing = 1024;           /* the camera turned as well */
    push(127, 0);
    CHECK(p->turn == PLAYER_TURN_FAST_RIGHT);
    push(0, 0);
    CHECK(p->momentum == PLAYER_STOP && p->turn == 0);

    /* A cut to another camera leaves a player on the way alone, until the
     * stick is moved. */
    g.stick.hold_view = 1;
    logic.pan = 0.25f;
    s.cameras.set.facing = 0;
    push(127, 0);
    CHECK(p->momentum == PLAYER_FORWARD && p->turn == 0);
    s.cameras.set.facing = 2048;
    push(127, 10);
    CHECK(p->momentum == PLAYER_FORWARD && p->turn == 0);
    push(0, 0);
    push(127, 0);
    CHECK(p->turn != 0);
    /* The directions of a pad are the arrow keys, also when running. */
    g.stick.keys = 1;
    p->state = PLAYER_RUNNING;
    p->buttons = PLAYER_BUTTON_RUN;
    push(0, -127);
    CHECK(p->momentum == PLAYER_RUN && p->turn == 0);
    p->buttons = p->state = 0;
    g.stick.keys = g.stick.hold_view = 0;

    /* In the inventory it is as four keys. */
    g.stick.x = -30;
    pm_read_ways(&s, STICK_FLOOR, 1);
    CHECK(p->turn == PLAYER_TURN_LEFT);
}

int main(void)
{
#ifdef _WIN32
    system("mkdir options_root");
#else
    if (system("mkdir -p options_root"))
        return 1;
#endif
    file();
    pages();
    extras();
    stick();
    if (failures)
        printf("%d failure(s)\n", failures);
    return failures != 0;
}
