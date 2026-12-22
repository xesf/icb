# `.bitmap_pc` and `.pcfont`: pictures and fonts

The icons, the Remora's screens and the fonts, in the cluster
`a/2dart`. Code: `src/gfx/bitmap.c`. Values are little-endian.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | `PCB\0` |
| 4 | 4 | version: 1 |
| 8 | 4 × 256 | palette, `0x00RRGGBB` |
| 1032 | 4 | number of frames |
| 1036 | 4 × frames | offset of each frame, from the start of the file |

A frame:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 8 | x and y of the frame in the whole picture. El Dorado's map uses them |
| 8 | 4 | width |
| 12 | 4 | height |
| 16 | width × height | one palette index a pixel, rows from the top |

## Pictures

- `inventory_icon\pc\<name>.bitmap_pc`: an icon, with two frames. The
  engine draws frame 0, or frame 1 of In Cold Blood's arrows. An icon is
  60 x 40 in In Cold Blood and 60 x 60 or 62 x 62 in El Dorado, with some
  exceptions. The menu shows at most 59 x 39 and 59 x 60 pixels of it.
- `inventory_icon\pc\transparent_ref.bitmap_pc`: one pixel. Its palette's
  entry 0 (`0x00FF00`) is the colour that is not drawn in the icons.
- `remora\pc\`: the Remora's screens, pictures and marks.

## Fonts

`fonts\pc\font.pcfont` is for the spoken lines and
`fonts\pc\futura.pcfont` for menus. A font has 224 frames, for the
characters 32 to 255. All frames of a font have the same height; each
has its letter's width. Index 0 is not drawn.

The engine puts the text's colour in the palette before it draws, and
then puts the old entries back:

| Entry | In Cold Blood | El Dorado |
|---:|---|---|
| 1 | as in the file | black |
| 2 | as in the file | `0x010101`: the outline |
| 3 | the colour | the colour |
| 4 | 65% of it | 65% of it |
| 5 | 30% of it | as in the file |

A pixel that comes out black (0, 0, 0) is not drawn. This is why the
outline of the fonts is a colour that is almost black. El Dorado draws
every text twice: first all black, 2 pixels down and to the left, as a
shadow.
