# The player

The player's script calls `fn_player()` (ICB op 12; the name is ours) in
a loop. Each call runs one cycle of the player's control. Code:
`src/game/player.c`, from ICB `0x456b60` and the functions it calls.
El Dorado's player code is different and not reversed. There is no input
yet, so the player stands; the states that need input or animations
report that they are not reversed.

## One cycle (ICB `0x456b60`)

1. The first call clears the animation step.
2. The *gateway* (ICB `0x456e90`) runs the state machine. It reads the
   controls first (ICB `0x45c390`): none here. It loops while a state
   hands over to another in the same cycle. The call returns "repeat",
   so the script stays on `fn_player`.
3. It picks the object the player would interact with (below).
4. It updates the player's floor (as for any character, with 20 units of
   slack).
5. It keeps the floor history (below).
6. It clears the "at a lift" mark (+613). Lifts set it while the
   player stands at them (`lift.md`).

## Standing (state 0, ICB `0x459f50`)

Before the stood state, two button checks run: interact (ICB `0x45bfe0`)
and attack (ICB `0x456760`). Each acts once per press. Without input
they only forget the last press. Standing then:

- sets the stand animation (type 4, motion 0);
- marks that a player state ran this frame (session byte 0). At the start
  of each frame the main loop (ICB `0x4433b0`) copies it to byte 1 and
  clears it;
- moves the player onto a floor height within 15 (ICB `0x421dd0`);
- checks the footsteps, kind 0;
- if the character holds a gun, puts it away: weapon 0, "just caught
  player in armed set";
- otherwise follows the buttons and the icon menu (inventory, remora,
  crouch, draw the gun). None are pressed here.

The attack button with no gun out, and no target or one that cannot be
struck (its `_mega` `+1337` clear), starts state 21: an unarmed blow (animation 28, or 29 one time
in ten when the target is a character). Guards ask for it with op 351
(`fn_is_player_striking`, our name).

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

Other code reads these points; it is not reversed yet.

## In conversations

Talkers bracket `fn_converse` with `fn_hold_player` and
`fn_release_player` (`speech.md`). The first stands the player still as
it is: crouched (state 7), armed (8) or not (0). It keeps that state as
the previous one (+16). The second goes back to it. When a
conversation ends, a talking player also goes back to its previous
state.
