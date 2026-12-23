/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Saved games: what a file holds, damaged files, the list of slots, the
 * small pictures, and moving about in the menus. */
#include "../src/core/hash.h"
#include "../src/game/menu.h"
#include "../src/game/save.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static GameState g;
static Session s;
static GameScript gs;
static Menu menu;
static char script[] = "B m01_one\r\nL m01_one first\r\nP\r\n";
static uint32_t screen[640 * 480];

static void setup(void)
{
    MicroSession *m = &g.micro.slot[0];

    icons_init(&g.icons);
    globals_declare(&g.globals, hash_string("one"), 7);
    globals_declare(&g.globals, hash_string("two"), -70000);
    globals_sort(&g.globals);
    gs.text = script;
    strcpy(gs.root, "test_save_root");
    strcpy(gs.mission, "m01_one");
    strcpy(g.session_key, "second");
    icons_add(&g.icons, icon_list_inventory, "torch");
    g.bullets = 6;
    g.micro.count = 1;
    strcpy(m->name, "first");
    m->objects = 2;
    m->obj[0].vars = 3;
    m->obj[0].var[0] = -8192;
    m->obj[0].var[1] = 8191;
    m->obj[0].var[2] = 1234;
    m->obj[1].vars = 2;
    m->obj[1].var[0] = -1;
    m->obj[1].status = 1;
}

static size_t read_all(const char *path, uint8_t *b, size_t size)
{
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(b, 1, size, f) : 0;

    if (f)
        fclose(f);
    return n;
}

static void write_all(const char *path, const uint8_t *b, size_t n)
{
    FILE *f = fopen(path, "wb");

    if (f) {
        fwrite(b, 1, n, f);
        fclose(f);
    }
}

static void files(void)
{
    static uint8_t b[8192];
    static const uint8_t packed[14] = { 0x00, 0x03, 0xFF, 0xF9, 0x34, 0x9F, 0xFF, 0x80, 0x00 };
    char path[600], bad[620];
    size_t n, i, at;

    save_path(path, sizeof(path), gs.root, 0, 3, 0);
    CHECK(strcmp(path, "test_save_root/saves/ICBgame03.index") == 0);
    save_path(path, sizeof(path), gs.root, 1, 42, 1);
    CHECK(strcmp(path, "test_save_root/saves/EDgame42.thumb") == 0);

    save_path(path, sizeof(path), "test", 0, 3, 0);
    CHECK(save_write(path, "A name far longer than the 23 letters kept", 3725, &gs, &g, &s));
    n = read_all(path, b, sizeof(b));
    CHECK(n > 29 && b[24] == 0x8D && b[25] == 0x0E && b[28] == SAVE_VERSION && b[23] == 0);
    CHECK(memcmp(b + 29, "\x08\0\0\0m01_one\0\x07\0\0\0second\0\x02", 24) == 0);
    /* The variables of "first": five numbers of 14 bits. */
    for (at = 0, i = 0; i + 14 <= n && !at; i++)
        if (memcmp(b + i, packed, 9) == 0)
            at = i;
    CHECK(at != 0);

    /* No session to open here, but the file itself is good. */
    CHECK(save_read(path, &gs, &g, &s) == LOAD_NO_SESSION);
    CHECK(save_read("test/saves/none.index", &gs, &g, &s) == LOAD_NO_FILE);
    snprintf(bad, sizeof(bad), "%s.bad", path);
    for (i = 28; i < n; i += 7) {
        b[i] ^= 0x10;
        write_all(bad, b, n);
        CHECK(save_read(bad, &gs, &g, &s) == (i == 28 ? LOAD_OLD_VERSION : LOAD_WRONG_GAME) || i + 8 >= n);
        b[i] ^= 0x10;
    }
    for (i = 0; i + 8 < n; i += 11) {   /* cut short */
        write_all(bad, b, i);
        CHECK(save_read(bad, &gs, &g, &s) == (i <= 28 ? LOAD_OLD_VERSION : LOAD_WRONG_GAME));
    }
    /* The original's own ends before our sum. */
    write_all(bad, b, n - 8);
    CHECK(save_read(bad, &gs, &g, &s) == LOAD_NO_SESSION);
    remove(bad);
}

/* El Dorado's are laid out in another way, and hold two inventories. */
static void el_dorado(void)
{
    static uint8_t b[60000];
    const char *path = "test/ed.index";
    size_t n;

    g.el_dorado = 1;
    s.game = &g;
    icons_add(&g.icons, "miguel", "rope");
    icons_add(&g.icons, "miguel", "rope");
    icons_add(&g.icons, "tulio", "dice");
    CHECK(save_write(path, "x", 1, &gs, &g, &s));
    n = read_all(path, b, sizeof(b));
    /* 24 name, 4 time, 17; "m01_one", "second"; 2 globals. */
    CHECK(n > 80 && b[28] == 17 && b[29] == 8 && b[41] == 7 && b[52] == 2);
    CHECK(b[61] == 1 && b[62] == 5 && memcmp(b + 63, "rope", 5) == 0 && b[72] == 2);
    CHECK(b[73] == 1 && b[74] == 5 && memcmp(b + 75, "dice", 5) == 0 && b[84] == 1);
    /* There is no such session; what was carried is not touched. */
    CHECK(save_read(path, &gs, &g, &s) == LOAD_NO_SESSION);
    b[62] = 200;
    write_all(path, b, n);
    CHECK(save_read(path, &gs, &g, &s) == LOAD_WRONG_GAME);
    remove(path);
    g.el_dorado = 0;
}

