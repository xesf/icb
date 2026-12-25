/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * main.c
 *
 * The game: runs a session and shows the camera's background, its props
 * in their current states, the characters, the spoken lines and the icon
 * menu in a window.
 *
 *   icb                                      the games found here (chooser.h)
 *   icb <game>                               from the start
 *   icb <game>/m/<mission>/<session>.sex     from that session
 *
 * The game starts on the title screen. When a mission is over the next one
 * follows; Escape, Space or Return end a movie. Escape pauses, with a menu
 * to save and load; in the menus the arrows choose, Control or Return takes
 * the choice and Escape goes back.
 *
 * The player's keys, until the options change them: the arrows, Z run, X
 * crouch, left Shift sidestep, Control interact, Alt arm, Space attack,
 * Return inventory (left and right choose, Control uses; loads the gun
 * while armed), Delete or Tab the Remora (on its map, up and down zoom, and
 * Shift with left or right turns; elsewhere up and down scroll). A
 * controller plays too once the options say so.
 * To look at things, with the keys no control has: P freezes the game, N
 * then runs one cycle, [ and ] show the session's other cameras (the logic
 * keeps its own), M goes back to the logic's camera. F1 to F4 show the walls,
 * the floors, the objects and the state (game/debug.h).
 */
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "chooser.h"
#include "core/files.h"
#include "core/hash.h"
#include "game/camera.h"
#include "game/credits.h"
#include "game/debug.h"
#include "game/menu.h"
#include "game/mission.h"
#include "game/session.h"
#include "game/stage.h"
#include "game/start.h"
#include "gfx/backdrop.h"
#include "gfx/props.h"
#include "movie/cinema.h"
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
static platform_t *window;
static Cinema title;      /* the film behind the title menu */
static int no_title;      /* there is none */
static int film_late;     /* a movie was shown: the game's clock starts again */
static int new_session;   /* the session or its cameras are others now */

static void lock_audio(int on)
{
    platform_audio_lock(on != 0);
}

/* On the audio thread, which holds the lock. */
static void fill_audio(void *user, float *out, int frames, int rate)
{
    mixer_render(user, out, (size_t)frames, (uint32_t)rate);
}

/* 0x414590 and 0x415eb0: the joystick, as the original numbers its axes
 * and buttons. Only the left stick, or the directions beside it. */
static void read_pad(platform_t *p, int32_t axis[AXES], uint8_t button[PAD_BUTTONS])
{
    platform_gamepad_state_t g;
    int32_t x, y;
    int i;

    platform_gamepad_poll(p, &g);
    game.stick.there = g.connected;
    game.stick.on = g.connected && game.options.joystick;
    game.stick.keys = g.dpad_left || g.dpad_right || g.dpad_up || g.dpad_down;
    if (game.stick.keys) {
        x = g.dpad_left ? -127 : g.dpad_right ? 127 : 0;
        y = g.dpad_up ? -127 : g.dpad_down ? 127 : 0;
    } else {
        /* Round: the same rest in all directions, and full before the rim,
         * which not every stick reaches. */
        float fx = (float)g.left_x / 32767.0f, fy = (float)-g.left_y / 32767.0f, far = sqrtf(fx * fx + fy * fy);
        float much = far < 0.2f ? 0.0f : far > 0.9f ? 1.0f : (far - 0.2f) / 0.7f;

        x = far > 0.0f ? (int32_t)(fx / far * much * 127.0f) : 0;
        y = far > 0.0f ? (int32_t)(fy / far * much * 127.0f) : 0;
        if (!game.options.screen_relative) {
            /* Nobody pushes quite straight: forward is not to turn. And the
             * original always turns who runs, so there it is four keys. */
            if (abs(x) * 5 < abs(y) * 2)
                x = 0;
            game.stick.keys = game.controls[PCTRL_RUN];
        }
    }
    game.stick.hold_view = 1;
    axis[AXIS_RIGHT] = x;
    axis[AXIS_LEFT] = -x;
    axis[AXIS_DOWN] = y;
    axis[AXIS_UP] = -y;
    for (i = 0; i < AXES; i++)
        if (axis[i] <= 20)
            axis[i] = 0;
    button[0] = g.btn_south;
    button[1] = g.btn_east;
    button[2] = g.btn_west;
    button[3] = g.btn_north;
    button[4] = g.btn_lb;
    button[5] = g.btn_rb;
    button[6] = g.btn_lt;
    button[7] = g.btn_rt;
    button[8] = g.btn_select;
    button[9] = g.btn_start;
    button[10] = g.btn_lstick;
    button[11] = g.btn_rstick;
}

static int pad_taps;   /* what went down since the last cycle: buttons, then axes */

/* The buttons that went down since the last call, a bit each; none while the
 * options have the pad off. */
