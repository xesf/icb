/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * walk.c
 *
 * Plays a game from a list of steps, with nothing but the player's
 * controls: it finds the way, turns, walks, climbs stairs, uses things and
 * chooses icons. To see whether a mission can be played to its end. The
 * steps are described in docs/engine/walk.md.
 */
#include "walk.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/hash.h"
#include "../game/hud.h"
#include "../game/mission.h"
#include "../game/motion.h"
#include "../game/player_moves.h"
#include "../game/start.h"
#include "../script/opnames.h"

#define STEP_MOST 6000   /* frames a step may take: 7 minutes */

typedef struct {
    GameState   game;
    Session     s;
    ScriptFn    table[ICB_OPCODE_COUNT];
    GameScript  gs;
    Hud         hud;
    unsigned    frame;
    unsigned    began, most; /* the frame the step began at, and how many it may take */
    int         over;        /* the mission has ended; its result is in state */
    int32_t     state;
    int         verbose;
    uint8_t     sneak;       /* crouch all the time */
    char        only[128];   /* the player moves only while this holds */
    int32_t     said;        /* hash of the line spoken */
    unsigned    line;        /* of the list of steps */
    const char *file;
    WalkPicture picture;
    WalkCall    call;        /* prints a script's call */
    unsigned    asked;       /* the last frame a script waited for a key in */
    char        traced[32];  /* the object whose calls to print, or "" */
} Walk;

static Walk w;

static ObjectLogic *me(void)
{
    return w.s.player_id < 0 || w.s.logic == NULL ? NULL : &w.s.logic[w.s.player_id];
}

static int32_t object_id(const char *name)
{
    return linked_find_hash(&w.s.objects, hash_string(name));
}

static void movie(void *user, const char *name, int fade, const char *credits, int from)
{
    (void)user, (void)fade, (void)credits, (void)from;
    printf("%6u movie %s\n", w.frame, name);
}

/* What has just been said, once. */
static void tell_speech(void)
{
    int32_t who = -1;

    if (w.s.speech.active && w.s.speech.text_shown && w.s.speech.text != NULL)
        who = (int32_t)hash_string(w.s.speech.text);
    if (who != w.said && who != -1 && w.verbose)
        printf("%6u   %s: %s\n", w.frame,
               w.s.speech.c.speaker >= 0 ? object_name(&w.s.obj[w.s.speech.c.speaker]) : "?", w.s.speech.text);
    w.said = who;
}

static void trace(Session *s, int fn, int argc, const ScriptValue *params)
{
    const char *name = s->game->fn_names[fn];

    if (strcmp(name, "fn_wait_for_control") == 0)
        w.asked = w.frame + 1;

    if (w.traced[0] && strcmp(object_name(&s->obj[s->cur_id]), w.traced) == 0 && strcmp(name, "fn_player") != 0) {
        printf("%6u ", w.frame);
        w.call(s, fn, argc, params);
        putchar('\n');
    }
}

static int holds(const char *what);

/* One frame; 0 when the mission is over. */
static int frame(void)
{
    if (w.over || w.frame - w.began > w.most)
        return 0;
    if (w.only[0] && !holds(w.only))   /* not now: stands still */
        memset(w.game.controls, 0, sizeof(w.game.controls));
    w.s.trace = trace;
    session_frame(&w.s);
    w.frame++;
    if (w.game.movie[0])
        movie(NULL, w.game.movie, 0, NULL, 0);
    w.game.movie[0] = '\0';
    tell_speech();
    if (w.game.mission_over) {
        w.state = mission_player_state(&w.s);
        printf("%6u the mission is over: %d\n", w.frame, (int)w.state);
        w.game.mission_over = 0;
        w.over = 1;
        return 0;
    }
    if (w.game.change_session)
        printf("%6u to the session %s, by %s\n", w.frame, w.game.next_session, w.game.arrival);
    if (game_change_session(&w.game, &w.s) < 0) {
        w.over = 1;
        w.state = -1;
        return 0;
    }
    return 1;
}

static void release(void)
{
    memset(w.game.controls, 0, sizeof(w.game.controls));
    w.game.controls[PCTRL_CROUCH] = w.sneak;
}

static void press(int control)
{
    w.game.controls[control] = 1;
}

static int on_stairs(void)
{
    int32_t state = w.s.player.state;

    return w.game.el_dorado ? state >= ED_PLAYER_STAIRS && state <= ED_PLAYER_LADDER_OFF_FOOT
                            : state >= PLAYER_STAIRS && state <= PLAYER_LADDER_SLIDE;
}

/* Crouching or creeping: the engine does not count that as its own logic
 * running, so whether a script has the player is not known. */
static int crouches(void)
{
    int32_t state = w.s.player.state;

    return w.sneak && (w.game.el_dorado ? state == ED_PLAYER_CREEPING || state == ED_PLAYER_CROUCHED
                                        : state == PLAYER_CREEPING || state == PLAYER_CROUCHED);
}

/* The player can be moved: its own logic runs, and no menu is open. */
static int is_free(void)
{
    const ObjectLogic *L = me();

    return !on_stairs() && L != NULL && L->mega != NULL && (w.s.player.moved || crouches()) && !w.game.menu.active;
}

/* Lets go of everything until the player can move again (for 4 frames, as
 * a script can hand over to another). */
static int wait_free(unsigned most)
{
    int n = 0;

    for (; most > 0; most--) {
        release();
        if (on_stairs())   /* got on by accident: off at the end */
            press(PCTRL_UP);
        n = is_free() ? n + 1 : 0;
        if (n >= 4)
            return 1;
        if (!frame())
            return w.over;
    }
    return 0;
}

static double wrap(double a)
{
    a = fmod(a, 1.0);
    return a > 0.5 ? a - 1.0 : a < -0.5 ? a + 1.0 : a;
}

/* --- the way ---------------------------------------------------------- */

/* The floors of one height as a grid: the engine's own route builder looks
 * only at the walls near a character, which is not enough to cross a town. */
#define CELL      8
#define GRID      1200
#define WAY_MAX   128
#define KEEP_OFF  21.5f   /* the player stops 20 from a wall */
#define KEEP_WIDE 48.0f   /* and is better off this far */
#define KEEP_TIGHT 15.0f  /* a cell this near may still hold a way between */
#define KEEP_LEAST 20.1f  /* two walls, at a point that is this far off */
#define LINE_MAX  8192

typedef struct {
    int     n, at;
    float   p[WAY_MAX][2];
    uint8_t exact[WAY_MAX];   /* between two walls: go to the very point */
} Way;

