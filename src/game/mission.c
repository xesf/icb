/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * mission.c
 *
 * Missions and the game script. See mission.h and docs/engine/missions.md.
 */
#include "mission.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../core/files.h"
#include "../core/hash.h"
#include "../core/random.h"
#include "start.h"

#define DEATH_LINES 4   /* "player_death1" to 4, for the first eight missions */

/* ICB 0x443320, ED 0x4480a0. In Cold Blood drops every icon list (their
 * +4, which nothing raises, is at most 2: 0x43b9c0). */
void mission_close(GameState *g, Session *s)
{
    if (s->objects_data != NULL)
        session_close(s);
    icon_menu_close(&g->menu);
    if (!g->el_dorado) {
        icons_init(&g->icons);
    } else {
        icons_reset(&g->icons, "miguel");
        icons_reset(&g->icons, "tulio");
    }
    g->timer.on = 0;   /* 0x47e4b0 */
}

/* "m08_entering_island_base" -> "08" */
static void number(GameState *g, const char *mission)
{
    snprintf(g->mission_number, sizeof(g->mission_number), "%.2s", mission[0] ? mission + 1 : "");
}

/* The file name of a name; or the name itself when that is one already,
 * as it is in the saves of a session started by its file. */
static void file_of(const char *root, const char *folder, const char *name, char out[HASH_NAME_LEN + 1])
{
    char path[1024];
    FILE *f;

    if (strlen(name) == HASH_NAME_LEN) {
        snprintf(path, sizeof(path), "%s/m/%s/%s.sex", root, folder, name);
        if ((f = file_open(path)) != NULL) {
            fclose(f);
            snprintf(out, HASH_NAME_LEN + 1, "%s", name);
            return;
        }
    }
    hash_name(name, out);
}

int mission_open(GameState *g, Session *s, const char *root, const char *mission, const char *session)
{
    char path[1024], folder[HASH_NAME_LEN + 1], file[HASH_NAME_LEN + 1];
    SessionTrace trace = s->trace;
    SessionTraceReturn trace_return = s->trace_return;
    void (*speech_line)(struct Session *, int32_t, const char *, const char *) = s->speech_line;
    int err;

    hash_name(mission, folder);
    file_of(root, folder, session, file);
    snprintf(path, sizeof(path), "%s/m/%s/%s.sex", root, folder, file);
    mission_close(g, s);
    if ((err = session_open(s, g, path)) != 0) {
        fprintf(stderr, "No such mission %s %s: cannot open %s (%d)\n", mission, session, path, err);
        session_close(s);
        return 0;
    }
    /* ICB 0x443180, ED 0x447f40. El Dorado's sequence of random numbers
     * starts from the clock with each mission. */
    if (g->fns == NULL || g->fn_names == NULL)
        game_identify(g, s);
    if (g->el_dorado && g->seed_from_clock)
        msvc_srand((uint32_t)time(NULL));
    s->vm.host.fns = g->fns;
    s->vm.host.fn_count = g->fn_count;
    s->trace = trace;
    s->trace_return = trace_return;
    s->speech_line = speech_line;
    memset(&g->micro, 0, sizeof(g->micro));
    /* El Dorado's tales between the missions end on black. */
    overlay_clear(&g->fade, &g->bars);
    snprintf(g->session_key, sizeof(g->session_key), "%s", session);
    g->player_globals_done = 0;
    g->bullets = g->clips = g->health_packs = 0;
    g->change_session = g->arrived = g->mission_over = 0;
    g->watch = g->watch_remora = 0;
    g->movie[0] = '\0';
    number(g, mission);
    return 1;
}

int mission_load(GameState *g, Session *s, const char *root, const char *mission, const char *session)
{
    if (!mission_open(g, s, root, mission, session))
        return 0;
    session_init_objects(s);
    return 1;
}

int32_t mission_player_state(const Session *s)
{
    int32_t v;

    if (s->player_id < 0) {
        fprintf(stderr, "no live player - must stop\n");
        return 0;
    }
    v = object_var_find(&s->obj[s->player_id], "state");
    return v < 0 ? 0 : object_var_get(&s->obj[s->player_id], v);
}

/* --- the game script -------------------------------------------------- */

int gamescript_open(GameScript *gs, const char *root)
{
    memset(gs, 0, sizeof(*gs));
    snprintf(gs->root, sizeof(gs->root), "%s", root);
    gs->text = game_global_item(root, "gamescript", NULL);
    return gs->text != NULL;
}

