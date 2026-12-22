# `.raj`: animation info for the logic

Each character animation has two files in the outfit's cluster: a `.rab`
with the bones, for drawing, and a `.raj` with what the logic needs: how
far the character moves on each frame and where its markers are. Both
games use the same files. Code: `src/game/raj.c`. Values are
little-endian.

The `.raj` files of all 2736 animations in both games are schema 5.

## Where they are

The outfit cluster is `<game>/c/<hash(character)>/<hash(outfit)>.oft`,
where hash is the 7-letter name hash of `clu.md`. Inside, the files are
named `<set>\<animation>.raj` and `.rab`, where the set is `unarmed`,
`gun`, `crouched` or `crouched_gun` (the character's weapon set, ICB
`0x4acce0`). A custom animation uses the custom set's name, if the
character has one, instead of the weapon set.

## Header

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | `Peas` |
| 4 | 4 | schema, 5 |
| 8 | 1 | number of frames |
| 9 | 1 | 1 or 2; not read (our guess: a speed) |
| 10 | 2 × n | offset of each frame, from the start of the file |

## Frame

| Offset | Size | Field |
|---:|---:|---|
| 0 | 2 | signed: where the legs are in the stride (our guess). Routing starts a new animation on the frame whose value is nearest (ICB `0x434b60`) |
| 2 | 2 | not read (signed) |
| 4 | 1 | number of markers |
| 5 | 1 | not 0: one foot comes down on this frame (`docs/engine/footsteps.md`) |
| 6 | 1 | the same for the other foot |
| 7 | 1 | not read; always 255 |
| 8 | 8 × n | the markers |

Exactly one frame in each file has two markers; the others have one.

## Marker

A marker packs a type, a position and a direction in 8 bytes. With `b`
the byte at +1, `w` the 16-bit value at +2 and `d` the 32-bit value at
+4:

| Field | Value |
|---|---|
| type | byte at +0: 0 `ORG`, 1 `INT`, 2 `INT0` |
| x | `b << 7 \| w >> 9`, 15 bits signed |
| y | `(w & 0x1ff) << 6 \| d >> 26`, 15 bits signed |
| z | `(d >> 11) & 0x7fff`, 15 bits signed |
| pan | `d & 0x7ff`; the engine reads it as `2 × pan / 4096` turns |

The first marker of a frame is `ORG`, the character's origin: the
difference of `ORG` between two frames is how far the character moves.
The second marker, on one frame, is `INT`: the point where the
character's hand meets what it uses (ICB `0x4330e0`).