static struct {
    float    x0, z0;
    int      w, h;
    uint8_t  shut[GRID * GRID];    /* 0 open, 1 near a wall, 2 tight, 3 shut */
    BarrierLine line[LINE_MAX];
    int      line_n;
    int32_t  cost[GRID * GRID];
    int32_t  from[GRID * GRID];
    uint8_t  done[GRID * GRID];
    int32_t  heap[GRID * GRID * 2];
    int32_t  heap_n;
    unsigned frame;
    float    y;
    int      made;
} grid;

static float line_distance(const BarrierLine *b, float x, float z)
{
    float dx = b->x2 - b->x1, dz = b->z2 - b->z1, len = dx * dx + dz * dz, t;

    t = len > 0.0f ? ((x - b->x1) * dx + (z - b->z1) * dz) / len : 0.0f;
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return hypotf(x - b->x1 - t * dx, z - b->z1 - t * dz);
}

static int column(float x)
{
    return (int)((x - grid.x0) / CELL);
}

static int row(float z)
{
    return (int)((z - grid.z0) / CELL);
}

static void shut_line(uint32_t id, float y)
{
    BarrierLine b;
    int c, r, c0, c1, r0, r1;

    if (!barriers_get_line(&w.s.barriers, id, &b) || fabsf(y - b.bottom) > 100.0f || b.type == 7 || b.type == 8)
        return;
    if (grid.line_n < LINE_MAX)
        grid.line[grid.line_n++] = b;
    c0 = column(fminf(b.x1, b.x2) - KEEP_WIDE), c1 = column(fmaxf(b.x1, b.x2) + KEEP_WIDE);
    r0 = row(fminf(b.z1, b.z2) - KEEP_WIDE), r1 = row(fmaxf(b.z1, b.z2) + KEEP_WIDE);
    for (r = r0 < 0 ? 0 : r0; r <= r1 && r < grid.h; r++)
        for (c = c0 < 0 ? 0 : c0; c <= c1 && c < grid.w; c++) {
            float d = line_distance(&b, grid.x0 + (c + 0.5f) * CELL, grid.z0 + (r + 0.5f) * CELL);
            uint8_t *cell = &grid.shut[r * GRID + c];

            if (d < KEEP_TIGHT)
                *cell = 3;
            else if (d < KEEP_OFF && *cell < 2)
                *cell = 2;
            else if (d < KEEP_WIDE && *cell == 0)
                *cell = 1;
        }
}

/* The point nearest the middle in a tight cell; 0 when nobody fits there. */
static int tight_point(int32_t cell, float *px, float *pz)
{
    const BarrierLine *near[16];
    float x = grid.x0 + (cell % GRID + 0.5f) * CELL, z = grid.z0 + (cell / GRID + 0.5f) * CELL, best = 0.0f;
    int i, j, k, n = 0;

    for (i = 0; i < grid.line_n && n < 16; i++)
        if (line_distance(&grid.line[i], x, z) < KEEP_OFF + CELL)
            near[n++] = &grid.line[i];
    for (i = -6; i <= 6; i++)
        for (j = -6; j <= 6; j++) {
            float d = 1e9f;

            for (k = 0; k < n; k++)
                d = fminf(d, line_distance(near[k], x + i, z + j));
            if (d > best)
                best = d, *px = x + i, *pz = z + j;
        }
    return best >= KEEP_LEAST;
}

static void make_grid(float y)
{
    static uint8_t moves[BARRIER_TABLE_MAX * 8];
    const Barriers *b = &w.s.barriers;
    float x1 = 1e9f, z1 = 1e9f, x2 = -1e9f, z2 = -1e9f;
    uint32_t i, n, ids[512];
    int c, r;

    if (grid.made && grid.frame == w.frame && grid.y == y)
        return;
    grid.made = 1, grid.frame = w.frame, grid.y = y;
    for (i = 0; i < w.s.floors.count; i++) {
        FloorRect f = floors_rect(&w.s.floors, i);

        if (fabsf(f.y - y) < 1.0f) {
            x1 = fminf(x1, f.x1), z1 = fminf(z1, f.z1);
            x2 = fmaxf(x2, f.x2), z2 = fmaxf(z2, f.z2);
        }
    }
    grid.x0 = x1 - 20.0f, grid.z0 = z1 - 20.0f;
    grid.w = x2 < x1 ? 0 : (int)((x2 - x1 + 40.0f) / CELL) + 1;
    grid.h = x2 < x1 ? 0 : (int)((z2 - z1 + 40.0f) / CELL) + 1;
    if (grid.w > GRID || grid.h > GRID)
        fprintf(stderr, "walk: the floors are too wide\n");
    grid.w = grid.w > GRID ? GRID : grid.w, grid.h = grid.h > GRID ? GRID : grid.h;
    for (r = 0; r < grid.h; r++)
        memset(grid.shut + r * GRID, 3, (size_t)grid.w);
    grid.line_n = 0;
    for (i = 0; i < w.s.floors.count; i++) {
        FloorRect f = floors_rect(&w.s.floors, i);

        if (fabsf(f.y - y) < 1.0f)
            for (r = row(f.z1 - 18.0f) < 0 ? 0 : row(f.z1 - 18.0f); r <= row(f.z2 + 18.0f) && r < grid.h; r++)
                for (c = column(f.x1 - 18.0f) < 0 ? 0 : column(f.x1 - 18.0f); c <= column(f.x2 + 18.0f) && c < grid.w; c++)
                    grid.shut[r * GRID + c] = 0;
    }
    /* Walls, but those of props only as the props are now. */
    memset(moves, 0, sizeof(moves));
    for (i = 0; i < b->table_used; i++)
        if (b->table[i] < sizeof(moves))
            moves[b->table[i]] = 1;
    for (i = 0; i < b->data_count; i++)
        if (i >= sizeof(moves) || !moves[i])
            shut_line(i, y);
    for (i = 0; i < b->slice_count; i++)
        if (y + 1.0f >= b->slice_bottom[i] && y <= b->slice_top[i]) {
            n = barriers_add_props(b, i, w.s.prop_state, ids, 0, 512);
            while (n > 0)
                shut_line(ids[--n], y);
        }
}

/* The nearest open cell to a point, at most 96 off; -1. */
static int open_cell(float x, float z)
{
    int c0 = column(x), r0 = row(z), c, r, best = -1;
    float d, least = 1e9f;

    for (r = r0 - 96 / CELL; r <= r0 + 96 / CELL; r++)
        for (c = c0 - 96 / CELL; c <= c0 + 96 / CELL; c++)
            if (r >= 0 && r < grid.h && c >= 0 && c < grid.w && grid.shut[r * GRID + c] < 2 &&
                (d = hypotf((float)(r - r0), (float)(c - c0))) < least) {
                least = d;
                best = r * GRID + c;
            }
    return best;
}

