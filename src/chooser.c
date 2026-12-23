/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * chooser.c
 *
 * See chooser.h.
 */
#include "chooser.h"

#include <stdio.h>
#include <string.h>

#include "core/files.h"
#include "game/hud.h"

static const char *const game_name[2] = { "In Cold Blood", "El Dorado" };

/* Whether the folder is that game's: each has missions of its own. */
static int is_game(const char *root, int which)
{
    char path[1100];
    FILE *f;

    snprintf(path, sizeof(path), "%s/m/%s/filelist.txt", root, which ? "ajbgzhb" : "1qyuoaa");
    if ((f = file_open(path)) == NULL)
        return 0;
    fclose(f);
    return 1;
}

static void look_in(Games *g, const char *folder)
{
    static const char *const in[] = { "", "/data/icb", "/data/eldorado", "/icb", "/eldorado" };
    char root[1100];
    size_t i;
    int which;

    for (i = 0; i < sizeof(in) / sizeof(in[0]); i++)
        for (which = 0; which < 2; which++) {
            if (g->root[which][0] || strlen(folder) + strlen(in[i]) >= sizeof(g->root[which]))
                continue;
            snprintf(root, sizeof(root), "%s%s", folder, in[i]);
            if (is_game(root, which))
                snprintf(g->root[which], sizeof(g->root[which]), "%.1023s", root);
        }
}

int games_find(Games *g, const char *program)
{
    char folder[1024];
    size_t n;

    memset(g, 0, sizeof(*g));
    snprintf(folder, sizeof(folder), "%s", program ? program : "");
    for (n = strlen(folder); n > 0 && folder[n - 1] != '/' && folder[n - 1] != '\\'; n--)
        ;
    if (n > 1) {
        folder[n - 1] = '\0';
        look_in(g, folder);
    }
    look_in(g, ".");
    return (g->root[0][0] != 0) + (g->root[1][0] != 0);
}

const char *games_choose(const Games *g, platform_t *p)
{
    static uint32_t screen[640 * 480];
    int item = 0, was = 1, i;
    const char *chosen = NULL;
    Hud hud;

    hud_open(&hud, g->root[0]);
    while (platform_pump_events(p) && !platform_key_hit(p, PKEY_ESCAPE)) {
        platform_gamepad_state_t pad;
        int up, down, take;

        platform_gamepad_poll(p, &pad);
        up = pad.dpad_up || pad.left_y > 16000;
        down = pad.dpad_down || pad.left_y < -16000;
        take = pad.btn_south || pad.btn_start;
        if (!was && take)
            chosen = g->root[item];
        if (!was && (up || down))
            item = !item;
        was = up || down || take;
        if (platform_key_hit(p, PKEY_UP) || platform_key_hit(p, PKEY_DOWN))
            item = !item;
        if (platform_key_hit(p, PKEY_RETURN) || platform_key_hit(p, PKEY_NUMENTER) || platform_key_hit(p, PKEY_LCTRL) ||
            platform_key_hit(p, PKEY_SPACE))
            chosen = g->root[item];
        if (chosen)
            break;
        for (i = 0; i < 640 * 480; i++)
            screen[i] = 0xFF000000u;
        for (i = 0; i < 2; i++)
            hud_menu_text(&hud, screen, game_name[i], -1, 210 + 30 * i, i == item ? HUD_RED : HUD_WHITE);
        platform_blit_rgba(p, (const uint8_t *)screen);
        platform_delay(15);
    }
    hud_close(&hud);
    return chosen;
}
