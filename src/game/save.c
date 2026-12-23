/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * save.c
 *
 * Saved games. A save does not hold the whole state of the session: it
 * keeps the globals, what the player carries and, as when the player
 * leaves through a door, the micro sessions. Loading opens the session
 * and puts that back. See save.h.
 */
#include "save.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

#include "../core/files.h"
#include "../core/hash.h"
#include "camera.h"
#include "motion.h"
#include "start.h"

#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#define make_dir(p) mkdir((p), 0777)
#endif

#define NAME_MAX_LEN 32
#define ED_MEGAS     16   /* characters in El Dorado's files */
#define TIMER_SIZE   36   /* _event_timer in the file */
/* Ours, after the original's data, which it does not read: this mark and
 * a sum of all before it, to tell a damaged file. A save without them,
 * the original's own, is taken as it is. */
#define SUM_MARK     0x31425343u   /* "CSB1" */
#define PACK_LOW     (-8192)
#define PACK_HIGH    8191

void save_folder(const char *root)
{
    char path[700];

    snprintf(path, sizeof(path), "%s/saves", root);
    make_dir(path);
}

void save_path(char *out, size_t size, const char *root, int el_dorado, int slot, int thumb)
{
    snprintf(out, size, "%s/saves/%sgame%02d.%s", root, el_dorado ? "ED" : "ICB", slot, thumb ? "thumb" : "index");
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t sum_of(const uint8_t *p, size_t n)   /* FNV-1a */
{
    uint32_t h = 2166136261u;

    while (n--)
        h = (h ^ *p++) * 16777619u;
    return h;
}

int save_list(const char *root, int el_dorado, SaveHeader header[SAVE_SLOTS])
{
    int i, latest = 0;
    time_t when = 0;

    memset(header, 0, SAVE_SLOTS * sizeof(*header));
    for (i = 0; i < SAVE_SLOTS; i++) {
        char path[700];
        uint8_t b[SAVE_NAME + 4];
        struct stat st;
        FILE *f;

        save_path(path, sizeof(path), root, el_dorado, i, 0);
        if ((f = file_open(path)) == NULL)
            continue;
        if (fread(b, 1, sizeof(b), f) == sizeof(b)) {
            header[i].used = 1;
            memcpy(header[i].name, b, SAVE_NAME);
            header[i].seconds = le32(b + SAVE_NAME);
            if (stat(path, &st) == 0 && st.st_mtime > when) {
                when = st.st_mtime;
                latest = i;
            }
        }
        fclose(f);
    }
    return latest;
}

/* --- numbers of 14 bits, four in seven bytes ---------------------------
 * (the original's DataPacker, ICB 0x47fac0..0x47fe80) */

typedef struct {
    uint8_t b[7];
    int     n;
} Packer;

static void pack_put(Packer *k, int32_t value, FILE *f)
{
    uint32_t v = (uint32_t)(value - PACK_LOW) & 0x3FFF;

    switch (k->n) {
    case 0: k->b[0] = (uint8_t)(v >> 6);   k->b[1] = (uint8_t)(v << 2); break;
    case 1: k->b[1] |= (uint8_t)(v >> 12); k->b[2] = (uint8_t)(v >> 4); k->b[3] = (uint8_t)(v << 4); break;
    case 2: k->b[3] |= (uint8_t)(v >> 10); k->b[4] = (uint8_t)(v >> 2); k->b[5] = (uint8_t)(v << 6); break;
    case 3: k->b[5] |= (uint8_t)(v >> 8);  k->b[6] = (uint8_t)v; break;
    }
    if (++k->n == 4) {
        fwrite(k->b, 1, 7, f);
        memset(k, 0, sizeof(*k));
    }
}

/* --- writing ---------------------------------------------------------- */

static void put8(FILE *f, int32_t v)
{
    fputc(v & 0xFF, f);
}

static void put32(FILE *f, int32_t v)
{
    uint32_t u = (uint32_t)v;

    fputc((int)(u & 0xFF), f), fputc((int)(u >> 8 & 0xFF), f), fputc((int)(u >> 16 & 0xFF), f), fputc((int)(u >> 24), f);
}

/* A length with the closing 0 counted, then the text and the 0. */
static void put_name(FILE *f, const char *name)
{
    put32(f, (int32_t)strlen(name) + 1);
    fwrite(name, 1, strlen(name) + 1, f);
}

/* El Dorado's two of an inventory (ED 0x4a9f4c, 0x4a9f50), in its order. */
static const char *const ed_list[2] = { "miguel", "tulio" };

/* How the two games' files differ: In Cold Blood counts with 32 bits. */
static void put_icons(FILE *f, const IconList *l, int ed)
{
    uint32_t i;

    if (ed)
        put8(f, l ? (int32_t)l->icons : 0);
    else
        put32(f, l ? (int32_t)l->icons : 0);
    for (i = 0; l && i < l->icons; i++) {
        if (ed) {
            put8(f, (int32_t)strlen(l->icon[i]) + 1);
            fwrite(l->icon[i], 1, strlen(l->icon[i]) + 1, f);
        } else {
            put_name(f, l->icon[i]);
        }
        put32(f, (int32_t)l->hash[i]);
        put8(f, l->count[i]);
    }
}

static void put_micro(FILE *f, const MicroSessions *ms, int packed, int ed)
{
    uint32_t i, k, v;

    for (i = 0; i < ms->count; i++) {
        const MicroSession *m = &ms->slot[i];
        Packer pack = { { 0 }, 0 };

        if (!ed)
            put_name(f, m->name);
        for (k = 0; k < (ed ? ED_MEGAS : MICRO_MEGAS); k++)
            for (v = 0; v < 4; v++)
                put32(f, m->coords[k][v]);
        put32(f, (int32_t)m->objects);
        for (k = 0; k < m->objects; k++) {
            put8(f, m->obj[k].status);
            put8(f, (int32_t)m->obj[k].vars);
        }
        put8(f, packed);
        for (k = 0; k < m->objects; k++)
            for (v = 0; v < m->obj[k].vars; v++) {
                int32_t value = (int16_t)m->obj[k].var[v];   /* the original keeps 16 bits */

                if (packed)
                    pack_put(&pack, value, f);
                else
                    put8(f, value), put8(f, value >> 8);
            }
        if (pack.n)
            fwrite(pack.b, 1, 7, f);
    }
}

static uint8_t *read_file(const char *path, size_t *size);

/* Ends the file with its sum. */
static int seal(const char *path)
{
    size_t size = 0;
    uint8_t *b = read_file(path, &size);
    FILE *f = b ? fopen(path, "ab") : NULL;
    int ok = f != NULL;

    if (ok) {
        put32(f, (int32_t)SUM_MARK);
        put32(f, (int32_t)sum_of(b, size));
        ok = !ferror(f);
        ok = fclose(f) == 0 && ok;
    }
    free(b);
    return ok;
}

static int all_pack(const MicroSessions *ms)
{
    uint32_t i, k, v;

    for (i = 0; i < ms->count; i++)
        for (k = 0; k < ms->slot[i].objects; k++)
            for (v = 0; v < ms->slot[i].obj[k].vars; v++) {
                int16_t value = (int16_t)ms->slot[i].obj[k].var[v];

                if (value < PACK_LOW || value > PACK_HIGH)
                    return 0;
            }
    return 1;
}

int save_write(const char *path, const char *name, uint32_t seconds, const GameScript *gs, GameState *g, Session *s)
{
    char folder[700], part[720], fixed[SAVE_NAME] = "", *slash;
    uint32_t i;
    int ok, timers = 0, ed = g->el_dorado;
    FILE *f;

    if (ed)
        g->micro.count = 0;   /* only the one that runs (ED 0x448450) */
    micro_save(&g->micro, g->session_key, s);
    snprintf(folder, sizeof(folder), "%s", path);
    if ((slash = strrchr(folder, '/')) != NULL) {
        *slash = '\0';
        make_dir(folder);
    }
    /* Ours: written beside, then put in place, so that a full disk does
     * not cost the save that was there. */
    snprintf(part, sizeof(part), "%s.part", path);
    if ((f = fopen(part, "wb")) == NULL) {
        fprintf(stderr, "Save_game_position cannot *OPEN* [%s]\n", part);
        return 0;
    }
    memcpy(fixed, name, strlen(name) < SAVE_NAME - 1 ? strlen(name) : SAVE_NAME - 1);
    fwrite(fixed, 1, SAVE_NAME, f);
    put32(f, (int32_t)seconds);
    put8(f, SAVE_VERSION);
    put_name(f, gs->mission);
    put_name(f, g->session_key);
    put8(f, (int32_t)g->globals.count);
    for (i = 0; i < g->globals.count; i++)
        put32(f, g->globals.vars[i].value);
    if (ed) {
        for (i = 0; i < 2; i++)
            put_icons(f, icons_list(&g->icons, ed_list[i]), 1);
    } else {
        put_icons(f, icons_list(&g->icons, icon_list_inventory), 0);
        put32(f, (int32_t)g->micro.count);
    }
    put_micro(f, &g->micro, all_pack(&g->micro), ed);
    /* Chi, if she is on her way after the player: at his last crumb. */
    if (s->chi_registered && s->chi.mode != CHI_STOPPED && s->chi.at != s->player.history_at) {
        put8(f, 1);
        for (i = 0; i < 3; i++)
            put32(f, (int32_t)s->player.crumb_last[i]);
    } else {
        put8(f, 0);
    }
    if (!ed) {
        put8(f, g->bullets);
        put8(f, g->clips);
        put8(f, g->health_packs);
    }
    if (s->cameras.manual && s->cameras.shown_path) {
        char camera[256] = "";

        snprintf(camera, sizeof(camera), "%s", s->cameras.shown_path);
        put8(f, 1);
        fwrite(camera, 1, sizeof(camera), f);
        put32(f, s->cameras.current);
    } else {
        put8(f, 0);
    }
    put32(f, (int32_t)gs->at);
    for (i = 0; i < EVENT_TIMERS; i++)
        timers += g->events.timer_active[i] != 0;
    put32(f, timers);
    for (i = 0; i < EVENT_TIMERS; i++) {
        const EventTimer *t = &g->events.timer[i];
        char event[16] = "";

        if (!g->events.timer_active[i])
            continue;
        put32(f, t->sender);
        put32(f, (int32_t)t->start);
        put32(f, (int32_t)t->end);
        put32(f, (int32_t)t->interval);
        put32(f, (int32_t)t->now);
        snprintf(event, sizeof(event), "%s", t->name);
        fwrite(event, 1, sizeof(event), f);
    }
    if (!ed) {
        char mail[12] = "";

        snprintf(mail, sizeof(mail), "%.11s", g->mail);
        fwrite(mail, 1, sizeof(mail), f);
    }
    put32(f, 0), put32(f, g->bars.top), put32(f, 640), put32(f, g->bars.bottom);
    for (i = 0; i < 3; i++)
        put8(f, g->bars.colour[i]);
    put8(f, g->bars.alpha);
    put32(f, g->bars.mode);
    put32(f, g->fade.mode);
    for (i = 0; i < 3; i++)
        put8(f, g->fade.colour[i]);
    for (i = 0; i < 3; i++)
        put8(f, g->fade.colour2[i]);
    put8(f, g->fade.alpha);
    ok = !ferror(f);
    ok = fclose(f) == 0 && ok && seal(part);
    if (ok) {
#ifdef _WIN32
        remove(path);
#endif
        ok = rename(part, path) == 0;
    }
    if (!ok) {
        fprintf(stderr, "cannot write %s\n", path);
        remove(part);
    }
    return ok;
}

/* --- reading ---------------------------------------------------------- */

typedef struct {
    const uint8_t *p;
    size_t         left;
    int            bad;       /* it ended too early, or makes no sense */
} Reader;

static const uint8_t *take(Reader *r, size_t n)
{
    static const uint8_t none[256];
    const uint8_t *p = r->p;

    if (r->bad || n > r->left) {
        r->bad = 1;
        return none;
    }
    r->p += n;
    r->left -= n;
    return p;
}

static uint8_t get8(Reader *r)
{
    return *take(r, 1);
}

static int32_t get32(Reader *r)
{
    return (int32_t)le32(take(r, 4));
}

static void get_name(Reader *r, char out[NAME_MAX_LEN])
{
    uint32_t n = (uint32_t)get32(r);

    out[0] = '\0';
    if (n == 0 || n > NAME_MAX_LEN) {
        r->bad = 1;
        return;
    }
    memcpy(out, take(r, n), n);
    if (r->bad || out[n - 1] != '\0')
        r->bad = 1, out[0] = '\0';
}

/* 0x47fcf0 */
static int32_t pack_get(Packer *k, Reader *r)
{
    const uint8_t *b = k->b;
    uint32_t v = 0;

    if (k->n == 0)
        memcpy(k->b, take(r, 7), 7);
    switch (k->n) {
    case 0: v = (uint32_t)b[0] << 6 | b[1] >> 2; break;
    case 1: v = (uint32_t)(b[1] & 3) << 12 | (uint32_t)b[2] << 4 | b[3] >> 4; break;
    case 2: v = (uint32_t)(b[3] & 15) << 10 | (uint32_t)b[4] << 2 | b[5] >> 6; break;
    case 3: v = (uint32_t)(b[5] & 63) << 8 | b[6]; break;
    }
    k->n = (k->n + 1) % 4;
    return (int32_t)v + PACK_LOW;
}

static void get_micro(Reader *r, MicroSessions *ms, const char *only)
{
    uint32_t i, k, v;

    ms->count = only ? 1 : (uint32_t)get32(r);
    if (ms->count > MICRO_SLOTS)
        r->bad = 1;
    for (i = 0; !r->bad && i < ms->count; i++) {
        MicroSession *m = &ms->slot[i];
        Packer pack = { { 0 }, 0 };
        int packed;

        if (only)
            snprintf(m->name, sizeof(m->name), "%s", only);
        else
            get_name(r, m->name);
        for (k = 0; k < (only ? ED_MEGAS : MICRO_MEGAS); k++)
            for (v = 0; v < 4; v++)
                m->coords[k][v] = get32(r);
        m->objects = (uint32_t)get32(r);
        if (m->objects > MICRO_OBJECTS) {
            r->bad = 1;
            return;
        }
        for (k = 0; k < m->objects; k++) {
            m->obj[k].status = get8(r);
            m->obj[k].vars = get8(r);
            if (m->obj[k].vars > MICRO_VARS) {
                r->bad = 1;
                return;
            }
        }
        packed = get8(r) == 1;
        for (k = 0; k < m->objects; k++)
            for (v = 0; v < m->obj[k].vars; v++) {
                if (packed) {
                    m->obj[k].var[v] = pack_get(&pack, r);
                } else {
                    const uint8_t *b = take(r, 2);

                    m->obj[k].var[v] = (int16_t)(b[0] | b[1] << 8);
                }
            }
    }
}

/* Everything in a save, before anything of the game is touched. */
typedef struct {
    char    mission[NAME_MAX_LEN], session[NAME_MAX_LEN];
    uint32_t globals;
    int32_t global[256];
    struct {
        const char *name;
        uint32_t    icons;
        struct { char name[NAME_MAX_LEN]; uint8_t count; } icon[ICON_LIST_ICONS];
    } list[2];
    MicroSessions micro;
    int     chi;
    int32_t chi_at[3];
    int32_t bullets, clips, packs;
    int     manual;
    char    camera[257];
    int32_t camera_now;
    uint32_t script;
    uint32_t timers;
    EventTimer timer[EVENT_TIMERS];
    char    mail[13];
    Bars    bars;
    Fade    fade;
} Saved;

static void get_icons(Reader *r, Saved *d, int which, const char *name, int ed)
{
    uint32_t i, n;

    d->list[which].name = name;
    d->list[which].icons = ed ? get8(r) : (uint32_t)get32(r);
    if (d->list[which].icons > ICON_LIST_ICONS)
        r->bad = 1;
    for (i = 0; !r->bad && i < d->list[which].icons; i++) {
        char *out = d->list[which].icon[i].name;

        if (!ed) {
            get_name(r, out);
        } else if ((n = get8(r)) == 0 || n > NAME_MAX_LEN) {
            r->bad = 1;
        } else {
            memcpy(out, take(r, n), n);
            if (r->bad || out[n - 1] != '\0')
                r->bad = 1, out[0] = '\0';
        }
        get32(r);   /* the name's hash */
        d->list[which].icon[i].count = get8(r);
    }
}

/* ed: as El Dorado lays it out (ED 0x449680). */
static void parse(Reader *r, Saved *d, int ed)
{
    uint32_t i;

    get_name(r, d->mission);
    get_name(r, d->session);
    d->globals = get8(r);
    for (i = 0; i < d->globals; i++)
        d->global[i] = get32(r);
    for (i = 0; i < (ed ? 2u : 1u); i++)
        get_icons(r, d, (int)i, ed ? ed_list[i] : icon_list_inventory, ed);
    get_micro(r, &d->micro, ed ? d->session : NULL);
    if ((d->chi = get8(r)) != 0)
        for (i = 0; i < 3; i++)
            d->chi_at[i] = get32(r);
    if (!ed) {
        d->bullets = get8(r);
        d->clips = get8(r);
        d->packs = get8(r);
    }
    if ((d->manual = get8(r)) != 0) {
        memcpy(d->camera, take(r, 256), 256);
        d->camera_now = get32(r);
    }
    d->script = (uint32_t)get32(r);
    d->timers = (uint32_t)get32(r);
    if (d->timers > EVENT_TIMERS)
        r->bad = 1;
    for (i = 0; !r->bad && i < d->timers; i++) {
        EventTimer *t = &d->timer[i];

        t->sender = get32(r);
        t->start = (uint32_t)get32(r);
        t->end = (uint32_t)get32(r);
        t->interval = (uint32_t)get32(r);
        t->now = (uint32_t)get32(r);
        snprintf(t->name, sizeof(t->name), "%.16s", (const char *)take(r, 16));
    }
    if (!ed)
        memcpy(d->mail, take(r, 12), 12);
    get32(r);
    d->bars.top = get32(r);
    get32(r);
    d->bars.bottom = get32(r);
    for (i = 0; i < 3; i++)
        d->bars.colour[i] = get8(r);
    d->bars.alpha = get8(r);
    d->bars.mode = get32(r);
    d->fade.mode = get32(r);
    for (i = 0; i < 3; i++)
        d->fade.colour[i] = get8(r);
    for (i = 0; i < 3; i++)
        d->fade.colour2[i] = get8(r);
    d->fade.alpha = get8(r);
    if (d->bars.top < 0 || d->bars.bottom > 480 || d->bars.top > d->bars.bottom || d->fade.mode < 0 || d->fade.mode > 4)
        r->bad = 1;
}

static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = file_open(path);
    uint8_t *b = NULL;
    long n;

    if (f == NULL)
        return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) >= 0 && fseek(f, 0, SEEK_SET) == 0 &&
        (b = malloc((size_t)n + 1)) != NULL && fread(b, 1, (size_t)n, f) != (size_t)n) {
        free(b);
        b = NULL;
    }
    if (b)
        *size = (size_t)n;
    fclose(f);
    return b;
}