static void heap_put(int32_t cell)
{
    int32_t i = grid.heap_n++;

    while (i > 0 && grid.cost[grid.heap[(i - 1) / 2]] > grid.cost[cell]) {
        grid.heap[i] = grid.heap[(i - 1) / 2];
        i = (i - 1) / 2;
    }
    grid.heap[i] = cell;
}

static int32_t heap_take(void)
{
    int32_t top = grid.heap[0], last = grid.heap[--grid.heap_n], i = 0, k;

    while ((k = 2 * i + 1) < grid.heap_n) {
        if (k + 1 < grid.heap_n && grid.cost[grid.heap[k + 1]] < grid.cost[grid.heap[k]])
            k++;
        if (grid.cost[grid.heap[k]] >= grid.cost[last])
            break;
        grid.heap[i] = grid.heap[k];
        i = k;
    }
    grid.heap[i] = last;
    return top;
}

/* Whether the straight line between two cells is open; wide: and not near a
 * wall either. */
static int straight(int32_t a, int32_t b, int wide)
{
    float r0 = (float)(a / GRID), c0 = (float)(a % GRID), r1 = (float)(b / GRID), c1 = (float)(b % GRID);
    int k, n = (int)(2.0f * hypotf(r1 - r0, c1 - c0)) + 1;

    for (k = 0; k <= n; k++) {
        int r = (int)(r0 + (r1 - r0) * k / n + 0.5f), c = (int)(c0 + (c1 - c0) * k / n + 0.5f);

        if (grid.shut[r * GRID + c] >= (wide ? 1 : 2))
            return 0;
    }
    return 1;
}

/* The points on the way from one place to another at the height y; tight:
 * also through gaps that are just wide enough. */
static int find_way_by(float fx, float y, float fz, float tx, float tz, Way *way, int tight)
{
    static const int dr[8] = { 0, 0, 1, -1, 1, 1, -1, -1 }, dc[8] = { 1, -1, 0, 0, 1, -1, 1, -1 };
    static int32_t cells[GRID * GRID];
    int32_t from, to, cell, n = 0, i, k;

    way->n = way->at = 0;
    make_grid(y);
    from = open_cell(fx, fz), to = open_cell(tx, tz);
    if (from < 0 || to < 0)
        return 0;
    for (i = 0; i < grid.h; i++) {
        memset(grid.done + i * GRID, 0, (size_t)grid.w);
        memset(grid.cost + i * GRID, 0x7f, (size_t)grid.w * sizeof(grid.cost[0]));
    }
    grid.heap_n = 0;
    grid.cost[from] = 0;
    grid.from[from] = -1;
    heap_put(from);
    while (grid.heap_n > 0 && !grid.done[to]) {
        cell = heap_take();
        if (grid.done[cell])
            continue;
        grid.done[cell] = 1;
        for (k = 0; k < 8; k++) {
            int r = cell / GRID + dr[k], c = cell % GRID + dc[k];
            int32_t next = r * GRID + c, cost;

            float px, pz;

            if (r < 0 || r >= grid.h || c < 0 || c >= grid.w || grid.shut[next] == 3 || grid.done[next] ||
                (k >= 4 && (grid.shut[cell / GRID * GRID + c] >= 2 || grid.shut[r * GRID + cell % GRID] >= 2)) ||
                (grid.shut[next] == 2 && (!tight || !tight_point(next, &px, &pz))))
                continue;
            cost = grid.cost[cell] + (k < 4 ? 10 : 14) * (grid.shut[next] == 2 ? 20 : grid.shut[next] ? 3 : 1);
            if (cost < grid.cost[next] && grid.heap_n < GRID * GRID * 2 - 1) {
                grid.cost[next] = cost;
                grid.from[next] = cell;
                heap_put(next);
            }
        }
    }
    if (!grid.done[to])
        return 0;
    for (cell = to; cell >= 0; cell = grid.from[cell])
        cells[n++] = cell;
    /* From the start (the last), as far as can be seen each time. */
    for (i = n - 1; i > 0 && way->n < WAY_MAX;) {
        if (grid.shut[cells[i - 1]] == 2) {
            float px = 0, pz = 0;

            tight_point(cells[--i], &px, &pz);
            if (way->n > 0 && way->exact[way->n - 1] &&
                hypotf(way->p[way->n - 1][0] - px, way->p[way->n - 1][1] - pz) < 6.0f)
                continue;
            way->p[way->n][0] = px, way->p[way->n][1] = pz;
            way->exact[way->n++] = 1;
            continue;
        }
        for (k = 0; k < i - 1; k++)
            if (straight(cells[i], cells[k], 1))
                break;
        if (k == i - 1)   /* close to a wall: as far as fits */
            for (k = i - 1; k > 0 && straight(cells[i], cells[k - 1], 0); k--)
                ;
        i = k;
        way->exact[way->n] = 0;
        way->p[way->n][0] = grid.x0 + (cells[i] % GRID + 0.5f) * CELL;
        way->p[way->n][1] = grid.z0 + (cells[i] / GRID + 0.5f) * CELL;
        way->n++;
    }
    if (way->n == 0)
        way->n = 1;
    if (hypotf(tx - (grid.x0 + (to % GRID + 0.5f) * CELL), tz - (grid.z0 + (to / GRID + 0.5f) * CELL)) < 1.5f * CELL)
        way->p[way->n - 1][0] = tx, way->p[way->n - 1][1] = tz;
    else if (n == 1)
        way->p[0][0] = grid.x0 + (to % GRID + 0.5f) * CELL, way->p[0][1] = grid.z0 + (to / GRID + 0.5f) * CELL;
    return way->n;
}

static int find_way(float fx, float y, float fz, float tx, float tz, Way *way)
{
    return find_way_by(fx, y, fz, tx, tz, way, 0) || find_way_by(fx, y, fz, tx, tz, way, 1);
}

static void tell_way(const Way *way)
{
    int i;

    if (!w.verbose)
        return;
    printf("%6u way from %.0f %.0f:", w.frame, me()->mega->x, me()->mega->z);
    for (i = 0; i < way->n; i++)
        printf(" (%.0f %.0f)", way->p[i][0], way->p[i][1]);
    putchar('\n');
}

/* Turns towards pan, a frame's worth; how far off it is. */
static double steer(double pan)
{
    double d = wrap(pan - me()->pan);

    if (fabs(d) > 0.012)
        press(d > 0 ? PCTRL_LEFT : PCTRL_RIGHT);
    return d;
}

static int face(double pan, double within)
{
    unsigned k;

    for (k = 0; k < 200; k++) {
        release();
        if (!is_free()) {
            if (!frame())
                return w.over;
            continue;
        }
        if (fabs(steer(pan)) <= within) {
            release();
            frame();
            return 1;
        }
        if (!frame())
            return w.over;
    }
    return 0;
}

