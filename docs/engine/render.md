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

### Which lamps

ICB `0x43f6f0` chooses, for each character, the three strongest of the
camera's lamps (`../formats/cam.md`) at the character's position. For
each lamp, in its current state:

1. Its strength starts at the state's (128 = 1), or 128 for a lamp of
   several states.
2. The squared distance must be between the start and the end; the
   light grows from the start to where it is full, and fades from where
   it starts to fade to the end.
3. A spot keeps the points inside its cone, fading between the two
   cosines. A cylinder keeps the points within its radius, fading
   between the two radii; its light comes along its direction instead
   of from its position.
4. Fall-off 1 multiplies by `204800 / d`, fall-off 2 by
   `10240000 / d²`, both at most 1.
5. Shades of one state that come between the lamp and the point lower
   it (ICB `0x46e760`): to nothing inside the polygon, and over 32 units
   outside its edges.

The lamp's power is its strength times its state's brightness. A lamp
enters the three when its power is at least the third's; it moves up
only when it is stronger. For each of the three, the light's row is
the direction from the lamp to the point (4096 long), and its colour is
strength times the state's colour, `>> 7`, after shades of several
states. The character's brightness, which the engine returns, is the
mean of `16 * (ambient red + 2 * ambient green)` and each lamp's
`red + green + blue`. ICB `0x475590` then sets the mega's "in shadow"
flag (`+1336`) when the brightness is below `12288 * percentage / 100`,
the percentage being the mega's `+1335` (`fn_set_shade_percentage`,
0 at start). Sight reads that flag (`sight.md`): the dark hides a
character. Like the anim_pan reset, this is drawing changing the logic;
we don't do it yet.

The ambient is the camera's plus the character's own (ICB `0x476450`;
a pulsing highlight from ICB `0x46b3d0` when the character is the one
the player has chosen, not done yet), each at most 255.

When any of the three lamps has a wrap or a back value, the corners are
lit by ICB `0x41ac60`: each dot product gets the lamp's wrap,
`(wrap << 12) / (wrap + distance)`, added (the third lamp's is added to
the second's result, a bug kept); a negative one becomes its absolute
value, up to the lamp's back value, instead of 0.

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

The filler writes the pixel's top byte from the colour's fourth lane,
which is 0 for the characters: it picks how the pixel is laid over the
scene, below.

## Behind the scenery

The characters are drawn into a buffer of their own, with a depth
buffer cleared to `0xffff`; the screen already holds the background and
the props. Then (ICB `0x476450`), for each of the screen's 10 x 10 tiles
of 64 x 48 pixels that a character's boxes touch:

1. For every prop, in its current state, its depth tile sets the depth
   to `0xffff` (no character) where the prop is nearer than the
   character, and its colour tile tints the character's pixels it is
   nearer than: `pixel * multiplier / 256 + addition` a channel,
   saturated, keeping the pixel's top byte and the lowest bit of its
   blue.
2. The camera's layer colour tile tints the same way.
3. The layer depth tile lays the character's pixels over the screen
   where the layer has no depth, and where it has one, if the character
   is nearer. Without a depth tile, every character pixel is laid.
4. The tile's depths go back to `0xffff`.

Laying a pixel goes by its top two bits: 0 replaces the screen's
pixel, 1 adds to it, 2 takes away from it, 3 averages with it (each
byte, saturated). Depths are smaller nearer the camera, in the units of
the polygons' depths (`Polygons` above).

Not done yet: the characters' shadows (ICB `0x475ed0`, drawn with a
second depth buffer after this) and the screen shake offset.