static int apply(const Saved *d, GameScript *gs, GameState *g, Session *s)
{
    char mission_key[HASH_NAME_LEN + 1];
    uint32_t i, k, n;

    /* Where the script was; and the mission's first session, for a
     * restart (the original has a table of them). */
    if (hash_name(d->mission, mission_key), !gamescript_seek(gs, g, mission_key, ""))
        fprintf(stderr, "%s is not in the game script\n", d->mission);
    snprintf(gs->mission, sizeof(gs->mission), "%s", d->mission);
    gs->at = d->script;
    for (i = 0; i < d->globals; i++)
        g->globals.vars[i].value = d->global[i];
    if (!mission_open(g, s, gs->root, d->mission, d->session))
        return 0;
    for (n = 0; n < 2 && d->list[n].name; n++) {
        icons_reset(&g->icons, d->list[n].name);
        for (i = 0; i < d->list[n].icons; i++)
            for (k = 0; k < d->list[n].icon[i].count; k++)
                icons_add(&g->icons, d->list[n].name, d->list[n].icon[i].name);
    }
    g->micro = d->micro;
    micro_restore_vars(&g->micro, g->session_key, s);
    session_init_objects(s);
    micro_restore_coords(&g->micro, g->session_key, s, 1);
    for (i = 0; i < s->mega_list_count; i++) {   /* 0x46b130 */
        ObjectLogic *L = &s->logic[s->mega_list[i]];

        if (L->mega)
            floors_update(&s->floors, &L->floor, L->mega->x, L->mega->y, L->mega->z);
    }
    if (s->player_id >= 0 && s->logic[s->player_id].mega) {
        s->cur_id = (uint32_t)s->player_id;
        motion_prepare_barriers(s, s->cur_id, 1);
        s->player.last_floor = s->logic[s->player_id].floor;
    }
    if (d->chi && s->chi_id >= 0 && (uint32_t)s->chi_id < s->count && s->logic[s->chi_id].mega) {
        Mega *m = s->logic[s->chi_id].mega;

        m->x = (float)d->chi_at[0];
        m->y = (float)d->chi_at[1];
        m->z = (float)d->chi_at[2];
        s->chi.following = 1;
    }
    g->bullets = d->bullets;
    g->clips = d->clips;
    g->health_packs = d->packs;
    if (d->manual && d->camera_now >= -2 && d->camera_now < (int32_t)s->cameras.count)
        cameras_show_manual(s, d->camera, d->camera_now);
    memset(g->events.timer_active, 0, sizeof(g->events.timer_active));
    for (i = 0; i < d->timers; i++) {
        g->events.timer[i] = d->timer[i];
        g->events.timer_active[i] = 1;
    }
    snprintf(g->mail, sizeof(g->mail), "%s", d->mail);
    if (d->mail[0])
        icon_menu_got_mail(&g->menu);
    else
        g->menu.mail = 0;
    g->bars = d->bars;
    g->fade = d->fade;
    /* The original runs the logic, the camera, and the logic again. */
    session_frame(s);
    return 1;
}

