/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * hud.c
 *
 * Lines, menus and gauges over the scene. See hud.h. Addresses are In
 * Cold Blood's.
 */
#include "hud.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/hash.h"
#include "session.h"

#define FULL_HITS   10
#define BAR_X       500
#define BAR_TOP     26
#define BAR_BOTTOM  32

/* One item of a cluster file, or the whole file when item is NULL. */
static uint8_t *read_item(const char *root, const char *file, const char *item, uint32_t *size)
{
    char path[1024];
    uint8_t *data = NULL;
    long at = 0, n = 0;
    FILE *f;

    snprintf(path, sizeof(path), "%s/%s", root, file);
    if ((f = fopen(path, "rb")) == NULL) {
        fprintf(stderr, "%s: cannot open\n", path);
        return NULL;
    }
    if (item == NULL) {
        if (fseek(f, 0, SEEK_END) == 0)
            n = ftell(f);
    } else {
        const CluEntry *e;
        Clu clu;

        if (clu_read(&clu, f) == CLU_OK) {
            if ((e = clu_find(&clu, hash_string(item))) != NULL) {
                at = (long)e->offset;
                n = (long)e->size;
            }
            clu_free(&clu);
        }
    }
    if (n > 0 && (data = malloc((size_t)n)) != NULL &&
        (fseek(f, at, SEEK_SET) != 0 || fread(data, 1, (size_t)n, f) != (size_t)n)) {
        free(data);
        data = NULL;
    }
    fclose(f);
    if (data == NULL)
        fprintf(stderr, "%s: cannot read %s\n", path, item ? item : "it");
    *size = (uint32_t)n;
    return data;
}

void hud_open(Hud *h, const char *root)
{
    uint32_t size = 0;

    memset(h, 0, sizeof(*h));
    h->art = read_item(root, "a/2dart", NULL, &h->art_size);
    if (h->art != NULL && clu_parse(&h->clu, h->art, h->art_size) != CLU_OK) {
        free(h->art);
        h->art = NULL;
    }
    h->text_data = read_item(root, "g/g", "english.ttpc", &size);
    if (h->text_data == NULL || linked_parse(&h->text, h->text_data, size) != LINKED_OK)
        memset(&h->text, 0, sizeof(h->text));
    h->sparkles = sparkles_load(root);
}

void hud_close(Hud *h)
{
    if (h->art)
        clu_free(&h->clu);
    free(h->art);
    free(h->text_data);
    free(h->still);
    free(h->sparkles);
    memset(h, 0, sizeof(*h));
}

int hud_open_art(const Hud *h, const char *name, Bitmap *b)
{
    const CluEntry *e = h->art ? clu_find(&h->clu, hash_string(name)) : NULL;

    memset(b, 0, sizeof(*b));
    return e != NULL && e->offset <= h->art_size && e->size <= h->art_size - e->offset &&
           bitmap_open(b, h->art + e->offset, e->size);
}

static int open_icon(const Hud *h, const char *icon, Bitmap *b)
{
    char name[96];

    snprintf(name, sizeof(name), "inventory_icon\\pc\\%s.bitmap_pc", icon);
    return hud_open_art(h, name, b);
}

/* ------------------------------------------------------------------ */

static const Mega *player_of(const Session *s)
{
    return s->player_id >= 0 ? s->logic[s->player_id].mega : NULL;
}

static int is_armed(const Session *s)
{
    const Mega *m = player_of(s);

    return m != NULL && (m->weapon == 1 || m->weapon == 3);
}

/* 0x43af10, the part that changes the bar. */
static void move_bar(Session *s, HealthBar *b)
{
    int32_t v = object_var_find(&s->obj[s->player_id], "hits");
    int32_t hits = v < 0 ? 0 : object_var_get(&s->obj[s->player_id], v);

    if (!b->started) {
        b->started = 1;
        b->hits = hits;
        b->length = b->target = 10 * hits;
        b->step = 0;
    }
    if (b->hits != hits) {
        b->hits = hits;
        b->target = 10 * hits;
        b->step = (b->target - b->length) / 6;
    }
    if (abs(b->length - b->target) < abs(b->step)) {
        b->length = b->target;
        b->step = 0;
    }
    b->drawn = b->length;
    b->length += b->step;
    b->visible = 1;
}

