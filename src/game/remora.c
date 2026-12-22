/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * remora.c
 *
 * The Remora's state. See remora.h and docs/engine/remora.md.
 */
#include "remora.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../core/hash.h"
#include "../core/random.h"
#include "../gfx/bitmap.h"
#include "session.h"

#define TURN_STEP  0.005f
#define ZOOM_STEP  7
#define SCROLL_CYCLES 4       /* a row */
#define SPEECH_CYCLES 36      /* ICB 0x472560, without the sound */
#define NOISE_CYCLES  6
#define NOISE_NUMBERS 15000   /* random numbers a cycle of static takes */

void remora_reset(Remora *r)
{
    memset(r, 0, sizeof(*r));
    r->mode = REMORA_MOTION_SCAN;
    r->prev_mode = REMORA_MOTION_SCAN;
    r->start_mode = REMORA_NO_MODE;
    r->zoom = 200;
    r->zoom_min = 100;
    r->zoom_max = 512;
    r->first = 1;
    r->progress = -1;
}

void remora_clear(Remora *r)
{
    if (!r->up)
        return;
    r->rows = 0;
    r->first = 0;
    r->too_long = 0;
    r->moving = 0;
    r->scroll = 0;
    r->scrolling = 0;
    r->has_picture = 0;
    r->has_heading = 0;
    r->speech[0] = '\0';
    r->speech_cycles = 0;
}

void remora_set_mode(Remora *r, int32_t mode)
{
    if (!r->up)
        return;
    if (r->mode != mode)
        r->mode_changed = 1;
    remora_clear(r);
    r->prev_mode = r->mode;
    r->mode = mode;
}

void remora_start_mode(Remora *r)
{
    remora_set_mode(r, r->start_mode == REMORA_NO_MODE ? REMORA_MOTION_SCAN : r->start_mode);
    r->start_mode = REMORA_NO_MODE;
}

/* ------------------------------------------------------------------ */

void remora_set_zoom(Remora *r, int32_t zoom)
{
    r->zoom = zoom > r->zoom_max ? r->zoom_max : zoom < r->zoom_min ? r->zoom_min : zoom;
}

static void check_zoom(int32_t zoom, const char *which)
{
    if (zoom < 100 || zoom > 512)
        fprintf(stderr, "Zoom %d out of range %d-%d in _remora::Set%sZoom()\n", zoom, 100, 512, which);
}

void remora_set_max_zoom(Remora *r, int32_t zoom)
{
    check_zoom(zoom, "Maximum");
    if (zoom < r->zoom_min)
        r->zoom_min = zoom;
    r->zoom_max = zoom;
}

void remora_set_min_zoom(Remora *r, int32_t zoom)
{
    check_zoom(zoom, "Minimum");
    if (zoom > r->zoom_max)
        r->zoom_max = zoom;
    r->zoom_min = zoom;
}

void remora_add_floor_range(Remora *r, int32_t from, int32_t to, uint32_t slices)
{
    if (to >= (int32_t)slices)
        to = (int32_t)slices - 1;
    if (to <= from)
        return;
    if (to - from + 1 > REMORA_SLICES)
        fprintf(stderr, "Range (%d-%d) greater than maximum %d in _remora::AddFloorRange()\n", from, to, REMORA_SLICES);
    if (r->ranges >= REMORA_RANGES)
        return;
    r->range[r->ranges][0] = (uint8_t)from;
    r->range[r->ranges][1] = (uint8_t)to;
    r->ranges++;
}

/* ------------------------------------------------------------------ */

static const Mega *player_mega(const Session *s)
{
    return s->player_id >= 0 && s->logic != NULL ? s->logic[s->player_id].mega : NULL;
}

/* The slices to show (part of 0x45fb20): the one the player is on, or the
 * whole of the first range that has it. */