LoadResult save_read(const char *path, GameScript *gs, GameState *g, Session *s)
{
    size_t size = 0;
    uint8_t *b = read_file(path, &size);
    LoadResult result = LOAD_WRONG_GAME;
    Saved *d;
    Reader r;

    if (b == NULL)
        return LOAD_NO_FILE;
    memset(&r, 0, sizeof(r));
    r.p = b;
    r.left = size;
    take(&r, SAVE_NAME + 4);
    if (get8(&r) != SAVE_VERSION || r.bad) {
        fprintf(stderr, "Old version save games are not supported: %s\n", path);
        free(b);
        return LOAD_OLD_VERSION;
    }
    if ((d = calloc(1, sizeof(*d))) != NULL) {
        Reader start = r;

        parse(&r, d, g->el_dorado);
        if (g->el_dorado && (r.bad || (r.left && r.left < 8))) {
            /* Ours were once laid out as In Cold Blood's, and had no
             * inventories. */
            memset(d, 0, sizeof(*d));
            r = start;
            parse(&r, d, 0);
        }
        if (!r.bad && r.left >= 8 && le32(r.p) == SUM_MARK && le32(r.p + 4) != sum_of(b, size - r.left))
            r.bad = 1;
        if (r.bad)
            fprintf(stderr, "%s: a damaged saved game\n", path);
        else if (d->globals != g->globals.count)
            fprintf(stderr, "%s: globals mismatch, %u and not %u\n", path, d->globals, g->globals.count);
        else if (gs->text == NULL || d->script > strlen(gs->text))
            fprintf(stderr, "%s: not of this game's script\n", path);
        else
            result = apply(d, gs, g, s) ? LOAD_DONE : LOAD_NO_SESSION;
        free(d);
    }
    free(b);
    return result;
}

