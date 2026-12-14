# `.rap`: a character's mesh

The mesh of a character's outfit, `mesh.rap` in the outfit's cluster
(`raj.md` says where that is; the name's hash is the entry's). In Cold
Blood's meshes are schema 10; El Dorado's are schema 11, with another
layout, not described here yet. Code: `src/gfx/model.c`. Values are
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
| 70 | 2 | frames of the animated polygons (our name) |
| 72 | 4 | lists of animated polygons |
| 76 | 4 | stride of those lists |
| 80 | 2 | number of bones |
| 84 | 4 | offset of the one-bone vertices |
| 88 | 4 | offset of the weighted vertices |
| 92 | 4 × 8 | offset of each polygon type's records |
| 124 | 2 | offset of the shadow polygons |
| 126 | 2 | offset of the animated polygons |
| 128 | 4 | offset of the normals |
| 132 | 4 | offset of the bones |
| 136 | 8 × n | the vertices that hang from no bone: x, y, z, vertex number |

The eight polygon types, in order: `0x48`, `0x4c`, `0x49`, `0x4d`,
`0x08`, `0x0c`, `0x09`, `0x0d`. Bit 1 (`0x01`) is textured, bit 2
(`0x04`) lit at each corner (Gouraud), bit 7 (`0x40`) colours of its own.
The meshes of both games use only three: `0x0d` (41301 polygons), `0x0c`
(2295) and `0x4d` (4).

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
| shadow | 8 | three vertex numbers (2 bytes each), padding |

Consecutive weighted records with the same vertex number belong to the
same vertex.

## The shadow mesh

Each outfit also has `mesh_shadow.rap`, a plainer body of the same
schema with only shadow polygons (64 or 66 in the meshes looked at). Its
vertices name the bones of the outfit's `mesh.rap`; its own bones may be
fewer. See `../engine/render.md`, "Shadows".
