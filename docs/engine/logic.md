# How objects run

This page describes how a game session sets up its objects and runs their
scripts each game cycle. Both games work the same way; the addresses are
In Cold Blood's (El Dorado's are in `decomp/functions/ed_engine.tsv`).
Code: `src/game/session.c`, `src/game/opcodes.c`. The data formats are in
`docs/formats/objects.md` and `docs/formats/scripts.md`.

Run a session headless, with a trace of every opcode function call:

```
icbtool run data/icb/m/fp3ynha/4g0flhb.sex 30
```

A `~` in the trace marks a function that is not reversed yet. It returns 0
and pauses the script until the next cycle (during set-up it lets the
script go on instead). The end of the output counts the calls per
function, which shows what to reverse next.

## Set-up: `Initialise_objects` (0x469890)

1. The first time in a game only: run the script `player::globals` with the
   player object.
2. For each object, in file order: run its `InitScript`, then the script
   `<object name>::local_init` if the session has one. An object without an
   init script is shut down.
3. Point the object's logic at level 0, at the start of its `LogicContext`.

Then it lists the characters (at most 24) and sets up the player. Those
steps are not reversed yet.

Script names: every script in a session's `scripts` file is hashed from
`<object name>::<script name>`, for example `keiffer::logic` or
`keiffer::local_init`. `InitScript` scripts use another name, not found yet.

## Each cycle: `Process_game_session` (0x469fa0)

Before the objects, the session ticks the event timers (`events.md`) and
runs the conversation (`speech.md`), and updates sound
([sound.md](sound.md)). Then, for each object in file order:

- A shut-down object (status 1) is skipped.
- Its logic mode decides what runs:

| Mode | Meaning |
|---:|---|
| 0 | Scripts: the pre-logic check, then one logic cycle. |
| 1 | Frozen by `fn_no_logic`: nothing runs. |
| 2, 3, 4 | Characters asleep out of the player's view (`camera.md`): mode 3 (`fn_set_mega_off_camera_hold`; 4 is the same) wakes when it comes into view, mode 2 (`fn_set_mega_slice_hold(h)`) also within h of the player's height. Their floor and view are still updated. |
| 5, 6, 7 | Built-in logic instead of scripts, set by `fn_set_custom_simple_animator`, `fn_set_custom_button_operated_door` and `fn_set_custom_auto_door`. See below. |

After the logic, characters (image type 1) get their animation and
movement updates (not reversed yet), then find their floor again
(`docs/formats/world.md`).

Modes 2–4, read from the cycle code: a character in mode 2 or 3/4 is
paused while it is far from the player in height (the distance is a
per-character setting), and goes back to mode 0, with its pending events
cleared, once it is near again or something wakes it. A per-object
setting (logic record +188, 5 at start) chooses whether it may be paused
like this. Not implemented yet.

## Built-in logic: animators and doors (`src/game/custom.c`)

These objects hand their logic to the engine. Their `logic` scripts are only
a debug print ("lib_button_operated_door says hoot if you see this"). The
parameters live in a shared area of the logic record (+32..+76), which also
holds the near list of `fn_object_name_to_list`.

- **Simple animator** (mode 5, ICB 0x4129a0): loops the prop's first
  animation, a frame per cycle.
- **Button-operated door** (mode 6, ICB 0x412b00): states closed, opening,
  closing and open. It opens when its own variable `state` is 0 (a button's
  script sets it), or, while closed, when Chi (`fn_register_chi`) is within
  200 of it on another floor than the player, so she can follow. Once open
  it waits 36 cycles, then stays open while a character of its near list is
  within 300 (`fn_near_list`), then closes and sets `state` to 1. El
  Dorado's version skips the near list.
- **Automatic door** (mode 7, ICB 0x4131c0): opens for any living character
  within a square around it (the range is a parameter, 320 in the data) and
  less than 200 below or above. It closes 48 cycles after the last one
  leaves, unless held, by playing the opening animation backwards, and
  turns round if someone comes back. El Dorado's version uses 206 for the
  height, closes an opening door at once when everyone has left, and writes
  its state to the `state` variable.

A door with nothing to do goes to sleep unless it is in view of the camera,
and the cycle skips sleeping objects until the camera code wakes them
(ICB 0x4697b0, 0x469840). There is no camera yet, so every object counts as
in view and nothing sleeps.

At the end of set-up the session lists its running characters (at most 24;
the automatic doors look through this list) and makes the object named
`player` the player.

## Logic levels

An object's logic record keeps two levels, each with its own resume
position:

- Level 0 runs `LogicContext`, which only chooses.
- Level 1 runs the chosen script.

`virtual_script` variant 0 (`fn_context_chosen_logic` → `Context_check`,
0x4417b0) moves to level 1 with the chosen script, but only if it is not
the script already chosen. So an object whose context keeps choosing
`logic` carries on in `logic` where it paused.

`fn_new_script(script)` (ICB 0x441c20, ED 0x446250) sends an object to
another of its own scripts, at level 1 and from its start. The call ends
the script that makes it. The Remora's pages, among others, work this
way.

## One logic cycle (0x46aad0)