/* --- the small pictures ----------------------------------------------- */

void thumb_make(const uint32_t *screen, uint32_t thumb[THUMB_W * THUMB_H])
{
    int x, y, i, k;

    for (y = 0; y < THUMB_H; y++)
        for (x = 0; x < THUMB_W; x++) {
            uint32_t c[3] = { 0, 0, 0 };

            for (i = 0; i < 100; i++) {
                uint32_t p = screen[(y * 10 + i / 10) * 640 + x * 10 + i % 10];

                for (k = 0; k < 3; k++)
                    c[k] += p >> (8 * k) & 0xFF;
            }
            thumb[y * THUMB_W + x] = 0xFF000000u | c[2] / 100 << 16 | c[1] / 100 << 8 | c[0] / 100;
        }
}

int thumb_write(const char *path, const uint32_t thumb[THUMB_W * THUMB_H])
{
    FILE *f = fopen(path, "wb");
    int i, ok;

    if (f == NULL)
        return 0;
    for (i = 0; i < THUMB_W * THUMB_H; i++)
        put32(f, (int32_t)thumb[i]);
    ok = !ferror(f);
    return fclose(f) == 0 && ok;
}

int thumb_read(const char *path, uint32_t thumb[THUMB_W * THUMB_H])
{
    size_t size = 0;
    uint8_t *b = read_file(path, &size);
    int i, ok = b != NULL && size >= THUMB_W * THUMB_H * 4;

    for (i = 0; ok && i < THUMB_W * THUMB_H; i++)
        thumb[i] = 0xFF000000u | le32(b + 4 * i);
    free(b);
    return ok;
}