static int new_buttons(platform_t *p)
{
    static int before;
    int32_t axis[AXES];
    uint8_t button[PAD_BUTTONS];
    int i, now = 0, was = before;

    read_pad(p, axis, button);
    for (i = 0; i < PAD_BUTTONS; i++)
        now |= (button[i] != 0) << i;
    for (i = 0; i < AXES; i++)
        now |= (axis[i] > 100) << (PAD_BUTTONS + i);
    before = now;
    now = game.stick.on ? now & ~was : 0;
    pad_taps |= now;
    return now;
}

static int32_t axis_of(const int32_t axis[AXES], int control)
{
    int half = game.options.pad[control];

    return half < AXES ? axis[half] : 0;
}

/* Forgets the keys pressed so far: what is on the screen changed. */
static void forget_keys(platform_t *p)
{
    int i;

    for (i = 1; i < 256; i++)
        platform_key_hit(p, i);
    pad_taps = 0;
}

/* Held now, or tapped since the last cycle. In a menu the arrows, Return
 * and the first button work whatever the controls are. */
static void read_controls(platform_t *p)
{
    static const uint8_t fixed[4] = { PKEY_UP, PKEY_DOWN, PKEY_LEFT, PKEY_RIGHT };
    static int was_menu;
    const Options *o = &game.options;
    uint8_t held[256], button[PAD_BUTTONS];
    int32_t axis[AXES];
    int i, listing = menu.up || game.over.up, tapped = 0, c;

    read_pad(p, axis, button);
    if (menu.up != was_menu)
        forget_keys(p);
    was_menu = menu.up;
    for (i = 0; i < PAD_BUTTONS; i++)
        button[i] |= pad_taps >> i & 1;
    for (i = 0; i < AXES; i++)
        if (pad_taps >> (PAD_BUTTONS + i) & 1)
            axis[i] = 127;
    pad_taps = 0;
    while ((c = platform_text(p)) != 0)
        if (menu.up)
            menu_type(&menu, c);   /* only while it asks for a name */
    if (menu.up) {
        /* One new key a frame; those after it wait for the next. */
        for (i = 1; i < 256 && !tapped; i++)
            if (platform_key_hit(p, i))
                tapped = i;
        menu.key = tapped;
        menu.digit = 0;
        for (i = 1; i <= 4; i++)
            if (platform_key_down(p, PKEY_1 + i - 1))
                menu.digit = i;
        menu.button = menu.axis = -1;
        for (i = 0; i < PAD_BUTTONS && menu.button < 0; i++)
            if (button[i])
                menu.button = i;
        for (i = 0; i < AXES && menu.axis < 0; i++)
            if (axis[i])
                menu.axis = i;
        for (i = 0; i < 256; i++)
            held[i] = platform_key_down(p, i) || (tapped && i == tapped);
    } else {
        for (i = 0; i < 256; i++)
            held[i] = platform_key_down(p, i);
        for (i = 0; i < PCTRL_COUNT; i++)
            if (o->key[i] && platform_key_hit(p, o->key[i]))
                held[o->key[i]] = 1;
        if (o->key[PCTRL_REMORA] == PKEY_DELETE && platform_key_hit(p, PKEY_TAB))
            held[PKEY_TAB] = 1;
    }
    held[0] = 0;
    /* Not every keyboard has a Delete. */
    if (o->key[PCTRL_REMORA] == PKEY_DELETE)
        held[PKEY_DELETE] |= held[PKEY_TAB];
    for (i = 0; i < PCTRL_COUNT; i++)
        game.controls[i] = held[o->key[i]] || (game.stick.on && i > PCTRL_RIGHT && o->pad[i] < PAD_BUTTONS &&
                                               button[o->pad[i]]);
    game.stick.x = game.stick.on ? axis_of(axis, PCTRL_RIGHT) - axis_of(axis, PCTRL_LEFT) : 0;
    game.stick.y = game.stick.on ? axis_of(axis, PCTRL_DOWN) - axis_of(axis, PCTRL_UP) : 0;
    if (!listing)
        return;
    for (i = 0; i < 4; i++)
        game.controls[i] |= held[fixed[i]];
    game.controls[PCTRL_UP] |= game.stick.y < -100;
    game.controls[PCTRL_DOWN] |= game.stick.y > 100;
    game.controls[PCTRL_LEFT] |= game.stick.x < -100;
    game.controls[PCTRL_RIGHT] |= game.stick.x > 100;
    game.controls[PCTRL_INTERACT] |= held[PKEY_RETURN] | (game.stick.on ? button[0] : 0);
}

/* One of our own keys, unless a control has it. */
static int own_key(platform_t *p, int key)
{
    int i;

    if (menu.up)
        return 0;
    for (i = 0; i < OPTION_CONTROLS; i++)
        if (game.options.key[i] == key)
            return 0;
    return platform_key_hit(p, key);
}