static void find_slices(Session *s)
{
    Remora *r = &s->remora;
    const LosMap *m = &s->los;
    int32_t on = 0, i, k;

    r->slices = 0;
    r->top = r->bottom = 0;
    if (!m->loaded || m->slices == 0)
        return;
    for (i = 0; i < (int32_t)m->slices; i++)
        if ((float)r->y >= m->slice_bottom[i] && (float)r->y < m->slice_top[i])
            on = i;
    for (i = 0; i < r->ranges && r->slices == 0; i++)
        if (on >= r->range[i][0] && on <= r->range[i][1])
            for (k = r->range[i][0]; k <= r->range[i][1] && r->slices < REMORA_SLICES; k++)
                r->slice[r->slices++] = k;
    if (r->slices == 0)
        r->slice[r->slices++] = on;
    r->bottom = (int32_t)m->slice_bottom[r->slice[0]];
    r->top = (int32_t)m->slice_top[r->slice[r->slices - 1]];
}

/* The sound "remora_enter" is not played yet. */
void remora_open(Session *s, int32_t mode)
{
    Remora *r = &s->remora;
    const Mega *m = player_mega(s);

    if (m == NULL) {
        fprintf(stderr, "no live player - must stop\n");
        return;
    }
    r->up = REMORA_OPENING;
    r->mode = mode;
    r->mode_changed = 0;
    r->noise = 0;
    r->x = (int32_t)m->x;
    r->y = (int32_t)m->y;
    r->z = (int32_t)m->z;
    r->pan = mode == REMORA_LOCATOR || mode == 5 ? 0.0f : s->logic[s->player_id].pan;
    find_slices(s);
    remora_clear(r);
    r->phase = 0;
}

void remora_close(Session *s, int force)
{
    Remora *r = &s->remora;

    if (!r->up || (!force && !s->game->menu.active))
        return;
    r->up = REMORA_CLOSING;   /* the sound "remora_exit" */
    r->rows = 0;
    r->has_heading = 0;
}

/* 0x460190. The names are the originals', of one session. */
static void find_doors(Session *s)
{
    static const char *const name[REMORA_DOORS] = {
        "door_corridor1_to_interorgation", "cell_door",
        "door_corridor1_to_liftstart",     "door_corridor1_to_security",
        "door_cell_to_lukyan",             "door_security_to_lukyan",
        "door_corridor2_to_security",      "door_security_to_exitlift",
        "door_security_to_doorcontrol",    "door_corridor2_to_doorcontrol",
        "door_exitlift_to_mainlift_sec",   "door_robot",
    };
    int i;

    for (i = 0; i < REMORA_DOORS; i++)
        s->remora.door[i] = linked_find_hash(&s->objects, hash_string(name[i]));
}

static int32_t remora_object(const Session *s)
{
    return s->objects.count ? linked_find_hash(&s->objects, hash_string("remora")) : -1;
}

/* The text runs on by a quarter of a row a cycle. */
static void scroll_on(Remora *r)
{
    int32_t row = r->row_height << 8;

    if (!r->moving)
        return;
    if (r->scrolling == 1) {
        r->scroll -= row / SCROLL_CYCLES;
        if (r->scroll > -row)
            return;
        r->scroll += row;
        r->first++;
    } else {
        r->scroll += row / SCROLL_CYCLES;
        if (r->scroll < row)
            return;
        r->scroll -= row;
        r->first--;
    }
    r->moving = 0;
    r->scrolling = 0;
}

/* 0x45f680: back scrolls down, forward up. */
static void scroll_by(Remora *r, int32_t momentum)
{
    if (!r->too_long || r->moving || momentum == PLAYER_STOP)
        return;
    r->scrolling = 0;
    if (momentum == PLAYER_BACK ? r->first + REMORA_SHOWN < r->rows : r->first > 1) {
        r->scroll = 0;
        r->scrolling = momentum == PLAYER_BACK ? 1 : 2;
        r->moving = 1;
    }
}

/* The scanner's part: the map follows the player; sidestep with left or
 * right turns it, forward and back zoom. */