/* Walks to (x, z) at the height it is on, to within `near`. 0 when there
 * is no way, or it gets stuck. */
static int walk_to(float x, float z, float near, int run)
{
    Way way;
    unsigned k, stuck = 0, tries = 0, back = 0;
    float px = 0, pz = 0, lx = me()->mega->x, lz = me()->mega->z;
    float y = me()->mega->y;

    if (!find_way(me()->mega->x, y, me()->mega->z, x, z, &way))
        return 0;
    tell_way(&way);
    for (k = 0; k < 6000; k++) {
        const Mega *m;
        float tx, tz, dx, dz, dist, last;
        double off;

        release();
        if (me() == NULL || (m = me()->mega) == NULL)
            return 0;
        if (on_stairs() || m->y != y)
            return 1;   /* it has taken some stairs */
        if (hypotf(m->x - lx, m->z - lz) > 300.0f)
            return 1;   /* a way out has taken it elsewhere */
        lx = m->x, lz = m->z;
        if (!is_free()) {
            if (!frame())
                return w.over;
            continue;
        }
        if (k % 24 == 23) {   /* pushed aside, or a door has moved */
            Way fresh;

            if (find_way(m->x, y, m->z, x, z, &fresh))
                way = fresh;
        }
        last = hypotf(x - m->x, z - m->z);
        if (last <= near && way.at >= way.n - 1)
            break;
        tx = way.p[way.at][0], tz = way.p[way.at][1];
        dx = tx - m->x, dz = tz - m->z;
        dist = hypotf(dx, dz);
        if (dist < (way.exact[way.at] ? 4.0f : 22.0f) && way.at < way.n - 1) {
            way.at++;
            continue;
        }
        if (dist < 12.0f)
            break;
        off = steer(direction_of(dz, dx));
        if (fabs(off) < 0.06 || (fabs(off) < 0.12 && dist > 150.0f)) {
            press(PCTRL_UP);
            if (w.sneak && fabs(off) < 0.03)
                w.game.controls[PCTRL_LEFT] = w.game.controls[PCTRL_RIGHT] = 0;
            if (run && !w.sneak && dist > 200.0f && fabs(off) < 0.04)
                press(PCTRL_RUN);
        }
        if (stuck % 12 >= 10)   /* after a bump, forward must be let go */
            w.game.controls[PCTRL_UP] = w.game.controls[PCTRL_RUN] = 0;
        if (back > 0) {   /* off a wall */
            back--;
            release();
            press(PCTRL_DOWN);
        }
        if (!frame())
            return w.over;
        if (hypotf(me()->mega->x - px, me()->mega->z - pz) > 25.0f) {
            px = me()->mega->x, pz = me()->mega->z;
            stuck = 0;
        } else if ((!w.only[0] || holds(w.only)) && ++stuck > 60) {
            stuck = 0;
            back = 8;
            if (++tries > 8 || !find_way(me()->mega->x, y, me()->mega->z, x, z, &way))
                return 0;
            tell_way(&way);
        }
    }
    release();
    if (!frame())
        return w.over;
    return on_stairs() || hypotf(me()->mega->x - lx, me()->mega->z - lz) > 300.0f || hypotf(x - me()->mega->x, z - me()->mega->z) <= near + 25.0f;
}

/* The place before stairs or a ladder, from where to take them. */
static void before(const Stair *t, float far, float *x, float *z)
{
    double a = t->pan * 6.283185307179586;

    *x = t->x - (float)sin(a) * far;
    *z = t->z - (float)cos(a) * far;
}

/* Up or down the stairs or the ladder i: to its foot, onto it, to the end. */
static int take_stairs(uint32_t i, int run)
{
    const Stair *t = &w.s.stairs.s[i];
    unsigned k;
    float x, z;
    Way way;

    before(t, 60.0f, &x, &z);
    if (!find_way(me()->mega->x, t->y, me()->mega->z, x, z, &way))
        x = t->x, z = t->z;
    if (!walk_to(x, z, 25.0f, run))
        return 0;
    if (!on_stairs() && me()->mega->y == t->y && !face(t->pan, 0.03))
        return 0;
    for (k = 0; k < 1500; k++) {
        const Stairs *all = &w.s.stairs;
        uint32_t to = t->partner;

        release();
        if (is_free() && to < all->count && fabsf(me()->mega->y - all->s[to].y) < 1.0f)
            return 1;   /* off the last step */
        if (on_stairs())
            press(t->up || t->is_stair ? PCTRL_UP : PCTRL_DOWN);
        else if (is_free())
            press(PCTRL_UP);
        if (!frame())
            return w.over;
    }
    return 0;
}

/* Which stairs to take first on the way to (x, y, z); -1 when none is
 * needed, -2 when there is no way. */
static int first_stairs(float x, float y, float z)
{
    const Stairs *t = &w.s.stairs;
    int from[STAIR_MAX], queue[STAIR_MAX], head = 0, tail = 0;
    uint32_t i;
    float bx, bz;
    Way way;
    const Mega *m = me()->mega;

    if (fabsf(m->y - y) < 1.0f && find_way(m->x, m->y, m->z, x, z, &way))
        return -1;
    memset(from, -1, sizeof(from));
    for (i = 0; i < t->count; i++)
        if (t->s[i].live && fabsf(t->s[i].y - m->y) < 1.0f && t->s[i].partner < t->count &&
            (before(&t->s[i], 45.0f, &bx, &bz), find_way(m->x, m->y, m->z, bx, bz, &way))) {
            from[i] = (int)i;
            queue[tail++] = (int)i;
        }
    while (head < tail) {
        int k = queue[head++];
        const Stair *end = &t->s[t->s[k].partner];
        float ex, ez;

        before(end, 45.0f, &ex, &ez);

        if (fabsf(end->y - y) < 1.0f && find_way(ex, end->y, ez, x, z, &way))
            return from[k];
        for (i = 0; i < t->count; i++)
            if (from[i] < 0 && t->s[i].live && fabsf(t->s[i].y - end->y) < 1.0f && t->s[i].partner < t->count &&
                (before(&t->s[i], 45.0f, &bx, &bz), find_way(ex, end->y, ez, bx, bz, &way))) {
                from[i] = from[k];
                queue[tail++] = (int)i;
            }
    }
    return -2;
}

static int go(float x, float y, float z, float near, int run)
{
    int k;

    for (k = 0; k < 12; k++) {
        int i;

        if (!wait_free(3000))
            return 0;
        if (w.over)
            return 1;
        i = first_stairs(x, y, z);
        if (i == -2)
            return 0;
        if (i == -1)
            return walk_to(x, z, near, run);
        if (w.verbose)
            printf("%6u by the stairs %s\n", w.frame, object_name(&w.s.obj[w.s.stairs.s[i].owner]));
        if (!take_stairs((uint32_t)i, run))
            return 0;
    }
    return 0;
}

