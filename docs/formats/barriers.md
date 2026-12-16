# Barriers and the line-of-sight grid

Three files of a session cluster describe the walls of a scene: the
barriers themselves, the height slices used for routing, and a grid that
says which barriers are where, for line of sight. Both games use them the
same way. Code: `src/game/barriers.c`, `src/game/sight.c`. All are linked
files (`linked.md`); values are little-endian, coordinates 32-bit floats.

## `pxwgbarrierlist`: the barriers

Two items. `Count` is a 32-bit number of barriers. `Data` holds that many
68-byte barriers. A barrier is a vertical wall: a segment on the ground
and a height range.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 16 | x1, z1, x2, z2: the ends of the wall |
| 16 | 4 | bottom |
| 20 | 4 | top |
| 24 | 4 | type, 0 to 8 (see below) |
| 28 | 4 | pan: the direction from end 1 to end 2, in turns |
| 32 | 4 | c: the line's constant (see below) |
| 36 | 4 | lstart: where the wall starts, along the line |
| 40 | 4 | lend: where it ends, negated |
| 44 | 4 | nx |
| 48 | 4 | nz: the line's normal (nx, nz) |
| 52 | 16 | not read |

For a point (x, z), `nz × z + nx × x − c` is its signed distance from
the line. The point is beside the wall (not past either end) when
`(nx × z − nz × x) − lstart ≥ 0` and `(nz × x − nx × z) − lend ≥ 0`.
The motion code (`docs/engine/animation.md`) uses these.

What a type stops, from a table in the engine (ICB `0x4c5e68`), for sight:

| Type | Sight | Barriers in the data (both games) |
|---:|---|---:|
| 0 | stopped | 19316 |
| 1 | passes | 28 |
| 2 | passes | 0 |
| 3 | stopped | 0 |
| 4 | passes | 29 |
| 5 | passes | 476 |
| 6 | passes | 143 |
| 7 | passes | 343 |
| 8 | passes | 348 |

The table has two more columns, probably for routing and for shots; not
reversed yet.

## `pxwgrouting`: routing slices

An item per height slice (at most 9). The top slice's top is
2147483648.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | bottom |
| 4 | 4 | top |
| 8 | 4 | number of parent boxes (at most 54 are used) |
| 12 | 4 × n | offset of each parent box, from the item |

A parent box (our name) is an area of the slice and the barriers in it:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 16 | z1, x1, z2, x2: the area; a point is in it when strictly inside |
| 16 | 4 | number of barriers |
| 20 | 4 | offset of their 32-bit ids |
| 24 | 4 | number of "nudge" barriers (our name) |
| 28 | 4 | offset of their ids |
| 32 | 4 | number of child boxes |
| 36 | 4 × n | offset of each child box |

A parent box is 36 bytes up to its list of child boxes, which may be
empty: the last box of an item can end there. Routing uses the child
boxes (`docs/engine/route.md`).

A child box has the same area fields, then at +16 a number of barriers
and their ids inline from +20.

When a character moves (ICB `0x40b680`, ED `0x40ab80`), the engine finds
the parent box that holds it on its slice and copies the box's barrier
ids, the ids of the child boxes that hold it, and the barriers of props
on the box, into the character's list (at most 96). For the player only,
the nudge barriers go to a second list: type 6 to the main list, types 7
and up to the nudge list. If the character is still in the same box,
the lists are kept. Each list advances only after an id is added: an id
that is skipped leaves its slot to the next one, as in the original.

At set-up (ICB `0x40bb40`) the engine also lists, for each parent box,
the props (at most 16) whose first barrier lies in the box. Then it finds the props whose animations
carry barriers (`world.md`, `pxwgpropanims`). Each is listed on the slice
that holds the bottom of its first barrier, with a table of its barriers
for each state. The tables are built in a scratch array that is never
cleared: a state that no animation shows keeps whatever an earlier prop,
or a pass that lists all prop barriers, left there.

## `pxwglineofsight`: the grid

An item per height slice. Each item:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | bottom |
| 4 | 4 | top |
| 8 | 16 | xmin, xmax, zmin, zmax of the grid (the same in every slice) |
| 24 | 4 | number of cells |
| 28 | 4 | cells per row (along x) |
| 32 | 4 × n | offset of each cell, from the item |

Cells are 1000 × 1000 units, aligned on multiples of 1000; cell (x, z) is
at index x + z × (cells per row), counted from the cell holding xmin and
zmin. A cell is the number of barriers in it and the offset of their
32-bit ids.