static void scan(Session *s, int32_t momentum, int32_t turn, uint32_t buttons)
{
    Remora *r = &s->remora;
    const Mega *m = player_mega(s);

    if (m != NULL) {
        r->x = (int32_t)m->x;
        r->z = (int32_t)m->z;
    }
    if (buttons & PLAYER_BUTTON_SIDESTEP) {
        if (turn) {
            float pan = (float)fmod(r->pan + (turn == PLAYER_TURN_LEFT ? -TURN_STEP : TURN_STEP), 1.0);

            if (pan > 0.5f)
                pan -= 1.0f;
            else if (pan < -0.5f)
                pan += 1.0f;
            r->pan = pan;
        }
    } else if (momentum != PLAYER_STOP) {
        remora_set_zoom(r, r->zoom + (momentum == PLAYER_BACK ? -ZOOM_STEP : ZOOM_STEP));
    }
    if (buttons & PLAYER_BUTTON_ATTACK)
        s->game->remora_colours = (uint8_t)((s->game->remora_colours + 1) % 3);
    r->sweep = (r->sweep + 4) % 360;
}

void remora_cycle(Session *s, int32_t momentum, int32_t turn, uint32_t buttons)
{
    static const int32_t top_level[REMORA_LEVELS];
    Remora *r = &s->remora;
    int32_t me;

    if (r->speech_cycles)
        r->speech_cycles--;
    if (++r->blink_count == 8) {
        r->blink_count = 0;
        r->blink = !r->blink;
    }
    scroll_on(r);
    switch (r->up) {
    case REMORA_OPENING:
        remora_set_levels(s, top_level);
        if (r->mode == REMORA_LOCATOR)
            find_doors(s);
        r->up = REMORA_UP;
        break;
    case REMORA_UP:
        if (r->mode_changed) {
            r->mode_changed = 0;
            if (r->mode == REMORA_LOCATOR)
                find_doors(s);
        } else if (r->mode == REMORA_MOTION_SCAN) {
            scan(s, momentum, turn, buttons);
        } else if (r->mode == REMORA_INFRARED || r->mode == REMORA_DATABASE) {
            scroll_by(r, momentum);
        }
        if (buttons & PLAYER_BUTTON_ATTACK)
            r->speech_cycles = 0;   /* the line is skipped */
        break;
    case REMORA_CLOSING:
        icon_menu_close(&s->game->menu);
        r->up = REMORA_OFF;
        if ((me = remora_object(s)) < 0)
            fprintf(stderr, "No logic object for Remora in _remora::CycleRemoraLogic()\n");
        else
            events_post_to_object(&s->game->events, "logic_rerun", me, me);
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ */

const char *remora_text(const Session *s, uint32_t hash)
{
    const Linked *of[2];
    int i;

    of[0] = &s->text;
    of[1] = s->game->hud ? &s->game->hud->text : NULL;
    for (i = 0; i < 2; i++) {
        int32_t at = of[i] && of[i]->count ? linked_find_hash(of[i], hash) : -1;
        uint32_t size;

        if (at >= 0)
            return (const char *)linked_item(of[i], (uint32_t)at, &size);
    }
    return NULL;
}

static RemoraRow *new_row(Remora *r)
{
    RemoraRow *w;

    if (r->rows >= REMORA_ROWS) {   /* the original writes on */
        fprintf(stderr, "Run out of adding blank line in Remora text - limit %d\n", REMORA_ROWS);
        return NULL;
    }
    w = &r->row[r->rows++];
    memset(w, 0, sizeof(*w));
    return w;
}

void remora_add_text(Session *s, const char *text, int style, int tab, int x)
{
    Remora *r = &s->remora;
    TextBlock t;
    Bitmap font;
    int i, heading = (style & REMORA_HEADING) && x == 0;

    if (!r->up)
        return;
    if (style == 0) {
        new_row(r);
        return;
    }
    if (*text == '*')
        text++;
    if (s->game->hud && hud_open_art(s->game->hud, REMORA_FONT, &font)) {
        uint32_t w, h;

        text_make(&t, &font, text, x ? REMORA_ROW_WIDTH - 20 * tab : REMORA_ROW_WIDTH, 0, 0);
        bitmap_frame(&font, 0, &w, &h);
        r->row_height = (uint8_t)h;
    } else {   /* running without art: it is not shown */
        memset(&t, 0, sizeof(t));
        t.lines = 1;
        t.line[0].at = text;
        t.line[0].length = (int)strlen(text);
        r->row_height = 20;
    }
    if (heading) {
        r->rows = 0;
        r->first = 1;
        r->has_heading = 1;
    } else if (r->rows == 0) {
        fprintf(stderr, "You cannot set text in the Remora until a heading has been set for the screen\n");
    }
    for (i = 0; i < t.lines; i++) {
        RemoraRow *w = new_row(r);

        if (w == NULL)
            break;
        w->x = x;
        w->style = (uint8_t)style;
        w->tab = (uint8_t)tab;
        snprintf(w->text, sizeof(w->text), "%.*s", t.line[i].length, t.line[i].at);
    }
    if (r->rows > REMORA_SHOWN)
        r->too_long = 1;
}

void remora_add_picture(Session *s, int32_t x, const char *name)
{
    Remora *r = &s->remora;
    Bitmap b;
    uint32_t w, h, i, rows;

    if (!r->up || r->has_picture)
        return;
    r->has_picture = 1;
    if (r->rows == 0)
        fprintf(stderr, "You cannot put a picture in the Remora until a heading has been set for the screen.\n");
    snprintf(r->picture, sizeof(r->picture), "%s", name);
    if (s->game->hud == NULL || r->row_height == 0 || !remora_open_picture(s->game->hud, name, &b) ||
        bitmap_frame(&b, 0, &w, &h) == NULL)
        return;
    if (w > 420 || h > 280)
        fprintf(stderr, "Picture %s is %ux%u, more than 420x280\n", name, w, h);
    rows = (h + r->row_height - 1) / r->row_height;
    for (i = 0; i < rows; i++) {
        RemoraRow *row = new_row(r);

        if (row == NULL)
            break;
        row->x = x;
        row->style = REMORA_PICTURE;
        row->tab = (uint8_t)i;
    }
    if (r->rows > REMORA_SHOWN)
        r->too_long = 1;
}

/* The line's sound would set how long it lasts. */
void remora_speak(Session *s, uint32_t line)
{
    Remora *r = &s->remora;
    const char *text = remora_text(s, line);

    if (text == NULL)
        fprintf(stderr, "_remora::DisplayCharacterSpeech() failed to find text for hash %x\n", line);
    /* A line is marked with "*" first. */
    snprintf(r->speech, sizeof(r->speech), "%s", text == NULL ? "" : *text == '*' ? text + 1 : text);
    r->speech_cycles = SPEECH_CYCLES;
    if (s->speech_line)
        s->speech_line(s, (int32_t)s->cur_id, "Remora", r->speech);
}

int remora_noise(Remora *r)
{
    if (r->noise)
        return --r->noise != 0;
    r->noise = NOISE_CYCLES;
    return 1;
}

static void levels(Session *s, int32_t *level, int set)
{
    int32_t me = remora_object(s), i;
    char name[16];

    for (i = 0; i < REMORA_LEVELS; i++) {
        int32_t v;

        snprintf(name, sizeof(name), "menu_level_%d", (int)i + 1);
        v = me >= 0 ? object_var_find(&s->obj[me], name) : -1;
        if (!set)
            level[i] = v >= 0 ? object_var_get(&s->obj[me], v) : 0;
        else if (v >= 0)
            object_var_set(&s->obj[me], v, level[i]);
    }
}

void remora_get_levels(Session *s, int32_t level[REMORA_LEVELS])
{
    levels(s, level, 0);
}

void remora_set_levels(Session *s, const int32_t level[REMORA_LEVELS])
{
    int32_t l[REMORA_LEVELS];

    memcpy(l, level, sizeof(l));
    levels(s, l, 1);
}

/* ------------------------------------------------------------------ */

/* An object's variable is 1. The original reads at random when there is
 * no such variable. */
static int var_is_one(const Session *s, uint32_t id, const char *name)
{
    int32_t v = object_var_find(&s->obj[id], name);

    return v >= 0 && object_var_get(&s->obj[id], v) == 1;
}

RemoraMark remora_mark(const Session *s, uint32_t id)
{
    const ObjectLogic *L = &s->logic[id];

    if ((int32_t)id == s->player_id)
        return MARK_PLAYER;
    switch (L->custom_kind) {
    case 1:
        return LOGIC_AREA(L, 56) ? MARK_DOOR_SHUT : MARK_DOOR_OPEN;
    case 7:
        return LOGIC_AREA(L, 36) ? MARK_DOOR_SHUT : MARK_DOOR_OPEN;
    case 2:
        return var_is_one(s, id, "set_mine") ? MARK_MINE_SET : MARK_MINE;
    case 3:
    case 5:
        return var_is_one(s, id, "state") ? MARK_DEAD_PERSON : MARK_PERSON;
    case 4:
        return var_is_one(s, id, "state") ? MARK_DEAD_ENEMY : MARK_ENEMY;
    default:
        return MARK_NONE;
    }
}

int remora_position(const Session *s, uint32_t id, float at[3])
{
    const ObjectLogic *L = &s->logic[id];

    if (L->status == OBJ_STATUS_HELD)
        return 0;
    at[0] = L->mega ? L->mega->x : L->prop_x;
    at[1] = L->mega ? L->mega->y : L->prop_y;
    at[2] = L->mega ? L->mega->z : L->prop_z;
    return 1;
}

uint32_t remora_beats(const Session *s)
{
    int32_t v = s->player_id >= 0 ? object_var_find(&s->obj[s->player_id], "hits") : -1;
    int32_t hits = v < 0 ? 0 : object_var_get(&s->obj[s->player_id], v);

    return (uint32_t)hits > 6 ? 3 : hits > 3 ? 2 : 1;
}

/* Each set mine drawn is bright in turn, so one alone flashes. */
static uint32_t mines_shown(const Session *s, int32_t mode)
{
    const Remora *r = &s->remora;
    uint32_t i, n = 0;
    float at[3];

    for (i = 0; i < s->count; i++)
        if (remora_mark(s, i) == MARK_MINE_SET && remora_position(s, i, at) &&
            (mode == REMORA_LOCATOR ? (int32_t)at[1] == r->y : (int32_t)at[1] >= r->bottom && (int32_t)at[1] <= r->top))
            n++;
    return n;
}

void remora_move(Session *s)
{
    Remora *r = &s->remora;
    uint32_t phases;
    int i;

    if (r->shown && (r->shown_mode == REMORA_MOTION_SCAN || r->shown_mode == REMORA_LOCATOR) &&
        (mines_shown(s, r->shown_mode) & 1))
        r->mine_lit = !r->mine_lit;
    r->shown = r->up != REMORA_OFF;
    if (!r->shown)
        return;
    r->shown_mode = r->mode_changed ? r->prev_mode : r->mode;
    if (r->mode_changed)
        r->phase = 0;
    phases = r->shown_mode == REMORA_INFRARED || r->shown_mode == REMORA_COMMS ? 9 : 13 * remora_beats(s);
    r->shown_phase = r->phase;
    r->phase = (r->phase + 1) % phases;
    r->shown_noise = r->noise && r->shown_mode == REMORA_MOTION_SCAN;
    if (r->shown_noise) {
        r->noise_seed = msvc_seed();
        for (i = 0; i < NOISE_NUMBERS; i++)
            msvc_rand();
    }
}
