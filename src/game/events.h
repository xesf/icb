/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * events.h
 *
 * The event manager: named events that objects post to each other, the
 * same in both games. Each object has a list of the event names it listens
 * for; posting an event marks it pending in every list that has it, with
 * the id of the sender. Scripts poll their list (fn_is_event_waiting), and
 * a new event makes the object re-run its logic context at the start of
 * its next cycle (docs/engine/events.md).
 */
#ifndef ICB_GAME_EVENTS_H
#define ICB_GAME_EVENTS_H

#include <stdint.h>

#define EVENT_MAX_OBJECTS 116  /* the original's fixed array size */
#define EVENT_LIST_SIZE    20  /* events an object can listen for */
#define EVENT_TIMERS        4
#define EVENT_NAME_MAX     16  /* timer event names, with the terminator */

/* Always entry 0 of a list: every object hears line of sight. */
extern const char event_line_of_sight[];
/* The name of a free entry. */
extern const char event_free[];

/* One entry of an object's list (12 bytes in the original). */
typedef struct {
    const char *name;
    int32_t     sender;       /* last object to post it, or -1 */
    uint8_t     pending;
} EventEntry;

/* An object's list (the original _event_list, 248 bytes). */
typedef struct {
    const char *owner;                     /* +0: the object's name */
    EventEntry  entry[EVENT_LIST_SIZE];    /* +4 */
    uint8_t     pending_count;             /* +244 */
    uint8_t     count;                     /* +245: entries in use or freed */
    uint8_t     new_event;                 /* +246: cleared by events_has_pending */
} EventList;

/* A timer posting an event to everyone (the original _event_timer). */
typedef struct {
    int32_t  sender;          /* +0: never set by PostRepeatingEvent */
    uint32_t start;           /* +4 */
    uint32_t end;             /* +8 */
    uint32_t interval;        /* +12 */
    uint32_t now;             /* +16: cycles since posted */
    char     name[EVENT_NAME_MAX];   /* +20 */
} EventTimer;

typedef struct {
    EventList  list[EVENT_MAX_OBJECTS];
    EventTimer timer[EVENT_TIMERS];
    uint8_t    count;                         /* objects */
    uint8_t    timer_active[EVENT_TIMERS];
    uint8_t    alive[EVENT_MAX_OBJECTS];      /* 0 once shut down */
    uint8_t    suspended[EVENT_MAX_OBJECTS];
    /* Reports what the original only logged (out-of-range ids, a full
     * list or timer table). May be NULL. */
    void      (*error)(void *user, const char *message);
    void       *user;
} EventManager;

/* names[i] and running[i] for each object of the session. */
void events_init(EventManager *em, uint32_t count, const char *const *names, const uint8_t *running);
void events_shut_down_object(EventManager *em, uint32_t id);
void events_register(EventManager *em, uint32_t id, const char *name);
void events_unregister(EventManager *em, uint32_t id, const char *name);
void events_clear_all(EventManager *em, uint32_t id);
void events_set_suspended(EventManager *em, uint32_t id, int suspended);
int events_has_pending(EventManager *em, uint32_t id);
int events_check_waiting(EventManager *em, uint32_t id, const char *name);
int events_did_object_send_last(EventManager *em, uint32_t caller, int32_t object, const char *name);
int32_t events_last_sender(EventManager *em, uint32_t caller, const char *name);
void events_post_to_object(EventManager *em, const char *name, int32_t target, int32_t sender);
void events_post(EventManager *em, const char *name, int32_t sender);
int events_is_registered(EventManager *em, uint32_t id, const char *name);
void events_post_repeating(EventManager *em, const char *name, uint32_t start, uint32_t interval, uint32_t end);
void events_cycle(EventManager *em);

#endif
