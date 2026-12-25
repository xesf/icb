# The player

The player's script calls `fn_player()` (ICB op 12; the name is ours) in
a loop. Each call runs one cycle of the player's control. Code:
`src/game/player.c` and `player_moves.c` for what both games share, from
ICB `0x456b60`, `player_icb.c` for In Cold Blood's controls and states,
and `player_ed.c` for El Dorado's. What follows is In Cold Blood's; the
last section says what El Dorado does differently.

## One cycle (ICB `0x456b60`)

1. The first call clears the animation step.
2. The *gateway* (ICB `0x456e90`) runs the state machine. It reads the
   controls first (ICB `0x45c390`). It loops while a state
   hands over to another in the same cycle. The call returns "repeat",
   so the script stays on `fn_player`.
3. It picks the object the player would interact with (below).
4. It updates the player's floor (as for any character, with 20 units of
   slack).
5. It keeps the floor history (below).
6. It clears the "at a lift" mark (+613). Lifts set it while the
   player stands at them (`lift.md`).

## Controls

Each control is held or not. They come to two values and a set of
buttons (ICB `0x45c390`, ED `0x45b750`; `stick.c`):

- **Forward or back** (+20): 0 stop, 1 back, 2 forward, 3 run. The run
  key alone runs; from standing it starts as a walk.
- **Turn** (+24): 1 left, 2 right. Standing, a joystick can also give 3
  and 4: left and right, but 0.07 of a turn a frame on top of the turning
  animation, not 0.01.
- **Buttons** (+28): interact 1, attack 2, inventory 4, arm 8, Remora
  16, crouch 32, sidestep 64, run 128.

The keys are those of the options ([menus.md](menus.md)). By default: the
arrows, Z run, X crouch, left Shift sidestep, left Control interact, left
Alt arm, Space attack, Return inventory, Delete the Remora. Not every
keyboard has a Delete, so Tab works as well while the Remora is on it.

### The joystick

With one in use the arrow keys no longer move the player; the other keys
still work. The stick gives x and y from -127 to 127, and 0 within 20 of
the middle. Angles below are 4096 a turn.

**Actor relative** (+44 is 0). Forward and back, left and right, as the
keys. A standing player turns fast when the stick is more than 80 to a
side. While running, the player always turns: to the left when x is below
0, else to the right, also with the stick straight ahead. That is what the
original does.

**Screen relative** (+44 is 1). The player goes where the stick points on
the screen. The goal is the stick's angle less the camera's pan (session
+130084). The player walks forward when within 113 of it (227 while
walking, and always in El Dorado), turns when it is further off, and turns
fast from 682. Running, the player turns from 341 on. With the sidestep
button the stick means a step to that side, or back when it points more
than 1536 away. On stairs and ladders it only tells up from down.

**Ours.** In the program, not in the engine by itself: a gamepad's directions
are the arrow keys, whatever the stick is; the stick's rest is a circle; and
when the camera changes under way, the player goes on as before until the
stick moves a twelfth of a turn or is let go; screen relative, who stands
turns before running, and running keeps within 113 too. With the stick actor relative,
pushing almost straight ahead does not turn, and running takes it as four
keys. A handheld starts screen relative.

In the inventory and on the Remora the stick is like four keys. +48 keeps
the player's choice; +44 is set from it each cycle, and conversations and
the inventory clear it.

## States (+8)

The names are ours.

