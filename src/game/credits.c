/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * credits.c
 *
 * See credits.h.
 */
#include "credits.h"

#include <stdlib.h>
#include <string.h>

#include "../core/hash.h"
#include "start.h"

#define LINE     20
#define TOP      67     /* the text shows between these */
#define BOTTOM   413
#define LOGO     60     /* points each way */

int credits_open(Credits *c, const char *root, const char *item, int from)
{
    memset(c, 0, sizeof(*c));
    c->text = game_global_item(root, item, NULL);
    c->from = from;
    c->climbed = from ? -175 : 0;
    c->left = 500;
    c->logo = -1;
    return c->text != NULL;
}

void credits_close(Credits *c)
{
    free(c->text);
    memset(c, 0, sizeof(*c));
}

/* 0x453c40: the sign of Bink, whose terms ask for it. */
static void draw_logo(const Hud *h, uint32_t *screen, int top)
{
    const CluEntry *e = h->art ? clu_find(&h->clu, hash_string("images\\pc\\binklogo.thb")) : NULL;
    int x, y;

    if (e == NULL || e->size < LOGO * LOGO * 4 || e->offset > h->art_size || e->size > h->art_size - e->offset)
        return;
    for (y = 0; y < LOGO; y++)
        for (x = 0; x < LOGO; x++) {
            const uint8_t *p = h->art + e->offset + 4 * (y * LOGO + x);

            if (top + y >= 0 && top + y < 480)
                screen[(top + y) * 640 + 290 + x] = 0xFF000000u | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0];
        }
}

int credits_step(Credits *c, const Hud *h, uint32_t frame, uint32_t *screen)
{
    const char *p = c->text;
    int y = 240 - c->climbed, i;
    char line[128];

    if (c->text == NULL || c->left == 0)
        return 0;
    if (frame < (uint32_t)c->from)
        return 1;
    /* What starts a line: * a role, in grey left of the middle; its first
     * name is beside it. ! in the middle. + left out, for the consoles.
     * - only here. The rest are names, right of the middle. */
    while (*p && y <= 460) {
        size_t n = strcspn(p, "\r\n");
        const char *s = p;
        int shown = y > -LINE;

        p += n;
        if (*p == '\r')
            p++;
        if (*p == '\n')
            p++;
        while (n && *s == '-')
            s++, n--;
        if (n && *s == '+')
            continue;
        if (n > sizeof(line) - 1)
            n = sizeof(line) - 1;
        memcpy(line, s, n);
        line[n] = '\0';
        if (line[0] == '*') {
            const char *next = p;

            if (shown)
                hud_menu_text(h, screen, line + 1, 310 - hud_menu_width(h, line + 1), y, HUD_GREY);
            while (*next == '-')
                next++;
            if (*next != '*')
                continue;   /* the name is on the same line */
        } else if (line[0] == '!') {
            if (shown)
                hud_menu_text(h, screen, line + 1, -1, y, HUD_WHITE);
        } else if (line[0] && shown) {
            hud_menu_text(h, screen, line, 330, y, HUD_WHITE);
        }
        y += LINE;
    }
    if (*p == '\0' && y <= 460) {
        if (c->logo < 0)
            c->logo = 470;
        c->left--;
    }
    c->climbed++;
    if (c->logo >= 0) {
        c->logo--;
        if (c->logo >= 0)
            draw_logo(h, screen, c->logo);
    }
    for (i = 0; i < 640 * TOP; i++)
        screen[i] = 0xFF000000u;
    for (i = 640 * BOTTOM; i < 640 * 480; i++)
        screen[i] = 0xFF000000u;
    return 1;
}
