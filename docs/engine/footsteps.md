# Footsteps

When a character puts a foot down near the player, it makes the sound
`"foot"`, which other characters can hear (`hearing.md`). Code:
`src/game/footstep.c`; the original's is ICB `0x42b210` (its
`footstep.cpp`), ED `0x435590`. It runs once a cycle for each character
whose scripts run, after its logic. Playing the sound is not done yet.

## When

- The character is within 2000 of the player on the ground, and within
  200 in height.
- The frame of its animation has a foot coming down: byte +5 or +6 of
  the frame is not 0 (`docs/formats/raj.md`).
- The last cycle had none: a foot that stays down sounds once (mega
  +1356).

In El Dorado, `tulio` and `miguel` step on frame 2 of `walk_left`,
`walk_right`, `run_left` and `run_right`, whatever the file says.

## Which sound

The first of these that is set:

1. the session's special sound, for a character with
   `fn_set_special_footsteps(1)`;
2. the ladder sound, while climbing up or down a ladder;
3. the sound of the floor the character is on;
4. the session's default.

A character with special footsteps never uses the others.

## How loud

Full volume is 63. It is multiplied by the character's weight (100% at
first), then:

- divided by 4 when crouching;
- otherwise halved, unless the character runs;
- raised by half in the plain walk.

So a run is 63, a walk 46 and a turn on the spot 31. The volume is only
for playing: hearing uses the ranges of the sound effect.

## Script functions

The names are ours.

| ICB | ED | Function |
|---:|---:|---|
| 360 | 276 | `fn_set_footstep_sfx(sfx)`: the session's default |
| 361 | 277 | `fn_set_floor_footstep_sfx(floor, sfx)`: a floor's (up to 32), or the `special` or `ladder` sound |
| 362 | 278 | `fn_set_footstep_weight(percent)`: this character's loudness, 0 to 200 (mega +1357) |
| 363 | 279 | `fn_set_special_footsteps(on)`: this character uses the special sound (mega +1358) |