/* --- things ----------------------------------------------------------- */

static int place_of(int32_t id, float *x, float *y, float *z)
{
    const ObjectLogic *L = &w.s.logic[id];

    *x = L->mega ? L->mega->x : L->prop_x;
    *y = L->mega ? L->mega->y : L->prop_y;
    *z = L->mega ? L->mega->z : L->prop_z;
    return L->mega != NULL || L->position_set;
}

/* The height of the floor a thing is on. */
static float level_of(int32_t id)
{
    const ObjectLogic *L = &w.s.logic[id];

    if (L->mega)
        return L->mega->y;
    if (L->floor >= 0 && (uint32_t)L->floor < w.s.floors.count)
        return floors_rect(&w.s.floors, (uint32_t)L->floor).y;
    return me()->mega->y;
}

/* Turns to a thing, the way it faces or towards it, to have it as the
 * player's target. */
static int face_it(int32_t id)
{
    const Player *p = &w.s.player;
    unsigned turn;

    for (turn = 0; turn < 3; turn++) {
        const ObjectLogic *L = &w.s.logic[id];
        float x, y, z;
        double pan;

        place_of(id, &x, &y, &z);
        pan = direction_of(z - me()->mega->z, x - me()->mega->x);
        if (!L->mega && turn == 0)
            pan = L->prop_pan;
        if (!wait_free(2000) || !face(pan, 0.03))
            return 0;
        if (w.over || (p->has_target && p->target == id))
            return 1;
        frame();
        if (p->has_target && p->target == id)
            return 1;
    }
    return 0;
}

/* For a thing used from any side: the nearest place about it that can be
 * got to. */
static int go_beside(int32_t id, int run)
{
    static const float far[] = { 70.0f, 110.0f, 160.0f };
    const ObjectLogic *L = &w.s.logic[id];
    float x, y, z, best = 1e9f, bx = 0, bz = 0;
    int i, k;

    place_of(id, &x, &y, &z);
    for (i = 0; i < 3 && best == 1e9f; i++)
        for (k = 0; k < 16; k++) {
            float px = x + far[i] * (float)sin(k * 0.39269908169872414), pd;
            float pz = z + far[i] * (float)cos(k * 0.39269908169872414);
            Way way;

            if ((L->interact_flags & 4) && far[i] >= (float)L->interact_radius)
                continue;
            make_grid(level_of(id));
            if (row(pz) < 0 || row(pz) >= grid.h || column(px) < 0 || column(px) >= grid.w ||
                grid.shut[row(pz) * GRID + column(px)] >= 2)
                continue;
            pd = hypotf(px - me()->mega->x, pz - me()->mega->z);
            if (pd < best && (level_of(id) != me()->mega->y ||
                              find_way(me()->mega->x, me()->mega->y, me()->mega->z, px, pz, &way)))
                best = pd, bx = px, bz = pz;
        }
    return best < 1e9f && go(bx, level_of(id), bz, 15.0f, run);
}

/* Goes where the player's target is id. */
static int aim_at(int32_t id, int run)
{
    static const float far[] = { 70.0f, 45.0f, 100.0f, 140.0f, 200.0f, 25.0f };
    const Player *p = &w.s.player;
    unsigned i;

    if (is_free() && p->has_target && p->target == id)
        return 1;
    if (!w.s.logic[id].mega && (w.s.logic[id].interact_flags & 6) && go_beside(id, run) && (w.over || face_it(id)))
        return 1;
    for (i = 0; i < sizeof(far) / sizeof(far[0]); i++) {
        const ObjectLogic *L = &w.s.logic[id];
        float x, y, z, tx, tz;

        place_of(id, &x, &y, &z);
        if (L->mega) {
            float dx = me()->mega->x - x, dz = me()->mega->z - z, d = hypotf(dx, dz);

            if (d < 1.0f)
                d = 1.0f;
            tx = x + dx / d * (far[i] + 40.0f), tz = z + dz / d * (far[i] + 40.0f);
            if (!go(tx, level_of(id), tz, 20.0f, run) && !go(x, level_of(id), z, far[i] + 60.0f, run))
                continue;
        } else {
            double a = L->prop_pan * 6.283185307179586;

            tx = x - (float)sin(a) * far[i], tz = z - (float)cos(a) * far[i];
            if (!go(tx, level_of(id), tz, 15.0f, run) && !go(x, level_of(id), z, far[i], run))
                continue;
        }
        if (w.over || face_it(id))
            return 1;
    }
    return face_it(id);   /* out of reach: from here, then */
}

/* El Dorado takes interact as "skip this line" while anybody speaks. */
static void silence(void)
{
    unsigned k, n = 0;

    release();
    for (k = 0; k < 600 && n < 3; k++) {
        n = w.s.speech.text_shown ? 0 : n + 1;
        if (!frame())
            return;
    }
}

/* Whether the player soon does something by itself. */
static int something_happens(void)
{
    int k;

    for (k = 0; k < 12; k++)
        if (!frame() || !is_free())
            return 1;
    return 0;
}

/* Presses interact and waits until something comes of it. */
static int use(int32_t id, int run)
{
    int k, done;

    for (k = 0; k < 6; k++) {
        if (!wait_free(3000) || !aim_at(id, run))
            return 0;
        silence();
        if (w.over)
            return 1;
        if (!w.s.player.has_target || w.s.player.target != id)
            continue;
        press(PCTRL_INTERACT);
        done = something_happens();
        release();
        if (done)
            return 1;
    }
    return 0;
}

/* El Dorado's stepping stones: things called jump01 and so on, each used to
 * jump the way it faces. Which to use first to get to (x, z); -1 when none is
 * needed, -2 when there is no way. */
#define JUMP_LENGTH 265.0f

static int first_jump(float x, float z)
{
    static int from[256], queue[256];
    static float at[256][2];
    const Mega *m = me()->mega;
    int head = 0, tail = 0, k = -1;
    uint32_t i, n = w.s.count < 256 ? w.s.count : 256;
    float px = m->x, pz = m->z;
    Way way;

    memset(from, -1, sizeof(from));
    for (;;) {
        if (find_way(px, m->y, pz, x, z, &way))
            return k < 0 ? -1 : from[k];
        for (i = 0; i < n; i++) {
            const ObjectLogic *L = &w.s.logic[i];
            double a = L->prop_pan * 6.283185307179586;

            if (from[i] >= 0 || !L->interact || strncmp(object_name(&w.s.obj[i]), "jump", 4) != 0 ||
                !find_way(px, m->y, pz, L->prop_x, L->prop_z, &way))
                continue;
            from[i] = k < 0 ? (int)i : from[k];
            at[i][0] = L->prop_x + (float)sin(a) * JUMP_LENGTH;
            at[i][1] = L->prop_z + (float)cos(a) * JUMP_LENGTH;
            queue[tail++] = (int)i;
        }
        if (head == tail)
            return -2;
        k = queue[head++];
        px = at[k][0], pz = at[k][1];
    }
}

