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
#include "../core/hash.h"
#include "../script/opnames.h"
#include "opcodes.h"

/* <game>/m/<mission>/<session>.sex -> <game>/g/g, item "globals". */
static int load_globals(GameState *g, const char *session_path)
{
    char root[1024], *p;
    const CluEntry *e;
    uint8_t *buf;
    FILE *f;
    Clu clu;
    int k;

    snprintf(root, sizeof(root), "%s", session_path);
    for (k = 0; k < 3 && (p = strrchr(root, '/')) != NULL; k++)
        *p = '\0';
    if (k < 3)
        return 1;
    strncat(root, "/g/g", sizeof(root) - strlen(root) - 1);
    if ((f = fopen(root, "rb")) == NULL)
        return 1;
    if (clu_read(&clu, f) != CLU_OK) {
        fclose(f);
        return 1;
    }
    e = clu_find(&clu, hash_string("globals"));
    if (e != NULL && (buf = malloc(e->size ? e->size : 1)) != NULL) {
        if (fseek(f, (long)e->offset, SEEK_SET) == 0 && fread(buf, 1, e->size, f) == e->size)
            globals_load(&g->globals, (const char *)buf, e->size);
        free(buf);
    }
    clu_free(&clu);
    fclose(f);
    return 0;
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
    snprintf(g->session_key, sizeof(g->session_key), "%s", name);
    micro_restore_vars(&g->micro, g->session_key, s);
    session_init_objects(s);
    micro_restore_coords(&g->micro, g->session_key, s);
    g->arrived = 0;   /* ICB 0x442fe0 */
    return 1;
}

int game_start_session(GameState *g, Session *s, ScriptFn *table, const char *path, int *real, int *no_globals)
{
    int err, n;

    memset(g, 0, sizeof(*g));
    icons_init(&g->icons);
    if ((err = session_open(s, g, path)) != 0)
        return err;
    {
        const char *base = strrchr(path, '/');

        /* The file's name is the hash; keep its 7 letters. */
        snprintf(g->session_key, sizeof(g->session_key), "%.7s", base ? base + 1 : path);
    }
    /* The scripts file's version tells the games apart. */
    if (s->scripts.header.version == 800750) {
        g->el_dorado = 1;
        g->fn_names = ed_opnames;
        g->fn_count = ED_OPCODE_COUNT;
    } else {
        g->fn_names = icb_opnames;
        g->fn_count = ICB_OPCODE_COUNT;
    }
    sound_init(&g->sound, s->root);
    n = opcodes_build(table, g->fn_names, g->fn_count);
    if (real)
        *real = n;
    g->fns = table;
    s->vm.host.fns = table;
    s->vm.host.fn_count = g->fn_count;
    n = load_globals(g, path);
    if (no_globals)
        *no_globals = n;
    return 0;
}
