/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * main.c
 *
 * The game: runs a session and shows the camera's background, its props
 * in their current states, the characters, the spoken lines and the icon
 * menu in a window.
 *
 *   icb <game>                               from the start
 *   icb <game>/m/<mission>/<session>.sex     from that session
 *
 * The game starts on the title screen. When a mission is over the next one
 * follows. Escape pauses, with a menu to save and load; in the menus the
 * arrows choose, Control or Return takes the choice and Escape goes back.
 *
 * The player's keys are the original's defaults: the arrows, Z run, X
 * crouch, left Shift sidestep, Control interact, Alt arm, Space attack,
 * Return inventory (left and right choose, Control uses; loads the gun
 * while armed), Tab the Remora (on its map, up and down zoom, and Shift
 * with left or right turns; elsewhere up and down scroll).
 * To look at things: P freezes the game, N then runs one cycle, [ and ] show the session's other
 * cameras (the logic keeps its own), M goes back to the logic's camera.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/hash.h"
#include "game/camera.h"
#include "game/menu.h"
#include "game/mission.h"
#include "game/session.h"
#include "game/stage.h"
#include "game/start.h"
#include "gfx/backdrop.h"
#include "gfx/props.h"
#include "platform.h"
#include "script/opnames.h"

#define CAMERAS_MAX 64

static GameState game;
static Session s;
static ScriptFn table[ICB_OPCODE_COUNT];
static uint32_t background[BACKDROP_W * BACKDROP_H];
static uint32_t screen[BACKDROP_W * BACKDROP_H];
static CameraSet browsed;
static Hud hud;
static char cameras[CAMERAS_MAX][600];
static int camera_count;
static Mixer mixer;
static GameScript script;
static Menu menu;
static int new_session;   /* the session or its cameras are others now */

/* icb.ini's [Keyboard Mappings] as installed, in the order of PCTRL_*;
 * the Remora's, Delete, is not on every keyboard, so it is Tab here. */
static const uint8_t keys[PCTRL_COUNT] = {
    PKEY_UP, PKEY_DOWN, PKEY_LEFT, PKEY_RIGHT, PKEY_LSHIFT, PKEY_Z, PKEY_X, PKEY_LCTRL,
    PKEY_LALT, PKEY_SPACE, PKEY_RETURN, PKEY_TAB
};

static void lock_audio(int on)
{
    platform_audio_lock(on != 0);
}

/* On the audio thread, which holds the lock. */
static void fill_audio(void *user, float *out, int frames, int rate)
{
    mixer_render(user, out, (size_t)frames, (uint32_t)rate);
}

/* Held now, or tapped since the last cycle. */
static void read_keys(platform_t *p)
{
    int i;

    for (i = 0; i < PCTRL_COUNT; i++) {
        int tapped = keys[i] && platform_key_hit(p, keys[i]);

        game.controls[i] = (uint8_t)(keys[i] && (platform_key_down(p, keys[i]) || tapped));
    }
}

/* Loads a camera file to look at, and decodes its background (or black). */
static void show_camera(const char *path)
{
    camera_set_free(&browsed);
    memset(&browsed, 0, sizeof(browsed));
    memset(background, 0, sizeof(background));
    if (camera_set_read(&browsed, path) && browsed.picture != NULL)
        backdrop_decode(browsed.picture, browsed.picture_size, background);
    else
        fprintf(stderr, "%s: no camera picture\n", path);
}

/* The frame: the background, then the props in their current states. */
static void draw(const CameraSet *c)
{
    memcpy(screen, background, sizeof(screen));
    if (c->loaded)
        props_draw(c->props, c->props_size, camera_prop_state, &s, screen);
    if (c == &s.cameras.set) {
        sparkles_draw(&hud, &s, screen);
        stage_draw_actors(&s, screen);
        stage_shake(&s, screen);
    }
    hud_draw(&hud, &s, screen);
}

