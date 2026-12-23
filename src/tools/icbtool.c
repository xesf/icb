/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * icbtool.c
 *
 * Command-line tool for the game data of In Cold Blood and El Dorado.
 *
 *   icbtool hash <name>...            hash and folder name of each name
 *   icbtool list <cluster>            files in a CLU cluster
 *   icbtool extract <cluster> <dir>   write every file of a cluster to <dir>
 *   icbtool items <cluster> <file>    items of a linked data file in a cluster
 *   icbtool script <cluster> [hash]   disassemble the scripts of a session
 *   icbtool objects <session>         objects with their scripts and variables
 *   icbtool run <session> [frames] [-o]  run a session's objects headless, with a trace
 *   icbtool run <session> <frames> -a <door>  ... as if arriving through a door
 *                                       (-o: the state of each object at the end)
 *   icbtool play <session> <keys> [out.png | out.wav]  play it, and write
 *                                     the last picture or all the sound; keys is a list like
 *                                     wait:60,up:20,up+left:5,run:30 (names
 *                                     and cycles); prints where the player goes and
 *                                     what its scripts call. at=<nico>:1 puts
 *                                     the player at a prop's place first
 *   icbtool missions <game dir> [frames]  the game script from start to end, with so many
 *                                     frames of each mission (then it counts as done)
 *   icbtool globals <g cluster>       global variables declared in the `globals` file
 *   icbtool check <game dir>          parse every cluster under a game folder
 */
#include "../core/clu.h"
#include "../core/hash.h"
#include "../core/linked.h"
#include "../script/disasm.h"
#include "../script/opnames.h"
#include "../script/globals.h"
#include "../script/object.h"
#include "../game/mission.h"
#include "../game/motion.h"
#include "../game/opcodes.h"
#include "../game/debug.h"
#include "../game/session.h"
#include "../game/stage.h"
#include "../game/start.h"
#include "../gfx/backdrop.h"
#include "../gfx/props.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "walk.h"

#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#define make_dir(p) mkdir((p), 0777)
#endif

