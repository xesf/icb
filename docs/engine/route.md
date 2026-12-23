# Routes

How a character walks or runs to a point (In Cold Blood). A script asks
for a route; the engine makes it once, then moves the character one
animation frame along it each cycle, until it arrives. Code:
`src/game/route.c`; the script functions are in `src/game/opcodes.c`.

## Script functions

| Op | Name (ours) | Parameters | What it does |
|---:|---|---|---|
| 388 | `fn_route_to_xz_straight` | x, z, run, end_stand | A straight line to (x, z), through barriers. |
| 170 | `fn_route_to_xz` | x, z, run, unused | Round the barriers near the way (below); if no way is found, a straight line. Never ends in a stand. |

| 11 | `fn_route_to_xz_and_stand` | x, z, run, unused | As op 170, ending in a stand. |
| 409 | `fn_route_to_xz_in_box` | x, z, run, end_stand | Only the barriers of the routing box at the end. No script uses it. |
| 95 | `fn_route_to_nico` (original) | nico, run, unused | To a nico position, round the barriers, ending in a stand. |
| 108 | `fn_route_to_marker` (original) | marker, run, unused, unused | The same, to a marker. |
| 248 | `fn_route_near` | name, run, unused, near | To within `near` of a nico, or of the character of that name. Ends in a stand. |
| 345 | `fn_route_near_no_stand` | name, run, unused, near | The same; the script goes on without a stand. |
| 263 | `fn_route_to_interacting_mega` | run, unused, near | To within `near` of the character it uses, for example a body to search. |
| 313 | `fn_route_to_sound` | sound, run, unused, near | To where that sound was last heard. |
| 346 | `fn_spectre_route_to_mega` (original) | character, run, unused, near, moved | Follows a character ("Following", below). |

El Dorado's numbers are 300, 134, 11, 86, 94, 187, 263, 196, 235 and 264
for ops 388, 170, 11, 95, 108, 248, 345, 263, 313 and 346.

`run` picks the run animation (type 12) instead of the walk (type 0).
`end_stand` ends the route by stepping into a stand (below).

Both functions run again every cycle until the character arrives, then
return 1. They return at once in two cases:

- Already there: the character is within 10 of the point on both axes.
  It is put on the point and the result is 1.
- The armed player: no route is made, and the result is 1.

When no way can be found, the result is 0.

Only one route is made per cycle, by any character: the session sets a
flag (`+19044`) when one is made and clears it after the conversations
update, early in the next cycle. A character that asks while the flag is
set waits for the next cycle. The flag is ignored in the first cycle.

## Making a route (ICB `0x468540`, `0x467040`)

The character's route lives in its `_mega` from `+928`: start, end,
height, the animation (`+960`), the points (`+972`, at most 16), their
number (`+1100`), the point it walks to (`+1104`), the length of the leg
still to go (`+1108`) and an arrived flag (`+1120`).

The engine then lists the barriers to go round. There are three choices:

- 0 (op 170): the barriers between the two points (below).
- 1: all the barriers of the routing box that holds the end.
- 3 (op 388): none, so the route is a straight line.

For choice 0, when the start and the end lie in the same routing box
(`barriers.md`), the list holds:

- the barriers of each child box that overlaps the rectangle of the two
  points, but only those whose bottom is exactly the character's height;
- the four sides of the box.

When the points are in different boxes, the list holds all the barriers
of both boxes. A point outside every box counts as being in the other
point's box.

Op 170 also limits the list to barriers that touch a square about the
character (Cohen-Sutherland clipping, ICB `0x464170`). The square's half
side is the distance to the point on x plus the distance on z.

The original goes on to grow the rectangle with boxes that overlap it on
one axis only. That code can never run: the tests that pick such a box
need an overlap on both axes, a box like that was already taken, and the
code reads through the pointer it has just cleared.

## The route builder (ICB `0x45d570`)

The builder works on points:

- the two ends of each barrier line, each pushed out along its line by
  the character's clearance (`+1384`: 25, set by `fn_set_door_width`);
- the start;
- the end.

Two points see each other when the segment between them crosses no
barrier line. The line a point belongs to does not count. The test
(ICB `0x45dd30`) is the usual one: a bounding box check, then the side
of each segment's ends.

1. The points that see the end are found first. When the start is one of
   them, the route is a straight line.
2. Then, step by step, the line ends that see the points found at the
   step before; each is found once. The start is never marked as found,
   so any step can reach it.
3. A depth-first search goes from the start back along these links to the
   end and keeps the shortest chain (ICB `0x45da30`).

At most 255 points fit: 126 barrier lines.

## Following a route (ICB `0x467370`, `0x468710`)

Each cycle:

- If the character still has a turn on the spot to make, it plays a
  frame of the turn (`animation.md`).
- Otherwise it plays the next frame of the walk or run, moved by the
  frame's step (the ORG marker) and turned by its pan.
  - If the step would take it past the point, it is put on the point.
  - At a point, the next leg starts.
  - At the last point, the route is done.

On switching to the walk or run, and to stand at the end, the engine
starts the new animation on its frame whose leg value (`.raj` frame
`+0`, `raj.md`) is nearest the current one (ICB `0x434b60`).

A route with `end_stand` ends in `walk_to_stand` or
`walk_to_other_stand_(left_leg)`, whichever starts with the nearer leg
value. Then comes `stand`. The function returns only after these have
played.

## Turning on a leg (ICB `0x468c60`, `0x468b80`)

At the start of each leg the character faces the next point (backwards
when its `+1344` is set):

- A change of 0.1 of a turn or less is taken at once.
- A larger change also sets the pan at once, so the walk heads the right
  way. The character is drawn at a second pan (logic `+176`) that follows
  0.1 of a turn per cycle until it catches up. Logic `+202` is set while
  this pan differs.

## Following (ICB `0x467b90`, ED `0x4618a0`)

`fn_spectre_route_to_mega` takes a character after another one until it
is within `near`. Each cycle it does one of these:

- **On the same floor:** it goes straight for the other one. When that
  one is `moved` or more from where the last route led, it makes a new
  route.
- **The other one has just left the floor:** it goes to the point where
  the *player* last left this floor. From there it goes from entry to
  entry of the player's floor history (`player.md`), so it only finds the
  player this way.
- **On another floor from the start:** it goes toward the other one's
  place.

A follower does not climb stairs. It reaches another floor only when
barriers and floors let it walk there.

El Dorado's op 340 (ED `0x461240`), `fn_chase_mega(character, near, walk,
moved)` (our name), picks its own pace: it walks within `walk`, runs from
there up to `moved`, and beyond that keeps the pace it had.

## El Dorado

El Dorado routes with the same builder and follower (its functions are
matched in `decomp/functions/ed_engine.tsv`). The differences:

- The script calls are op 300 (straight, 0x460df0) and op 134 (limited
  square, 0x460c90). The clearance is mega +1324; walking backwards is
  mega +1286.
- An armed player still makes a route.
- A walk is made of half strides. A route starts on the right foot
  (`walk_right`, or `run_right` when running) and sets mega +1333 ("our
  name": `right_stride`). When a half stride ends, the step
  (0x462400) plays the other foot's: `walk_left` or `walk_right`,
  `run_left` or `run_right`, and flips the flag. In Cold Blood loops one
  `walk` or `run` instead.
- The step does not switch into the walk animation itself; the current
  animation plays out first.
- At the end the character stops through `walk_right_to_stand` or
  `walk_left_to_stand`, whichever has the nearer leg frame.
- When the route ends while the character is still turning on the spot
  (logic +460), the call waits with looping = 42 until the turn is done.
