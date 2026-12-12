/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The event manager, including the original's quirks. */
#include "../src/game/events.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main(void)
{
    static EventManager em;
    const char *names[3] = { "a", "b", "c" };
    const uint8_t running[3] = { 1, 1, 1 };

    events_init(&em, 3, names, running);

    /* Only listeners get a post; a new event shows once. */
    events_register(&em, 1, "gunshot");
    events_post(&em, "gunshot", 0);
    CHECK(!events_has_pending(&em, 2));
    CHECK(events_has_pending(&em, 1));
    CHECK(!events_has_pending(&em, 1));
    CHECK(events_last_sender(&em, 1, "gunshot") == 0);
    CHECK(events_did_object_send_last(&em, 1, 0, "gunshot"));
    CHECK(events_check_waiting(&em, 1, "gunshot"));
    CHECK(!events_check_waiting(&em, 1, "gunshot"));

    /* Asking for another event drops a pending line of sight. */
    events_post(&em, event_line_of_sight, 2);
    events_register(&em, 1, "alarm");
    CHECK(!events_check_waiting(&em, 1, "alarm"));
    CHECK(!events_check_waiting(&em, 1, event_line_of_sight));

    /* Unregistering one event clears every pending one. */
    events_register(&em, 1, "x");
    events_post(&em, "alarm", 0);
    events_unregister(&em, 1, "x");
    CHECK(!events_check_waiting(&em, 1, "alarm"));
    /* The freed entry is reused before the list grows. */
    events_register(&em, 1, "y");
    CHECK(em.list[1].count == 4 && strcmp(em.list[1].entry[3].name, "y") == 0);

    /* Suspended: no post to everyone, but a direct post still arrives. */
    events_set_suspended(&em, 1, 1);
    events_post(&em, "alarm", 0);
    events_post_to_object(&em, "y", 1, 2);
    events_set_suspended(&em, 1, 0);
    CHECK(!events_check_waiting(&em, 1, "alarm"));
    CHECK(events_check_waiting(&em, 1, "y"));

    /* A shut-down object is deaf and not registered. */
    events_shut_down_object(&em, 1);
    CHECK(!events_is_registered(&em, 1, "y"));

    /* Timers post once, on their last cycle, if end - start fits the
     * interval. */
    events_register(&em, 2, "tick");
    events_clear_all(&em, 2);   /* the line-of-sight post above */
    events_post_repeating(&em, "tick", 1, 2, 5);
    events_cycle(&em); events_cycle(&em); events_cycle(&em); events_cycle(&em);
    CHECK(!events_has_pending(&em, 2));
    events_cycle(&em);
    CHECK(events_check_waiting(&em, 2, "tick"));
    events_cycle(&em);
    CHECK(!em.timer_active[0]);
    events_post_repeating(&em, "tick", 0, 2, 5);
    for (int i = 0; i < 6; i++)
        events_cycle(&em);
    CHECK(!events_check_waiting(&em, 2, "tick"));

    if (failures == 0)
        printf("test_events: ok\n");
    return failures != 0;
}