void gamescript_close(GameScript *gs)
{
    free(gs->text);
    memset(gs, 0, sizeof(*gs));
}

/* ICB 0x432d90, ED 0x43ba40: up to the next space or line's end, which is
 * passed. The original has no limit. */
static void word(GameScript *gs, char *out, size_t size)
{
    size_t n = 0;

    for (; gs->text[gs->at] && gs->text[gs->at] != '\r' && gs->text[gs->at] != ' '; gs->at++)
        if (n + 1 < size)
            out[n++] = gs->text[gs->at];
    out[n] = '\0';
    if (gs->text[gs->at])   /* the original passes the end of the text too */
        gs->at++;
}

/* ICB 0x432e20, ED 0x43bad0: past this line and the empty ones after. */
static void next_line(GameScript *gs)
{
    do {
        while (gs->text[gs->at] && gs->text[gs->at] != '\n')
            gs->at++;
        if (!gs->text[gs->at])
            break;
        gs->at++;
    } while (gs->text[gs->at] == '\r');
}

static char command(GameScript *gs, char a[3][64], int words)
{
    char c = gs->text[gs->at];
    int i;

    for (i = 0; i < 3; i++)
        a[i][0] = '\0';
    if (words && c) {
        gs->at++;
        if (gs->text[gs->at])
            gs->at++;
        for (i = 0; i < words; i++)
            word(gs, a[i], 64);
    }
    next_line(gs);
    return c;
}

/* How many words follow each command. */
static int words_of(char c)
{
    switch (c) {
    case 'B': case 'C':
        return 1;
    case 'G': case 'L': case 'M': case 'S':
        return 2;
    case 'T':
        return 3;
    }
    return 0;
}

static void show(MoviePlayer movie, void *user, const char *name, int fade, const char *credits, int from)
{
    if (movie != NULL)
        movie(user, name, fade, credits, from);
}

MissionNext gamescript_run(GameScript *gs, GameState *g, Session *s, MoviePlayer movie, void *user)
{
    char a[3][64];

    if (gs->text == NULL)
        return MISSION_END;
    for (;;) {
        char c = command(gs, a, words_of(gs->text[gs->at]));

        switch (c) {
        case '\0':   /* "thank you for playing In Cold Blood" */
            return MISSION_END;
        case 'B':    /* a bookmark: a saved game or the mission menu goes to it */
        case 'C':    /* the number of the disc */
        case 'D':    /* turns the debug text on; in neither script */
            break;
        case 'Z':    /* the menu gets its "extras" */
            options_complete(&g->options);
            break;
        case 'G':
            globals_set(&g->globals, hash_string(a[0]), atoi(a[1]));
            break;
        case 'L':    /* loads it, and runs its first cycle behind the movie that follows */
        case 'M':    /* loads and plays it; in neither script */
            snprintf(gs->mission, sizeof(gs->mission), "%s", a[0]);
            snprintf(gs->session, sizeof(gs->session), "%s", a[1]);
            if (!mission_load(g, s, gs->root, a[0], a[1]))
                return MISSION_ERROR;
            if (c == 'M')
                return MISSION_PLAY;
            session_frame(s);
            break;
        case 'P':
            return MISSION_PLAY;
        case 'R':    /* from the start again */
            gs->at = 0;
            game_load_globals(g, gs->root);
            break;
        case 'S':
            options_saw_movie(&g->options, g->el_dorado, a[0]);
            show(movie, user, a[0], atoi(a[1]), NULL, 0);
            break;
        case 'T':    /* the credits: a text over a movie from this frame on */
            show(movie, user, a[1], 0, a[0], atoi(a[2]));
            break;
        case 'X':
            return MISSION_TITLE;
        default:
            fprintf(stderr, "unknown game script command %c\n", c);
            break;
        }
    }
}

/* ICB 0x432790, ED 0x43b460. The script sets the globals as it runs on
 * from there; only "demo" is kept. */
int gamescript_bookmark(GameScript *gs, GameState *g, const char *name)
{
    char a[3][64];
    int32_t demo;

    if (gs->text == NULL)
        return 0;
    demo = globals_get(&g->globals, hash_string("demo"), "demo", 1);
    game_load_globals(g, gs->root);
    globals_set(&g->globals, hash_string("demo"), demo);
    for (gs->at = 0; gs->text[gs->at];)
        if (command(gs, a, words_of(gs->text[gs->at])) == 'B' && strcmp(a[0], name) == 0)
            return 1;
    gs->at = 0;
    return 0;
}