/* The pause control was pressed. */
static int pause_hit(platform_t *p)
{
    static int before;
    int32_t axis[AXES];
    uint8_t button[PAD_BUTTONS];
    int now, was = before, n = game.options.pad[OPTION_PAUSE];

    read_pad(p, axis, button);
    before = now = game.stick.on && n < PAD_BUTTONS && button[n];
    return (game.options.key[OPTION_PAUSE] && platform_key_hit(p, game.options.key[OPTION_PAUSE])) || (now && !was);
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
        stage_draw_props(&s, c, screen);
    if (c == &s.cameras.set) {
        sparkles_draw(&hud, &s, screen);
        stage_draw_actors(&s, screen);
        stage_shake(&s, screen);
    }
    hud_draw(&hud, &s, screen);
    if (c == &s.cameras.set)
        debug_draw(&s, screen, game.debug_views);
}

static int by_name(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

/* The session's camera files, sorted, for looking around. */
static void list_cameras(const char *dir)
{
    struct dirent *e;
    char found[1024];
    DIR *d = file_find(dir, found, sizeof(found)) ? opendir(found) : NULL;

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

/* A movie was seen for the first time, or an option changed. */
static void keep_options(void)
{
    if (game.options.changed)
        options_write(&game.options, &game.sound, script.root[0] ? script.root : s.root, game.el_dorado);
}

/* Shows a movie to its end, or round and round while the credits last,
 * with its own small loop. Escape, Space or Return end it, or the pad's A, B
 * or Start. */
static void show_film(const char *name, int fade, const char *credits, int from, int loop)
{
    const char *root = script.root[0] ? script.root : s.root;
    int climbing = 0;
    Credits text;
    Cinema c;

    if (title.bink)
        cinema_close(&title);
    if (window == NULL || !cinema_open(&c, &mixer, root, name, fade, loop))
        return;
    if (credits)
        climbing = credits_open(&text, root, credits, from);
    while (platform_pump_events(window)) {
        CinemaState state;

        if (platform_key_hit(window, PKEY_ESCAPE) || platform_key_hit(window, PKEY_SPACE) ||
            platform_key_hit(window, PKEY_RETURN) || (new_buttons(window) & (1 << 0 | 1 << 1 | 1 << 9)))
            break;
        state = cinema_step(&c, platform_ticks(window), screen);
        if (state == CINEMA_END && climbing)   /* the text goes on over the last picture */
            state = cinema_still(&c, platform_ticks(window), screen);
        if (state == CINEMA_END)
            break;
        if (state == CINEMA_NEW) {
            if (climbing && c.frame && !credits_step(&text, &hud, c.frame, screen))
                break;
            platform_blit_rgba(window, (const uint8_t *)screen);
        }
        platform_delay(2);
    }
    if (credits)
        credits_close(&text);
    cinema_close(&c);
    memset(screen, 0, sizeof(screen));
    film_late = 1;
    forget_keys(window);
    keep_options();
}

static void show_movie(void *user, const char *name, int fade, const char *credits, int from)
{
    (void)user;
    show_film(name, fade, credits, from, 0);
}

/* The film behind the title menu, round and round. */
static void title_film(void)
{
    /* El Dorado has a picture there instead (menu.c). */
    if (!menu.up || menu.home != MENU_TITLE || game.el_dorado) {
        if (title.bink)
            cinema_close(&title);
        return;
    }
    if (title.bink == NULL && !no_title && !cinema_open(&title, &mixer, script.root, "title", 0, 1))
        no_title = 1;
    if (title.bink)
        cinema_step(&title, platform_ticks(window), menu.behind);
}

/* The game script goes on to the next session to play, or to the title
 * screen; 0 when there is nothing more. */
static int go_on(void)
{
    switch (gamescript_run(&script, &game, &s, show_movie, NULL)) {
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

    switch (a) {
    case MENU_NOTHING:
        return 1;
    case MENU_MOVIE:
        show_film(menu.wanted, 0, NULL, 0, 0);
        return 1;
    case MENU_CREDITS:   /* 0x453310, over the title's film */
        show_film("title", 0, "english.crd", 0, 1);
        return 1;
    case MENU_CONTINUE:
        menu.box_since = menu.clock = platform_ticks(window);
        while (platform_pump_events(window) && menu_draw_closing(&menu, &hud, screen)) {
            platform_blit_rgba(window, (const uint8_t *)screen);
            platform_delay(5);
            menu.clock = platform_ticks(window);
        }
        break;
    default:
        break;
    }
    menu_close(&menu);
    mixer_pause(&mixer, 0);
    switch (a) {
    case MENU_LOADED:
        game.over.up = 0;
        game.mission_over = 0;
        new_session = 1;
        break;
    case MENU_NEW_GAME:
        return go_on();
    case MENU_MISSION:
        return gamescript_bookmark(&script, &game, menu.wanted) && go_on();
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
        show_movie(NULL, game.movie, game.movie_fades, NULL, 0);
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
    platform_t *p = NULL;
    uint32_t next, shown = (uint32_t)-1;
    int paused = 0, browse = -1, running = 1;
    const char *path = argc > 1 ? argv[1] : NULL;
    Games games;

    if (argc > 2 || (path != NULL && path[0] == '-')) {
        fprintf(stderr, "usage: icb [<game> | <game>/m/<mission>/<session>.sex]\n");
        return 2;
    }
    if (path == NULL) {
        int n = games_find(&games, argv[0]);

        if (n == 0) {
            platform_message("No game found. Make a folder called data next to this program and copy the games' "
                             "folders into it: In Cold Blood as data/icb, El Dorado as data/eldorado.");
            return 1;
        }
        path = games.root[games.root[0][0] == '\0'];
        if (n == 2) {
            if ((p = platform_init("In Cold Blood / El Dorado", BACKDROP_W, BACKDROP_H, 1)) == NULL) {
                fprintf(stderr, "cannot open a window\n");
                return 1;
            }
            if ((path = games_choose(&games, p)) == NULL) {
                platform_shutdown(p);
                return 0;
            }
        }
    }
#ifdef ICB_HANDHELD
    options_handheld = 1;
#endif
    if (!start(path)) {
        platform_message("That is not a folder of In Cold Blood or El Dorado.");
        return 1;
    }
    /* Before the first session: its first frame can start sounds. */
    mixer.lock = lock_audio;
    game.sound.mixer = &mixer;
    sound_volumes_changed(&game.sound);
    hud_open(&hud, script.root);
    game.hud = &hud;
    if (p == NULL)
        p = platform_init(game.el_dorado ? "El Dorado" : "In Cold Blood", BACKDROP_W, BACKDROP_H, 1);
    else
        platform_set_title(p, game.el_dorado ? "El Dorado" : "In Cold Blood");
    if (p == NULL) {
        fprintf(stderr, "cannot open a window\n");
        session_close(&s);
        return 1;
    }
    platform_audio_set_source(fill_audio, &mixer);
    platform_audio_init();
    window = p;
    if (s.game != NULL)
        session_init_objects(&s);
    else
        running = go_on();
    if (s.game != NULL)
        list_cameras(s.dir);
    new_session = 0;
    next = platform_ticks(p);
    while (running && platform_pump_events(p)) {
        uint32_t now = platform_ticks(p);
        int step = 0, pressed = new_buttons(p);

        if (menu.up) {
            /* The second button goes back, as Escape. */
            if (!menu.waiting && (platform_key_hit(p, PKEY_ESCAPE) || (pressed & 1 << 1)))
                menu_escape(&menu);
        } else if (pause_hit(p) && !game.over.up) {
            mixer_pause(&mixer, 1);
            menu_open_pause(&menu, &hud, &game, &s, &script, screen);
            menu.clock = menu.box_since = now;
        }
        if (own_key(p, PKEY_P))
            mixer_pause(&mixer, paused = !paused);
        if (paused && own_key(p, PKEY_N))
            step = 1;
        for (int i = 0; i < DEBUG_VIEWS; i++)
            if (own_key(p, PKEY_F1 + i))
                game.debug_views ^= 1u << i;
        if (camera_count > 0 && own_key(p, PKEY_RBRACKET)) {
            browse = (browse + 1) % camera_count;
            show_camera(cameras[browse]);
        }
        if (camera_count > 0 && own_key(p, PKEY_LBRACKET)) {
            browse = browse <= 0 ? camera_count - 1 : browse - 1;
            show_camera(cameras[browse]);
        }
        if (browse >= 0 && own_key(p, PKEY_M)) {
            browse = -1;
            shown = s.cameras.changes - 1;
        }
        if ((!paused && (int32_t)(now - next) >= 0) || step) {
            read_controls(p);
            running = frame();
            if (new_session && s.game != NULL) {
                new_session = 0;
                list_cameras(s.dir);
                browse = -1;
                shown = s.cameras.changes - 1;
            }
            if (!running)
                break;
            if (film_late) {
                film_late = 0;
                next = platform_ticks(p);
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
        title_film();
        menu.clock = now;
        if (menu.up)
            menu_draw(&menu, &hud, screen);
        else
            draw(browse < 0 ? &s.cameras.set : &browsed);
        platform_blit_rgba(p, (const uint8_t *)screen);
        platform_delay(5);
    }
    keep_options();
    cinema_close(&title);
    platform_audio_shutdown();
    platform_shutdown(p);
    camera_set_free(&browsed);
    hud_close(&hud);
    session_close(&s);
    gamescript_close(&script);
    mixer_close(&mixer);
    return 0;
}
