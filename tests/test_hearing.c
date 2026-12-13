/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Hearing: volumes, thresholds and the original's quirks. */
#include "../src/game/session.h"
#include "../src/core/hash.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static Session s;
static GameState g;
static ObjectLogic logic[3];

int main(void)
{
    Hearing *h = &g.hearing;

    s.game = &g;
    s.count = 3;
    s.logic = logic;
    s.player_target = -1;
    cameras_reset(&s.cameras);
    hearing_reset(h, 0);
    CHECK(h->max_hearers == 24 && h->max_links == 10 && h->recent[0].age == 0xFFFFFFFFu);

    /* Two characters, 500 and 10000 away from a prop at the origin.
     * There are no floors, so neither is in the sound's area: half
     * volume. 500 is within the default near range (1000): 127 / 2 = 63.
     * 10000: 127 * (14062500 - 6250000) / (14062500 - 62500) = 70, so 35. */
    logic[0].image_type = logic[1].image_type = 1;
    logic[0].mega = &s.megas[0];
    logic[1].mega = &s.megas[1];
    logic[0].floor = logic[1].floor = -1;
    s.megas[0].x = 500.0f;
    s.megas[1].z = -10000.0f;
    CHECK(hearing_listen(h, 0, "open") && hearing_listen(h, 1, "open"));
    CHECK(h->count == 2 && h->hearer[0].threshold == 56);   /* sensitivity 5 */
    hearing_object_sound(&s, 2, 0, "door_test", "open");
    CHECK(hearing_heard_something(h, 0) && !hearing_heard_something(h, 1));
    CHECK(h->recent[0].name == hash_string("open") && h->recent[0].age == 0);

    /* The keenest sensitivity hears it. */
    hearing_set_sensitivity(h, 1, 9);
    CHECK(h->hearer[1].threshold == 0);
    hearing_object_sound(&s, 2, 0, "door_test", "open");
    CHECK(hearing_heard_something(h, 1));

    /* Asking about another sound forgets the one heard. */
    CHECK(!hearing_heard_this(h, 0, "close"));
    CHECK(!hearing_heard_something(h, 0) && !hearing_heard_this(h, 0, "open"));
    CHECK(hearing_heard_this(h, 1, "open") && !hearing_heard_something(h, 1));

    /* Nobody hears its own sound, nor while suspended, nor what it does
     * not listen for. */
    hearing_object_sound(&s, 0, 0, "door_test", "open");
    CHECK(!hearing_heard_something(h, 0));
    hearing_suspend(h, 1, 1);
    hearing_object_sound(&s, 2, 0, "door_test", "open");
    CHECK(!hearing_heard_something(h, 1) && hearing_heard_this(h, 0, "open"));
    hearing_object_sound(&s, 2, 0, "door_test", "close");
    CHECK(!hearing_heard_something(h, 0));

    /* Ten names at most. */
    {
        static const char *const n[9] = { "a", "b", "c", "d", "e", "f", "g", "h", "i" };
        int i;

        for (i = 0; i < 9; i++)
            CHECK(hearing_listen(h, 0, n[i]));
        CHECK(!hearing_listen(h, 0, "j") && hearing_listen(h, 0, "a"));
    }

    /* Sounds age each cycle; the never-made ones wrap to 0 and age too. A
     * new name takes the oldest slot, the first if several. (In a session
     * the cycle runs before any sound, so the free slots are as old as
     * the session.) */
    hearing_cycle(h);
    CHECK(h->recent[0].age == 1 && h->recent[1].age == 1 && h->recent[2].age == 0);
    {
        int32_t x, z;

        hearing_object_sound(&s, 1, 0, "door_test", "foot");
        CHECK(h->recent[0].name == hash_string("foot") && hearing_last_place(h, "foot", &x, &z) && x == 0 &&
              z == -10000);
        CHECK(!hearing_last_place(h, "gunshot", &x, &z));
    }

    printf("%s\n", failures ? "FAIL" : "ok");
    return failures != 0;
}
