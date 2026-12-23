# Camera files (`.cam`)

Each camera of a session has a file in a folder named like the session's
cluster: `m/<mission>/<session>/<camera>.cam`. The original builds the
name `\M\<mission>\<session>\<camera>.CAM`. `<camera>` is the 7-letter
hash name of the camera's path (the `hash_name` of
`<set>\pc\<camera>`). Floors store this name in capitals, and the files
are in lower case. In Cold Blood has 490 files and El Dorado 99.

Code: `src/game/camera.c` (`load_set`). The loader is ICB `0x46b7f0`,
ED `0x4651d0`. The logic needs only part of the file: the projection, the
names of the props in the picture, and the weather's settings. The
background picture (`backdrop.md`) and the props' pictures are drawn,
the lights light the characters, and the depth layers and the props'
tiles put the characters behind the scenery in front of them.

## Container

A CLU cluster (`clu.md`). Its item `p.rcvf` is the *set*. In Cold Blood
files hold only that item. Every El Dorado file has one more item, hash
`0x01de3699` (name unknown), of 20 + 120·n bytes. The camera loader
never reads it.

## The set

Offsets are from the start of the set.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `mint` (all ICB files) or `pint` (all ED files). ED takes both; ICB takes only `mint` ("Unsupported set files"). |
| 4 | 4 | Offset of the camera. Also the header's size: 24 (ICB) or 28 (ED). |
| 8 | 4 | Offset of the lights, tag `RLP`. |
| 12 | 4 | Offset of the props, tag `Prop`. |
| 16 | 4 | Offset of the depth layers, tag `Layr`. |
| 20 | 4 | Offset of the background. |
| 24 | 4 | ED only: offset of the props that are part of the background, tag `Tack`. |

### Camera

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | −320 in every file. Not read. |
| 4 | 12 | Position x, y, z (floats). |
| 16 | 36 | Axes: a 3×3 matrix of floats, by rows. Row 0 is the camera's x axis (right), row 1 its y axis (up) and row 2 its z axis (towards the viewer). |
| 52 | 4 | Zoom (float, negative). |

ICB `0x46dea0` turns this into the fixed-point form the projection uses
(4096 = 1):

- Each *column* of the axes should have length 1. If it does not, the
  original logs "Camera scale…" and divides it by its length.
- The rows become the matrix rows: x·4096, y·−4096 (screen y points
  down) and z·−16384. The z row is four times larger, so depths come out
  in quarter units: the projection divides them by 4.
- The translation is −(matrix · position) >> 12.
- The focal length is zoom·−4. The camera's *facing* is
  atan(m[2] / m[0]) as a turn of 4096. It is 1024 or 3072 when m[0] is 0,
  plus 2048 when m[0] is negative.

### Props (`Prop`, version 3)

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `Prop` |
| 4 | 4 | Version: 3 ("Load props invalid version"). |
| 8 | 4 | The address the section was saved at: 0 in every file. The loader adds the difference to every address below. |
| 12 | 4 | Number of props. |
| 16 | 4·n | Addresses of the props. |

A prop starts with its name (32 bytes). A count of states follows at +32,
then the addresses of the states. A prop that a camera's picture shows is
*on camera* for the logic (see `camera.md`).

#### A prop's state

A state holds the prop's pictures in that state (a door a little more
open, say). Each state has four pictures: background and foreground, at
low and high resolution. The low-resolution pictures are half size and
are drawn stretched twice as large.

| Offset | Size | Field |
|---|---|---|
| 0 | 400 | 100 addresses of depth tiles, one for each tile of the screen, 0 when none |
| 400 | 400 | 100 addresses of colour tiles |
| 800 | 2 × 4 | Number of rectangles of each picture: low bg, low fg, high bg, high fg. |
| 808 | 4 | Address of the palette: 256 colours, `0x..RRGGBB`. The top byte varies and is dropped. |
| 812 | 4 × 4 | Width and height (2 bytes each) of each picture, in the same order. |
| 828 | 4 × 4 | Address of each picture's run-length data, in the same order. |
| 844 | 32 × n | The rectangles, all four pictures' in that order. |

A picture is `height` rows. A row is pairs of bytes, a number of pixels
to skip and a number to draw. The pair is followed by that many palette
indexes. Pairs follow until the row's width is used up.

A rectangle is eight 32-bit values: a source rectangle in the picture
(x0, y0, x1, y1, ends excluded) and where it goes on the screen. The
high-resolution rectangles are all 1:1; the low-resolution ones double
the size.

The original makes a surface for each picture when it loads the camera
(ICB `0x46bbb0`, ED `0x4655c0`). It fills the surface with the colour key
`0xff00ff`, then writes the rows into it. It loads the high-resolution
pictures, and the low-resolution ones only if video memory runs out.
Each frame (ICB `0x46c760`, ED `0x466380`) it blits, with the colour key:

1. the high bg rectangles of every prop, in the state that prop is in;
2. then the high fg rectangles of every prop.

A palette colour equal to the key (161 entries across both games) is
transparent too. The state comes from the prop's object, found by name
(ICB `0x46ac30`, ED `0x464720`). A name with no object is drawn in
state 0. Each destination rectangle is clipped to the 640 × 480 screen,
and the source rectangle loses as much (ICB `0x46b640`). The 51,036
pictures of both games all decode.

