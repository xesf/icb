/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * events.c
 *
 * The event manager of both games (ICB 0x420cd0..0x421980; ED 0xB060
 * higher, the same code and layout). Quirks of the original are kept and
 * marked. Where the original only logged an error (its log is compiled
 * out of the release builds) and then read or wrote out of range, this
 * reports the error and does nothing.
 */
#include "events.h"

#include <stdio.h>
#include <string.h>

const char event_line_of_sight[] = "line_of_sight";
const char event_free[] = "**";

static void report(EventManager *em, const char *fmt, long a)
{
    char msg[160];

    if (em->error == NULL)
        return;
    snprintf(msg, sizeof(msg), fmt, a);
    em->error(em->user, msg);
}

static int bad_id(EventManager *em, long id)
{
    if (id >= 0 && id < em->count)
        return 0;
    report(em, "object id %ld out of range in the event manager", id);
    return 1;
}

/* --- one object's list ------------------------------------------------ */

static int list_find(const EventList *l, const char *name)
{
    int i;

    for (i = 0; i < l->count; i++)
        if (strcmp(l->entry[i].name, name) == 0)
            return i;
    return -1;
}

/* ICB 0x421250: _event_list::Initialise. Only the names of the free
 * entries are reset: the senders and pending flags left by the previous
 * session stay (they are cleared again when an entry is reused). */
static void list_init(EventList *l, const char *owner)
{
    int i;

    l->owner = owner;
    l->pending_count = 0;
    l->new_event = 0;
    l->entry[0].pending = 0;
    l->entry[0].name = event_line_of_sight;
    l->entry[0].sender = -1;
    l->count = 1;
    for (i = 1; i < EVENT_LIST_SIZE; i++)
        l->entry[i].name = event_free;
}

/* ICB 0x420d30: _event_list::AddEventToList. Takes the first free entry,
 * or the entry with that name, or a new one at the end. */
static void list_add(EventManager *em, EventList *l, const char *name)
{
    int i;

    for (i = 0; i < l->count; i++)
        if (strcmp(l->entry[i].name, event_free) == 0 || strcmp(l->entry[i].name, name) == 0)
            break;
    if (i == EVENT_LIST_SIZE) {
        /* The original writes past the list. */
        report(em, "event list full (%ld events)", EVENT_LIST_SIZE);
        return;
    }
    if (i == l->count)
        l->count++;
    if (strcmp(l->entry[i].name, name) != 0) {
        l->entry[i].name = name;
        l->entry[i].pending = 0;
        l->entry[i].sender = -1;
    }
}

/* ICB 0x420e70: _event_list::RemoveEventFromList. */
static void list_remove(EventList *l, const char *name)
{
    int i = list_find(l, name);

    if (i < 0)
        return;
    l->entry[i].name = event_free;
    l->entry[i].sender = -1;
    if (l->entry[i].pending) {
        l->entry[i].pending = 0;
        l->pending_count--;
    }
}

/* ICB 0x420f10: _event_list::ClearAllEvents. */
static void list_clear(EventList *l)
{
    int i;

    l->new_event = 0;
    for (i = 0; i < l->count; i++)
        l->entry[i].pending = 0;
    l->pending_count = 0;
}

/* ICB 0x420f50: _event_list::PostEvent. Only an event in the list is
 * taken; posting it again only updates the sender. */
static void list_post(EventList *l, const char *name, int32_t sender)
{
    int i = list_find(l, name);

    if (i < 0)
        return;
    if (!l->entry[i].pending) {
        l->pending_count++;
        l->entry[i].pending = 1;
    }
    l->entry[i].sender = sender;
    l->new_event = 1;
}

/* ICB 0x421000: _event_list::CheckEventWaiting. Takes the event off the
 * list if it is pending. Quirk: asking for any other event also drops a
 * pending line-of-sight event. */
static int list_check_waiting(EventList *l, const char *name)
{
    int i;

    if (strcmp(name, event_line_of_sight) != 0 && l->entry[0].pending) {
        l->entry[0].pending = 0;
        l->pending_count--;
    }
    if (l->pending_count == 0)
        return 0;
    for (i = 0; i < l->count; i++)
        if (strcmp(l->entry[i].name, name) == 0 && l->entry[i].pending) {
            l->entry[i].pending = 0;
            l->pending_count--;
            l->new_event = l->pending_count != 0;
            return 1;
        }
    return 0;
}

/* --- the manager ------------------------------------------------------ */

/* ICB 0x4216a0: _event_manager::Initialise, at session start. The lists
 * are not cleared first (see list_init). */
void events_init(EventManager *em, uint32_t count, const char *const *names, const uint8_t *running)
{
    uint32_t i;

    if (count > EVENT_MAX_OBJECTS) {
        report(em, "%ld objects, more than the event manager holds", (long)count);
        count = EVENT_MAX_OBJECTS;
    }
    em->count = (uint8_t)count;
    memset(em->alive, 0, sizeof(em->alive));
    memset(em->suspended, 0, sizeof(em->suspended));
    for (i = 0; i < count; i++) {
        list_init(&em->list[i], names[i]);
        em->alive[i] = running[i];
    }
    memset(em->timer_active, 0, sizeof(em->timer_active));
}

/* ICB 0x421350: ShutDownEventProcessingForObject. */
void events_shut_down_object(EventManager *em, uint32_t id)
{
    if (!bad_id(em, id))
        em->alive[id] = 0;
}

