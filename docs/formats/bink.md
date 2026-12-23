# Bink movies (`gmovies/*.bik`, `movies/*.bik`)

Both games' movies are Bink 1, by RAD Game Tools: 640 points wide, 12 to 25
frames a second. In Cold Blood has 54 in `gmovies`. El Dorado has 9 there
and 22 in `movies`. Code: `src/movie/bink.c` and `src/movie/bink_audio.c`.

All of this was read from the games' own `binkw32.dll`. Addresses are those
of El Dorado's, which still names its decoder: `_ExpandBink` (`0x10005440`),
`_ExpandPlane` (`0x10002610`) and `_ExpandBundleSizes` (`0x10002510`).

## The file

Numbers are little endian.

| Offset | Size | What |
|---:|---:|---|
| 0 | 4 | `BIK` and the revision: `f`, `g` or `i`. |
| 4 | 4 | The file's size, less 8. |
| 8 | 4 | How many frames. |
| 12 | 4 | The largest frame's size. |
| 20 | 8 | Width, height. |
| 28 | 8 | Frames a second: this number, divided by the next. |
| 36 | 4 | Flags; 0 in all of them. |
| 40 | 4 | How many sound tracks: 0 or 1. |

With a sound track, 12 bytes follow: the most it takes, the rate (u16), its
flags (u16: `0x2000` stereo, `0x1000` a kind of sound the games do not
use), and a number for the track. Then come the frames' offsets, and the
file's end. Bit 0 of an offset marks a frame that needs no earlier one.

A frame is its sound (a u32 size, then that many bytes), then its picture.

## The picture

Three planes follow each other: brightness, then the two colours at half
the size, as 8 x 8 blocks. The second plane is red's (V) and the third
blue's (U); in revisions `f` and `g` it is the other way round. Since
revision `i`, the size of the first plane goes before it.

Bits are taken from 32-bit words, the lowest first. A plane starts at a new
word.

A block needs values of up to nine kinds. They are not in the block's place:
before each row of blocks comes what the row needs, sorted by kind. We call
these nine lists *bundles*.

| Bundle | What it holds |
|---|---|
| types | A type for each block. |
| sub types | The same for blocks drawn at twice the size. |
| colours | Bytes; each half has a Huffman tree. The high half's is chosen by the high half before it. |
| patterns | Bytes: a bit a point. |
| x, y | Motion, -15 to 15. |
| means | For blocks that stand alone (11 bits), and for differences (10 and a sign). |
| runs | Lengths, less 1. |

A plane first gives the bundles' trees, each one of 16 shapes and an order
for its symbols. A bundle is read when it is empty: a count, then the
values. A count of 0 means there are no more in this plane.

| Type | Block |
|---:|---|
| 0 | The last picture's, at the same place. |
| 1 | Twice as large: a sub type, for 16 x 16 points. |
| 2 | The last picture's, moved. |
| 3 | Runs of colours along one of 16 ways through the block. |
| 4 | Moved, plus small differences, sent a bit at a time. |
| 5 | A transform (DCT). |
| 6 | One colour. |
| 7 | Moved, plus a transform. |
| 8 | Two colours and a pattern. |
| 9 | 64 colours. |

The transform's numbers come the highest bits first, from a list of places
that splits where there is something to find. The quantisers are one table
for each kind, in sixteenths, times one of 16 scales and the transform's own
factors. The original's tables are 1 higher in 84 of the 2048 numbers than
exact arithmetic gives; `tables()` lists those.

Results are not limited to 0..255: the low 8 bits are kept.

## The sound

The channels are interleaved into one signal, so stereo is one signal of
twice the rate. At 44.1 kHz a block has 4096 numbers and overlaps the last
one by 256.

A block starts at a new word. It gives the mean and the highest frequency
as numbers of 29 bits, a level for each of 25 bands (10 to the power of
0.0664 a step), and the spectrum in groups. A group has 8 numbers, or 8
times one of 16 lengths; its size in bits comes first.

## How it was checked

ffmpeg decoded all 85 movies too, and the results were compared. Every point
of every frame is the same. The sound differs by at most 2 in most movies,
and 19 in the worst, out of 32768. Only the output was compared; ffmpeg's
source was not used.

## Into the game's colours

As `_YUV_init` (`0x1000ab20`) does: brightness from 16 to 235, 15-bit
fractions, each product cut toward 0. The colours are not smoothed. The
original has several ways to do this, for different processors, which can
differ in the last bit.
