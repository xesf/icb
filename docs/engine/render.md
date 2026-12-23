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
the frame count. Once it has taken the character, the engine sets the
logic's anim_pan (`+168`) to 0: the next frame turns it by its pan alone
unless the logic sets anim_pan again (the walking code `0x433580`, the
turns `0x4345d0`, and the player's `Advance_frame_motion_and_pan`
`0x45a830` and `Reverse_frame_motion_and_pan` `0x45ac90`, not done yet).

The original draws once a logic cycle, and two things it does while
choosing and lighting the characters change the logic: that anim_pan
reset and the "in shadow" flag (below). We do both after each logic
cycle (`stage_update`), with or without a window, so the logic runs the
same either way; the drawing then uses what that pass kept.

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
0 at start, so never). Sight reads that flag (`sight.md`): the dark
hides a character.

A mega can also carry a lamp of its own, at `+1184`, laid out as a
camera lamp of one state (`docs/formats/cam.md`), so that the same code
ranks it. ICB `0x441f40` resets the fixed parts: a point lamp, strength
128, fading in over the first 100 units (squared distances 0 to 10000).
ICB `0x442060` sets the rest, with the "Dynamic light" message:

| Argument | Kept as |
|---|---|
| cycles | `+1300`: 0 off, else cycles + 1 |
| red, green, blue (0..255) | `+1252`: `(c << 12) / 256`; `+1258` the largest |
| x, y, z | `+1304`: from the feet; x and z turn with the pan, z is ahead |
| reach | `+1296` reach squared, `+1292` that / 100; `+1187` set; 0 keeps the last |

Opcode 343 (`fn_set_dynamic_light`, our name) sets the current mega's
lamp; opcode 344 (`fn_set_mega_dynamic_light`, our name) a mega's by
name. Opcode 42 (`fn_gun_flash`, our name) lights a white one for a
cycle, 150 up and 100 ahead, reaching 200, and marks a shot (`+1345`,
see "Shots" below). Scripts use 343 for red lamps of 8 cycles (200, 0, 0 at
`(0, 50, 100)`, reaching 150 or 200).

While the mega runs its script in view, each cycle takes one off
`+1300` (ICB `0x442280`); off camera the lamp waits. When the stage
lights its characters (`0x476450`), ICB `0x4421a0` places a burning lamp
at the mega's feet (each coordinate truncated) plus the offset turned
by `-2π * pan`: `x + cos*ox - sin*oz`, `y + oy`, `z + sin*ox + cos*oz`.
It then appends the lamp to the list, which is not reset between the
characters, so a lamp lights its own mega and every character after it
on the stage. The list has room for 32 lamps; the camera's and the
characters' together could overrun it.

The ambient is the camera's plus the character's own, each at most 255
(ICB `0x476450`). The character's own is a pulsing highlight (ICB
`0x46b3d0`: 40 to 128 by 8 a frame, the sum at most 150) on the object
the player has chosen (`0x46b390`), but only with the option byte
`0x922371`, which starts at 0 (`0x438f90`) and which nothing sets: it is
always 0.

In Cold Blood can also make a prop glow (`0x46b4f0`: 100 to 255 by 4 a frame,
128 leaving it as it is). That is never on either.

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

The buckets get coarser when the frame before had a wide range of depths (ICB
`0x435200`, ED `0x47ca10`). Each is twice as deep once the range, divided by 4,
reaches 32000 in In Cold Blood and 1000 in El Dorado, and again at each double
of that, up to four times. So in a deep scene of El Dorado more triangles share
a bucket, and their order in the list decides. The original also counts its
buckets from the nearest depth of the frame before; we do not, because what is
nearer than that would be drawn in the wrong order for a frame.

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
scene, below. `DrawGouraudUnTexturedPolygon` (gfxlib `0x10002720`)
starts that lane at the first corner's top byte and never steps it, so
a whole polygon takes the first corner's mode; the flash and the smoke
are added this way.