static int cross(float x, float z, int run)
{
    int32_t who = w.s.player_id;
    int k, i;

    for (k = 0; k < 40; k++) {
        if (!wait_free(3000))
            return 0;
        if (w.over || w.s.player_id != who)   /* it is the friend's turn */
            return 1;
        w.began = w.frame;
        i = first_jump(x, z);
        if (i == -2)
            return 0;
        if (i == -1)
            return go(x, me()->mega->y, z, 25.0f, run);
        if (w.verbose)
            printf("%6u over %s\n", w.frame, object_name(&w.s.obj[i]));
        if (!use(i, run))
            return 0;
    }
    return 0;
}

/* Moves the open menu's cursor to the icon and chooses it. */
static int choose(const char *icon)
{
    IconMenu *m = &w.game.menu;
    unsigned k;

    release();
    for (k = 0; k < 3000 && !m->active; k++)
        if (!frame())
            return 0;
    for (k = 0; k < 400; k++) {
        if (!m->active)
            return 0;
        release();
        if (icons_find(m->list, icon) < 0)
            return 0;
        if (m->scrolling == 0 && strcmp(m->list->icon[m->cursor], icon) == 0) {
            frame();
            press(PCTRL_INTERACT);
            for (k = 0; k < 60 && m->active; k++)
                if (!frame())
                    return w.over;
            release();
            return !m->active;
        }
        if (m->scrolling == 0)
            press(PCTRL_RIGHT);
        if (!frame())
            return w.over;
    }
    return 0;
}

static int open_inventory(void)
{
    unsigned k;

    if (!wait_free(3000))
        return 0;
    for (k = 0; k < 20 && !w.game.menu.active; k++) {
        release();
        if (k % 4 < 2)
            press(PCTRL_INVENTORY);
        if (!frame())
            return w.over;
    }
    release();
    frame();
    return w.game.menu.active != 0;
}

/* Uses an icon of the inventory on something. */
static int give(const char *icon, int32_t id, int run)
{
    int k;

    for (k = 0; k < 6; k++) {
        if (!wait_free(3000) || !aim_at(id, run))
            return 0;
        silence();
        if (w.over)
            return 1;
        if (!w.s.player.has_target || w.s.player.target != id)
            continue;
        if (!open_inventory() || !choose(icon))
            return 0;
        if (something_happens())
            return 1;
    }
    return 0;
}

static void tell_icons(const IconList *l)
{
    uint32_t i;

    for (i = 0; l && i < l->icons; i++)
        printf(" %s", l->icon[i]);
    putchar('\n');
}

/* El Dorado's dice game, to its end: the likelier guess, and one peseta. */
static int play_dice(void)
{
    const Dice *d = &w.s.dice;
    unsigned k;

    for (k = 0; k < 1500 && !d->up; k++)
        if (!frame())
            return w.over;
    for (k = 0; d->up && d->up != DICE_CLOSING; k++) {
        int lower = d->total > 7;

        release();
        w.began = w.frame;   /* it takes its time */
        if (k > 60000)
            return 0;
        if (k % 4 == 0) {
            if (d->tulio == 2 && d->cursor != (lower ? DICE_ICON_LOWER : DICE_ICON_HIGHER))
                press(lower ? PCTRL_RIGHT : PCTRL_LEFT);
            else if (d->tulio == 2 || d->tulio == 6)
                press(PCTRL_INTERACT);
        }
        if (!frame())
            return w.over;
    }
    release();
    return 1;
}

/* --- the steps -------------------------------------------------------- */

static void where(void)
{
    const ObjectLogic *L = me();
    uint32_t i;

    if (L == NULL || L->mega == NULL) {
        printf("%6u no player\n", w.frame);
        return;
    }
    printf("%6u %s at %.0f %.0f %.0f pan %.3f floor %d state %d %s, camera %s, target %s\n", w.frame,
           object_name(&w.s.obj[w.s.player_id]), L->mega->x, L->mega->y, L->mega->z, L->pan, (int)L->floor,
           (int)w.s.player.state, is_free() ? "free" : "held", w.s.cameras.set.path,
           w.s.player.has_target ? object_name(&w.s.obj[w.s.player.target]) : "none");
    for (i = 0; i < ICON_LISTS; i++)
        if (w.game.icons.list[i].icons && strcmp(w.game.icons.list[i].name, "DELETED_LIST") != 0) {
            printf("       %s:", w.game.icons.list[i].name);
            tell_icons(&w.game.icons.list[i]);
        }
    if (w.game.menu.active) {
        printf("       to choose from:");
        tell_icons(w.game.menu.list);
    }
}

/* The walls about a point, 16 a letter: # shut, . near one. */
static void map(float x, float z)
{
    int c, r, c0, r0;

    make_grid(me()->mega->y);
    c0 = column(x), r0 = row(z);
    for (r = r0 + 48; r >= r0 - 48; r -= 2) {   /* every other cell */
        printf("       ");
        for (c = c0 - 96; c <= c0 + 96; c += 2) {
            int k = r < 0 || c < 0 || r >= grid.h || c >= grid.w ? 3 : grid.shut[r * GRID + c];

            putchar(r == r0 && c == c0 ? '@' : k == 3 ? '#' : k == 2 ? '+' : k ? '.' : ' ');
        }
        putchar('\n');
    }
}

/* What there is to use now. */
static void around(void)
{
    uint32_t i;

    for (i = 0; i < w.s.count; i++) {
        const ObjectLogic *L = &w.s.logic[i];
        float x, y, z;

        if (!L->interact || L->status == OBJ_STATUS_HELD)
            continue;
        place_of((int32_t)i, &x, &y, &z);
        printf("       %-28s %6.0f %5.0f %6.0f pan %.3f floor %d%s\n", object_name(&w.s.obj[i]), x, y, z,
               L->mega ? L->pan : L->prop_pan, (int)L->floor, L->mega ? " (somebody)" : "");
    }
}

static void tell_floors(void)
{
    uint32_t i;

    for (i = 0; i < w.s.floors.count; i++) {
        FloorRect f = floors_rect(&w.s.floors, i);
        const char *name = linked_name(&w.s.floors.file, i);

        printf("       %3u %-34s x %6.0f to %6.0f z %6.0f to %6.0f y %4.0f\n", i, name ? name : "?", f.x1, f.x2,
               f.z1, f.z2, f.y);
    }
}

