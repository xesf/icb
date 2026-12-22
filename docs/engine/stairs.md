# Stairs and ladders

Code: `src/game/stairs.c`. Both games do this the same way.

## Registering

Each end of a flight of stairs or a ladder is a script object with a nico
(a prop position, see world.md) of the same name. In its init script each
end registers itself:

| Op (ICB / ED) | Call | Step height |
|---|---|---|
| 276 / 207 | `fn_register_stairway(other end, down, length)` | 18 |
| 286 / 216 | `fn_register_ladder(other end, down, length)` ("our name") | 24 |

The function (ICB 0x4316f0, ED 0x43a0d0) adds a 92-byte entry to the
session's table (up to 32 entries; ICB session +121932, ED +146104):

- **A line across the foot.** It is `length` either side of the nico,
  square to the nico's pan, at the nico's floor height. Its first 28
  bytes are laid out as a barrier, followed by the line's direction, its
  normal and three distances along it. The original rounds the ends as
  x87 code does; stairs.c keeps that rounding.
- **The number of steps or rungs.** This is the height between the two
  nicos' floors divided by the step height, rounded to the nearest whole
  step (half a step rounds up). It is also the call's result.
- **The direction.** `down` = 0 marks an end that goes up. A ladder end
  that goes down has a walking pan half a turn from the nico's pan.
- **The owner object, stair or ladder, and a live flag**, which starts
  at 1.
- **The partner.** This is the entry of the other end, when that end
  registered earlier. The two entries then point at each other.

The new entry's index is left in the logic's +76, where
`fn_get_found_object` reads it. The scripts keep it to switch the
stairs on and off later.

## Switching

`fn_activate_stair_or_ladder(index)` and
`fn_deactivate_stair_or_ladder(index)` ("our names"; ICB ops 369 and
370, ED ops 283 and 284) go through
`_game_session::Set_state_of_stair_or_ladder` (ICB 0x431690, ED
0x43a070). It sets the live flag of the entry and of its partner.

The two games differ when an entry has no partner:

- In Cold Blood leaves the partner field at 0, so switching such an
  entry also switches entry 0.
- El Dorado starts the partner field at 0xff and skips it.

## Using them

The player steps onto a live end by walking to its line
(`player.md`). For everyone the lines also stop movement, except while
the player walks or runs.
