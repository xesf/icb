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
background picture is drawn (`backdrop.md`); the props' pictures, the
depth layers and the lights are not used yet.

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
| 24 | 4 | ED only: one more offset, not read by the code reversed so far. |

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
then the addresses of the states. A state holds the prop's pictures for
the background and foreground, in low and high resolution: their sizes
are at +800.., their run-length data and palette at +808... A prop that a
camera's picture shows is *on camera* for the logic (see `camera.md`).

### Background (version 7)

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Version: 7 ("Camera %s is out of date"). |
| 4 | 4 | Offset of the picture, from this section (`backdrop.md`). |
| 8 | 4 | Offset of the weather, from this section. |

The weather is six 32-bit values: a kind (0 none, 1 and 2 two kinds of
particle), a number of particles (at most 256 are drawn) and four
values passed through. Across all files:

| Game | Kind 0 | Kind 1 | Kind 2 |
|---|---:|---:|---:|
| In Cold Blood | 464 | 6 | 20 |
| El Dorado | 99 | 0 | 0 |

Loading a camera always places 257 particles at random (ICB `0x46d000`).
It calls the C library's `rand()` three times per particle, plus one more
for kind 1 and three more for kind 2. Scripts draw from the same
generator (`fn_random`). So a camera change moves the scripts' random
sequence on by 771, 1028 or 1542 numbers, and the port does the same.