static void list(void)
{
    static SaveHeader header[SAVE_SLOTS];
    static uint32_t small[THUMB_W * THUMB_H], again[THUMB_W * THUMB_H];
    char path[600];
    int i;

    CHECK(save_list("test", 0, header) == 3);
    CHECK(header[3].used && !header[2].used && header[3].seconds == 3725);
    CHECK(strcmp(header[3].name, "A name far longer than ") == 0);

    for (i = 0; i < 640 * 480; i++)
        screen[i] = i % 640 < 10 && i / 640 < 5 ? 0xFF804020u : 0xFF000000u;
    thumb_make(screen, small);
    CHECK(small[0] == 0xFF402010u && small[1] == 0xFF000000u);
    save_path(path, sizeof(path), "test", 0, 3, 1);
    CHECK(thumb_write(path, small) && thumb_read(path, again) && memcmp(small, again, sizeof(small)) == 0);
    remove(path);
}

static MenuAnswer key(int k)
{
    MenuAnswer a;

    memset(g.controls, 0, sizeof(g.controls));
    menu_cycle(&menu, &gs, &g, &s);
    g.controls[k] = 1;
    a = menu_cycle(&menu, &gs, &g, &s);
    CHECK(menu_cycle(&menu, &gs, &g, &s) == MENU_NOTHING);   /* once for a press */
    return a;
}

static void menus(void)
{
    static Hud h;
    char path[600];

    strcpy(gs.root, "test");
    s.player.moved = 0;
    menu_open_pause(&menu, &h, &g, &s, &gs, screen);
    CHECK(menu.page == MENU_PAUSE && menu.item == 0 && !menu.can_save);
    key(PCTRL_DOWN);
    CHECK(menu.item == 2);    /* past "Save Game" */
    key(PCTRL_DOWN);
    CHECK(menu.item == 3);
    key(PCTRL_DOWN);
    CHECK(menu.item == 4);
    key(PCTRL_INTERACT);
    CHECK(menu.page == MENU_QUIT && menu.item == 1);
    key(PCTRL_INTERACT);
    CHECK(menu.page == MENU_PAUSE);
    menu.item = 0;
    CHECK(key(PCTRL_INTERACT) == MENU_CONTINUE);

    s.player.moved = 1;
    menu_open_pause(&menu, &h, &g, &s, &gs, screen);
    key(PCTRL_DOWN);
    key(PCTRL_INTERACT);
    CHECK(menu.page == MENU_SAVE && menu.item == 3 && menu.first == 0);   /* on the latest */
    key(PCTRL_INTERACT);
    CHECK(menu.naming && strcmp(menu.typed_name, "A name far longer than") == 0);
    menu_type(&menu, 'x');          /* no room */
    menu_type(&menu, 8);
    menu_type(&menu, '~');          /* not one of the letters */
    menu_type(&menu, 'N');
    CHECK(strcmp(menu.typed_name, "A name far longer thaN") == 0);
    key(PCTRL_DOWN);
    CHECK(menu.naming && menu.item == 3);
    menu_type(&menu, 13);
    menu_cycle(&menu, &gs, &g, &s);
    CHECK(menu.page == MENU_OVERWRITE && menu.item == 1 && !menu.naming);
    menu_escape(&menu);
    menu_cycle(&menu, &gs, &g, &s);
    CHECK(menu.page == MENU_SAVE && menu.item == 3);
    key(PCTRL_RIGHT);
    CHECK(menu.first == 4);
    key(PCTRL_INTERACT);   /* slot 7 is free: the mission's name, until a letter is typed */
    CHECK(menu.naming && strcmp(menu.typed_name, menu.name) == 0);
    menu_escape(&menu);
    CHECK(!menu.naming && menu.page == MENU_SAVE);
    key(PCTRL_INTERACT);
    menu_type(&menu, 'm');
    menu_type(&menu, 'e');
    menu_type(&menu, 8);
    menu_type(&menu, 8);
    menu_type(&menu, 8);
    menu_type(&menu, 13);
    menu_cycle(&menu, &gs, &g, &s);
    CHECK(menu.naming);             /* not without a name */
    menu_type(&menu, 'q');
    menu_type(&menu, 13);
    menu_cycle(&menu, &gs, &g, &s);
    CHECK(strcmp(menu.header[7].name, "q") == 0);
    CHECK(menu.header[7].used && menu.latest == 7 && menu.item == MENU_BACK);
    save_path(path, sizeof(path), "test", 0, 7, 0);
    CHECK(remove(path) == 0);
    save_path(path, sizeof(path), "test", 0, 7, 1);
    CHECK(remove(path) == 0);

    menu_open_title(&menu, &g, "test");
    key(PCTRL_UP);
    CHECK(menu.item == 4);
    key(PCTRL_DOWN);
    CHECK(menu.item == 0 && key(PCTRL_INTERACT) == MENU_NEW_GAME);
}

int main(void)
{
    char path[600];

#ifdef _WIN32
    system("mkdir test");
#else
    if (system("mkdir -p test"))
        return 1;
#endif
    setup();
    files();
    el_dorado();
    list();
    menus();
    save_path(path, sizeof(path), "test", 0, 3, 0);
    remove(path);
    remove("test/saves");
    remove("test");
    return failures != 0;
}
