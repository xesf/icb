# Turned bones: talking, looking and aiming

On top of its animation, the engine turns a few of a character's bones:
the jaw and head of the one who speaks, the head of the player towards
what it could use, or its torso when it aims a gun. Code:
`src/game/look.c`; drawing adds the angles in `src/gfx/model.c`. The
function names are ours, except those in the executables' messages.

## A turn

Each turn (20 bytes in the character's `_vox_image`) has a bone, a speed
and, for x, y and z, the angle now and the angle to reach, 4096 a turn.
Every cycle (ICB `0x480210`) each angle moves towards its target by at
most the speed. When the character is drawn, the angles are added to the
animation's for that bone.

| ICB | Turn |
|---:|---|
| +1758 | neck: the head's nods while it speaks |
| +1778 | jaw |
| +1798 | look: the head or the torso |

The player has a fourth, for a hit's recoil (session +133336, ICB
`0x40cba0`): in the cycle after a shot the torso is tipped by 256 if the
shot came from ahead, or by -256 if it came from behind, and by 32 to a
random side; it goes back at 128 a cycle. A turn of bone 1, the torso, also swings the
object the character holds (`render.md`).

They move only while the character is in the camera's view and its
scripts run (ICB `0x442280`).

## Talking

While a character says a line in a conversation of two or more (ICB
`0x40ca70`), each cycle:

- one time in six (16%), the head gets a new target of up to 95 either
  way on each axis, at speed 8;
- two times in five (40%), the jaw gets a new opening of 0 to 255, at
  speed 32.

Then both go back to 0. The bones come from the mesh header of
`<set>\pose.rap`: the jaw at +82 and the neck at +83 (El Dorado's: +114
and +115), -1 for none. The head is the bone after the neck. These
random numbers come from the same sequence as the scripts'.

## The player's look

Each cycle the player looks at the target it could interact with (ICB
`0x40cd20`, ED `0x40c0f0`), unless a script asks for another direction
or a custom animation plays.

- **From** 180 above its feet, 65 crouching.
- **To** a character: 170 above its feet, or 55 crouching, or its feet
  when its `state` variable is not 0. El Dorado uses the height set by
  `fn_set_mega_height`, a third of it crouching.
- **To** a prop: the height difference is only 180 (or 65) less the
  height set by `fn_set_look_height`, 170 if none; where the prop is in
  height does not count.

With no gun out, the head (bone 23) turns up to 256 up or down and from
-512 to 384 sideways, at speed 128. It looks lower the more it turns
aside: x is less by a third of z. With the gun out, the torso (bone 1)
turns up to 1024 sideways, at speed 256. The player changes from one to
the other only after the turn is back at 0. El Dorado has only the head.

Turning to face something within a tenth of a turn does not move the
feet: the torso turns the rest of the way (ICB `0x434990`).

## El Dorado's faces

El Dorado's characters have five turns (`0x446790`): neck, jaw, look and
the two eyebrows, whose bones are found by name (`R_eyebrow`,
`L_eyebrow`). Each cycle (`0x40bda0`) the mood set by
`fn_speak_set_mood` gives (table `0x49a0e0`):

| Mood | Head x, y, z | Moves | How far | Eyebrows |
|---|---|---:|---:|---:|
| neutral | 0, 0, 0 | 16% | 96 | 0 |
| happy | -64, 0, 0 | 24% | 128 | 256 |
| sad | 64, 0, 0 | 8% | 64 | -256 |
| upset | 64, 0, 0 | 8% | 96 | -256 |
| puzzled | 32, 64, 0 | 16% | 96 | -256 |
| angry | 64, 0, 0 | 24% | 128 | 128 |

The head rests there. While the character speaks, it moves that often to
a point within that distance, and the jaw opens to -128 to 127, 40% of
the time. The eyebrows turn at speed 256.

## Script functions

| ICB | ED | Function |
|---:|---:|---|
| 335 | | `fn_set_neck_bone(bone)`: of the neck and look turns |
| 336 | 256 | `fn_set_neck_vector(x, y, z, speed)` |
| 337 | 257 | `fn_set_object_neck_vector(object, x, y, z, speed)` (our name) |
| 338 | 258 | `fn_simple_look(direction)` (our name) |
| 339 | 259 | `fn_object_simple_look(object, direction)` (our name) |
| | 307 | `fn_set_mega_height(height)`: 170 at first |

A direction is 0 (ahead) or 1 to 8, an eighth of a turn apart around the
line of sight: 1 and 5 only move x, 3 and 7 only z.

In Cold Blood keeps the asked direction where only the player's look
reads it, so these four do nothing for other characters. In El Dorado,
the two simple looks work for everyone.