```
repeat:
    run the script at the current level, from where it paused
    if it finished:
        drop one level (a character that was using an object stops)
        if at level 0:
            forget the chosen script, run LogicContext from the start
            if it chose nothing: shut the object down, stop
until a script pauses
```

A script that switches script (`virtual_script`) makes the loop run the new
script in the same cycle. After 1,000 rounds the original reports "object
is in an infinite loop" and goes on; this version stops the cycle there.

A character using an object (for example the player at a console) runs
that object's chosen script on that object's variables, through its own
logic record.

## Pre-logic check (0x46a980)

Before its logic cycle, an object that has something new re-runs
`LogicContext` from the start, so it can switch script at once. "New" is
any of: a context request flag, a new event for it (event manager,
0x421290, see `events.md`), or a sound it heard (0x471a20, see
`hearing.md`). Objects in a conversation (speech state 1 or 2) are
skipped; an object leaving one (state 3) drops its pending events
instead.

## Opcode functions reversed so far

| Function | What it does |
|---|---|
| Events | The 18 event functions, see `events.md`. |
| `fn_create_mega()` | Take a character record (24 per session). |
| `fn_set_voxel_image_path(character, outfit)` | Name the character's outfit cluster; the object is now a character, standing. |
| `fn_init_from_nico_file()`, `fn_init_from_marker_file()`, `fn_init_mega_from_nico()` | Place the object (`docs/formats/world.md`). |
| `fn_get_objects_x/y/z(object)` | Its position, in whole units. |
| `fn_is_mega_within_area(object, x1, z1, x2, z2)` | Is the character strictly inside the rectangle? |
| `fn_is_object_on_this_floor(object, floor)` | Is it on the floor with that name? |
| `fn_prop_animate(anim)`, `fn_test_prop_anim`, `fn_prop_set_to_first_frame`, `fn_prop_set_to_last_frame` | Prop animation (`docs/formats/world.md`). |
| `fn_set_interact()`, `fn_stop_interact()` | Set and clear logic record +198. Our names, after the log messages; the meaning is not confirmed. |
| `fn_print(value)` | A debug print. Our name. |
| `fn_has_nico()` | Does this object have a nico position? Our name. |
| `fn_object_name_to_list(object)`, `fn_near_list(distance)` | Build the object's near list (at most 10); is a living character of it within distance (and 200 in height)? |
| `fn_register_chi()` | This object is Chi, the companion. |
| `fn_watch_object(o)`, `fn_stop_watching_object(o)`, `fn_object_watches(w, o)`, `fn_object_stops_watching(w, o)` | Start or stop watching: see `sight.md`. Our names. |
| `fn_can_see(o)`, `fn_can_object_see(w, o)` | Did the last test see it? Our names. |
| `fn_set_field_of_view(deg)`, `fn_set_sight_range(d)`, `fn_set_sight_height(h)` | The watcher's limits. |
| `fn_line_of_sight_suspend()`, `fn_line_of_sight_unsuspend()`, `fn_line_of_sight_now(o, stance)` | See `sight.md`. |
| `fn_can_see_in_dark(flag)`, `fn_mega_never_in_shadow(flag)` | The dark rule. |
| `fn_is_object_on_our_floor(o)` | Is o in the view of our floor's camera? 0 in the first cycle. |
| `fn_is_dead_body_on_our_floor()` | Is a dead character in that view? Our name. |
| `fn_are_we_on_camera()`, `fn_hold_if_off_screen()` | Are we in the view of the camera in use? The second holds the script until we are. The first name is ours. |
| `fn_are_we_on_screen()` | Is a 200 unit box at our feet on the screen? See `camera.md`. |
| `fn_is_object_on_screen(name)` | Is the object's point on the screen, 100 or more in front? See `camera.md`. |
| `fn_floor_and_floor_camera_linked(f1, f2)` | Each floor shows in the other's camera view too. |
| `fn_switch_to_manual_camera(set, camera, floor)`, `fn_release_manual_camera()` | A fixed camera, until released (second name ours). |
| `fn_set_camera_hold(flag)`, `fn_set_mega_off_camera_hold()`, `fn_set_mega_slice_hold(h)` | Sleep out of view: props (far mode 1) and characters (modes 3 and 2). |
| `fn_set_as_player(o)` | El Dorado: o is the player. |
| `fn_sound_new_entry(n)`, `fn_sound_remove_entry(n)`, `fn_sound_set_hearing_sensitivity(0..9)` | What we listen for, and how keenly (`hearing.md`). |
| `fn_sound_heard_this(n)`, `fn_sound_heard_something()` | Did we hear it? The first forgets what was heard, even another sound. |
| `fn_sound_suspend()`, `fn_sound_unsuspend()`, `fn_sound_link_floors(f1, f2)` | Deaf for a while; floors that hear each other. |
| `fn_set_sfx(kind, sfx)` | Our own sfx for gunshot, ricochet, tinkle, or a door's open and close. Our name. |
| `fn_object_sfx(sfx, n)`, `fn_object_sfx_restart(sfx, n, t)`, `fn_sfx_from_object(o, sfx, n, x, y, z, rel)`, `fn_sfx_from_object_restart(...)` | A sound made at an object: heard by those near. Nothing is played. Our names. |
| `fn_sfx_at_point`, `fn_sfx_volume_pan`, `fn_stop_object_sfx` | Sounds only played, heard by nobody ([sound.md](sound.md)). Our names. |
| `fn_get_object_state_flag(o)` | o's variable `state` (a door's: 0 open). Our name. |
| `fn_is_door_open(d)` | Is the automatic door's state (+36) 0? Our name. |
| `fn_is_current_camera(n)` | Is n part of the path of the camera in use? Our name. |
| `fn_set_weapon(name)` | `unarmed`, `gun`, `crouched` or `crouched_gun`. An unknown name pauses the script. |
| `fn_get_persons_weapon(object)` | 1 if the character holds a gun (`gun`, `crouched_gun`). |
| `fn_set_to_dead()`, `fn_get_state_flag(object)` | Mark the character dead; ask whether it is. A dead character is not animated. |
| `fn_is_object_near(object, distance)` | Our name. Less than distance away on the ground and less than 200 in height. The original's error message says `fn_is_object_dead`, copied from elsewhere. |
| `fn_random(n)` | `rand() % n`, with the Microsoft C library generator. ICB never seeds it, so its sequence is the same every run; ED seeds it with the time. |
| `fn_kill_me()` | Shut this object down for good. |
| `fn_no_logic()` | Freeze this object's logic (mode 1). |
| `fn_pause(n)` | Hold the script on this call for n cycles. Our name. Uses the record's "looping" flag and counter, which a script switch clears. |
| `fn_get_objects_lvar_value(object, variable)` | Another object's variable, by names. |
| `fn_player()` (ICB op 12, our name) | The player's control, every cycle. See `player.md`. |
| `fn_prime_player_history()` | Start the player's floor history at its floor. |
| `fn_can_hear_players_feet()` | Does the current character hear the player's feet? Always 0 in El Dorado, which leaves the result alone. |
| `fn_is_mega_near_mega(a, b, range)` | Within 200 in height, and nearer than range across. |
| `fn_set_evil(flag)` | An armed player targets evil characters first. |
| `fn_three_sixty_interact()`, `fn_interact_crouched()` (op 389, our name) | How the player can use this prop: from any side facing it, or crouching. |
| `fn_lift_process_list`, `fn_register_platform_coords`, `fn_use_lift` and two more | Lifts. See `lift.md`. |
| `fn_request_speech`, `fn_speak`, `fn_converse` and 29 more | Conversations. See `speech.md`. |
| `fn_play_generic_anim`, `fn_face_object`, `fn_set_anim_speed` and 19 more | Character animation and turning. See `animation.md`. |

