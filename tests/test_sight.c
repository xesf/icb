/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Line of sight: the watch tables, including the original's quirks. */
#include "../src/game/sight.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main(void)
{
    static Sight si;

    sight_init(&si, 116);
    CHECK(si.per_cycle == 3 && si.fov[5] == 180 && si.range[5] == 2000 && si.height[5] == 100.0f);

    /* A watch counts once; nobody watches itself. */
    sight_watch(&si, 1, 2);
    sight_watch(&si, 1, 2);
    sight_watch(&si, 3, 3);
    CHECK(si.watches == 1 && si.watching[1] == 1 && si.watching[3] == 0);
    CHECK(sight_bit(si.watches_bits, 1, 2));

    /* Unwatching also forgets that it saw. */
    si.sees[14 * 1] |= 1 << 2;
    sight_unwatch(&si, 1, 2);
    CHECK(si.watches == 0 && !sight_bit(si.sees, 1, 2));

    /* Rows are 14 bytes, 112 bits: object 112 shares a byte with object 0
     * of the next watcher. */
    sight_watch(&si, 4, 112);
    CHECK(sight_bit(si.watches_bits, 5, 0));

    /* Suspending clears what it sees and what sees it. */
    si.sees[14 * 7] |= 1 << 1;   /* 7 sees 1 */
    si.sees[14 * 1] |= 1 << 7;   /* 1 sees 7 */
    sight_suspend(&si, 7);
    CHECK(si.suspended[7] && !sight_bit(si.sees, 7, 1) && !sight_bit(si.sees, 1, 7));

    if (failures == 0)
        printf("sight: all passed\n");
    return failures != 0;
}