/* In the original this happens as the frame is drawn (0x445510), once a
 * cycle; a window redraws more often. */
void hud_move(Session *s)
{
    GameState *g = s->game;

    icon_menu_move(s);
    if (!g->el_dorado)
        remora_move(s);
    else if (s->dice.up == DICE_UP)
        dice_move(s);
    /* 0x46d140, 0x939dc8: 12 frames on and 21 off. */
    g->sparkle_count = g->sparkle_count >= 32 ? 0 : g->sparkle_count + 1;
    g->bar.visible = 0;
    if (g->el_dorado)
        return;
    if (is_armed(s)) {
        move_bar(s, &g->bar);
        s->show_health = 0;
    } else if (!g->menu.active && s->show_health && player_of(s) != NULL) {
        s->show_health--;
        move_bar(s, &g->bar);
    }
}

/* ------------------------------------------------------------------ */

static void draw_text(const Bitmap *font, uint32_t *screen, const char *text, int x, int y, TextAlign align,
                      int margin, int max_width, int line_gap, int letter_gap, const uint8_t *colour,
                      int ed)
{
    TextBlock t;

    text_make(&t, font, text, max_width, line_gap, letter_gap);
    text_place(&t, align, margin, &x, &y);
    text_draw(&t, font, screen, x, y, align, colour, ed);
}

/* 0x473d30: the small text of menus. */
static void draw_label(const Bitmap *font, uint32_t *screen, const char *text, int x, int y, int max_width,
                       const uint8_t *colour, int ed)
{
    draw_text(font, screen, text, x, y, TEXT_CORNER, 2, max_width, 3, 2, colour, ed);
}

/* The spoken line. 0x4737e0 places it as it starts: over the speaker,
 * or in a corner for a voice with no place. */
static void draw_line(const Hud *h, const Session *s, uint32_t *screen)
{
    const Speech *sp = &s->speech;
    int ed = s->game->el_dorado;
    Bitmap font;

    if (!sp->text_shown || sp->text == NULL || !hud_open_art(h, "fonts\\pc\\font.pcfont", &font))
        return;
    if (sp->text_placed) {
        draw_text(&font, screen, sp->text, sp->text_x, sp->text_y, TEXT_MIDDLE_ABOVE, ed ? 30 : 5, 300, 0, 0,
                  sp->colour, ed);
    } else {
        TextBlock t;

        text_make(&t, &font, sp->text, 300, 0, 0);
        text_draw(&t, &font, screen, 20, ed ? 20 : 400, TEXT_MIDDLE_ABOVE, sp->colour, ed);
    }
}

