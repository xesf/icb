# `.rab`: bone rotations of an animation

The other half of a character animation (see `raj.md`): for each frame,
the rotation of every bone of the character's mesh. Code:
`src/gfx/model.c`. Values are little-endian. All `.rab` files of In Cold
Blood are schema 7, and El Dorado's are schema 8.

## Header

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | `RAB\0` |
| 4 | 4 | schema, 7 |
| 8 | 2 | number of frames |
| 10 | 1 | number of bones |
| 11 | 1 | the frame decoded last; the engine caches it here (our name) |
| 12 | 4 | offset of a buffer the engine decodes into (our name) |
| 16 | 4 × n | offset of each frame |

## Frame

| Offset | Size | Field |
|---:|---:|---|
| 0 | 2 × 3 | x, y, z (signed) |
| 6 | 2 | the bone a held object hangs from; the number of bones when none |
| 8 | 1 | type |
| 9 | 1 | count |
| 10 | | data |

A rotation is three 10-bit angles packed in 32 bits, 1024 for a turn:
`x << 20 | y << 10 | z`. The engine's getter is ICB `0x482590`.

| Type | Data |
|---|---|
| 68 | `count` rotations, for bones 0, 1, ... |
| 4 | `count` pairs of a bone number (1 byte) and its rotation (4 bytes); the other bones are 0 |
| high bit set | differences from the frame before, see below |

A difference frame: the low 4 bits of the type are the bytes per
bone: 1, 2 or 3, for 2, 5 or 8 bits an angle. With bit `0x40` the bones
are 0, 1, ... in order; without it, each entry starts with the bone's
number. The entry holds `x << 2b | y << b | z` for `b` bits an angle,
each biased by `1 << (b - 1)`. The difference is added to the angle of
the frame before and wrapped to 0..1023. The engine decodes a difference
frame by first decoding the frame before, so the first frame of a
sequence is never a difference frame.

## Schema 8

El Dorado's frames start with eight bytes more; the fields above follow,
from +8:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 2 × 2 | not read (signed) |
| 4 | 2 | the height of the body's middle, for the next field (signed) |
| 6 | 2 | squash (below 0) or stretch, in steps of 1/32 (signed); 0 in nearly all frames, from -6 to 35 in the others |
