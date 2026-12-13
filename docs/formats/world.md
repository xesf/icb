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
| 20 | 8 | the camera's short name (7 characters and a zero) |
| 28 | 4 | offset of the camera's path, from the item (for example `cavern01\pc\camera01`); 0: no camera |
| 32 | … | more, then the path and a `NOT_USED` string; not read yet |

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

## `pxwgpropanims`: prop animations

A linked file, version 300. Each item is named after a prop and lists its
animations. Offsets are from the start of the item; values are
little-endian.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 2 | number of animations |
| 2 | 2 × n | offset of each animation |

An animation:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 2 | offset of its name (for example `opening`) |
| 2 | 2 | offset of its barrier list, or 0 |
| 4 | 2 | an offset, mostly 0 (1840 of 1955); not read yet |
| 6 | 1 | number of frames (1 to 121; never 0 in the data) |
| 7 | 1 | barriers per frame (0 to 16) |
| 8 | n | the frames: one byte each, the prop state to show |

The barrier list holds, for each frame in turn, the 16-bit ids of the
barriers (`barriers.md`) that the prop has while it shows that frame;
`ffff` is none. It is there exactly when the count at +7 is not 0. A
double door has 2 per frame: one per leaf. This is how a closed door
blocks sight and an open one does not.

A prop's current state is one number per object; it is 0 at the start and
again once the object is shut down. `fn_prop_animate(name)` shows the
frames one per cycle and holds the script on the call until the last one
is shown. `fn_prop_set_to_first_frame` and `fn_prop_set_to_last_frame`
show one frame at once; `fn_test_prop_anim` asks whether the prop has the
animation. A prop without the animation is shut down (and the two
set-frame calls then answer "repeat", a quirk of the original).

## `walkarea`: cameras for parts of a floor

A linked file (In Cold Blood only; El Dorado's are empty, and so are 3 of
In Cold Blood's 26). Each item holds a u32 at +8, the number of walkareas
in it, then their u32 offsets from the item. A walkarea, with 32-bit
integers:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 32 | unused (left-over text) |
| 32 | 8 | the camera's short name |
| 40 | 12 | x, y, z: a corner of the bounding box; y is the height |
| 52 | 8 | its size along x and along z |
| 60 | 4 | number of points, n |
| 64 | 12 × n | the polygon's points (x, y, z); the last repeats the first |
| 64 + 12n | … | the camera's path, zero-terminated |

158 walkareas in all, at most 16 in a session (the engine takes 32).