Running every session of both games for 100 cycles ends with no script
errors and no runaway loops.

## Scripts of other objects

- **Sockets.** `fn_call_socket(object, script)` runs a script of another
  object at once, for the calling object, and gives back its value (ICB
  `0x42d4d0`). In it, `socket_force_new_logic(script)` (op 39 in both
  games) makes the object that owns it drop what it does and run another
  of its own scripts as its logic. This is how a guard falls when struck.
- **`fn_mega_interacts(object, script)`** makes a character use an object
  as the player would. The object's script runs as logic level 2, and the
  character's own script then goes on.
- **`fn_mega_generic_interact(object)`** does so with the script
  `interact`, and **`fn_interact_with_id(id, script)`** with an object
  given by id. `fn_set_interacting(object)` only sets the object it uses,
  and op 200 (`fn_clear_interacting`, our name) clears it.
- **`fn_sony_door_interact(near, far, sides)`** picks which of a door's
  two objects the character uses: the near side's if it faces it, else
  the far side's.
- **`fn_hold_while_list_near_nico(nico, near)`** holds a door open: the
  script waits while a living character of its near list is there.
- **`fn_kill_object(object)`** shuts an object down for good, and
  **`fn_restart_object()`** makes this object's context choose again.
- **`fn_set_sleep(object, on)`** freezes an object's logic, and
  `fn_set_mega_wait_for_player()` holds a character until it comes into
  view (mode 4).

## Teleports

`fn_teleport(object, x, z)` puts a character at an object's place, or
from the world's origin with `"from_origin"`, moved by (x, z).
`fn_teleport_to_nico` puts it at a nico, facing as it does;
`fn_panless_teleport_to_nico` (our name for the op) keeps its pan,
`fn_teleport_to_nico_y`, `fn_teleport_z` and `fn_teleport_y_to_id` change
only the height.

## Standing idle (ICB `0x46aff0`, ED `0x464a60`)

A character that waits does something small now and then: scratches, looks
round. Each cycle that all of this is so counts one:

- its script waits by counting cycles (logic +12, `fn_pause`);
- it stands, not crouched, and takes no part in a conversation;
- it is in the camera's view, and in El Dorado it is not the player.

After 25 of them (mega +1392, ED +1332) the script `<name>::idle` runs, if
the character has one and level 1 of its logic is running. It runs on level 2: the
script below waits, and goes on where it was. All characters of both games
that wait have one.
