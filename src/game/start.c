/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * start.c
 *
 * Opening a session ready to run. See start.h.
 */
#include "start.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/clu.h"
#include "../core/files.h"
#include "../core/hash.h"
#include "../script/opnames.h"
#include "opcodes.h"

char *game_global_item(const char *root, const char *name, uint32_t *size)
{
    char path[1024];
    const CluEntry *e;
    char *buf = NULL;
    FILE *f;
    Clu clu;

    snprintf(path, sizeof(path), "%s/g/g", root);
    if ((f = file_open(path)) == NULL)
        return NULL;
    if (clu_read(&clu, f) == CLU_OK) {
        e = clu_find(&clu, hash_string(name));
        if (e != NULL && (buf = malloc((size_t)e->size + 1)) != NULL) {
            if (fseek(f, (long)e->offset, SEEK_SET) == 0 && fread(buf, 1, e->size, f) == e->size) {
                buf[e->size] = '\0';
                if (size)
                    *size = e->size;
            } else {
                free(buf);
                buf = NULL;
            }
        }
        clu_free(&clu);
    }
    fclose(f);
    return buf;
}

int game_load_globals(GameState *g, const char *root)
{
    uint32_t size = 0;
    char *text = game_global_item(root, "globals", &size);

    if (text == NULL)
        return 0;
    globals_load(&g->globals, text, size);
    free(text);
    return 1;
}

int game_identify(GameState *g, const Session *s)
{
    /* The scripts file's version tells the games apart. */
    if (s->scripts.header.version == 800750) {
        g->el_dorado = 1;
        g->fn_names = ed_opnames;
        g->fn_count = ED_OPCODE_COUNT;
    } else {
        g->fn_names = icb_opnames;
        g->fn_count = ICB_OPCODE_COUNT;
    }
    g->fns = g->table;
    return opcodes_build(g->table, g->fn_names, g->fn_count);
}

int game_start(GameState *g, ScriptFn *table, const char *root)
{
    memset(g, 0, sizeof(*g));
    icons_init(&g->icons);
    g->table = table;
    sound_init(&g->sound);
    options_read(&g->options, &g->sound, root);
    if (!game_load_globals(g, root))
        return 0;
    /* Only El Dorado's scenes between missions count this. The first
     * session says it for certain, but the title screen comes before. */
    g->el_dorado = globals_find(&g->globals, hash_string("tale")) >= 0;
    return 1;
}

int game_change_session(GameState *g, Session *s)
{
    char path[1024], name[HASH_NAME_LEN + 1], *slash;
    SessionTrace trace;
    SessionTraceReturn trace_return;
    void (*speech_line)(struct Session *, int32_t, const char *, const char *);
    int err;

    if (!g->change_session)
        return 0;
    g->change_session = 0;
    snprintf(path, sizeof(path), "%s", s->dir);
    slash = strrchr(path, '/');
    if (slash == NULL)
        return -1;
    hash_name(g->next_session, name);
    snprintf(slash + 1, sizeof(path) - (size_t)(slash + 1 - path), "%s.sex", name);
    fprintf(stderr, "fn_change_session changing to [%s] (%s)\n", g->next_session, path);
    /* What the caller set up on the session, kept across. */
    /* El Dorado keeps nothing of the one it leaves (ED 0x448130). */
    if (!g->el_dorado)
        micro_save(&g->micro, g->session_key, s);   /* ICB 0x443730 */
    trace = s->trace;
    trace_return = s->trace_return;
    speech_line = s->speech_line;
    icon_menu_close(&g->menu);
    session_close(s);
    if ((err = session_open(s, g, path)) != 0) {
        fprintf(stderr, "%s: cannot open session (%d)\n", path, err);
        return -1;
    }
    s->vm.host.fns = g->fns;
    s->vm.host.fn_count = g->fn_count;
    s->trace = trace;
    s->trace_return = trace_return;
    s->speech_line = speech_line;
    snprintf(g->session_key, sizeof(g->session_key), "%s", g->next_session);
    if (!g->el_dorado)
        micro_restore_vars(&g->micro, g->session_key, s);
    session_init_objects(s);
    if (!g->el_dorado)
        micro_restore_coords(&g->micro, g->session_key, s, 0);
    g->arrived = 0;   /* ICB 0x442fe0 */
    return 1;
}

int game_start_session(GameState *g, Session *s, ScriptFn *table, const char *path, int *real, int *no_globals)
{
    int err, n;

    memset(g, 0, sizeof(*g));
    icons_init(&g->icons);
    g->table = table;
    if ((err = session_open(s, g, path)) != 0)
        return err;
    {
        const char *base = strrchr(path, '/');

        /* The file's name is the hash; keep its 7 letters. */
        snprintf(g->session_key, sizeof(g->session_key), "%.7s", base ? base + 1 : path);
    }
    sound_init(&g->sound);
    options_read(&g->options, &g->sound, s->root);
    n = game_identify(g, s);
    if (real)
        *real = n;
    s->vm.host.fns = table;
    s->vm.host.fn_count = g->fn_count;
    n = game_load_globals(g, s->root);
    if (no_globals)
        *no_globals = !n;
    return 0;
}