int gamescript_seek(GameScript *gs, GameState *g, const char *mission_key, const char *session_key)
{
    char a[3][64], key[HASH_NAME_LEN + 1];
    uint32_t found = 0;
    int pass;

    if (gs->text == NULL)
        return 0;
    /* First to find the line, then to set the globals up to it. */
    for (pass = 0; pass < 2; pass++) {
        int exact = 0;

        gs->at = 0;
        while (gs->text[gs->at]) {
            uint32_t line = gs->at;
            char c = command(gs, a, words_of(gs->text[gs->at]));

            if (pass && c == 'G')
                globals_set(&g->globals, hash_string(a[0]), atoi(a[1]));
            if (c != 'L' && c != 'M')
                continue;
            if (pass) {
                if (line != found)
                    continue;
                snprintf(gs->mission, sizeof(gs->mission), "%s", a[0]);
                snprintf(gs->session, sizeof(gs->session), "%s", a[1]);
                number(g, a[0]);
                while (c == 'L' && gs->text[gs->at] && command(gs, a, words_of(gs->text[gs->at])) != 'P')
                    ;
                return 1;
            }
            hash_name(a[0], key);
            if (!hash_name_same(key, mission_key) || exact)
                continue;
            hash_name(a[1], key);
            exact = hash_name_same(key, session_key);
            if (exact || !found)
                found = line;
        }
        if (!found)
            break;
    }
    gs->at = 0;
    return 0;
}

/* --- the end of a mission --------------------------------------------- */

/* ICB 0x445960 and 0x445820. The game script stays where it is. */
int mission_restart(GameScript *gs, GameState *g, Session *s)
{
    static const char *const kept[3] = { "demo", "missionelapsedtime", "mission9" };
    int32_t value[3];
    int i;

    if (gs->mission[0] == '\0') {
        fprintf(stderr, "Can't restart a deleted mission\n");
        return 0;
    }
    for (i = 0; i < 3; i++)
        value[i] = globals_get(&g->globals, hash_string(kept[i]), kept[i], 0);
    game_load_globals(g, gs->root);
    for (i = 0; i < 3; i++)
        globals_set(&g->globals, hash_string(kept[i]), value[i]);
    return mission_load(g, s, gs->root, gs->mission, gs->session);
}

/* ICB 0x447aa0: which line speaks of the death; not one heard already
 * while there are others (it tries ten times). */
static int death_line(GameState *g)
{
    int i, k;

    for (i = 0; i < 10; i++) {
        k = msvc_rand() % DEATH_LINES;
        if (!g->over.heard[k])
            break;
    }
    if (i == 10) {
        memset(g->over.heard, 0, sizeof(g->over.heard));
        k = msvc_rand() % DEATH_LINES;
    }
    g->over.heard[k] = 1;
    return k + 1;
}

void game_over_open(GameState *g, Session *s)
{
    uint32_t mission9 = hash_string("mission9");
    char line[32];
    int last = strcmp(g->mission_number, "10") == 0 ||
               (strcmp(g->mission_number, "08") == 0 && globals_get(&g->globals, mission9, "mission9", 1) != 0);

    g->over.up = 1;
    g->over.black = mission_player_state(s) == 2;
    /* The original starts on "Load Game". */
    g->over.item = GAME_OVER_RESTART;
    g->over.held = 1;
    snprintf(line, sizeof(line), "player_death%d", last ? 5 : death_line(g));
    sound_stop_all(&g->sound);
    sound_speak(s, hash_string(line));
}

int game_over_cycle(GameState *g)
{
    int up = g->controls[PCTRL_UP], down = g->controls[PCTRL_DOWN];
    int choose = g->controls[PCTRL_INTERACT] || g->controls[PCTRL_INVENTORY];

    sound_advance(&g->sound, FRAME_MS);
    if (!up && !down && !choose) {
        g->over.held = 0;
        return GAME_OVER_NOTHING;
    }
    if (g->over.held)
        return GAME_OVER_NOTHING;
    g->over.held = 1;
    if (choose)
        return g->over.item;
    g->over.item = (g->over.item + (down ? 1 : GAME_OVER_ITEMS - 1)) % GAME_OVER_ITEMS;
    return GAME_OVER_NOTHING;
}