static int open_cluster(const char *path, Clu *clu, FILE **out, long *file_size)
{
    FILE *f = fopen(path, "rb");
    int err;

    if (f == NULL) {
        fprintf(stderr, "%s: %s\n", path, strerror(errno));
        return 0;
    }
    err = clu_read(clu, f);
    if (err != CLU_OK) {
        fprintf(stderr, "%s: %s\n", path, clu_error(err));
        fclose(f);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    *file_size = ftell(f);
    *out = f;
    return 1;
}

/* Files of a session cluster and of the global cluster that are linked data. */
static int is_linked(const char *name)
{
    static const char *const names[] = {
        "text", "objects", "scripts", "walkarea", "m_sfxlist", "s_sfxlist",
        "pxwgbarrierlist", "pxwgfeatures", "pxwgfloors", "pxwglineofsight",
        "pxwgpropanims", "pxwgrouting"
    };
    size_t i, n = strlen(name);

    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (strcmp(name, names[i]) == 0)
            return 1;
    return n > 5 && strcmp(name + n - 5, ".ttpc") == 0;
}

/* Reads one file of a cluster; NULL if it does not fit in the cluster. */
static uint8_t *load_entry(FILE *f, long file_size, const CluEntry *e)
{
    uint8_t *buf;

    if ((long)e->offset + (long)e->size > file_size || (buf = malloc(e->size ? e->size : 1)) == NULL)
        return NULL;
    fseek(f, (long)e->offset, SEEK_SET);
    if (fread(buf, 1, e->size, f) != e->size) {
        free(buf);
        return NULL;
    }
    return buf;
}

static int cmd_hash(int argc, char **argv)
{
    int i;

    for (i = 0; i < argc; i++) {
        char name[HASH_NAME_LEN + 1];
        uint32_t h = hash_name(argv[i], name);
        char *p;

        for (p = name; *p; p++)
            *p = (char)tolower((unsigned char)*p);
        printf("%08x  %s  %s\n", h, name, argv[i]);
    }
    return 0;
}

static int cmd_list(const char *path)
{
    Clu clu;
    FILE *f;
    long size;
    uint32_t i;

    if (!open_cluster(path, &clu, &f, &size))
        return 1;
    printf("# %s: \"%s\" schema %u, header %u bytes, %u files, cluster hash %08x\n",
           path, clu.name, clu.schema, clu.header_size, clu.count, clu.cluster_hash);
    for (i = 0; i < clu.count; i++) {
        const CluEntry *e = &clu.entries[i];
        printf("%08x  %10u  %10u  %s\n", e->hash, e->offset, e->size, e->name ? e->name : "");
    }
    clu_free(&clu);
    fclose(f);
    return 0;
}

static int cmd_items(const char *path, const char *file)
{
    Clu clu;
    FILE *f;
    long size;
    const CluEntry *e;
    uint8_t *buf;
    Linked l;
    uint32_t i;
    int err;

    if (!open_cluster(path, &clu, &f, &size))
        return 1;
    e = clu_find(&clu, hash_string(file));
    if (e == NULL || (buf = load_entry(f, size, e)) == NULL) {
        fprintf(stderr, "%s: no file %s\n", path, file);
        clu_free(&clu);
        fclose(f);
        return 1;
    }
    err = linked_parse(&l, buf, e->size);
    if (err != LINKED_OK) {
        fprintf(stderr, "%s: %s: %s\n", path, file, linked_error(err));
    } else {
        printf("# %s: \"%s\" version %u, type %08x, %u items, flags %02x\n",
               file, l.header.desc, l.header.version, l.header.type, l.count, l.flags);
        for (i = 0; i < l.count; i++) {
            uint32_t n;
            const uint8_t *item = linked_item(&l, i, &n);
            const char *name = linked_name(&l, i);
            int text = n > 0 && item[n - 1] == 0 && strlen((const char *)item) == n - 1;

            printf("%5u  %08x  %7u  %s%s%s\n", i, linked_hash(&l, i), n, name ? name : "",
                   text && name ? "  " : "", text ? (const char *)item : "");
        }
    }
    free(buf);
    clu_free(&clu);
    fclose(f);
    return err != LINKED_OK;
}

static int cmd_script(const char *path, const char *only)
{
    Clu clu;
    FILE *f;
    long size;
    const CluEntry *e;
    uint8_t *buf;
    Linked l;
    uint32_t i, want = only ? (uint32_t)strtoul(only, NULL, 16) : 0;
    unsigned problems = 0;
    const char *const *names = NULL;
    int count = 0;

    if (!open_cluster(path, &clu, &f, &size))
        return 1;
    e = clu_find(&clu, hash_string("scripts"));
    if (e == NULL || (buf = load_entry(f, size, e)) == NULL || linked_parse(&l, buf, e->size) != LINKED_OK) {
        fprintf(stderr, "%s: no readable scripts file\n", path);
        clu_free(&clu);
        fclose(f);
        return 1;
    }
    /* The scripts file's version tells the games apart. */
    if (l.header.version == 963730) {
        names = icb_opnames;
        count = ICB_OPCODE_COUNT;
    } else if (l.header.version == 800750) {
        names = ed_opnames;
        count = ED_OPCODE_COUNT;
    }
    for (i = 0; i < l.count; i++) {
        uint32_t n;
        const uint8_t *code = linked_item(&l, i, &n);

        if (only && linked_hash(&l, i) != want)
            continue;
        printf("script %08x, %u bytes\n", linked_hash(&l, i), n);
        problems += script_disasm(code, n, stdout, names, count, NULL);
    }
    free(buf);
    clu_free(&clu);
    fclose(f);
    return problems != 0;
}

static int cmd_globals(const char *path)
{
    static Globals g;
    Clu clu;
    FILE *f;
    long size;
    const CluEntry *e;
    uint8_t *buf;
    uint32_t i;
    int n;

    if (!open_cluster(path, &clu, &f, &size))
        return 1;
    e = clu_find(&clu, hash_string("globals"));
    if (e == NULL || (buf = load_entry(f, size, e)) == NULL) {
        fprintf(stderr, "%s: no globals file\n", path);
        clu_free(&clu);
        fclose(f);
        return 1;
    }
    globals_reset(&g);
    n = globals_load(&g, (const char *)buf, e->size);
    printf("# %d declarations, %u variables\n", n, g.count);
    for (i = 0; i < g.count; i++)
        printf("%08x  %d\n", g.vars[i].hash, g.vars[i].value);
    free(buf);
    clu_free(&clu);
    fclose(f);
    return 0;
}

/* Names for hashes, guessed from the identifiers in some data: the script
 * names an object files its scripts under appear as strings in scripts. */
typedef struct {
    uint32_t hash;
    char     name[64];
} NameGuess;

static NameGuess *guesses;
static size_t n_guesses;

static void guess_names(const uint8_t *data, uint32_t size)
{
    /* The three every object has, then names that most sessions use. */
    static const char *const fixed[] = {
        "InitScript", "LogicContext", "InteractContext", "logic", "interact", "trigger",
        "local_init", "converse", "dead", "shot", "give_state", "gun_shot", "lift_ascend",
        "lift_descend", "ko", "koed", "heard_gunshot", "idle", "player_present", "see_ko",
        "lost_player", "chi", "see_koed", "lock", "unlock", "set_to_unlocked", "toggle",
        "open", "close", "toggle_lock", "activate", "deactivate", "non_evil_interact",
        "mega_interact", "mega_interacts", "kill_frenzy", "mega_ascends", "mega_descends",
        "tulio_interact", "miguel_interact", "sidekick"
    };
    uint32_t i = 0;
    size_t k;

    for (k = 0; k < sizeof(fixed) / sizeof(fixed[0]); k++) {
        NameGuess *g = realloc(guesses, (n_guesses + 1) * sizeof(*g));

        if (g == NULL)
            return;
        guesses = g;
        guesses[n_guesses].hash = hash_string(fixed[k]);
        snprintf(guesses[n_guesses++].name, sizeof(guesses->name), "%s", fixed[k]);
    }
    while (i < size) {
        uint32_t j = i;
        char word[64];

        while (j < size && (isalnum(data[j]) || data[j] == '_') && j - i < sizeof(word) - 1)
            j++;
        if (j - i >= 2) {
            NameGuess *g = realloc(guesses, (n_guesses + 1) * sizeof(*g));

            if (g == NULL)
                return;
            guesses = g;
            memcpy(word, data + i, j - i);
            word[j - i] = '\0';
            guesses[n_guesses].hash = hash_string(word);
            memcpy(guesses[n_guesses++].name, word, j - i + 1);
        }
        i = j + 1;
    }
}

static const char *guessed_name(uint32_t hash)
{
    size_t k;

    for (k = 0; k < n_guesses; k++)
        if (guesses[k].hash == hash)
            return guesses[k].name;
    return "?";
}

static int cmd_objects(const char *path)
{
    Clu clu;
    FILE *f;
    long size;
    const CluEntry *eo, *es;
    uint8_t *ob = NULL, *sb = NULL;
    Linked lo;
    uint32_t i, k;
    int bad = 0;

    if (!open_cluster(path, &clu, &f, &size))
        return 1;
    eo = clu_find(&clu, hash_string("objects"));
    es = clu_find(&clu, hash_string("scripts"));
    if (eo == NULL || es == NULL || (ob = load_entry(f, size, eo)) == NULL ||
        (sb = load_entry(f, size, es)) == NULL || linked_parse(&lo, ob, eo->size) != LINKED_OK) {
        fprintf(stderr, "%s: no readable objects or scripts file\n", path);
        bad = 1;
        goto done;
    }
    guess_names(sb, es->size);
    for (i = 0; i < lo.count; i++) {
        uint32_t n;
        ScriptObject obj;

        obj.data = (uint8_t *)linked_item(&lo, i, &n);
        obj.size = n;
        printf("object %u: %s%s\n", i, object_name(&obj), object_check(&obj) ? "  (bad record)" : "");
        for (k = 0; k < object_script_count(&obj); k++)
            printf("  script %2u  %08x  %s\n", k, object_script_hash(&obj, k),
                   guessed_name(object_script_name_hash(&obj, k)));
        for (k = 0; k < object_var_count(&obj); k++) {
            const char *vn = object_var_name(&obj, k);

            if (object_var_type(&obj, k) == OBJ_VAR_STRING)
                printf("  var %2u  %-20s \"%s\"\n", k, vn ? vn : "?",
                       (const char *)obj.data + object_var_get(&obj, (int32_t)k));
            else
                printf("  var %2u  %-20s %d\n", k, vn ? vn : "?", object_var_get(&obj, (int32_t)k));
        }
    }
done:
    free(ob);
    free(sb);
    free(guesses);
    guesses = NULL;
    n_guesses = 0;
    clu_free(&clu);
    fclose(f);
    return bad;
}

static unsigned run_counts[ICB_OPCODE_COUNT];
static int run_quiet;

/* Prints a parameter as text when it points into the session's data. */
static void print_param(const Session *s, ScriptValue v)
{
    const uint8_t *p = (const uint8_t *)v;

    if ((p >= s->scripts_data && p < s->scripts_data + s->scripts_size) ||
        (p >= s->objects_data && p < s->objects_data + s->objects_size) ||
        p == (const uint8_t *)script_player_name)
        printf("\"%s\"", (const char *)p);
    else
        printf("%ld", (long)v);
}

static void run_trace(Session *s, int fn, int argc, const ScriptValue *params)
{
    int i;

    if (fn >= 0 && fn < ICB_OPCODE_COUNT)
        run_counts[fn]++;
    if (run_quiet)
        return;
    printf("%5u %-24s %s%s(", s->cycle, object_name(&s->obj[s->cur_id]),
           opcodes_is_reversed(s->game->fns[fn]) ? "" : "~", s->game->fn_names[fn]);
    for (i = 0; i < argc; i++) {
        if (i)
            printf(", ");
        print_param(s, params[i]);
    }
    printf(")");
}

/* A line of a conversation: who says it and its text. */
static void run_speech_line(Session *s, int32_t who, const char *line, const char *text)
{
    /* Inside the trace of fn_speak, which ends the line. */
    printf("%s%5u %-24s says [%s] \"", run_quiet ? "" : "\n", s->cycle, who >= 0 ? object_name(&s->obj[who]) : "?",
           line);
    for (; *text; text++)
        putchar((unsigned char)*text >= 32 && *text != 127 ? *text : '.');
    printf(run_quiet ? "\"\n" : "\"");
}

static void run_trace_return(Session *s, int fn, int rc, ScriptValue result, int has_result)
{
    (void)rc;
    if (run_quiet)
        return;
    if (has_result && opcodes_is_reversed(s->game->fns[fn]))
        printf(" = %ld", (long)result);
    printf("\n");
}

static int cmd_run(const char *path, unsigned cycles, int list_objects, const char *arrive)
{
    static GameState game;
    static Session s;
    static ScriptFn table[ICB_OPCODE_COUNT];
    unsigned i, held = 0, over = 0;
    int err, real, fn, no_globals;

    err = game_start_session(&game, &s, table, path, &real, &no_globals);
    if (err) {
        fprintf(stderr, "%s: cannot open session (%d)\n", path, err);
        return 1;
    }
    if (no_globals)
        fprintf(stderr, "%s: no globals file found, globals start empty\n", path);
    s.trace = run_trace;
    s.trace_return = run_trace_return;
    s.speech_line = run_speech_line;
    printf("# %s: %u objects, %u scripts, %u globals, %d of %d opcode functions reversed (~ = not yet)\n",
           path, s.count, s.scripts.count, game.globals.count, real, game.fn_count);
    printf("# init\n");
    if (arrive != NULL) {
        /* As if changed to from another session, through that door. */
        snprintf(game.arrival, sizeof(game.arrival), "%s", arrive);
        game.arrived = 1;
    }
    session_init_objects(&s);
    game.arrived = 0;
    for (i = 0; i < cycles; i++) {
        unsigned changes = s.cameras.changes;

        printf("# frame %u (cycle %u)\n", i, s.cycle);
        session_frame(&s);
        game.movie[0] = '\0';   /* shown */
        if (game.mission_over && !over++)   /* the trace goes on: a session started on its own can end at once */
            printf("# the mission is over (the player's state: %d)\n", (int)mission_player_state(&s));
        if (game.change_session) {
            int r = game_change_session(&game, &s);

            if (r < 0)
                return 1;
            printf("# changed session to %s (%s)\n", game.next_session, s.dir);
            changes = s.cameras.changes - 1;
        }
        if (s.cameras.changes != changes) {
            const CameraSet *c = &s.cameras.set;

            printf("# camera %s (%s)\n", s.cameras.shown_name ? s.cameras.shown_name : "?",
                   s.cameras.shown_path ? s.cameras.shown_path : "?");
            if (!c->loaded)
                printf("# camera file %s not loaded\n", c->path);
            else
                printf("# camera file: focal %u, facing %d, %u props, weather %d (%d)\n", c->focal, c->facing,
                       c->prop_count, c->weather.type, c->weather.count);
        }
    }
    for (i = 0; i < s.count; i++)
        held += s.logic[i].status == OBJ_STATUS_HELD;
    printf("# after %u frames (%u logic cycles): %u of %u objects held\n", cycles, s.cycle, held, s.count);
    {
        unsigned modes[8] = { 0 }, asleep = 0, shown = 0;

        for (i = 0; i < s.count; i++) {
            if (s.logic[i].status == OBJ_STATUS_HELD)
                continue;
            modes[s.logic[i].mode < 8 ? s.logic[i].mode : 7]++;
            asleep += s.logic[i].asleep;
            shown += s.prop_state[i] != 0;
        }
        printf("# running objects by logic mode: script %u, frozen %u, animator %u, button door %u, auto door %u;"
               " %u asleep; %u props not on frame 0\n",
               modes[0], modes[1], modes[5], modes[6], modes[7], asleep, shown);
    }
    if (list_objects)
        for (i = 0; i < s.count; i++) {
            const ObjectLogic *L = &s.logic[i];
            int k;

            printf("# object %3u %-28s status %u mode %u level %u floor %d state %u", i,
                   object_name(&s.obj[i]), L->status, L->mode, L->level, L->floor, s.prop_state[i]);
            if (L->mode >= 5 && L->mode <= 7) {
                printf(" area");
                for (k = 0; k < 12; k++)
                    printf(" %d", L->area[k]);
            }
            if (L->mega)
                {
                printf(" at %.0f %.0f %.0f pan %.3f", L->mega->x, L->mega->y, L->mega->z, L->pan);
                if (L->anim >= 0 && L->anim < anim_slots(game.el_dorado)->count)
                    printf(" anim %s frame %u", anim_name(game.el_dorado, L->anim), L->anim_step);
                printf(" barriers %u+%u camera %d%s", L->mega->route.count, L->mega->route.anim_count,
                       cameras_of_floor(&s.cameras, L->floor), cameras_object_in_view(&s, i) ? " in view" : "");
                if (s.cameras.set.loaded) {
                    float pos[3] = { L->mega->x, L->mega->y, L->mega->z }, film[3];
                    int on = camera_world_to_film(&s.cameras.set, pos, film);

                    printf(", film %.0f %.0f depth %.0f%s", film[0], film[1], film[2], on ? " on screen" : "");
                }
            }
            printf("\n");
        }
    if (list_objects) {
        printf("# player %d, %u cameras, camera in view %d, %u walkareas%s\n", s.player_id, s.cameras.count,
               s.cameras.current, s.cameras.walkarea_count, s.cameras.in_walkarea ? " (in one)" : "");
        if (s.player_id >= 0)
            printf("# player floor %d (camera %d), %s\n", s.logic[s.player_id].floor,
                   cameras_of_floor(&s.cameras, s.logic[s.player_id].floor),
                   s.logic[s.player_id].mega ? "a character" : "not a character");
        if (s.player_id >= 0) {
            const Player *p = &s.player;
            unsigned k;

            printf("# player state %d, target %s%s, last floor %d, %u crumbs\n", p->state,
                   p->has_target ? object_name(&s.obj[p->target]) : "none", p->target_body ? " (a body)" : "",
                   p->last_floor, p->crumb_count);
            for (k = 0; k < s.mega_list_count && k < 24; k++)
                if (p->feet[k])
                    printf("# %s hears the player's feet\n", object_name(&s.obj[s.mega_list[k]]));
        }
    }
    if (list_objects)
        for (i = 0; i < s.count && i < SIGHT_OBJECT_MAX; i++) {
            unsigned j;

            for (j = 0; j < s.count && j < SIGHT_OBJECT_MAX; j++)
                if (sight_bit(s.sight.watches_bits, i, j))
                    printf("# %s watches %s%s\n", object_name(&s.obj[i]), object_name(&s.obj[j]),
                           sight_bit(s.sight.sees, i, j) ? " and sees it" : "");
        }
    for (i = 0; i < game.hearing.count; i++) {
        const Hearer *r = &game.hearing.hearer[i];
        unsigned k, n = 0;

        for (k = 0; k < HEARING_LISTEN_MAX; k++)
            n += r->listen[k] != 0;
        if (r->id >= 0 && (uint32_t)r->id < s.count)
            printf("# %s listens for %u sounds, threshold %u%s%s\n", object_name(&s.obj[r->id]), n, r->threshold,
                   r->suspended ? ", suspended" : "", r->has_heard ? ", has heard one" : "");
    }
    for (i = 0; i < HEARING_RECENT; i++)
        if (game.hearing.recent[i].name)
            printf("# sound %08x made at %d %d, %u cycles ago\n", game.hearing.recent[i].name,
                   game.hearing.recent[i].x, game.hearing.recent[i].z, game.hearing.recent[i].age);
    printf("# calls per opcode function:\n");
    for (fn = 0; fn < game.fn_count; fn++)
        if (run_counts[fn])
            printf("#  %6u  %s%s\n", run_counts[fn], opcodes_is_reversed(table[fn]) ? "" : "~", game.fn_names[fn]);
    session_close(&s);
    return 0;
}

static int cmd_extract(const char *path, const char *dir)
{
    Clu clu;
    FILE *f;
    long size;
    uint32_t i;
    int bad = 0;

    if (!open_cluster(path, &clu, &f, &size))
        return 1;
    make_dir(dir);
    for (i = 0; i < clu.count; i++) {
        const CluEntry *e = &clu.entries[i];
        char out[1024];
        uint8_t *buf;
        FILE *o;

        if ((long)e->offset + (long)e->size > size || (buf = malloc(e->size ? e->size : 1)) == NULL) {
            fprintf(stderr, "%s: entry %u out of range\n", path, i);
            bad = 1;
            continue;
        }
        if (e->name && e->name[0] && !strpbrk(e->name, "/\\:"))
            snprintf(out, sizeof(out), "%s/%s", dir, e->name);
        else
            snprintf(out, sizeof(out), "%s/%08x", dir, e->hash);
        fseek(f, (long)e->offset, SEEK_SET);
        if (fread(buf, 1, e->size, f) != e->size || (o = fopen(out, "wb")) == NULL) {
            fprintf(stderr, "%s: cannot write entry %u\n", out, i);
            free(buf);
            bad = 1;
            continue;
        }
        fwrite(buf, 1, e->size, o);
        fclose(o);
        free(buf);
    }
    clu_free(&clu);
    fclose(f);
    return bad;
}

static int linked_files;
static ScriptStats script_stats;
static unsigned script_count;
static unsigned object_files;

/* A linked data file: table in bounds, sorted, names hashing to their
 * entries, and every item found again through the engine's lookup. */
static void check_linked(const char *path, FILE *f, long size, const CluEntry *e, int *problems)
{
    uint8_t *buf = load_entry(f, size, e);
    Linked l;
    uint32_t i;
    int err;

    if (buf == NULL)
        return;
    linked_files++;
    err = linked_parse(&l, buf, e->size);
    if (err != LINKED_OK) {
        printf("%s: %s: %s\n", path, e->name, linked_error(err));
        (*problems)++;
    }
    for (i = 0; err == LINKED_OK && i < l.count; i++) {
        const char *name = linked_name(&l, i);
        int32_t k = linked_find_hash(&l, linked_hash(&l, i));

        if (k < 0 || linked_hash(&l, (uint32_t)k) != linked_hash(&l, i)) {
            printf("%s: %s: item %u not found by its hash\n", path, e->name, i);
            (*problems)++;
        }
        if (strcmp(e->name, "objects") == 0) {
            uint32_t n;
            ScriptObject obj;

            obj.data = (uint8_t *)linked_item(&l, i, &n);
            obj.size = n;
            object_files++;
            if (object_check(&obj) != 0 || object_script_count(&obj) < 3 ||
                object_script_name_hash(&obj, OBJ_SCRIPT_INIT) != hash_string("InitScript") ||
                object_script_name_hash(&obj, OBJ_SCRIPT_LOGIC_CONTEXT) != hash_string("LogicContext") ||
                object_script_name_hash(&obj, OBJ_SCRIPT_INTERACT_CONTEXT) != hash_string("InteractContext")) {
                printf("%s: objects: object %u is not a sound record\n", path, i);
                (*problems)++;
            }
        }
        if (strcmp(e->name, "scripts") == 0) {
            uint32_t n;
            const uint8_t *code = linked_item(&l, i, &n);

            script_count++;
            if (script_disasm(code, n, NULL, NULL, 0, &script_stats) != 0) {
                printf("%s: scripts: script %u (%08x) does not decode\n", path, i, linked_hash(&l, i));
                (*problems)++;
            }
        }
        if (name && hash_string(name) != linked_hash(&l, i)) {
            printf("%s: %s: item %u \"%s\" does not hash to %08x\n", path, e->name, i, name,
                   linked_hash(&l, i));
            (*problems)++;
        }
    }
    free(buf);
}

/* Checks one file that may be a cluster: header, entry bounds, overlaps, hashes. */
static void check_file(const char *path, int *clusters, int *problems)
{
    FILE *f = fopen(path, "rb");
    char magic[4];
    Clu clu;
    long size;
    uint32_t i, j;
    int err;

    if (f == NULL)
        return;
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "CLU", 4) != 0) {
        fclose(f);
        return;
    }
    rewind(f);
    (*clusters)++;
    err = clu_read(&clu, f);
    if (err != CLU_OK) {
        printf("%s: %s\n", path, clu_error(err));
        (*problems)++;
        fclose(f);
        return;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    for (i = 0; i < clu.count; i++) {
        const CluEntry *e = &clu.entries[i];

        if (e->offset < clu.header_size || (long)e->offset + (long)e->size > size) {
            printf("%s: entry %u (%08x) outside the file\n", path, i, e->hash);
            (*problems)++;
        }
        if (e->name && e->name[0] && hash_string(e->name) != e->hash) {
            printf("%s: entry %u name \"%s\" hashes to %08x, table has %08x\n",
                   path, i, e->name, hash_string(e->name), e->hash);
            (*problems)++;
        }
        for (j = 0; j < i; j++)
            if (clu.entries[j].hash == e->hash) {
                printf("%s: entries %u and %u share hash %08x\n", path, j, i, e->hash);
                (*problems)++;
            }
        if (e->name && e->size > 0 && is_linked(e->name))
            check_linked(path, f, size, e, problems);
    }
    clu_free(&clu);
    fclose(f);
}

