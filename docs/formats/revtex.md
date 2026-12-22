# `.revtex`: a character's texture

The texture of a character's outfit, `material.revtex` in the outfit's
cluster. Code: `src/gfx/raster.c`. Values are little-endian.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | `RTX\0` |
| 4 | 4 | version: 1, or 2 in El Dorado |
| 8 | 4 × 256 | palette, `0x00RRGGBB` |
| 1032 | 4 | width |
| 1036 | 4 | height |
| 1040 | 4 × 9 | offset of each mip level, 0 after the last |

Version 2 has four more bytes at 8 (0 in all of them), and everything
after is moved by 4.

Each level is one palette index a texel, rows from the top, each level
half the size of the one before. A palette file (the same 256 colours,
1024 bytes) can replace the palette; the engine registers the texture
with the graphics library, which keeps it in 4 x 4 tiles.

The engine's default names (ICB `0x42c640`): the mesh `mesh.rap`, the
shadow mesh `mesh_shadow.rap`, the texture and palette
`material.revtex`, and a held object's mesh `<set>\pose.rap`.
