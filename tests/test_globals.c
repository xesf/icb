/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * test_globals.c
 *
 * Global variable table, including the original's quirks.
 */
#include "core/hash.h"
#include "script/globals.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond) do { if (!(cond)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static Globals g;

static void test_load(void)
{
    static const char text[] = "\r\ndemo 0\r\n\r\ntest_var1\r\nchi_held 5\r\nneg -3\r\nlast\t\t12\r\n";
    int n;

    globals_reset(&g);
    n = globals_load(&g, text, sizeof(text) - 1);
    CHECK(n == 6);                               /* "", demo, test_var1, chi_held, neg, last */
    CHECK(g.count == 6 && g.sorted);
    CHECK(globals_find(&g, 0) >= 0);             /* the empty name from the leading line break */
    CHECK(globals_get(&g, hash_string("test_var1"), NULL, 0) == 0);
    CHECK(globals_get(&g, hash_string("chi_held"), NULL, 0) == 5);
    CHECK(globals_get(&g, hash_string("neg"), NULL, 0) == 3);   /* '-' is a separator */
    CHECK(globals_get(&g, hash_string("last"), NULL, 0) == 12);
}

static void test_declare_quirk(void)
{
    uint32_t h = hash_string("door_open");

    globals_reset(&g);
    globals_declare(&g, h, 1);
    /* Unsorted: the lookup sorts and answers "not found", so declaring the
     * same name again adds a second entry. */
    globals_declare(&g, h, 2);
    CHECK(g.count == 2);
    CHECK(globals_find(&g, h) == -1);            /* sorts */
    CHECK(globals_find(&g, h) >= 0);             /* now found */
}

static void test_set_flag(void)
{
    uint32_t h = hash_string("seen");
    int32_t i;

    globals_reset(&g);
    globals_declare(&g, h, 7);
    globals_sort(&g);
    i = globals_find(&g, h);
    CHECK(i == 0 && !g.set[0]);
    CHECK(globals_get(&g, h, NULL, 1) == 7);
    CHECK(g.set[0]);                             /* warned once, then marked */
    globals_set(&g, hash_string("undeclared"), 3);
    CHECK(g.count == 1);                         /* set never declares */
    globals_set(&g, h, 9);
    CHECK(globals_get(&g, h, NULL, 1) == 9);
}

int main(void)
{
    test_load();
    test_declare_quirk();
    test_set_flag();
    if (failures == 0)
        puts("test_globals: ok");
    return failures != 0;
}