The prop the player can use glows in El Dorado
([render.md](../engine/render.md#what-the-player-can-use)): its foreground
is drawn with a palette that is brighter or darker. In Cold Blood has the
same code (ICB `0x46b580`) and never turns it on.

Code: `src/gfx/props.c` (`props_draw`), `camera_prop_state` in
`src/game/camera.c`. To check a scene: `icbtool scene <session> <cycles>
<out.png>` runs the logic and writes the background with its props.

### Props in the background (`Tack`, version 2, El Dorado only)

Where in the background picture the props are that have no picture of
their own (ED `0x466180`), so that they can glow. All 99 files have the
section; there are 41 props in them.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | `Tack` |
| 4 | 4 | version, 2 |
| 8 | 4 | the address the section was saved at, 0 |
| 12 | 4 | how many props |
| 16 | 4·n | their addresses |

A prop has its name (32 bytes), then its width, height, x and y (4 bytes
each), then its rows. A row is a byte, how many pairs it has, and the
pairs: how many points to skip and how many are the prop's (a byte each).

### Depth layers (`Layr`, version 1)

What of the picture is in front of the characters, cut into the
screen's 10 x 10 tiles of 64 x 48 pixels (tile `row * 10 + column`). Its
addresses are offsets from the start of the section (its base is 0).
Code: `src/gfx/depth.c`. All 490 In Cold Blood files have one; 481 have
tiles, 22232 depth tiles and 17559 colour tiles in all.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | `Layr` |
| 4 | 4 | version, 1 |
| 8 | 4 | the address the section was saved at, 0 |
| 12 | 400 | 100 addresses of depth tiles, 0 when none |
| 412 | 400 | 100 addresses of colour tiles, 0 when none |

A depth tile (the same for a prop's state) is 48 rows; each row is
runs until 64 pixels are covered: a u16 with the pixels to skip in its
low byte and the count in its high byte, then count u16 depths.

A colour tile (the same for a prop's state) is runs over the whole
tile, 3072 pixels, a row ending when what is left is a multiple of 64:
a byte to skip, a byte of count, then count pixels of 8 bytes: a u16
depth, three multipliers (blue, green, red; 256 = 1) and three additions.
Of the layers' colour pixels 96% have a multiplier: they tint the
characters behind them (haze, shadows, glass) rather than hide them.

### Lights (`RLP`, schema 10)

The camera's lamps and shades: what lights the characters. Code:
`src/gfx/lights.c`; all 490 In Cold Blood camera files have them.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | `RLP\0` |
| 4 | 4 | schema, 10 |
| 8 | 1 | number of lamps, 1 to 32 |
| 9 | 1 | number of shades, 0 to 4 |
| 10 | 2 | offset of the shades' offsets |
| 12 | 2 × 3 | ambient red, green, blue (256 = 1) |
| 20 | 4 × n | offset of each lamp |

Offsets are from the start of the section.

A lamp: a head of 68 bytes, then 48 bytes for each of its states.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 1 | number of states |
| 1 | 1 | type: 0 a point, 1 a spot, 2 a cylinder |
| 3 | 1 | in a mega's own lamp (`engine/render.md`): a reach was given; not read by the lighting |
| 4 | 4 | spot: cos of the cone lit fully (4096 = 1); cylinder: its radius |
| 8 | 4 | spot: cos of the cone's edge; cylinder: the radius where it ends |
| 12 | 4 | fall-off: 0 none, 1 as 1/d, 2 as 1/d² (both full up to 50 units) |
| 16 | 2 | wrap (our name): lets the light reach round the sides |
| 18 | 2 | back (our name): the most light a face turned away still gets |
| 20 | 16 | the lamp's name |
| 36 | 32 | the prop whose state picks the lamp's state, `not_a_prop` when none |

A state:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 2 × 3 | red, green, blue (4096 = 1) |
| 6 | 2 | brightness, for ranking the lamps (the brightest channel) |
| 8 | 4 × 3 | position |
| 24 | 2 × 3 | direction (4096 = 1), for spots and cylinders |
| 30 | 2 | strength, 128 = 1; 0 is off |
| 32 | 4 | squared distance where the light starts |
| 36 | 4 | squared distance where it is full |
| 40 | 4 | squared distance where it starts to fade (`0x40000000`: never) |
| 44 | 4 | squared distance where it ends |

A shade blocks lamps: a flat polygon, a head of 44 bytes (8 bytes of
name, 32 of the prop that picks its state, 4 of the number of states),
then 96 bytes for each state:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | which of the four edges are used, one bit each; 0 is off |
| 4 | 32 | not read by the code reversed so far (our guess: the corners) |
| 36 | 8 × 4 | each edge's outward normal (2 × 3, then padding) |
| 68 | 2 × 3 | the plane's normal |
| 76 | 4 | the plane's distance (times 4096) |
| 80 | 4 × 4 | each edge's distance |

A lamp or shade with more than one state takes the state of its prop
(ICB `0x476450`). Of 3863 lamps, 3662 have one state; 2606 are points,
1212 spots and 45 cylinders.

### Background (version 7)

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Version: 7 ("Camera %s is out of date"). |
| 4 | 4 | Offset of the picture, from this section (`backdrop.md`). |
| 8 | 4 | Offset of the weather, from this section. |

The weather is six 32-bit values: a kind (0 none, 1 rain, 2 snow), a
number of particles (at most 256 are drawn), whether there is lightning,
and the wind (x, y, z), which is what every particle moves by in a cycle
(`../engine/weather.md`). Across all files:

| Game | Kind 0 | Kind 1 | Kind 2 |
|---|---:|---:|---:|
| In Cold Blood | 464 | 6 | 20 |
| El Dorado | 99 | 0 | 0 |

Loading a camera always places 257 particles at random (ICB `0x46d000`).
It calls the C library's `rand()` three times per particle, plus one more
for kind 1 and three more for kind 2. Scripts draw from the same
generator (`fn_random`). So a camera change moves the scripts' random
sequence on by 771, 1028 or 1542 numbers, and the port does the same.
