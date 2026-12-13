# Drawing the characters

In Cold Blood draws its characters in software, over the camera's
background and props, in fixed point where 4096 is 1. Code:
`src/game/stage.c` (which characters), `src/gfx/model.c` (the
geometry) and `src/gfx/raster.c` (the fillers of the graphics library,
`gfxlib.dll`). Formats: `../formats/rab.md`, `../formats/rap.md`,
`../formats/revtex.md`.

## Which characters

ICB `0x474900` goes through the objects with a mega (a character) and
draws one when:

1. it is in the camera's view (`0x40dd40`);
2. it is more than 100 units in front of the camera (`world_to_film`'s
   z below -100);
3. its box is on the screen (`0x401000` does not return 1).

Its place: its position, with y lifted by the y of the frame's ORG
marker (`.raj`); its turn about y is `(pan - anim_pan) * 4096`, where
anim_pan is the ORG marker's pan, which the walking code adds back as
the character moves. The frame is the logic's `anim_step`, kept below
the frame count. After drawing, the engine sets the logic's anim_pan
(`+168`) to 0; we don't yet, as nothing draws during the logic's runs.

## Bones

ICB `0x402a10`. For each bone, its rotation from the `.rab` frame makes
a matrix `Mx(4x) * My(4y) * Mz(4z)` (angles 4096 a turn, the z one
taken as signed 16 bits). The cos and sin are times 4096, rounded half
away from zero, from `a * (double)3.1415927f / 2048`. The bone's
translation is its joint from the mesh. Each bone then takes on its
parents' places in turn, `T = P.R * T / 4096 + P.T`, `R = P.R * R`, every
product of matrices dividing each element by 4096 and truncating (ICB
`0x404e40`).

## Vertices

ICB `0x46f740`. A one-bone vertex is `T + R * v / 4096`. A weighted
vertex is the sum of `w * (T + R * v / 4096)` over its records, shifted
right by `weight shift - shift`. The original compares each record's
vertex number with the next record's, also for the last record, where it
reads past the list.

## Projection

ICB `0x406150`. The screen matrix is the camera's times the
character's; its translation is `camera * position / 4096 + camera's`.
Each vertex: `x' = (t << shift) + M * v / 4096` (and so for y', z'); then
`sx = focal * x' / z'`, `sy = focal * y' / z'` (both 2048 when z' is 0),
and the depth `4 * ((z' >> shift) / 4)`. A vertex is off when `|sx|` or
`|sy|` is over 1024 or its depth is below 0.

## Polygons

ICB `0x41f560` and its relatives, one for each polygon type. A
triangle is dropped when a corner is off or when it faces away:
`(y2 - y0)(x1 - x0) - (x2 - x0)(y1 - y0) <= 0`. Each corner is lit
(ICB `0x41aaa0`): for each of three lights, `l = n . dir / 4096`, at
least 0; the colour `c = colour row . l / 4096`, at least 0; the corner's
colour is `base * (ambient + (c >> 4)) >> 8`, at most 255. The base is
128 (1.0) for textured polygons and the polygon's colour for plain
ones. The light directions are turned into the model's space by the
character's turn and the root bone's.

The lights come from the camera (ICB `0x43f6f0`, the set's `RLP`
section), which is not reversed yet: we use one white light from the
camera, with an ambient of half.

A triangle's bucket in the ordering table is its mean depth divided by
4, plus 5, kept to 5..65531; its depth for the depth buffer is that
mean depth divided by 16 (ICB `0x419560`). The table has 65536 buckets,
drawn from the far end; in a bucket, the last triangle in is drawn first
(ICB `0x481a90`, `0x481ad0`).

## The fillers

ICB `0x437380` moves the corners to the screen (`+320`, `+240`, in
16.16) and hands them to the graphics library's
`DrawGouraudTexturedPolygon`, the same in both games. It picks a mip
level from the ratio of the texture's area to the screen's, steps the
colours and texels across the triangle with plane gradients, and makes
each pixel `((colour >> 1) * (texel << 2)) >> 16` a channel, so a colour
of 128 shows the texel as it is. It writes the depth with no test.