/* 0x43cc00, ED 0x4418e0. */
static void draw_menu(const Hud *h, const Session *s, uint32_t *screen)
{
    static const uint8_t white[3] = { 255, 255, 255 }, grey[3] = { 160, 160, 160 };
    const IconMenu *m = &s->game->menu;
    const IconList *l = m->list;
    int ed = s->game->el_dorado, high = ed ? 60 : 39, x = 4 + m->shown_x;
    uint32_t clear = BITMAP_OPAQUE, room = m->across, i, k;
    Bitmap font, b;

    if (!m->active || l == NULL || l->icons == 0)
        return;
    hud_open_art(h, "fonts\\pc\\futura.pcfont", &font);
    if (open_icon(h, "transparent_ref", &b))   /* 0x43d160 */
        clear = bitmap_colour(&b, 0);
    if (m->arrows) {
        int right = m->across * ICON_MENU_STEP - 60;

        x += ICON_MENU_STEP;
        room -= 2;
        if (open_icon(h, "left_arrow", &b))
            bitmap_draw(&b, ed ? 0 : 1, screen, 4, m->y, 59, high, clear, 0);
        if (open_icon(h, "right_arrow", &b))
            bitmap_draw(&b, ed ? 0 : 1, screen, right, ed ? 410 : 420, 59, high, clear, 0);
    }
    if (room > l->icons)
        room = l->icons;
    for (i = 0; i < room; i++, x += ICON_MENU_STEP) {
        int lit;

        k = (m->shown_first + i) % l->icons;
        lit = k == m->cursor && !m->moving;
        if (open_icon(h, l->icon[k], &b))
            bitmap_draw(&b, 0, screen, x, m->y, 59, high, clear, !lit);
        if (lit && h->text.count) {
            int32_t at = linked_find_hash(&h->text, l->hash[k]);
            uint32_t size;
            const uint8_t *label = at < 0 ? NULL : linked_item(&h->text, (uint32_t)at, &size);

            if (label != NULL)
                draw_label(&font, screen, (const char *)label, x, m->y - 17, 600, white, ed);
        }
        if (m->count[k] > 1 ||
            (!ed && (strcmp(l->icon[k], "health_pack") == 0 || strcmp(l->icon[k], "ammo") == 0))) {
            char n[8];

            if (x <= 0 && !ed)
                continue;
            snprintf(n, sizeof(n), "%u", m->count[k]);
            /* El Dorado leaves the lit one in the font's own colours. */
            draw_label(&font, screen, n, x, m->y, 60, !lit ? grey : ed ? NULL : white, ed);
        }
    }
}

static void blend(uint32_t *screen, int x0, int x1, int y, uint32_t c)
{
    int x;

    for (x = x0; x <= x1; x++) {
        uint32_t *p = &screen[y * BITMAP_SCREEN_W + x];

        *p = 0xFF000000u | (((*p & 0xFEFEFE) >> 1) + ((c & 0xFEFEFE) >> 1) + (*p & c & 0x010101));
    }
}

static void fill(uint32_t *screen, int x0, int x1, int y0, int y1, uint32_t c)
{
    int x, y;

    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++)
            screen[y * BITMAP_SCREEN_W + x] = 0xFF000000u | c;
}

/* 0x43af10 */
static void draw_bar(const HealthBar *b, uint32_t *screen)
{
    /* 0x4b5ad8, by the hits left */
    static const uint32_t colours[FULL_HITS + 1] = { 0xFE0000, 0xFE0000, 0xFE0000, 0xFE4000, 0xFE8000, 0xFEC400,
                                                     0xFEFE00, 0xC4FE00, 0x80FE00, 0x20FE00, 0x00FE00 };
    const uint32_t frame = 0x606080;
    int32_t hits = b->hits < 0 ? 0 : b->hits > FULL_HITS ? FULL_HITS : b->hits;
    int32_t drawn = b->drawn < 0 ? 0 : b->drawn > 100 ? 100 : b->drawn;
    int32_t target = b->target < 0 ? 0 : b->target > 100 ? 100 : b->target;
    int32_t solid = b->step > 0 ? drawn : target;
    int y;

    for (y = BAR_TOP; y <= BAR_BOTTOM; y++)
        blend(screen, BAR_X, BAR_X + 100, y, frame);
    fill(screen, 498, 602, 24, 24, frame);
    fill(screen, 498, 602, 34, 34, frame);
    fill(screen, 498, 498, 24, 34, frame);
    fill(screen, 602, 602, 24, 34, frame);
    if (b->hits)
        fill(screen, BAR_X, BAR_X + solid, BAR_TOP, BAR_BOTTOM, colours[hits]);
    blend(screen, BAR_X, BAR_X + solid, 27, 0xFFFFFF);
    blend(screen, BAR_X, BAR_X + solid, BAR_BOTTOM, 0x000000);
    /* What was just lost or won, half there. */
    if (drawn > target)
        for (y = BAR_TOP; y <= BAR_BOTTOM; y++)
            blend(screen, BAR_X + target, BAR_X + drawn, y, colours[hits]);
    else if (drawn < target)
        for (y = BAR_TOP; y <= BAR_BOTTOM; y++)
            blend(screen, BAR_X + drawn + 1, BAR_X + target - 1, y, colours[hits]);
}

