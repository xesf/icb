/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * main.c
 *
 * The game: runs a session and shows the camera's background, its props
 * in their current states, the characters, the spoken lines and the icon
 * menu in a window.
 *
 *   icb <game>/m/<mission>/<session>.sex
 *
 * The player's keys are the original's defaults: the arrows, Z run, X
 * crouch, left Shift sidestep, Control interact, Alt arm, Space attack,
 * Return inventory (left and right choose, Control uses; loads the gun
 * while armed), Tab the Remora (on its map, up and down zoom, and Shift
 * with left or right turns; elsewhere up and down scroll). Escape quits,
 * P pauses,
 * N runs one cycle while paused, [ and ] show the session's other
 * cameras (the logic keeps its own), M goes back to the logic's camera.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/camera.h"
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

int main(int argc, char **argv)
{
    platform_t *p;
    uint32_t next, shown = (uint32_t)-1;
    int err, paused = 0, browse = -1;

    if (argc != 2) {
        fprintf(stderr, "usage: icb <game>/m/<mission>/<session>.sex\n");
        return 2;
    }
    err = game_start_session(&game, &s, table, argv[1], NULL, NULL);
    if (err) {
        fprintf(stderr, "%s: cannot open session (%d)\n", argv[1], err);
        return 1;
    }
    list_cameras(s.dir);
    hud_open(&hud, s.root);
    game.hud = &hud;
    p = platform_init(game.el_dorado ? "El Dorado" : "In Cold Blood", BACKDROP_W, BACKDROP_H, 1);
    if (p == NULL) {
        fprintf(stderr, "cannot open a window\n");
        session_close(&s);
        return 1;
    }
    mixer.lock = lock_audio;
    game.sound.mixer = &mixer;
    platform_audio_set_source(fill_audio, &mixer);
    platform_audio_init();
    session_init_objects(&s);
    next = platform_ticks(p);
    while (platform_pump_events(p)) {
        uint32_t now = platform_ticks(p);
        int step = 0;

        if (platform_key_hit(p, PKEY_ESCAPE))
            break;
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
            session_frame(&s);
            switch (game_change_session(&game, &s)) {
            case 1:
                list_cameras(s.dir);
                browse = -1;
                shown = s.cameras.changes - 1;
                break;
            case -1:
                platform_audio_shutdown();
                platform_shutdown(p);
                camera_set_free(&browsed);
                return 1;
            }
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
        draw(browse < 0 ? &s.cameras.set : &browsed);
        platform_blit_rgba(p, (const uint8_t *)screen);
        platform_delay(5);
    }
    platform_audio_shutdown();
    platform_shutdown(p);
    camera_set_free(&browsed);
    hud_close(&hud);
    session_close(&s);
    mixer_close(&mixer);
    return 0;
}
