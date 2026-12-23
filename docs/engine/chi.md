# Chi

Code: `src/game/chi.c`. For El Dorado's version, see the last section.

Chi is the partner who follows the player. Her script registers her
(`fn_register_chi`), sets two distances (op 376), starts following
(`fn_start_chi_following`, op 189), then calls op 141 every cycle. That
op ("our name" `fn_chi`, ICB 0x40f080) runs her step (0x40f0a0) until
the step is done for the cycle.

## The player's history

The player's logic keeps a ring of 10 history entries (session +23688,
16 bytes each; player.c). The newest is at +23848. An entry is one of
these:

- **A floor the player stepped onto**, with where they stepped on.
- **An object they went through** (`used` = 1), such as a door or lift.
  The object's script adds it with op 225 or 191. Op 309
  (`fn_send_chi_to_named_object`) adds a named object.

Chi keeps her own place in the ring (+23852). While her place is behind
the newest entry, she goes to the next one:

- **A floor entry:** she routes to the point where the player stepped
  on. She runs if the player is 400 or more away. When she arrives
  (state 0), she moves her place on by one.
- **An object entry:** she runs that object's `chi` script (or else its
  `interact` script) as logic level 2, on the object's variables
  (`chi_interacts`, 0x442e50). Back from it (state 1), she moves her
  place on by two.

If the object has neither script, she is "lost" (mode 2). She follows
again when she is on the player's floor.

## On the player's floor

Once she has caught up, she decides each cycle (state 7):

- **Too far away.** Beyond the far distance, if the player is at her
  height and has moved, she routes to the player within a square of 450
  either side (state 9). She runs when the player is 400 or more away;
  when she walks, she ends in a stand.
- **Bumbling.** When her timer (+23872, 50 to 249 cycles, set at
  random) runs out, she walks to one of the player's last three crumbs
  (state 8). A crumb is a point recorded every 12 cycles of movement.
  The route is limited to a square of 300 either side of the crumb.
- **Stopping.** A walk ends early within half the near distance (when
  bumbling) or within the near distance (walking up to the player). She
  then stops through `walk_to_stand` (state 3).
- **Trouble.** If she is on screen, within the far distance and at the
  player's height, and either the player is in trouble (+23930, op 354)
  or she sees the player armed, she goes to fight (state 6, below).

## Script calls

| Op | Call | |
|---|---|---|
| 141 | `fn_chi` | her step, every cycle |
| 189, 249 | `fn_start_chi_following`, `fn_stop_chi_following` | mode 1 and mode 3 |
| 376 | `fn_set_chi_distances(near, far)` | kept squared (+23932, +23936) |
| 197 | `fn_get_chi_mode` | 1 following, 2 lost, 3 stopped |
| 223 | `fn_is_chi_following` | registered, running, following and alive |
| 224 | `fn_wait_for_chi` | repeats until she has caught up |
| 230 | `fn_chi_catch_up` | she counts as caught up |
| 225, 191, 309 | add an object to the history | see above |
| 354 | `fn_chi_check_trouble` | the player is in trouble if she sees them, or is fighting |
| 140 | `fn_simple_chi` | "not supported" in the original too |

Only `fn_start_chi_following`, `fn_stop_chi_following`,
`fn_simple_chi` and `fn_send_chi_to_named_object` are names from the
executable; the other names are ours.

## Fighting

She fights when the player is armed in her sight, or in trouble. "In
trouble" (+23930) is set by her script, through op 354, when she hears a
shot.

| State | What she does |
|---:|---|
| 6 | Waits (+23929: 3 cycles, or none if the player was in trouble), then takes her gun and picks a target. |
| 4 | Plays `pull_out_weapon` or `stand_and_shoot`, then goes to 11. |
| 11 | Decides, below, after a wait. |
| 13 | Turns to the target, 3 times as fast. |
| 5 | Turns to face anywhere, 2 times as fast. |
| 12 | Plays `pull_out_weapon` backwards, puts the gun away and follows again (state 7). |

**Her target** (+23924, 0x40eef0) is the first evil character of the
session's list that is alive, in view and seen by her.

**In state 11** she puts the gun away (0x40efd0) in any of these cases:

- The player has gone on to another floor or through a door.
- The player is not in trouble, holds no gun and she sees them.
- She is out of view.
- She does not see the player, though she faces them (within 0.2 of a
  turn): something is between them.

Otherwise, when the wait is over:

- **A target, and the player in trouble:** she shoots if she faces the
  target, else she turns to it. Every shot hits: the target's `gun_shot`
  script runs. She then waits 1 to 10 cycles.
- **A target, but no trouble:** she turns to it and only aims.
- **No target:** she picks one, or looks about when there is none, and
  the player is no longer in trouble. She then waits 6 to 15 cycles.

## A failed interaction

When an object has no `chi` or `interact` script, the original leaves
her "interacting", so she would run her own script on the object's
variables. The reimplementation clears it.

## El Dorado's sidekick

El Dorado has the same partner logic (ED 0x40d8b0), run by Miguel or
Tulio. The ops are ED 110 (`fn_chi`), 149 and 188 (start and stop), 150,
172 and 231 (history), 155, 170, 171, 177, 204 (`fn_register_chi`) and
289 (distances). The step is chi's without the fighting. The
differences:

- **States.** They are numbered 0 routing, 1 through an object,
  2 stopping, 3 deciding, 4 bumbling and 5 walking up.
- **Catching up.** On the player's floor and at the player's height,
  she catches up with the history at once.
- **Waiting.** When the player is within 100 of the next history point,
  she waits there in a stand. When a route to that point finds she is
  already there, she catches up.
- **Objects.** She uses an object's `sidekick` script, else its
  `interact` script.
- **Stopping.** She stops through `walk_right_to_stand` into `stand`.
- **Registering.** Starting and stopping to follow also set and clear
  the "registered" flag.

El Dorado's player logic (ED op 12, `fn_player`) keeps the history and
the crumbs as In Cold Blood's does, but writes the first history entry
at once, without waiting for the player to move. Its states are In Cold
Blood's numbers for standing, walking and running (0, 1, 3); only
standing is reversed.