/* 0x43d4f0: the bullets in the gun and the spare clips, each with the
 * most there can be. */
static void draw_gun(const Hud *h, const Session *s, uint32_t *screen)
{
    int max = globals_get(&s->game->globals, hash_string("bullets_per_clip"), "bullets_per_clip", 1);
    uint32_t clear = BITMAP_OPAQUE;
    Bitmap font, b;
    char n[32];

    hud_open_art(h, "fonts\\pc\\futura.pcfont", &font);
    if (open_icon(h, "transparent_ref", &b))
        clear = bitmap_colour(&b, 0);
    if (open_icon(h, "gun", &b))
        bitmap_draw(&b, 0, screen, 14, 10, 59, 39, clear, 0);
    snprintf(n, sizeof(n), "%d/%d", (int)s->game->bullets, max);
    draw_label(&font, screen, n, 14, -5, 300, NULL, 0);
    if (open_icon(h, "ammo", &b))
        bitmap_draw(&b, 0, screen, 78, 10, 59, 39, clear, 0);
    snprintf(n, sizeof(n), "%d/%d", (int)s->game->clips, max);
    draw_label(&font, screen, n, 78, -5, 300, NULL, 0);
}

/* 0x43d3c0 */
static void draw_pickup(const Hud *h, const IconMenu *m, uint32_t *screen)
{
    static const char *const icon[4] = { NULL, "health_pack", "ammo", "mail" };
    uint32_t clear = BITMAP_OPAQUE;
    Bitmap b;

    if (m->pickup < 1 || m->pickup > 3)
        return;
    if (open_icon(h, "transparent_ref", &b))
        clear = bitmap_colour(&b, 0);
    if (open_icon(h, icon[m->pickup], &b))
        bitmap_draw(&b, 0, screen, 570, 420, 59, 39, clear, 0);
}

/* ED 0x446ec0 and 0x4472e0: the map, with the places reached so far
 * (global "location", 1 to 5); the last brings a sixth picture. */
static void draw_map(const Hud *h, const Session *s, uint32_t *screen)
{
    int32_t reached = globals_get(&s->game->globals, hash_string("location"), "location", 1), i;
    uint32_t clear = BITMAP_OPAQUE;
    Bitmap b;

    fill(screen, 0, 639, 0, 479, 0);
    if (open_icon(h, "transparent_ref", &b))
        clear = bitmap_colour(&b, 0);
    if (hud_open_art(h, "remora\\pc\\eldorado_map.bitmap_pc", &b))
        bitmap_draw(&b, 0, screen, 0, 0, 640, 480, clear, 0);
    if (reached > 5)
        fprintf(stderr, "Illegal value for global [location]\n");
    if (!hud_open_art(h, "remora\\pc\\map_locations.bitmap_pc", &b))
        return;
    for (i = 0; i < (reached < 5 ? reached : 6); i++) {
        int x, y;

        bitmap_place(&b, (uint32_t)i, &x, &y);
        bitmap_draw(&b, (uint32_t)i, screen, x, y, 640, 480, bitmap_colour(&b, 0), 0);
    }
}

/* ED 0x4151b0: an icon of the dice game. Those in play are lit, and only
 * once the row is up. */