| State | |
|---:|---|
| 0 | stands |
| 1, 3 | walks, runs |
| 2, 7 | walks crouching, crouches |
| 8, 9 | aims standing, crouching |
| 13 | steps forward aiming |
| 4, 5, 6, 10, 11 | changes the weapon set after an animation (got up, put the gun away) |
| 12, 14, 15, 16, 18, 34 | plays an animation, then goes to the state at +12: normally, two frames a cycle, through barriers, backwards, on the spot, on the spot backwards |
| 19 | the inventory is open ([icons.md](icons.md#the-icon-menu)) |
| 20 | the Remora is up ([remora.md](remora.md)) |
| 21 | strikes |
| 22 to 25 | on stairs: step by step, running, standing, turned round |
| 26 to 30 | on a ladder: climbing, on at the top, off at the top, off at the foot, sliding |
| 31 to 33 | has loaded the gun from the inventory: 32 stood, 33 crouched |

- **Walking and running** play their animation a frame a cycle and turn
  by 0.02 and 0.04 of a turn. They stop with the one of two animations
  whose legs are nearer (`raj.md`, the frame's first value). When
  something is in the way the player stops, and forward must be let go
  before it walks again (+591).
- **On the spot** the turning animation is 0.031 a cycle, plus 0.01
  (0.02 aiming).
- **Crouching and aiming** last as long as their button. Each changes
  the weapon set (unarmed, gun, crouched, crouched_gun), and with it all
  the animations.

## Moving

The player tests its way as others do (`animation.md`), with more (ICB
`0x409880`):

- Its radius is 35 when running, 20 otherwise.
- It steps onto stairs or a ladder within 25 of the foot line (50 at a
  ladder's top), facing within a tenth of a turn of it, and with neither
  the gun out nor crouching.
- Barriers of type 7 and 8 push it 10 aside when it walks into them.
- It never crosses a wall's line.
- Coming within 120 of its target, a character, it turns 0.03 aside
  every other cycle until within 50.

## Interacting (ICB `0x45bfe0`)

The interact button runs the target's `InteractContext` script, which
starts a script for the player on the target (`logic.md`). Objects
registered with `fn_register_for_auto_interaction` need no button: the
player walks or runs into reach. At a lift the lift's script takes the
button.

Such a script then calls, for example, `fn_use_prop("push_button")`
(ICB `0x428310`):

1. The animation's interaction marker says where to stand so that the
   hand meets the prop. Within 35, the player is put there. Otherwise it
   takes a route there, or steps back when it is too close.
2. It turns to face the prop.
3. It plays the animation. On the marker's frame the prop's `trigger`
   script runs.

| ICB op | Our name | |
|---:|---|---|
| 19, 20 | `fn_use_prop`, `fn_use_prop_custom` | ends exactly at the place worked out |
| 317, 316 | `fn_use_prop_stay`, `fn_use_prop_custom_stay` | ends where the animation does |
| 196, 195 | `fn_go_to_prop`, `fn_go_to_prop_custom` | only goes there |

## Striking and shooting

- **Attack with no gun out** (ICB `0x456760`): an unarmed blow. It does
  nothing to a friend within 200. On the frame of the hand's marker, an
  evil character within 150 of the hand gets its `ko` script, or `see_ko`
  if it sees the player. `fn_set_strike_overide` makes a character's
  `strike` script run instead of the blow. Guards ask for a blow with op
  351 (`fn_is_player_striking`, our name).
- **Attack while aiming** (ICB `0x456390`) uses a bullet. If the target
  has a `give_state` script and it answers 0, its `gun_shot` script runs;
  otherwise the shot is a ricochet. A character that is not evil gets
  `non_evil_interact` instead, and `fn_set_shoot_overide` makes `shoot`
  run.
- **The gun** holds a clip (mission +136, the global
  `bullets_per_clip`). With none left, attack loads a spare clip (+140);
  while aiming, the inventory button does too.

## Being shot

A guard or a gun shoots with `fn_shoot(target, percent)` (ICB op 124,
`0x425420`, our name). It hits that often out of 100. It never misses from
under 300 away, or when the shooter crouches. It cannot hit a target on
another floor. A miss is a ricochet.

A hit takes 4 of the player's `hits` from under 200 away, 2 from under 500
and 1 from farther. The player's `gun_shot` script runs then: it shows the
health bar for 12 cycles (`fn_show_health`, op 297, our name) and starts
the script `shot`. With no `hits` left, the script `dead` follows and ends
the mission ([missions.md](missions.md)). The torso also jerks
([look.md](look.md)).

An evil character counts its own bullets and clips, in its variables
`cur_bullets` and `number_of_clips`.
- Evil characters that see the gun out or a blow run their scripts again.

## Stairs and ladders

Each step of 18 (or rung of 24) is one animation, and the height changes
when the next begins (ICB `0x458ce0`, `0x4594a0`). Going up, the place
of every step is kept; going up again uses it, so that the player ends
where it began. Running takes two steps at a time (`0x458a80`). On
stairs, back or nothing stops, and turning turns round. On a ladder, back
and forward go down and up, and run slides down. The stairs' object goes
into the floor history below.

## The interact target (ICB `0x45b930`)

Every cycle the engine picks one object, and the interact button would
run its interaction script. `fn_set_interact` makes an object a
candidate. It must be running.

- **Props**: only when the player is unarmed, and crouching only for
  props marked by `fn_interact_crouched` (op 389). The prop's point must
  be on the player's floor, 0 to 190 above the player's feet, and between
  5 and 500 away. It must also be nearer than the best prop so far.
  - Normal props must face the way the player faces: within a quarter
    turn when nearer than 70, an eighth otherwise. They must also lie in
    front of the player.
  - Props marked by `fn_three_sixty_interact` can be used from any side:
    the player must face the prop's point, within a tenth of a turn.
- **Characters**: at exactly the player's height, seen by the player
  (the sight tables) and in the camera's view. When armed, the partner
  (`fn_register_chi`) does not count, and evil characters (`fn_set_evil`)
  come before all others. A dead one counts only when the player crouches
  within 230, to search the body.
- The nearer of the best prop and the best character wins. When the
  player crouches and a character was found, the character wins only in
  two cases: it is a body and the player is unarmed, or it is alive and
  the player is armed.

The result is the player's target (player +36) and a flag that it is
valid (+597). Hearing uses it: the player's target ignores gunshots.

## Footsteps (ICB `0x45b260`)

Each character on the character list has a flag "hears the player's
feet" (`fn_can_hear_players_feet`). The player states call this check
with a kind: 0 when still, 2 when walking (only after 8 steps), 1 when
running. For each character other than the player:

- A character that sees the player loses the flag.
- Otherwise only characters within 200 in height count. Within 70 the
  flag is set, the character reruns its script next cycle
  (`context_request`), and the check stops there.
- Farther away, running is heard within 400, walking within 200. Steps
  are drowned out when the sounds playing are loud: 75 or more for
  running, 50 or more for walking (ICB `0x470cf0` measures this, 0..100).
  A character that heard keeps the flag until the player is out of range.

## Floor history

`fn_prime_player_history()` (ICB `0x456900`) starts the history.

- **Floors** (10, a ring): when the player stands on a floor height,
  on a floor other than the last, and a player state ran last frame, the
  engine:
  - adds the floor and the point where the player stepped onto it;
  - stores, for the floor left, the last crumb. This is where the player
    left it.
- **Crumbs** (3, a ring): while the player walks or runs, a timer counts
  12 cycles. Then, if the player is 30 or more from the last crumb, the
  engine drops another crumb there.

Chi and `fn_spectre_route_to_mega` follow these points (`chi.md`,
`route.md`).

## Script functions about the player

Names are ours unless marked.

| Op | ED | Function | What it does |
|---:|---:|---|---|
| 46 | 44 | `fn_reset_player()` | After a script moved the player's character: it stands, and what it had begun is forgotten. |
| 58 | | `fn_wait_for_player()` | Until the player's own logic ran in the last frame. |
| 130 | 104 | `fn_player_has_target()` | Is there something to use? |
| 131 | 105 | `fn_get_player_target()` | Its id. |
| 132 | 106 | `fn_is_object_interact_object(object)` (original) | Is it this object? |
| | 213, 214 | `fn_set_manual_interact_object(object)` (original), `fn_clear_manual_interact_object()` | Picks what the player uses; nothing. |
| 228 | 175 | `fn_is_player_id(id)` | Is this the player? |
| 298 | 222 | `fn_set_player_pose(set)` (original) | Changes the animation set; the player is then still. |
| 300, 301 | 224, 225 | `fn_is_player_running()`, `fn_is_player_walking()` | Its state. |
| | 328 | `fn_is_player_still()` | Standing, crouched or with the inventory open. |
| 400 | 312 | `fn_wait_for_control(which)` | Until a control is held: 0 interact, 1 attack, 2 forward, 3 back, 4 right, 5 left. El Dorado adds 6, the inventory, and -1, any. |

## In conversations

Talkers bracket `fn_converse` with `fn_hold_player` and
`fn_release_player` (`speech.md`). The first stands the player still as
it is: crouched (state 7), armed (8) or not (0). It keeps that state as
the previous one (+16). The second goes back to it. When a
conversation ends, a talking player also goes back to its previous
state.

## El Dorado (`0x457840`)

El Dorado's player cannot strike or aim. Its states (+92; our names):

| State | |
|---:|---|
| 0, 1, 3 | stands, walks, runs |
| 2, 4 | walks crouching, crouches |
| 5, 6, 7, 8 | plays an animation, then goes to the state at +96: normally, through barriers, backwards, on the spot |
| 9 | the inventory is open |
| 10 | the map is up ([map.md](map.md)) |
| 11 | the dice game ([dice.md](dice.md)); nothing puts the player in it |
| 12, 13, 14 | on stairs: climbing, standing, turned round |
| 15 to 18 | on a ladder: climbing, on at the top, off at the top, off at the foot |
| 19 | has got up |

- **Strides.** Walking and running are half strides, the right foot's
  then the left's (mega +1333), as in routes (`route.md`). Both turn by
  0.02 of a turn a cycle.
- **Stopping** plays the stand of the foot that is down, from the
  nearest frame.
- **Crouching** is not possible in the outfits `barrel` and `dress`, nor
  for Bibo. `fn_inventory_active(0)` takes away the inventory button.
- **Meeting stairs** (`0x408ba0`) is easier: within 45 of the line, and
  up to 100 past an end of it, facing within a fifth of a turn, the
  player is moved 10 along it towards the stairs.
- **Stairs** are always climbed two steps at a time. The player comes
  off 30 further on, still walking.
- **Ladders** count their rungs from the foot. There is no sliding. A
  player that hangs still for 240 cycles goes the other way.