/* ICB 0x421390: RegisterForEvent. */
void events_register(EventManager *em, uint32_t id, const char *name)
{
    if (!bad_id(em, id) && em->alive[id])
        list_add(em, &em->list[id], name);
}

/* ICB 0x4213e0: UnregisterForEvent. Quirk: it also clears every pending
 * event of the object. */
void events_unregister(EventManager *em, uint32_t id, const char *name)
{
    if (bad_id(em, id) || !em->alive[id])
        return;
    list_remove(&em->list[id], name);
    list_clear(&em->list[id]);
}

/* ICB 0x421440: ClearAllEventsForObject. */
void events_clear_all(EventManager *em, uint32_t id)
{
    if (!bad_id(em, id) && em->alive[id])
        list_clear(&em->list[id]);
}

/* ICB 0x421490: SetSuspendFlagForObject. A suspended object hears nothing
 * posted to everyone, and its checks answer no. */
void events_set_suspended(EventManager *em, uint32_t id, int suspended)
{
    if (!bad_id(em, id))
        em->suspended[id] = (uint8_t)suspended;
}

/* ICB 0x421290: HasEventPending. Whether an event arrived since the last
 * call; asking clears it. */
int events_has_pending(EventManager *em, uint32_t id)
{
    int r;

    if (bad_id(em, id) || !em->alive[id] || em->suspended[id])
        return 0;
    r = em->list[id].new_event;
    em->list[id].new_event = 0;
    return r;
}

/* ICB 0x4212f0: CheckEventWaitingForObject. */
int events_check_waiting(EventManager *em, uint32_t id, const char *name)
{
    if (bad_id(em, id) || !em->alive[id] || em->suspended[id])
        return 0;
    return list_check_waiting(&em->list[id], name);
}

/* ICB 0x4214d0 with 0x421120: DidObjectSendLastNamedEvent. */
int events_did_object_send_last(EventManager *em, uint32_t caller, int32_t object, const char *name)
{
    int i;

    if (bad_id(em, caller) || bad_id(em, object))
        return 0;
    if (!em->alive[caller] || em->suspended[caller])
        return 0;
    i = list_find(&em->list[caller], name);
    return i >= 0 && em->list[caller].entry[i].sender == object;
}

/* ICB 0x421560 with 0x4211c0: GetIDOfLastObjectToPostEvent. -1 for an
 * event not listened for, but 0 for a shut-down or suspended caller. */
int32_t events_last_sender(EventManager *em, uint32_t caller, const char *name)
{
    int i;

    if (bad_id(em, caller) || !em->alive[caller] || em->suspended[caller])
        return 0;
    i = list_find(&em->list[caller], name);
    return i < 0 ? -1 : em->list[caller].entry[i].sender;
}

/* ICB 0x4215c0: PostNamedEventToObject. Quirk: unlike a post to everyone,
 * it reaches a suspended object, and even a shut-down one if suspended. */
void events_post_to_object(EventManager *em, const char *name, int32_t target, int32_t sender)
{
    if (bad_id(em, sender) || bad_id(em, target))
        return;
    if (em->alive[target] || em->suspended[target])
        list_post(&em->list[target], name, sender);
}

/* ICB 0x421770: PostNamedEvent, to every running, unsuspended object
 * (the sender included, if it listens). */
void events_post(EventManager *em, const char *name, int32_t sender)
{
    uint32_t i;

    for (i = 0; i < em->count; i++)
        if (em->alive[i] && !em->suspended[i])
            list_post(&em->list[i], name, sender);
}

/* ICB 0x421640: IsObjectRegisteredForEvent. */
int events_is_registered(EventManager *em, uint32_t id, const char *name)
{
    if (bad_id(em, id) || !em->alive[id])
        return 0;
    return list_find(&em->list[id], name) >= 0;
}

/* ICB 0x421840: PostRepeatingEvent, with _event_timer::SetEventName. */
void events_post_repeating(EventManager *em, const char *name, uint32_t start, uint32_t interval, uint32_t end)
{
    EventTimer *t;
    int i;

    for (i = 0; i < EVENT_TIMERS && em->timer_active[i]; i++)
        ;
    if (i == EVENT_TIMERS) {
        report(em, "all %ld event timers in use", EVENT_TIMERS);
        return;
    }
    if (strlen(name) >= EVENT_NAME_MAX)
        report(em, "timer event name longer than %ld characters", EVENT_NAME_MAX - 1);
    t = &em->timer[i];
    snprintf(t->name, sizeof(t->name), "%s", name);
    t->start = start;
    t->end = end;
    t->interval = interval;
    t->now = 0;
    em->timer_active[i] = 1;
}

/* ICB 0x4217d0: the timer part of each game cycle, before the objects
 * run. Quirk: a timer posts only on its last cycle (now == end), and only
 * if end - start is a multiple of the interval, so a "repeating" event
 * fires once at most. The sender is whatever the slot held (0 unless a
 * saved game set it). */
void events_cycle(EventManager *em)
{
    int i;

    for (i = 0; i < EVENT_TIMERS; i++) {
        EventTimer *t = &em->timer[i];

        if (!em->timer_active[i])
            continue;
        t->now++;
        if (t->now > t->end) {
            em->timer_active[i] = 0;
        } else if (t->now == t->end) {
            uint32_t d = t->now - t->start;

            if (t->interval == 0 || d % t->interval == 0)
                events_post(em, t->name, t->sender);
        }
    }
}
