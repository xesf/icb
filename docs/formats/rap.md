# `.rap`: a character's mesh

The mesh of a character's outfit, `mesh.rap` in the outfit's cluster
(`raj.md` says where that is; the name's hash is the entry's). In Cold
Blood's meshes are schema 10; El Dorado's are schema 11. Code: `src/gfx/model.c`. Values are
little-endian; coordinates are signed 16-bit, `1 << shift` times finer
than the world's.

## Header (schema 10)

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | `RAP\0` |
| 4 | 4 | schema, 10 |
| 12 | 4 | shift (3) |
| 20 | 4 | weight shift (10): a vertex's weights add up to `1 << weight shift` |
| 24 | 4 | vertices that hang from no bone |
| 28 | 4 | vertices that hang from one bone |
| 32 | 4 | records of vertices weighted between bones |
| 36 | 4 × 8 | number of polygons of each type, see below |
| 68 | 2 | number of shadow polygons (`mesh_shadow.rap`) |
| 70 | 2 | frames of the polygons that change (the strip, our name) |
| 72 | 4 | the strip's lists of polygons |
| 76 | 4 | bytes of one of the strip's frames |
| 80 | 2 | number of bones |
| 84 | 4 | offset of the one-bone vertices |
| 88 | 4 | offset of the weighted vertices |
| 92 | 4 × 8 | offset of each polygon type's records |
| 124 | 2 | offset of the shadow polygons |
| 126 | 2 | offset of the strip |
| 128 | 4 | offset of the normals |
| 132 | 4 | offset of the bones |
| 136 | 8 × n | the vertices that hang from no bone: x, y, z, vertex number |

The eight polygon types, in order: `0x48`, `0x4c`, `0x49`, `0x4d`,
`0x08`, `0x0c`, `0x09`, `0x0d`. Bit 1 (`0x01`) is textured, bit 2
(`0x04`) lit at each corner (Gouraud), bit 7 (`0x40`) colours of its own.
In Cold Blood's meshes use only `0x0d`, `0x0c` and `0x4d`; El Dorado's
`0x0d` and `0x0c`, one side or both, and `0x4c` on both sides.

## Header (schema 11, El Dorado)

As schema 10 up to 36, then:

| Offset | Size | Field |
|---:|---:|---|
| 36 | 4 × 16 | number of polygons of each type: the eight above, then the same eight drawn on both sides |
| 100 | 2 | number of shadow polygons |
| 102 | 2 | frames of the strip |
| 104 | 4 | the strip's lists |
| 108 | 4 | bytes of one of its frames |
| 112 | 2 | number of bones |
| 114 | 1 | jaw bone, -1 none |
| 115 | 1 | neck bone, -1 none |
| 116 | 4 | offset of the one-bone vertices |
| 120 | 4 | offset of the weighted vertices |
| 124 | 4 × 16 | offset of each polygon type's records |
| 188 | 2 | offset of the shadow polygons |
| 190 | 2 | offset of the strip |
| 192 | 4 | offset of the normals |
| 196 | 4 | offset of the bones; the hash of each bone's name follows them |
| 200 | 8 × n | the vertices that hang from no bone |

In schema 10 the jaw and neck bones are at 82 and 83.

## The strip

For each list, its type and its number of polygons (4 bytes each), then
the frames one after another. A frame holds the polygons of each list in
turn. A type with `0x10000` added is drawn on both sides. All the meshes
that have a strip have one list, of type `0x0d` or `0x4d`.

## Records

| Record | Size | Fields |
|---|---:|---|
| one-bone vertex | 12 | x, y, z, bone (2), vertex number (4) |
| weighted vertex | 16 | x, y, z, bone (2), vertex number (4), weight (4) |
| normal | 8 | x, y, z (4096 = 1), padding |
| bone | 8 | x, y, z of its joint relative to its parent, parent (the number of bones when none) |
| `0x0d` | 24 | three texels `u \| v << 16` (8.8), then three `normal \| vertex << 16` |
| `0x0c` | 16 | colour (r, g, b, pad), then three `normal \| vertex << 16` |
| `0x4d` | 32 | three colours, three texels, then the vertex numbers: low half of word 6, both halves of word 7 |
| `0x4c` | 20 | three colours, then three vertex numbers (2 bytes each), padding |
| shadow | 8 | three vertex numbers (2 bytes each), padding |

Consecutive weighted records with the same vertex number belong to the
same vertex.

## The shadow mesh

Each outfit also has `mesh_shadow.rap`, a plainer body of the same
schema with only shadow polygons (64 or 66 in the meshes looked at). Its
vertices name the bones of the outfit's `mesh.rap`; its own bones may be
fewer. See `../engine/render.md`, "Shadows".