static void check_dir(const char *dir, int *clusters, int *problems)
{
    DIR *d = opendir(dir);
    struct dirent *de;

    if (d == NULL)
        return;
    while ((de = readdir(d)) != NULL) {
        char path[1024];
        struct stat st;

        if (de->d_name[0] == '.')
            continue;
        snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
        if (stat(path, &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode))
            check_dir(path, clusters, problems);
        else if (S_ISREG(st.st_mode))
            check_file(path, clusters, problems);
    }
    closedir(d);
}

static int cmd_check(const char *dir)
{
    int clusters = 0, problems = 0;

    check_dir(dir, &clusters, &problems);
    printf("%d clusters, %d linked data files, %u objects, %u scripts (%u tokens, %u calls, highest fn %u), "
           "%d problems\n", clusters, linked_files, object_files, script_count, script_stats.tokens,
           script_stats.calls, script_stats.max_fn, problems);
    return problems != 0 || clusters == 0;
}

/* A PNG without compression (stored deflate blocks), for looking at
 * pictures. */
static uint32_t png_crc(uint32_t crc, const uint8_t *p, size_t n)
{
    size_t i;
    int k;

    for (i = 0; i < n; i++) {
        crc ^= p[i];
        for (k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
    }
    return crc;
}

static void png_chunk(FILE *f, const char *type, const uint8_t *data, uint32_t n)
{
    uint8_t b[4] = { (uint8_t)(n >> 24), (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n };
    uint32_t crc;

    fwrite(b, 1, 4, f);
    fwrite(type, 1, 4, f);
    if (n)
        fwrite(data, 1, n, f);
    crc = png_crc(0xffffffffu, (const uint8_t *)type, 4);
    crc = ~png_crc(crc, data, n);
    b[0] = (uint8_t)(crc >> 24);
    b[1] = (uint8_t)(crc >> 16);
    b[2] = (uint8_t)(crc >> 8);
    b[3] = (uint8_t)crc;
    fwrite(b, 1, 4, f);
}

static int write_png(const char *path, const uint32_t *px, int w, int h)
{
    size_t raw_n = (size_t)h * (size_t)(1 + 3 * w), blocks = (raw_n + 65534) / 65535, i, at = 0;
    uint8_t *raw = malloc(raw_n), *z = malloc(2 + raw_n + 5 * blocks + 4), hdr[13];
    uint32_t a = 1, b = 0;
    size_t zn = 0;
    FILE *f;
    int x, y;

    if (raw == NULL || z == NULL) {
        free(raw);
        free(z);
        return 1;
    }
    for (y = 0; y < h; y++) {
        raw[at++] = 0;
        for (x = 0; x < w; x++) {
            uint32_t c = px[y * w + x];

            raw[at++] = (uint8_t)(c >> 16);
            raw[at++] = (uint8_t)(c >> 8);
            raw[at++] = (uint8_t)c;
        }
    }
    z[zn++] = 0x78;
    z[zn++] = 0x01;
    for (i = 0; i < raw_n; i += 65535) {
        size_t n = raw_n - i < 65535 ? raw_n - i : 65535;

        z[zn++] = i + n == raw_n;
        z[zn++] = (uint8_t)n;
        z[zn++] = (uint8_t)(n >> 8);
        z[zn++] = (uint8_t)~n;
        z[zn++] = (uint8_t)(~n >> 8);
        memcpy(z + zn, raw + i, n);
        zn += n;
    }
    for (i = 0; i < raw_n; i++) {
        a = (a + raw[i]) % 65521;
        b = (b + a) % 65521;
    }
    a |= b << 16;
    z[zn++] = (uint8_t)(a >> 24);
    z[zn++] = (uint8_t)(a >> 16);
    z[zn++] = (uint8_t)(a >> 8);
    z[zn++] = (uint8_t)a;
    if ((f = fopen(path, "wb")) == NULL) {
        free(raw);
        free(z);
        return 1;
    }
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    hdr[0] = 0; hdr[1] = 0; hdr[2] = (uint8_t)(w >> 8); hdr[3] = (uint8_t)w;
    hdr[4] = 0; hdr[5] = 0; hdr[6] = (uint8_t)(h >> 8); hdr[7] = (uint8_t)h;
    hdr[8] = 8; hdr[9] = 2; hdr[10] = 0; hdr[11] = 0; hdr[12] = 0;
    png_chunk(f, "IHDR", hdr, 13);
    png_chunk(f, "IDAT", z, (uint32_t)zn);
    png_chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(raw);
    free(z);
    return 0;
}

/* Decodes a camera file's background to a PNG. */
static int cmd_backdrop(const char *cam, const char *out)
{
    static uint32_t px[BACKDROP_W * BACKDROP_H];
    CameraSet c;
    int ok;

    memset(&c, 0, sizeof(c));
    if (!camera_set_read(&c, cam) || c.picture == NULL) {
        fprintf(stderr, "%s: no camera picture\n", cam);
        camera_set_free(&c);
        return 1;
    }
    ok = backdrop_decode(c.picture, c.picture_size, px);
    camera_set_free(&c);
    if (!ok)
        fprintf(stderr, "%s: picture ends early\n", cam);
    return write_png(out, px, BACKDROP_W, BACKDROP_H) || !ok;
}

/* Runs a session for some logic cycles and writes what the camera shows:
 * its background and its props in their states. */
static int cmd_scene(const char *path, unsigned cycles, const char *out)
{
    static GameState game;
    static Session s;
    static ScriptFn table[ICB_OPCODE_COUNT];
    static uint32_t px[BACKDROP_W * BACKDROP_H];
    static Hud hud;
    unsigned i;
    int err, n;

    err = game_start_session(&game, &s, table, path, NULL, NULL);
    if (err) {
        fprintf(stderr, "%s: cannot open session (%d)\n", path, err);
        return 1;
    }
    hud_open(&hud, s.root);
    game.hud = &hud;
    session_init_objects(&s);
    for (i = 0; i < cycles; i++) {
        session_frame(&s);
        game.movie[0] = '\0';
        if (game_change_session(&game, &s) < 0)
            return 1;
    }
    memset(px, 0, sizeof(px));
    if (s.cameras.set.loaded && s.cameras.set.picture != NULL) {
        backdrop_decode(s.cameras.set.picture, s.cameras.set.picture_size, px);
        stage_draw_props(&s, &s.cameras.set, px);
        sparkles_draw(&hud, &s, px);
        n = stage_draw_actors(&s, px);
        printf("%s: %d characters\n", s.cameras.set.path, n);
        stage_shake(&s, px);
        hud_draw(&hud, &s, px);
    } else {
        fprintf(stderr, "%s: no camera after %u cycles\n", path, cycles);
    }
    hud_close(&hud);
    session_close(&s);
    return write_png(out, px, BACKDROP_W, BACKDROP_H);
}

/* Sets the controls from "up+left"; 0 for a name that is none. */
static int hold_keys(GameState *g, const char *names)
{
    static const char *const name[PCTRL_COUNT] = { "up",       "down", "left",   "right",     "sidestep", "run", "crouch",
                                                   "interact", "arm",  "attack", "inventory", "remora" };
    char buf[128], *k;
    int i;

    memset(g->controls, 0, sizeof(g->controls));
    snprintf(buf, sizeof(buf), "%s", names);
    for (k = strtok(buf, "+"); k != NULL; k = strtok(NULL, "+")) {
        if (strcmp(k, "wait") == 0)
            continue;
        for (i = 0; i < PCTRL_COUNT && strcmp(k, name[i]) != 0; i++)
            ;
        if (i == PCTRL_COUNT)
            return 0;
        g->controls[i] = 1;
    }
    return 1;
}

/* The player's script calls, but not the one that runs every cycle. */
static void play_trace(Session *s, int fn, int argc, const ScriptValue *params)
{
    if ((int32_t)s->cur_id == s->player_id && strcmp(s->game->fn_names[fn], "fn_player") != 0) {
        run_trace(s, fn, argc, params);
        putchar('\n');
    }
}

/* Puts the player at a nico, facing as it does. */
static int put_player(Session *s, const char *name)
{
    ObjectLogic *L = &s->logic[s->player_id];
    Nico n;

    if (s->player_id < 0 || L->mega == NULL || !nico_find(&s->features, name, &n))
        return 0;
    L->mega->x = n.x;
    L->mega->y = n.floor_y;
    L->mega->z = n.z;
    L->pan = n.pan;
    L->floor = floors_find(&s->floors, n.x, n.z, n.floor_y, 0);
    motion_prepare_barriers(s, (uint32_t)s->player_id, 1);
    return 1;
}

/* --- a session's sound, written to a file ---------------------------- */

#define SOUND_RATE   44100
#define SOUND_FRAMES (SOUND_RATE * FRAME_MS / 1000)

/* 16 bit stereo; the sizes are filled in when it is closed. */
static void wav_header(FILE *f, uint32_t bytes)
{
    static const uint8_t head[24] = { 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0,
                                      0x44, 0xAC, 0, 0, 0x10, 0xB1, 2, 0 };
    static const uint8_t align[4] = { 4, 0, 16, 0 };
    uint32_t n[2];
    int i, k;

    n[0] = bytes + 36;
    n[1] = bytes;
    for (k = 0; k < 2; k++) {
        fputs(k ? "data" : "RIFF", f);
        for (i = 0; i < 4; i++)
            fputc((int)(n[k] >> (8 * i) & 0xFF), f);
        if (k == 0) {
            fwrite(head, 1, sizeof(head), f);
            fwrite(align, 1, sizeof(align), f);
        }
    }
}

static void wav_frame(FILE *f, Mixer *m)
{
    static float out[2 * SOUND_FRAMES];
    int i;

    mixer_render(m, out, SOUND_FRAMES, SOUND_RATE);
    for (i = 0; i < 2 * SOUND_FRAMES; i++) {
        int v = (int)(out[i] * 32767.0f);

        fputc(v & 0xFF, f);
        fputc(v >> 8 & 0xFF, f);
    }
}

static int cmd_play(const char *path, const char *keys, const char *out)
{
    static GameState game;
    static Session s;
    static ScriptFn table[ICB_OPCODE_COUNT];
    static Hud hud;
    static uint32_t px[BACKDROP_W * BACKDROP_H];
    unsigned cycle = 0, changes = 0;
    int32_t state = -1, anim = -1;
    const char *p = keys;
    static Mixer mixer;
    FILE *wav = NULL;

    if (game_start_session(&game, &s, table, path, NULL, NULL)) {
        fprintf(stderr, "%s: cannot open session\n", path);
        return 1;
    }
    s.trace = play_trace;
    if (out != NULL && strlen(out) > 4 && strcmp(out + strlen(out) - 4, ".wav") == 0) {
        if ((wav = fopen(out, "wb")) == NULL) {
            fprintf(stderr, "cannot write %s\n", out);
            session_close(&s);
            return 1;
        }
        wav_header(wav, 0);
        game.sound.mixer = &mixer;
        out = NULL;
    }
    hud_open(&hud, s.root);
    game.hud = &hud;
    session_init_objects(&s);
    while (*p) {
        char names[128];
        unsigned n = 1;
        int used = 0;

        if (sscanf(p, "%127[^:,]:%u%n", names, &n, &used) < 2 ||
            (strncmp(names, "at=", 3) == 0 ? !put_player(&s, names + 3) : !hold_keys(&game, names))) {
            fprintf(stderr, "cannot read keys at: %s\n", p);
            hud_close(&hud);
    session_close(&s);
            return 2;
        }
        p += used;
        if (*p == ',')
            p++;
        printf("# %u: %s for %u\n", cycle, names, n);
        for (; n > 0; n--, cycle++) {
            const ObjectLogic *L;

            session_frame(&s);
            if (wav)
                wav_frame(wav, &mixer);
            if (game.movie[0])
                printf("# %u: movie %s\n", cycle, game.movie);
            game.movie[0] = '\0';
            if (game.mission_over) {
                printf("# %u: the mission is over (the player's state: %d)\n", cycle, (int)mission_player_state(&s));
                game.mission_over = 0;
            }
            if (game.change_session)
                printf("# %u: changed session to %s\n", cycle, game.next_session);
            if (game_change_session(&game, &s) < 0)
                return 1;
            if (s.cameras.changes != changes) {
                changes = s.cameras.changes;
                printf("# %u: camera %s\n", cycle, s.cameras.set.loaded ? s.cameras.set.path : "none");
            }
            if (s.player_id < 0 || s.logic[s.player_id].mega == NULL)
                continue;
            L = &s.logic[s.player_id];
            if (s.player.state != state || L->anim != anim || n == 1) {
                printf("%5u state %2d %-34s frame %2u at %.1f %.1f %.1f pan %.3f floor %d target %s\n", cycle,
                       s.player.state, anim_name(game.el_dorado, L->anim), L->anim_step, L->mega->x, L->mega->y,
                       L->mega->z, L->pan, L->floor,
                       s.player.has_target ? object_name(&s.obj[s.player.target]) : "-");
                state = s.player.state;
                anim = L->anim;
            }
        }
    }
    if (out != NULL && s.cameras.set.loaded && s.cameras.set.picture != NULL) {
        memset(px, 0, sizeof(px));
        backdrop_decode(s.cameras.set.picture, s.cameras.set.picture_size, px);
        stage_draw_props(&s, &s.cameras.set, px);
        sparkles_draw(&hud, &s, px);
        stage_draw_actors(&s, px);
        hud_draw(&hud, &s, px);
        write_png(out, px, BACKDROP_W, BACKDROP_H);
    }
    if (wav) {
        long bytes = ftell(wav) - 44;

        rewind(wav);
        wav_header(wav, (uint32_t)bytes);
        fclose(wav);
    }
    hud_close(&hud);
    session_close(&s);
    mixer_close(&mixer);
    return 0;
}

static void tell_movie(void *user, const char *name, int fade, const char *credits, int from)
{
    (void)user;
    printf("movie %s%s%s\n", name, fade ? " (after a fade)" : "", credits ? " with the credits" : "");
    (void)from;
}

/* The game script, with some frames of each session it plays. */
static int cmd_missions(const char *root, unsigned frames)
{
    static GameState game;
    static Session s;
    static ScriptFn table[ICB_OPCODE_COUNT];
    GameScript gs;
    int titles = 0, bad = 0;

    if (!game_start(&game, table, root) || !gamescript_open(&gs, root)) {
        fprintf(stderr, "%s: no globals or no game script\n", root);
        return 1;
    }
    for (;;) {
        MissionNext n = gamescript_run(&gs, &game, &s, tell_movie, NULL);
        unsigned i;

        if (n == MISSION_TITLE) {
            printf("title screen\n");
            if (titles++)
                break;
            continue;
        }
        if (n != MISSION_PLAY) {
            bad = n == MISSION_ERROR;
            break;
        }
        printf("play %s %s: %u objects, player %s\n", gs.mission, gs.session, s.count,
               s.player_id < 0 ? "none" : object_name(&s.obj[s.player_id]));
        for (i = 0; i < frames && !game.mission_over; i++) {
            session_frame(&s);
            if (game.movie[0])
                tell_movie(NULL, game.movie, game.movie_fades, NULL, 0);
            game.movie[0] = '\0';
            if (!game.mission_over && game_change_session(&game, &s) < 0)
                return 1;
        }
        if (game.mission_over)
            printf("over after %u frames, the player's state: %d\n", i, (int)mission_player_state(&s));
        mission_close(&game, &s);
    }
    gamescript_close(&gs);
    if (s.game)
        session_close(&s);
    return bad;
}

/* What the camera shows now, for walk.c. */
static int walk_picture(Session *s, Hud *hud, const char *out)
{
    static uint32_t px[BACKDROP_W * BACKDROP_H];

    if (!s->cameras.set.loaded || s->cameras.set.picture == NULL)
        return 0;
    memset(px, 0, sizeof(px));
    backdrop_decode(s->cameras.set.picture, s->cameras.set.picture_size, px);
    stage_draw_props(s, &s->cameras.set, px);
    sparkles_draw(hud, s, px);
    stage_draw_actors(s, px);
    hud_draw(hud, s, px);
    debug_draw(s, px, s->game->debug_views);
    return write_png(out, px, BACKDROP_W, BACKDROP_H) == 0;
}

static int usage(void)
{
    fputs("usage: icbtool hash <name>...\n"
          "       icbtool list <cluster>\n"
          "       icbtool extract <cluster> <dir>\n"
          "       icbtool items <cluster> <file>\n"
          "       icbtool script <cluster> [hash]\n"
          "       icbtool objects <session>\n"
          "       icbtool run <session> [frames] [-o]\n"
          "       icbtool run <session> <frames> -a <door>\n"
          "       icbtool missions <game dir> [frames]\n"
          "       icbtool globals <g cluster>\n"
          "       icbtool check <game dir>\n"
          "       icbtool backdrop <camera file> <out.png>\n"
          "       icbtool scene <session> <cycles> <out.png>\n"
          "       icbtool play <session> <keys> [out.png | out.wav]\n"
          "       icbtool walk <game dir> <mission> <steps>\n", stderr);
    return 2;
}

int main(int argc, char **argv)
{
    if (argc >= 3 && strcmp(argv[1], "hash") == 0)
        return cmd_hash(argc - 2, argv + 2);
    if (argc == 3 && strcmp(argv[1], "list") == 0)
        return cmd_list(argv[2]);
    if (argc == 4 && strcmp(argv[1], "extract") == 0)
        return cmd_extract(argv[2], argv[3]);
    if (argc == 4 && strcmp(argv[1], "items") == 0)
        return cmd_items(argv[2], argv[3]);
    if ((argc == 3 || argc == 4) && strcmp(argv[1], "script") == 0)
        return cmd_script(argv[2], argc == 4 ? argv[3] : NULL);
    if (argc == 3 && strcmp(argv[1], "objects") == 0)
        return cmd_objects(argv[2]);
    if (argc >= 3 && argc <= 5 && strcmp(argv[1], "run") == 0) {
        int list = argc >= 4 && strcmp(argv[argc - 1], "-o") == 0;
        int has_cycles = argc - list >= 4;

        return cmd_run(argv[2], has_cycles ? (unsigned)strtoul(argv[3], NULL, 10) : 10, list, NULL);
    }
    if (argc == 6 && strcmp(argv[1], "run") == 0 && strcmp(argv[4], "-a") == 0)
        return cmd_run(argv[2], (unsigned)strtoul(argv[3], NULL, 10), 0, argv[5]);
    if ((argc == 3 || argc == 4) && strcmp(argv[1], "missions") == 0)
        return cmd_missions(argv[2], argc == 4 ? (unsigned)strtoul(argv[3], NULL, 10) : 100);
    if (argc == 3 && strcmp(argv[1], "globals") == 0)
        return cmd_globals(argv[2]);
    if (argc == 4 && strcmp(argv[1], "backdrop") == 0)
        return cmd_backdrop(argv[2], argv[3]);
    if (argc == 5 && strcmp(argv[1], "scene") == 0)
        return cmd_scene(argv[2], (unsigned)strtoul(argv[3], NULL, 10), argv[4]);
    if ((argc == 4 || argc == 5) && strcmp(argv[1], "play") == 0)
        return cmd_play(argv[2], argv[3], argc == 5 ? argv[4] : NULL);
    if (argc == 5 && strcmp(argv[1], "walk") == 0)
        return walk_run(argv[2], argv[3], argv[4], walk_picture, run_trace);
    if (argc == 3 && strcmp(argv[1], "check") == 0)
        return cmd_check(argv[2]);
    return usage();
}
