# Character animation

How characters play their animations, move with them, stop at walls and
turn. Code: `src/game/anim.c` (the generic animations), `src/game/vox.c`
(a character's animation set), `src/game/raj.c` (the `.raj` files, see
`docs/formats/raj.md`), `src/game/motion.c` (moving and turning) and
`src/game/animate.c` (the script functions). Addresses are In Cold
Blood's; El Dorado's differences are at the end.

## Animation sets

A character's animation set (ICB `_vox_image`, 24228 bytes) names its
outfit cluster and, for each animation, its `.rab` and `.raj` files and
whether the `.rab` is in the cluster: not looked up yet, missing or
there. `fn_set_voxel_image_path(character, outfit)` starts a set
(`0x408430`) with the character's weapon set, and the character stands.
An animation is looked up the first time something needs it
(`0x4086b0`).

The set has a slot for each generic animation (70 in In Cold Blood),
then two for the custom animation: slot 70 is where the custom
animation ops name it (`0x408800`), and slot 71 is a copy that plays
(`0x408a70`). A character's next animation (mega +792) is 73 when
nothing is queued.

## Fields

| Where | Field |
|---|---|
| logic +4 | looping: 0 idle, 100 waiting for the file, 1 playing |
| logic +36 | hash of the animation's name |
| logic +132 | the animation that shows |
| logic +136 | its frame |
| logic +164 | pan: the direction the character faces, in turns |
| logic +168 | the pan of the animation's first `ORG` marker (our name) |
| mega +792 | next animation |
| mega +796 | turn left to do (our name), in turns |
| mega +800 | pan to turn to |
| mega +808 | pan the turn started from (our name) |
| mega +1330 | turn direction: 1 when it turns the other way (our name) |
| mega +1343 | frames a cycle, 1 at first (`fn_set_anim_speed`) |
| mega route list | the barriers near the character (`docs/formats/barriers.md`) |

## Moving a frame

`Core_advance` (`0x433dd0`) moves a character by one step of an
animation: the difference between the `ORG` markers of the next frame
and this one, turned by the character's pan. The frame advances even if
the move is refused. Pan 0 moves towards +z, pan 0.25 towards +x.

Before moving, `0x409880` tests the new position against each barrier
in the character's list whose bottom is within 100 of the character's
height. A character is a circle of radius 20 (35 for the running
player). Against a barrier the circle would cross (`0x40a2a0`):

- head on, within 0.1944 of a turn of square to the wall, the move is
  refused;
- at a shallower angle, the character slides: its pan turns a sixtieth
  of a turn towards the wall's direction, and it is pushed 15 units
  away from the wall.

When the move is allowed, the character's barrier list is built again
for its new position. `0x433ce0` retries a bumped move once from the
same frame. The "easy" functions (`Easy_frame_and_motion`, `0x4339c0`,
and `0x433580`, which also turns the character with the markers' pans)
move through barriers. `Core_reverse` (`0x434230`) steps backwards.

## Turning

To face a point, `0x434990` works out the pan to it. Within 0.1 of a
turn, the character snaps to it and does not turn. Otherwise each cycle
`Animate_turn_to_pan` (`0x4345d0`) plays a frame of
`turn_on_the_spot_cw` (backwards to turn the other way) and turns the
pan by the marker's pan difference, until the turn left is used up.

## Script functions

Each runs over several cycles: it answers "repeat" until it is done. The
first call asks for the animation and waits for its file; the next ones
play a frame a cycle (or more, with `fn_set_anim_speed`).

| Function | What it does |
|---|---|
| `fn_play_generic_anim(anim)` (op 16) | Plays a generic animation to its end, moving with it. A barrier in the way ends it early. |
| `fn_easy_play_generic_anim(anim)` (op 66) | The same, through barriers. |
| `fn_easy_play_generic_anim_with_pan(anim)` (op 220) | Through barriers, turning with the markers. |
| `fn_reverse_generic_anim(anim)` (op 181) | Backwards from the next-to-last frame, with barriers. |
| `fn_set_first_frame_generic_anim(anim)` (op 219), `fn_set_last_frame_generic_anim(anim)` (op 62) | Shows the first, or the next-to-last, frame. (The last frame repeats the first.) |
| `fn_play_custom_anim(anim)` (op 68), `fn_easy_play_custom_anim` (83), `fn_easy_play_custom_anim_with_pan` (331), `fn_reverse_custom_anim` (277) | As the generic ones, with a custom animation from the character's custom set, or its weapon set. These stop the custom set afterwards. |
| `fn_set_first_frame_custom_anim` (104), `fn_set_last_frame_custom_anim` (105) | Show a frame of a custom animation; the custom set stays. |
| `fn_preload_generic_anim` (410), `fn_preload_custom_anim` (411) | Load the files ahead. |
| `fn_face_coord(x, z)` (op 14), `fn_face_object(object)` (op 15) | Turn to face a point, or a character or prop; then stand. |
| `fn_face_object_speed(object, speed)` (op 256) | The same, `speed` frames a cycle. |
| `fn_face_coord_speed(x, z, speed)` (op 305) | `fn_face_coord`, `speed` times faster. |
| `fn_face_sound(sound, speed)` (op 306) | Turn to where that sound was last heard. |
| `fn_snap_face_object(object)` (op 84) | Face it at once. Within 0.1 of a turn, the torso turns instead. |
| `fn_face_exactly()` (op 408) | The body faces what the last turn aimed at; the torso goes back. |
| `fn_apply_anim_y(anim)` (op 214) | Moves the character by the height an animation climbs. Playing it does not. |
| `fn_cycle_custom_anim(anim)` (El Dorado's op 327) | `fn_easy_play_custom_anim`, first moving by the last step, for one that goes round. |
| `fn_set_held_object(set)`, `fn_reset_held_object()` (El Dorado's ops 330 and 331) | The character holds the object of that animation set (`<set>\pose.rap`) whatever it plays. |
| `fn_face_nico(nico)` (op 271) | Turn to a nico position's pan. |
| `fn_face_nico_or_away(nico, away)` (El Dorado's op 202, our name) | The same, or half a turn from it. |
| `fn_set_anim_speed(frames)` | How many frames a cycle the character plays. Characters only. |

Names marked in the opcode table as ours are not in the executables:
ops 14, 15, 16, 62, 66, 68, 83, 104, 105, 181, 219, 220, 256, 271, 277,
305, 306, 408, 410 and 411.

Conversations use the same functions for their commands (`speech.md`).

## Not done

- The player's own movement path in `0x409880`, which crosses lines
  instead of sliding.
- The weapon set a character starts with: the original starts at 5 (no
  weapon set; the set falls back to `unarmed`).

## El Dorado

- Its generic animations are a different list of 89 (`walk_left` first,
  `stand` is 6 and `turn_on_the_spot_cw` 33), so the custom slots are 89
  and 90, and "nothing queued" is 92.
- The functions above are at: `Core_advance` `0x43cbc0`, `0x433ce0` →
  `0x43cad0`, the barrier test `0x408ba0` and `0x4097a0`, turning
  `0x43d8d0` and `0x43d480`, the animation set `0x4075a0`, `0x407850`,
  `0x4079a0`, the route lists `0x40ab80`. They work the same; the
  fields are at other offsets (the pan at logic +176, the turn direction
  at mega +1275, the speed at mega +1285).
- When an animation's file is not loaded yet, a character waits a
  random 0 to 7 cycles (mega +1336) before it asks again. Ours are
  always loaded.