**Cut at the screen's edge.** The engine cuts a polygon to the screen before it
fills it (ICB `0x437940`, ED `0x47f270`), the last column and row being 639 and
479, and draws what is left as a fan. A new corner takes the colour of the
corner before it in In Cold Blood; El Dorado mixes the two.

**Holes.** El Dorado draws a texture that has them (`revtex.md`) with
`DrawGouraudTexturedColourKeyedPolygon` (gfxlib `0x10003b70`). A texel of the
palette's first colour leaves the picture as it was; one with the number 0
leaves the depth too.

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

## Shadows

ICB `0x475590` hands `0x402a10` the outfit's `mesh_shadow.rap` and a
number of shadows: the player's option (`0x922358`, cycled by the
options menu: -1 simple, 0 off, 1 to 3 lights; -1 at start, from the
option block `0x438f90` sets up) when the mega's `+1346` is set
(`fn_shadows_on`/`fn_shadows_off`, 1 at start). With "simple", or when
none of the chosen lamps shines down on the character, there is one
shadow, straight down (`(0, -4096, 0)`), of colour 128 each; with 1 to 3,
one for each of that many lamps that shines down, along its direction,
of its colour `>> 4` (not done yet).

ICB `0x46ead0` and `0x46ec70` draw a shadow:

1. The shadow mesh's vertices hang from the character's bones (those of
   `mesh.rap`); `0x46f740` keeps none of the mesh's finer bits, so they
   come out in the world's units.
