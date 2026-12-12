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
| 28 | 40 | the wall's line equation and normals, for routing; not read yet |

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

An item per height slice (at most 9): bottom, top (floats), a number of
"parents" (routing boxes) and more, for routing; only the heights are
read so far. The top slice's top is 2147483648.

At set-up (ICB `0x40bb40`) the engine finds the props whose animations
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