static int by_name(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

/* The session's camera files, sorted, for looking around. */
static void list_cameras(const char *dir)
{
    struct dirent *e;
    DIR *d = opendir(dir);

    camera_count = 0;
    if (d == NULL)
        return;
    while ((e = readdir(d)) != NULL && camera_count < CAMERAS_MAX) {
        size_t n = strlen(e->d_name);

        if (n > 4 && strcmp(e->d_name + n - 4, ".cam") == 0)
            snprintf(cameras[camera_count++], sizeof(cameras[0]), "%s/%s", dir, e->d_name);
    }
    closedir(d);
    qsort(cameras, (size_t)camera_count, sizeof(cameras[0]), by_name);
}

/* There is no Bink decoder yet. */
static void skip_movie(void *user, const char *name, int loop)
{
    (void)user;
    (void)loop;
    fprintf(stderr, "movie %s.bik: skipped, movies are not done yet\n", name);
}

/* The game script goes on to the next session to play, or to the title
 * screen; 0 when there is nothing more. */
static int go_on(void)
{
    switch (gamescript_run(&script, &game, &s, skip_movie, NULL)) {
    case MISSION_PLAY:
        new_session = 1;
        return 1;
    case MISSION_TITLE:
        if (s.game != NULL)
            mission_close(&game, &s);
        menu_open_title(&menu, &game, script.root);
        return 1;
    case MISSION_END:
        fprintf(stderr, "the end\n");
        break;
    case MISSION_ERROR:
        break;
    }
    return 0;
}

/* Leaves the mission; the script from its start, which is the way to the
 * title screen. */
static int to_title(void)
{
    if (script.text == NULL)
        return 0;
    game.over.up = 0;
    game.mission_over = 0;
    mission_close(&game, &s);
    script.at = 0;
    game_load_globals(&game, script.root);
    return go_on();
}

/* A mission has ended: 0 to stop. */
static int mission_ended(void)
{
    game.mission_over = 0;
    if (!game.el_dorado && mission_player_state(&s) != 0) {
        game_over_open(&game, &s);
        return 1;
    }
    mission_close(&game, &s);
    return go_on();
}

/* A frame of a menu; 0 to stop. */
static int menu_frame(void)
{
    MenuAnswer a = menu_cycle(&menu, &script, &game, &s);

    if (a == MENU_NOTHING)
        return 1;
    menu.up = 0;
    mixer_pause(&mixer, 0);
    switch (a) {
    case MENU_LOADED:
        game.over.up = 0;
        game.mission_over = 0;
        new_session = 1;
        break;
    case MENU_NEW_GAME:
        return go_on();
    case MENU_TO_TITLE:
        return to_title();
    case MENU_LEAVE:
        return menu.over;   /* back to the game over screen, or out */
    case MENU_BROKEN:
        return 0;
    default:
        break;
    }
    return 1;
}

/* A frame of the game, or of the game over screen; 0 to stop. */
static int frame(void)
{
    if (menu.up)
        return menu_frame();
    if (game.over.up) {
        switch (game_over_cycle(&game)) {
        case GAME_OVER_LOAD:
            menu_open_load(&menu, &game, script.root, screen);
            break;
        case GAME_OVER_RESTART:
            game.over.up = 0;
            new_session = 1;
            return mission_restart(&script, &game, &s);
        case GAME_OVER_QUIT:
            return to_title();
        }
        return 1;
    }
    session_frame(&s);
    if (game.movie[0]) {
        skip_movie(NULL, game.movie, game.movie_loops);
        game.movie[0] = '\0';
    }
    if (game.mission_over)
        return mission_ended();
    switch (game_change_session(&game, &s)) {
    case 1:
        new_session = 1;
        break;
    case -1:
        return 0;
    }
    return 1;
}

/* The session at `path`, or the start of the game if it is a folder. */
static int start(const char *path)
{
    size_t n = strlen(path);
    const char *base;
    char folder[64];
    int err;

    game.seed_from_clock = 1;
    if (n < 4 || strcmp(path + n - 4, ".sex") != 0) {
        if (!game_start(&game, table, path) || !gamescript_open(&script, path)) {
            fprintf(stderr, "%s: not a game's folder\n", path);
            return 0;
        }
        game.seed_from_clock = 1;
        return 1;
    }
    err = game_start_session(&game, &s, table, path, NULL, NULL);
    if (err) {
        fprintf(stderr, "%s: cannot open session (%d)\n", path, err);
        return 0;
    }
    game.seed_from_clock = 1;
    if (!gamescript_open(&script, s.root))
        fprintf(stderr, "%s: no game script\n", s.root);
    /* <mission>/<session>, both hashed */
    base = strrchr(s.dir, '/');
    if (base != NULL) {
        const char *from = base;

        while (from > s.dir && from[-1] != '/')
            from--;
        snprintf(folder, sizeof(folder), "%.*s", (int)(base - from), from);
        /* Its name, for the saved games, when the script tells it. */
        if (gamescript_seek(&script, &game, folder, base + 1)) {
            hash_name(script.session, folder);
            if (hash_name_same(folder, game.session_key))
                snprintf(game.session_key, sizeof(game.session_key), "%.31s", script.session);
        }
    }
    return 1;
}

int main(int argc, char **argv)
{
    platform_t *p;
    uint32_t next, shown = (uint32_t)-1;
    int paused = 0, browse = -1, running = 1;

    if (argc != 2) {
        fprintf(stderr, "usage: icb <game> | <game>/m/<mission>/<session>.sex\n");
        return 2;
    }
    if (!start(argv[1]))
        return 1;
    /* Before the first session: its first frame can start sounds. */
    mixer.lock = lock_audio;
    game.sound.mixer = &mixer;
    hud_open(&hud, script.root);
    game.hud = &hud;
    /* Before the window, which has the game's name. */
    if (s.game != NULL)
        session_init_objects(&s);
    else if (!go_on())
        return 1;
    if (s.game != NULL)
        list_cameras(s.dir);
    p = platform_init(game.el_dorado ? "El Dorado" : "In Cold Blood", BACKDROP_W, BACKDROP_H, 1);
    if (p == NULL) {
        fprintf(stderr, "cannot open a window\n");
        session_close(&s);
        return 1;
    }
    platform_audio_set_source(fill_audio, &mixer);
    platform_audio_init();
    next = platform_ticks(p);
    while (running && platform_pump_events(p)) {
        uint32_t now = platform_ticks(p);
        int step = 0;

        if (platform_key_hit(p, PKEY_ESCAPE)) {
            if (menu.up)
                menu_escape(&menu);
            else if (!game.over.up) {
                mixer_pause(&mixer, 1);
                menu_open_pause(&menu, &hud, &game, &s, &script, screen);
            }
        }
        if (platform_key_hit(p, PKEY_P))
            mixer_pause(&mixer, paused = !paused);
        if (paused && platform_key_hit(p, PKEY_N))
            step = 1;
        if (camera_count > 0 && platform_key_hit(p, PKEY_RBRACKET)) {
            browse = (browse + 1) % camera_count;
            show_camera(cameras[browse]);
        }
        if (camera_count > 0 && platform_key_hit(p, PKEY_LBRACKET)) {
            browse = browse <= 0 ? camera_count - 1 : browse - 1;
            show_camera(cameras[browse]);
        }
        if (browse >= 0 && platform_key_hit(p, PKEY_M)) {
            browse = -1;
            shown = s.cameras.changes - 1;
        }
        if ((!paused && (int32_t)(now - next) >= 0) || step) {
            read_keys(p);
            running = frame();
            if (new_session && s.game != NULL) {
                new_session = 0;
                list_cameras(s.dir);
                browse = -1;
                shown = s.cameras.changes - 1;
            }
            if (!running)
                break;
            next += FRAME_MS;
            if ((int32_t)(now - next) > 1000)
                next = now;   /* fell far behind: do not catch up */
        }
        /* Follow the logic's camera unless the player is looking around. */
        if (browse < 0 && s.cameras.changes != shown) {
            shown = s.cameras.changes;
            if (s.cameras.set.loaded && s.cameras.set.picture != NULL)
                backdrop_decode(s.cameras.set.picture, s.cameras.set.picture_size, background);
            else
                memset(background, 0, sizeof(background));
        }
        if (menu.up)
            menu_draw(&menu, &hud, screen);
        else
            draw(browse < 0 ? &s.cameras.set : &browsed);
        platform_blit_rgba(p, (const uint8_t *)screen);
        platform_delay(5);
    }
    platform_audio_shutdown();
    platform_shutdown(p);
    camera_set_free(&browsed);
    hud_close(&hud);
    session_close(&s);
    gamescript_close(&script);
    mixer_close(&mixer);
    return 0;
}
