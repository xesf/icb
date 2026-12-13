# Events

Objects tell each other that something happened by posting named events,
such as `"gunshot"` or `"lift_ascend"`. The event manager is the same code
in both games (In Cold Blood 0x420cd0–0x421980; El Dorado 0xB060 higher).
Code: `src/game/events.c`; script functions in `src/game/opcodes.c`.

## How it works

Each object has a list of up to 20 event names it listens for. Entry 0 is
always `line_of_sight`. An object adds names with `fn_register_for_event`,
usually in its `InitScript`.

Posting an event marks it pending in every list that has the name, and
stores the id of the sender. An object that is not listening for the name
gets nothing. Posting the same event again before it is read only updates
the sender.

A posted event does two things for the listener:

1. Its script can ask for it: `fn_is_event_waiting("gunshot")` answers 1
   once and takes the event off the list.
2. At the start of its next cycle the object re-runs its `LogicContext` from
   the start (see `logic.md`, pre-logic check). The context can then choose
   a script that reacts. This flag is cleared when it is read, and set again
   only by a new post.

Timers post an event to everyone later (`fn_post_future_event`,
`fn_post_repeating_event`). There are 4 timer slots; they count game cycles
and are checked before the objects run.

## Object states

| State | Effect |
|---|---|
| Running | Normal. |
| Shut down | Set by `Shut_down_object`, `fn_kill_me` and `fn_shut_down_event_processing`. Hears nothing, all checks answer no, cannot register. |
| Suspended | Set by `fn_suspend_events`. Posts to everyone skip it and its checks answer no, but a post addressed to it still arrives and is waiting when it is unsuspended. |

## Quirks of the original, kept

- Asking for any event other than `line_of_sight` drops a pending
  `line_of_sight` event, unread.
- `fn_unregister_for_event` also clears every pending event of the object.
- A post addressed to one object reaches it if it is running *or*
  suspended, so a shut-down object that is also suspended still gets it.
- `fn_get_id_of_last_object_to_post_event` answers -1 for an event the
  object does not listen for, but 0 when the object is shut down or
  suspended.
- A timer posts only on its last cycle, and only if (end − start) is a
  multiple of the interval (or the interval is 0). So a "repeating" event
  fires once at most; `fn_post_future_event(name, n)` fires once, after
  n cycles. The sender of a timer post is never set (0).
- The manager is global: it is not cleared between sessions. Each session
  start resets the names in every list, but not the pending flags and
  senders of the entries beyond the first; those are reset when an entry is
  reused.
- Sizes are fixed: 116 objects, 20 events per object, 4 timers, timer names
  of 15 characters. The original does not check them (its error log is
  compiled out) and overwrites memory; this version reports and refuses.

## Script functions

Only `fn_is_event_waiting` is an original name; the others are ours,
after the manager method each one calls. Object arguments are names.

| ICB | ED | Function | Manager method |
|---:|---:|---|---|
| 21 | 21 | `fn_register_for_event(event)` | RegisterForEvent |
| 22 | 22 | `fn_unregister_for_event(event)` | UnregisterForEvent |
| 23 | 23 | `fn_register_object_for_event(object, event)` | RegisterForEvent |
| 24 | 24 | `fn_unregister_object_for_event(object, event)` | UnregisterForEvent |
| 25 | 25 | `fn_post_event(event)` | PostNamedEvent (to everyone) |
| 26 | 26 | `fn_post_future_event(event, cycles)` | PostRepeatingEvent |
| 27 | 27 | `fn_post_repeating_event(event, start, interval, end)` | PostRepeatingEvent |
| 28 | 28 | `fn_post_named_event_to_object(object, event)` | PostNamedEventToObject |
| 77 | 71 | `fn_clear_all_events()` | ClearAllEventsForObject (and speech) |
| 79 | 72 | `fn_is_event_waiting(event)` | CheckEventWaitingForObject |
| 80 | 73 | `fn_did_object_send_last_event(object, event)` | DidObjectSendLastNamedEvent |
| 81 | 74 | `fn_get_id_of_last_object_to_post_event(event)` | GetIDOfLastObjectToPostEvent |
| 106 | 92 | `fn_shut_down_event_processing()` | ShutDownEventProcessingForObject |
| 157 | 125 | `fn_is_registered_for_event(event)` | IsObjectRegisteredForEvent |
| 158 | 126 | `fn_is_object_registered_for_event(object, event)` | IsObjectRegisteredForEvent |
| 174 | 136 | `fn_post_named_event_to_object_id(id, event)` | PostNamedEventToObject |
| 184 | 144 | `fn_suspend_events()` | SetSuspendFlagForObject (and speech) |
| 185 | 145 | `fn_unsuspend_events()` | SetSuspendFlagForObject (and speech) |

The speech parts of `fn_clear_all_events` and the suspend functions call
the conversation manager. Those parts are not reversed yet (`speech.md`).

## Data layout

Per object (`_event_list`, 248 bytes):

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | owner name (pointer) |
| 4 | 20 × 12 | entries: name pointer, sender id (−1 = none), pending byte |
| 244 | 1 | number of pending entries |
| 245 | 1 | entries in use (freed ones are named `**`) |
| 246 | 1 | new-event flag |

The manager: 116 lists, then 4 timers of 36 bytes (sender, start, end,
interval, cycles counted, name[16]), the object count (byte), 4
timer-active bytes, 116 running bytes and 116 suspended bytes. A saved
game stores the active timers (ICB 0x421900 / 0x421980).
