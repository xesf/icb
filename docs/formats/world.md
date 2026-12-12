# World files of a session: floors, markers, nico

A session cluster (`<session>.sex`) holds, next to `objects` and `scripts`,
the files that say where things are. This page covers the three used to
place objects. Both games use them the same way. Code: `src/game/world.c`.

All values are little-endian; coordinates are 32-bit floats in world units.
y is height (up is larger); x and z are the ground plane.

## `pxwgfloors`: floors

A linked file (`linked.md`), version 300. Each item is one floor: a
rectangle at one height, named like `#floor5001#rect5001_01`.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | y: height of the floor |
| 4 | 4 | x1 |
| 8 | 4 | z1 |
| 12 | 4 | x2 (x1 ≤ x2 in every file) |
| 16 | 4 | z2 (z1 ≤ z2 in every file) |
| 20 | … | the 7-character name of the floor's camera, the camera's path (for example `cavern01\pc\camera01`) and more; not read yet |

At most 48 floors and 9 distinct heights (the most in the data: 25 floors,
8 heights).

At session start the engine lists the distinct heights, sorts them and adds
100000 on top. Each floor gets a ceiling one unit below the next height up.
A character belongs to a floor when its height is between the floor's
height and its ceiling and its x and z are inside the rectangle.

After every logic cycle, a character keeps its floor while it is within 20
units of the floor's rectangle, so it does not flicker between two floors
that meet. Otherwise it takes the first floor, in file order, that holds
it. A character on no floor keeps the last one it had. (A character starts
on floor 0 until its first update.)

A prop's floor is found once, when it is placed, with a stricter test: its
floor height, cut to a whole number, must equal the floor's height exactly.

## `markers`: where characters start

Not a linked file: a bare array of 52-byte records, as many as fit in the
file (at most 32; the most in the data is 22).

| Offset | Size | Field |
|---:|---:|---|
| 0 | 32 | name: the object's name, zero-terminated |
| 32 | 12 | x, y, z |
| 44 | 4 | unused: 0, or `cd cd cd cd` (the debug heap's fill) |
| 48 | 4 | pan: facing direction |

`fn_init_from_marker_file` finds the marker named after the current object,
comparing the first 31 characters without regard to case.

Pan values are fractions of a turn (−0.5 to 0.5 in the data).

## `pxwgfeatures`: where props are ("nico")

A linked file, version 200. Each item is 24 bytes and is named after the
object it places. The engine's messages call these "nico" positions.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | x |
| 4 | 4 | y: top of the prop |
| 8 | 4 | z |
| 12 | 4 | floor y: the height of the floor under it |
| 16 | 4 | an integer flag, 0 or 1 (ICB: 579 of 1196 records set; ED: 288 of 414). Not read by any function reversed so far |
| 20 | 4 | pan |

`fn_init_from_nico_file` places a prop: its height is the larger of y and
floor y (47 records have the top below the floor), and its floor is the one
at floor y under (x, z). A prop with no record or no floor is shut down.

`fn_init_mega_from_nico` (In Cold Blood only) places a character on a nico
position, standing at floor y.