static void tell_stairs(void)
{
    const Stairs *t = &w.s.stairs;
    uint32_t i;
    Way way;

    for (i = 0; i < t->count; i++)
        printf("       %2u %-24s at %.0f %.0f %.0f %s%s to %u pan %.3f%s\n", i, object_name(&w.s.obj[t->s[i].owner]), t->s[i].x,
               t->s[i].y, t->s[i].z, t->s[i].is_stair ? "stairs" : "ladder", t->s[i].live ? "" : " (off)",
               t->s[i].partner, t->s[i].pan,
               t->s[i].y == me()->mega->y &&
                       find_way(me()->mega->x, me()->mega->y, me()->mega->z, t->s[i].x, t->s[i].z, &way)
                   ? ", in reach" : "");
}

/* "object.variable=value", "global.name=value", "session=key", "free",
 * "menu", "over", "player=object", "has=icon"; a "!" before turns it round; "&" between two asks for both. */
static int holds(const char *what)
{
    const char *and = strchr(what, '&');
    char name[128], *eq, *dot;
    int no = what[0] == '!', yes = 0;
    int32_t v, id;

    snprintf(name, sizeof(name), "%.*s", and ? (int)(and - what) - no : (int)sizeof(name) - 1, what + no);
    if (and && !holds(and + 1))
        return 0;
    eq = strchr(name, '=');
    if (eq)
        *eq++ = '\0';
    dot = strchr(name, '.');
    if (strcmp(name, "free") == 0) {
        yes = is_free();
    } else if (strcmp(name, "asked") == 0) {
        yes = w.asked == w.frame && w.frame > 0;
    } else if (strcmp(name, "menu") == 0) {
        yes = w.game.menu.active != 0;
    } else if (strcmp(name, "over") == 0) {
        yes = w.over;
    } else if (strcmp(name, "session") == 0 && eq) {
        yes = strstr(w.s.dir, eq) != NULL;
    } else if (strcmp(name, "camera") == 0 && eq) {
        yes = strstr(w.s.cameras.set.path, eq) != NULL;
    } else if (strcmp(name, "player") == 0 && eq) {
        yes = w.s.player_id >= 0 && strcmp(object_name(&w.s.obj[w.s.player_id]), eq) == 0;
    } else if (strcmp(name, "has") == 0 && eq) {
        uint32_t i;

        for (i = 0; i < ICON_LISTS; i++)
            yes |= w.game.icons.list[i].icons && strcmp(w.game.icons.list[i].name, "DELETED_LIST") != 0 &&
                   icons_find(&w.game.icons.list[i], eq) >= 0;
    } else if (dot && eq) {
        *dot++ = '\0';
        if (strcmp(name, "global") == 0) {
            yes = globals_get(&w.game.globals, hash_string(dot), dot, 0) == atoi(eq);
        } else if ((id = object_id(name)) >= 0 && (v = object_var_find(&w.s.obj[id], dot)) >= 0) {
            yes = object_var_get(&w.s.obj[id], v) == atoi(eq);
        }
    }
    return no ? !yes : yes;
}

static int controls(char *names)
{
    static const char *const name[PCTRL_COUNT] = { "up",       "down", "left",   "right",     "sidestep", "run", "crouch",
                                                   "interact", "arm",  "attack", "inventory", "remora" };
    char *k;
    int i;

    release();
    for (k = strtok(names, "+"); k != NULL; k = strtok(NULL, "+")) {
        for (i = 0; i < PCTRL_COUNT && strcmp(k, name[i]) != 0; i++)
            ;
        if (i == PCTRL_COUNT)
            return 0;
        press(i);
    }
    return 1;
}