2. Each goes into the world (the character's turn and place), then
   along the light onto the floor's plane, normal `(0, 1, 0)` and height
   the mega's y: `p - light * (p.y - y) / light.y`, as a matrix of
   4096 = 1 with each of `light * 4096 / light.y` kept to +-32767.
3. Then onto the screen, as the character's vertices (shift 0).
4. ICB `0x420aa0` puts its polygons into the ordering table as flat
   triangles: three vertex numbers and a pad, 8 bytes each, from the
   mesh's `+124`, `+68` of them. A triangle turned away from the camera
   is turned round, so both faces show; one with a corner off the
   screen is left out. Its bucket and depth are the character's
   triangles'.

The triangle's mode word asks for the PlayStation's "background minus
foreground"; on the PC that becomes the pixel's top byte, `0x80`
(`0x481ad0`), so the shadow takes 128 off each channel of what is
behind it, when the character's pixels are laid over the scene. The
graphics library's `DrawFlatUnTexturedPolygon` (`0x10001000`) fills
it: spans from the edges going back from the top vertex to those going
forward, so a triangle turned the other way draws nothing; colour and
depth written with no test. Like `0x10002ec0`, the edges going back
take their first step with the slope of the record after the one they
start from, which only matters for corners between pixels.

A straight-down shadow lies under the character: from most cameras it
shows as a dark patch round the feet.

## Shots

A shot (the mega's `+1345`, set by opcode 42 and by the shooting code)
waits for a frame whose second marker is the hand's (INT or INT0). On
that frame ICB `0x475ed0` takes the hand's point in the character's
space, its height less the origin's, and there:

- flashes the gun, in that frame only (ICB `0x4022b0`);
- throws out a spent case (ICB `0x40c880`).

The flash is 6 triangles from the muzzle: two thin ones 40 ahead and
four petals 20 ahead, reaching 40 out to the four sides. They are
Gouraud shaded, (192, 128, 32) at the muzzle and (32, 16, 8) at the
tips, and added to the scene (E1 word `0xe1000220`: mode 1, add). All 6 go into the
muzzle's bucket.

The case is a box 2 × 2 × 4 (corners at `0x4a5020`, quads at
`0x4a5050`), 6 Gouraud quads, its near end at `brightness * 255 / 256`
and its far end at `brightness * 100 / 256`, all in the bucket of its
last corner (ICB `0x401e00`). Quads are drawn as the fan of corners 0,
1, 3, 2, each triangle left out when it faces away (ICB `0x436ca0`,
`0x435280`).

The case lives in the mega:

| Offset | Field |
|---|---|
| `+1326` | flying |
| `+1310` | x, y, z (16 bits each), in the character's space |
| `+1318`, `+1320` | x and y speed: 4 and 16 at first |
| `+1322` | floor: it bounces below `-floor`; always 0 |
| `+1324` | bounces |
| `+1325` | brightness: 200 at first |

While the mega runs its script in view, each cycle (ICB `0x40c8d0`)
takes 8 off the y speed, moves the case, and dims it by 8. The first
time it drops below the floor, it lands on it, its y speed halves and
turns, its x speed halves, and the object makes the sound "tinkle"
with its `tinkle_sfx` variable, or `cartridge_tinkle`. The second time,
it is gone.

Not done: when the character turns a bone (aiming, vox `+1798` = 1),
the original turns the hand's point with it.

## Smoke

A mega can breathe out smoke (mega `+1124`, our name): opcode 342
(`fn_set_smoke`, our name; ICB `0x40d800`) sets the mode and a point in
the character's space, and starts 8 puffs again (`0x40d880`). The
guards smoking a cigarette use mode 2 at `(0, 60, 20)` after
"dropping_hand_and_exhaling"; a guard in 1qyuoaa turns mode 1 on and
off at `(0, 50, 20)`.

| Offset | Field |
|---|---|
| `+0` | x, y, z (16 bits each) |
| `+8` | life of each puff (16 bits): drawn while above 0 |
| `+24` | each puff's offset ahead (signed byte) |
| `+32` | each puff's offset up (signed byte) |
| `+40` | each puff's size (signed byte) |
| `+48` | each puff has started |
| `+56` | floor (16 bits): -64 |
| `+58` | mode: 0 none, 1 steady, 2 one breath |
| `+59` | the breath is finished |

The puffs start below the floor, one after another: puff `i` at
`floor + 4i` (mode 1) or `floor + 2i` (mode 2). While the mega runs its
script in view, each cycle (ICB `0x40d8c0`):

- mode 1: each puff drifts ahead by `rand() % 4` and down by
  `rand() % 2`, grows by 2 and loses 4 of its life;
- mode 2: each goes 2 ahead and 6 up, grows by 4 and loses 2.

A puff whose life falls to the floor starts again at 32, at the point,
size 2 (mode 1) or 4 (mode 2). In mode 2 the breath is finished once all
8 have started, and its puffs no longer start again; once all have
fallen to the floor, the mode becomes 0. The original then clears the
"started" marks of puffs 0 and 4 to 7 only.

ICB `0x401ba0` draws the first 4 puffs (mode 1) or all 8 (mode 2). It
takes 8 random numbers, `rand() % 5 - 2`, each frame, for the corners;
we take them once a cycle in the stage, so that the logic's random
numbers do not depend on the window. A puff of depth `d` (the camera's
z / 4) has size `s = (size << 7) / d` and is drawn when `s` is not 0
(ICB `0x4019b0`): 12 triangles of grey `2 * life`, added to the scene,
from the centre to corners `(w cos a, h sin a)`, with `w = 3s / 2` and
`h = s`, each moved by the next of the random numbers. The angle `a`
steps by `341 / 4096` of a radian, not of a turn, so the fan only opens
to about one radian, below and to the right of the centre.

## On the screen

ICB `0x475ed0` then works out each character's box on the screen
(`0x401880`), taking in the flash, the case and the smoke. The box is
not done yet.

## Shaking the screen

Opcode 350, `fn_shake_screen(cycles, x range, y range, x step, y step)`
(ICB `0x46f550`, ED `0x468f40`), shakes the whole scene. It keeps its
state in globals (`0x939ddc..0x939df8`): the offset shown, the offset
it moves to, the ranges and the cycles left.

The call repeats every cycle (returns 3). The first call takes the
cycles; later calls only take the ranges (at most 3) and the steps (at
most 6). Each call:

1. Shows the offset the last call chose.
2. While cycles are left, takes one off and picks the next offset: the
   shown one plus `rand() % (2 * step + 1) - step` in x, then in y.
   This is tried up to 1000 times until both are within the ranges,
   else the shown one is kept. When a step cannot reach the range from
   the last offset, the shown one counts as 0 for this.
3. When no cycles are left, it moves back to 0; the call ends (returns
   1) once 0 is shown.

Opcode 349 (`fn_set_screen_offset(x, y)`, our name; ICB `0x46f520`)
sets both offsets at once.

The scene is drawn moved by `(x, 2 * y)` pixels (`0x46f500`,
`0x46f510`). This applies to the background blit (`0x46c6e0`, its
rectangles moved by `0x46b5e0`), the props (`0x46b640`) and the
characters with the scenery over them (`0x476450`). We move the
finished frame instead, and fill the strip it uncovers with black;
the original does not draw that strip.

## Sparkles

An object can have a sparkle: `fn_set_sparkle(x, y, z)` (ICB op 412, our
name) keeps the point as an offset from the object (logic +192, +194,
+196) and turns it on (+206); `fn_stop_sparkle` (413) turns it off. The
state is drawn by ICB `0x46d140`, after the props and before the
characters. A counter shared by all sparkles runs from 0 to 32, and on
its first 12 frames every sparkling object in view gets a 32 × 32 image
added to the picture at that point. The six images are not in a data
file but in the executable, at `0x4bbd40`: `src/game/sparkle.c` reads
them from the player's own `engine/linc/engine.exe`.

## Mesh and texture

A character is drawn with `mesh.rap` and `material.revtex` from its
outfit cluster. A script can name others there: `fn_set_texture(name)`
(ICB op 318, ED op 240) and El Dorado's `fn_set_mesh(name)` (op 298);
both are our names. In Cold Blood uses it for a dead technician
(`dead_tech`), El Dorado for close views of its heroes (`hires_tulio`,
`hires_miguel`, `hires_material`).

## Held objects

What a character holds (a rifle, a card, the gun on its back) is a mesh
of its own, `<weapon set>\pose.rap` in the outfit cluster; many are
empty. It is drawn after the body, with the same texture and lights
(ICB `0x402a10`, the second call of `0x405350`), when the animation's
frame has a place for it: the frame's parent bone (`docs/formats/rab.md`)
is then one of the mesh's, and the frame has one rotation more than the
mesh has bones. The object hangs from that extra bone, at the frame's
position in the parent.

When the engine turns the torso (`look.md`), the object is swung round
with it, about a point 20 to the side and 50 up. Its shadow is not drawn.

## El Dorado's characters

They are drawn by the same steps (`0x401880`), from their own versions
of the files: `.rap` schema 11, `.rab` schema 8 and `.revtex` version 2.
What differs:

- **Both sides.** Some polygons are drawn from behind too, turned round
  and with their normals reversed.
- **Squash and stretch.** A frame can squash or stretch the whole body
  (`rab.md`): a step makes it 1/32 taller, and narrower by as much.
- **Faces.** The jaw, head and eyebrows turn with the mood (`look.md`).

## Polygons that change

A mesh can have a strip of polygons with a version for each of several
frames (`rap.md`): El Dorado's eyelids (13 frames), and in In Cold Blood
the robots' lights. While the object's `state` variable is 0, a global
counter of cycles (ICB `0x9354e4`, ED `0x608318`) picks the frame.
Otherwise the first frame is drawn, in black if its colours are its own:
a dead robot's lights are out.

## What the player can use

El Dorado shows it by its brightness: the player's target
([player.md](player.md)) glows for as long as it is the target. It takes 24
frames to grow brighter, go back, and in a prop's case darker and back.

- **A prop** (ED `0x464e90`): each colour times (a table at `0x4aef30` plus
  128, kept to a byte), over 128. So it goes from 1 to nearly 2, back to 1,
  then down to 0.16. This is for its foreground picture, or, when it has
  none, its points of the background (the section `Tack`,
  [cam.md](../formats/cam.md)).
- **A character** (ED `0x464db0`): the table at `0x4aef48`, 0 to 128, is
  added to the ambient light on it.

Characters do not glow during a conversation or the dice game.

Code: `glow_step` and `stage_draw_props` in `src/game/stage.c`, and
`src/gfx/props.c`. In Cold Blood has two options for the same (`0x922371`,
`0x92237d`), which nothing turns on.