static void draw_die_icon(const Hud *h, const Bitmap *font, const Dice *d, uint32_t *screen, int icon, int x)
{
    static const char *const name[DICE_ICONS] = { "peseta_pot", "roll_1", "roll_2",     "roll_3",     "roll_4",
                                                  "roll_5",     "roll_6", "up",         "down",       "tulio_gold",
                                                  "one_peseta", "two_pesetas", "three_pesetas", "four_pesetas" };
    int lit = !d->sliding && (icon <= DICE_ICON_ROLL_6 || icon == DICE_ICON_GOLD || icon == d->cursor);
    int32_t at;
    Bitmap b;
    char n[16];

    if (open_icon(h, name[icon], &b))
        bitmap_draw(&b, 0, screen, x, d->y, 59, 60, bitmap_colour(&b, 0), !lit);
    if (!lit)
        return;
    if (icon == d->cursor && h->text.count &&
        (at = linked_find_hash(&h->text, hash_string(name[icon]))) >= 0) {
        uint32_t size;

        draw_label(font, screen, (const char *)linked_item(&h->text, (uint32_t)at, &size), x, d->y - 17, 300, NULL, 1);
    }
    if (icon == DICE_ICON_GOLD || icon == DICE_ICON_POT) {
        snprintf(n, sizeof(n), "%d", (int)(icon == DICE_ICON_GOLD ? d->mine : d->pot));
        draw_label(font, screen, n, x + 40, d->y + 5, 300, NULL, 1);
    }
}

/* ED 0x4148e0 */
static void draw_dice(const Hud *h, const Dice *d, uint32_t *screen)
{
    Bitmap font;
    int i;

    hud_open_art(h, "fonts\\pc\\futura.pcfont", &font);
    if (d->tulio == 2) {
        draw_die_icon(h, &font, d, screen, DICE_ICON_HIGHER, 4);
        draw_die_icon(h, &font, d, screen, DICE_ICON_LOWER, 68);
    } else if (d->tulio == 6) {
        for (i = 0; i < 4 && i < d->mine; i++)
            draw_die_icon(h, &font, d, screen, DICE_ICON_ONE + i, 4 + 64 * i);
    }
    draw_die_icon(h, &font, d, screen, d->die[0], 260);
    draw_die_icon(h, &font, d, screen, d->die[1], 324);
    draw_die_icon(h, &font, d, screen, DICE_ICON_POT, 484);
    draw_die_icon(h, &font, d, screen, DICE_ICON_GOLD, 548);
}

/* ICB 0x47c2b0, ED 0x476290: the fade, then the bars. In In Cold Blood
 * a mixing fade leaves no time for the bars. In El Dorado what is faded
 * is a still, taken when the fade starts; the game goes on unseen. */
static void draw_overlay(Hud *h, const GameState *g, uint32_t *screen)
{
    const size_t size = 640 * 480 * sizeof(uint32_t);
    const Fade *f = &g->fade;

    if (g->el_dorado) {
        if (f->mode == 0 || f->mode == FADE_SOLID) {
            h->is_still = 0;
        } else {
            if (h->still == NULL)
                h->still = malloc(size);
            if (h->still != NULL) {
                if (h->is_still)
                    memcpy(screen, h->still, size);
                else
                    memcpy(h->still, screen, size);
                h->is_still = 1;
            }
        }
    }
    fade_draw(f, screen);
    if (g->el_dorado || f->mode != FADE_MIX || f->alpha == 0)
        bars_draw(&g->bars, screen);
}

void hud_draw(Hud *h, const Session *s, uint32_t *screen)
{
    draw_overlay(h, s->game, screen);
    if (s->remora.shown)
        remora_draw(h, s, screen);   /* instead of the scene */
    else if (s->map == MAP_UP)
        draw_map(h, s, screen);
    else
        draw_line(h, s, screen);
    draw_menu(h, s, screen);
    if (s->dice.up == DICE_UP)
        draw_dice(h, &s->dice, screen);
    if (s->game->bar.visible)
        draw_bar(&s->game->bar, screen);
    if (!s->game->el_dorado) {
        if (is_armed(s) && !(s->remora.shown && s->game->menu.active))
            draw_gun(h, s, screen);
        if (!s->remora.shown)
            draw_pickup(h, &s->game->menu, screen);
    }
}