static int one_step(char *text)
{
    char *a[6] = { NULL };
    char *k;
    int n = 0, run = 1;
    unsigned i;
    int32_t id;
    float x, y, z;

    for (k = strtok(text, " \t"); k != NULL && n < 6; k = strtok(NULL, " \t"))
        a[n++] = k;
    if (n > 1 && strcmp(a[n - 1], "walk") == 0)
        n--, run = 0;
    if (strcmp(a[0], "where") == 0)
        return where(), 1;
    if (strcmp(a[0], "sneak") == 0 && n == 2)
        return w.sneak = strcmp(a[1], "on") == 0, release(), frame();
    if (strcmp(a[0], "only") == 0)   /* only <what holds>; alone: always again */
        return snprintf(w.only, sizeof(w.only), "%s", n == 2 ? a[1] : ""), 1;
    if (strcmp(a[0], "map") == 0)
        return map(n == 3 ? (float)atof(a[1]) : me()->mega->x, n == 3 ? (float)atof(a[2]) : me()->mega->z), 1;
    if (strcmp(a[0], "tell") == 0 && n == 2) {   /* where a thing is, and its variables */
        int32_t v;

        if ((id = object_id(a[1])) < 0)
            return -1;
        place_of(id, &x, &y, &z);
        printf("       %s at %.0f %.0f %.0f pan %.3f floor %d", a[1], x, y, z,
               w.s.logic[id].mega ? w.s.logic[id].pan : w.s.logic[id].prop_pan, (int)w.s.logic[id].floor);
        if (w.s.logic[id].mega)
            printf(" %s\\%s weapon %u anim %s", w.s.logic[id].mega->character, w.s.logic[id].mega->outfit,
                   (unsigned)w.s.logic[id].mega->weapon, anim_name(w.game.el_dorado, w.s.logic[id].anim));
        for (v = 0; v < (int32_t)object_var_count(&w.s.obj[id]); v++)
            if (object_var_type(&w.s.obj[id], (uint32_t)v) == OBJ_VAR_INTEGER)
                printf(" %s=%d", object_var_name(&w.s.obj[id], (uint32_t)v), (int)object_var_get(&w.s.obj[id], v));
        putchar('\n');
        return 1;
    }
    if (strcmp(a[0], "stairs") == 0)
        return tell_stairs(), 1;
    if (strcmp(a[0], "floors") == 0)
        return tell_floors(), 1;
    if (strcmp(a[0], "around") == 0)
        return where(), around(), 1;
    if (strcmp(a[0], "wait") == 0 && n == 2) {
        release();
        for (i = (unsigned)atoi(a[1]); i > 0 && frame(); i--)
            ;
        return 1;
    }
    if (strcmp(a[0], "free") == 0)
        return wait_free(n == 2 ? (unsigned)atoi(a[1]) : 4000);
    if (strcmp(a[0], "hold") == 0 && n == 3) {
        if (!controls(a[1]))
            return -1;
        for (i = (unsigned)atoi(a[2]); i > 0 && frame(); i--)
            ;
        release();
        return 1;
    }
    if (strcmp(a[0], "until") == 0 && n >= 2) {
        release();
        for (i = n == 3 ? (unsigned)atoi(a[2]) : 4000; i > 0 && !holds(a[1]); i--)
            if (!frame())
                break;
        return holds(a[1]);
    }
    if (strcmp(a[0], "expect") == 0 && n == 2)
        return holds(a[1]);
    if (strcmp(a[0], "goto") == 0 && n >= 3)
        return go((float)atof(a[1]), n >= 4 ? (float)atof(a[3]) : me()->mega->y, (float)atof(a[2]), 20.0f, run);
    if (strcmp(a[0], "cross") == 0 && n == 3)
        return cross((float)atof(a[1]), (float)atof(a[2]), run);
    if (strcmp(a[0], "face") == 0 && n == 2)
        return wait_free(2000) && face(atof(a[1]), 0.02);
    if (strcmp(a[0], "near") == 0 && n >= 2) {
        if ((id = object_id(a[1])) < 0)
            return -1;
        place_of(id, &x, &y, &z);
        return go(x, level_of(id), z, n == 3 ? (float)atof(a[2]) : 100.0f, run);
    }
    if (strcmp(a[0], "aim") == 0 && n == 2)
        return (id = object_id(a[1])) < 0 ? -1 : wait_free(3000) && aim_at(id, run);
    if (strcmp(a[0], "use") == 0 && n == 2)
        return (id = object_id(a[1])) < 0 ? -1 : use(id, run);
    if (strcmp(a[0], "give") == 0 && n == 3) {   /* give <icon> <object> */
        if ((id = object_id(a[2])) < 0)
            return -1;
        return give(a[1], id, run);
    }
    if (strcmp(a[0], "dice") == 0 && n == 1)
        return play_dice();
    if (strcmp(a[0], "choose") == 0 && n == 2)
        return choose(a[1]);
    if (strcmp(a[0], "swap") == 0 && n == 1) {
        const char *to = strcmp(object_name(&w.s.obj[w.s.player_id]), "tulio") == 0 ? "miguel" : "tulio";
        char what[32];

        snprintf(what, sizeof(what), "player=%s", to);
        if (!open_inventory() || !choose(to))
            return 0;
        for (i = 0; i < 400 && !holds(what); i++)
            if (!frame())
                return 0;
        return holds(what) && wait_free(1000);
    }
    if (strcmp(a[0], "tap") == 0 && n == 2) {
        if (!controls(a[1]))
            return -1;
        frame(), frame();
        release();
        frame();
        return 1;
    }
    if (strcmp(a[0], "debug") == 0 && n == 2)
        return w.game.debug_views = (unsigned)atoi(a[1]), 1;
    if (strcmp(a[0], "picture") == 0 && n == 2)
        return w.picture && w.picture(&w.s, &w.hud, a[1]);
    if (strcmp(a[0], "trace") == 0)
        return snprintf(w.traced, sizeof(w.traced), "%s", n == 2 ? a[1] : ""), 1;
    if (strcmp(a[0], "quiet") == 0)
        return w.verbose = 0, 1;
    if (strcmp(a[0], "loud") == 0)
        return w.verbose = 1, 1;
    return -1;
}

/* One step; 1 done, 0 failed, -1 not understood. */
static int step(char *text)
{
    if (strncmp(text, "try ", 4) == 0) {   /* try <frames> <step>: may fail */
        char *rest;
        int done;

        w.most = (unsigned)strtoul(text + 4, &rest, 10);
        while (*rest == ' ')
            rest++;
        done = step(rest);
        w.began = w.frame;
        w.most = STEP_MOST;
        return done < 0 ? -1 : 1;
    }
    if (strncmp(text, "if ", 3) == 0) {   /* if <what> <step> */
        char *rest = strchr(text + 3, ' ');

        if (rest == NULL)
            return -1;
        *rest++ = '\0';
        return holds(text + 3) ? step(rest) : 1;
    }
    return one_step(text);
}

static int next_mission(void)
{
    MissionNext n;

    if (w.over)
        mission_close(&w.game, &w.s);
    w.over = 0;
    while ((n = gamescript_run(&w.gs, &w.game, &w.s, movie, NULL)) == MISSION_TITLE)
        printf("%6u title screen\n", w.frame);
    if (n != MISSION_PLAY)
        return 0;
    printf("%6u play %s %s\n", w.frame, w.gs.mission, w.gs.session);
    return 1;
}

int walk_run(const char *root, const char *bookmark, const char *steps, WalkPicture picture, WalkCall call)
{
    char text[512];
    FILE *f = strcmp(steps, "-") == 0 ? stdin : fopen(steps, "r");
    int ok = 1;

    w.file = steps;
    w.picture = picture;
    w.call = call;
    w.said = -1;
    w.most = STEP_MOST;
    if (f == NULL || !game_start(&w.game, w.table, root) || !gamescript_open(&w.gs, root)) {
        fprintf(stderr, "cannot open %s or %s\n", root, steps);
        return 1;
    }
    hud_open(&w.hud, root);
    w.game.hud = &w.hud;
    if (!gamescript_bookmark(&w.gs, &w.game, bookmark) || !next_mission()) {
        fprintf(stderr, "no mission %s\n", bookmark);
        return 1;
    }
    while (ok > 0 && fgets(text, sizeof(text), f) != NULL) {
        char said[512], *p = text;

        w.line++;
        text[strcspn(text, "#\r\n")] = '\0';
        while (isspace((unsigned char)*p))
            p++;
        if (*p == '\0')
            continue;
        snprintf(said, sizeof(said), "%s", p);
        if (strcmp(p, "mission") == 0) {   /* the next one */
            ok = w.over && next_mission();
        } else if (w.over && strncmp(p, "expect", 6) != 0 && strcmp(p, "until over") != 0) {
            fprintf(stderr, "%s:%u: the mission is over\n", steps, w.line);
            ok = 0;
            break;
        } else {
            w.began = w.frame;
            w.most = STEP_MOST;
            ok = step(p);
        }
        if (ok <= 0) {
            printf("%6u %s:%u: %s: %s\n", w.frame, steps, w.line, said, ok < 0 ? "not understood" : "FAILED");
            if (!w.over)
                where();
        } else if (w.verbose) {
            printf("%6u done: %s\n", w.frame, said);
        }
    }
    if (f != stdin)
        fclose(f);
    printf("%6u %s\n", w.frame, ok > 0 ? "all steps done" : "stopped");
    hud_close(&w.hud);
    gamescript_close(&w.gs);
    if (!w.over)
        session_close(&w.s);
    return ok > 0 ? 0 : 1;
}
