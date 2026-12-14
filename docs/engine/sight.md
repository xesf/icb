# Line of sight

Who can see whom. Code: `src/game/sight.c`. The original's
`_line_of_sight` (ICB `0x4400a0` onwards, ED `0x4448e0`), one global
object; the code is the same in both games.

## Watching

An object sees only the objects it watches. Scripts start and stop
watches (`fn_watch_object`, `fn_object_watches` and their opposites; the
names are ours). For each pair the engine keeps whether the watcher saw
the object at the last test. Scripts read that with `fn_can_see`; when it
turns from no to yes the engine posts `line_of_sight` to the watcher,
with the object as the sender.

The first thing in every logic cycle (ICB `0x440ae0`) is testing:

- every object the player watches, unless the player is held or
  suspended;
- then the watches of up to 3 other watchers, in turn, one cycle after
  another. A watcher or object that is held, or far from the player
  (logic modes 2 to 4), or suspended, is not tested, and is not seen.

A watcher that is testing the player, and whom the player sees, sees the
player without a ray if the player is in its field of view.

`fn_line_of_sight_suspend` stops an object seeing and being seen until
`fn_line_of_sight_unsuspend`. `fn_line_of_sight_now(object, stance)` tests
at once, whatever the heights.

## The test (ICB `0x4403b0`)

1. In the dark: if the object is a character the renderer finds in shadow,
   it is not seen, unless the watcher can see in the dark
   (`fn_can_see_in_dark`) or the object never hides there
   (`fn_mega_never_in_shadow`). A character is in shadow when, the last
   time the camera showed it, the light on it was below its
   `fn_set_shade_percentage` of 12288 (`render.md`, "Which lamps"); with
   the percentage at 0, as at start, never.
2. Eyes: a character's eyes are 160 above its feet, 61 when crouched; a
   prop's are at its position, facing pan 0. The object is looked at at
   the same height above its feet.
3. Height: the object must be within the watcher's sight height (100 by
   default, `fn_set_sight_height`) above or below the eyes.
4. Range: within the sight range (2000 by default, `fn_set_sight_range`),
   first along each axis, then as a distance.
5. Field of view: for a character, unless it is 360 degrees
   (`fn_set_field_of_view`, 180 by default). At 180 the object must be in
   front; otherwise within half the angle either side of the facing.
6. Barriers: a ray from the eyes to the object, through the grid of
   `pxwglineofsight` (`../formats/barriers.md`), cell by cell. In each
   cell the whole ray is tested against the cell's barriers that stop
   sight, and against the barriers that props on the slice have in their
   current state (an open door has none). A hit within the ray's height
   range blocks it. Leaving the grid, passing through a floor between
   two slices, or crossing 100 cells, also blocks it.

The crossing test is Franklin Antonio's segment intersection (Graphics
Gems III), with its rounding of the crossing point by half a unit.
