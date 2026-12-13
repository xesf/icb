# Lifts

In Cold Blood only; El Dorado has no lift functions. Code:
`src/game/lift.c`. A lift is a prop whose script asks, every cycle,
whether someone stands at it. The lift's position is a feature point
(`pxwgfeatures`, the "nico" file), named in each call. A lift can also
register the rectangle of its platform, which then replaces the radius
around the point. All distances are across (x and z), and a character
must be within 200 of the point in height.

## Functions

| Function | ICB | What it does |
|---|---|---|
| `fn_register_platform_coords(x1, z1, x2, z2)` (op 366, our name) | `0x4300d0` | Registers the current lift's platform. At most 10 lifts. |
| `fn_lift_process_list(feature, radius, up)` | `0x42f730` | Is the player at the lift (on its platform, or within radius)? If so, the player is marked as *at a lift* for this cycle. Pressing interact while standing then answers 1 and posts `lift_ascend` (up ≠ 0) or `lift_descend` to the player, from the lift. Each press counts once. Answers 0 in the frame before the player's logic first runs. |
| `fn_lift_process_list_megas(feature, radius, up)` (op 96, our name) | `0x42f570` | The first character of the lift's list (`fn_object_name_to_list`) within radius gets `lift_ascend` or `lift_descend`; answers 1. |
| `fn_lift_platform_list(feature, radius, unused, too_near)` (op 173, our name) | `0x42fb10` | Who of the lift's list is on it: within radius, or on the platform if one is registered. A character other than the player counts at once. The player counts only when pressing interact. The one found goes into the list's "found" slot (+76) and the answer is 1. If no one counts, the slot gets 999. If someone stands within too_near, the call instead holds the script and runs again next cycle. The answer is not written then. |
| `fn_use_lift(lift)` | `0x430e70` | Sets the lift's variable `request` to 2. |

## Quirks kept

- A lift that registered no platform but calls `fn_lift_platform_list`
  tests characters beyond the radius against the *first* registered
  platform.
- "Lift %s says please register" and "... says no items" are logged once
  for the whole run.
- While the player is at a lift, the interact button does not use the
  player's interact target (`player.md`). The lift's script takes it.
