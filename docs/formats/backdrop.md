# Camera backgrounds

Each camera's background is a 640 × 480 picture inside its `.cam` file
(`cam.md`): the background section's +4 gives its offset, and it runs to
the weather at +8. All 490 In Cold Blood and 99 El Dorado pictures use
this format. Code: `src/gfx/backdrop.c`; the decoder is ICB `0x43e2e0`
and the functions it calls (El Dorado `0x442520` and the following
ones, identical). `icbtool backdrop <file.cam> <out.png>` writes one to
a PNG.

## A JPEG variant

The picture is a baseline JPEG stream (SOI, SOF0, DQT, DHT, SOS, EOI),
with these differences:

- **Segment lengths are little-endian.**
- **The frame header has no size**: after the length and the precision
  (8) comes the number of components, 3. The length still counts the 4
  missing bytes (17). The decoder always makes 640 × 480 (80 × 60
  blocks).
- Every component is sampled 1 × 1 (no subsampling): component 1 is Y,
  2 is Cb, 3 is Cr.
- **Each scan holds one component**, so there are three scans.
- **The scan data has no byte stuffing**: a 0xff byte in it is data. The
  reader takes the bits most significant first, a byte at a time, and
  never looks for markers inside a scan. After a scan, bytes up to the
  next 0xff are skipped.
- No restart markers.

The decoder reads the quantisation tables as 8-bit values. Between
segments it skips bytes until a 0xff; an unknown marker stops it
("unknown/unsupported marker").

## Inverse DCT and colours

The inverse DCT is the engine's own integer version (ICB `0x43e940`),
run on rows then columns:

- Each quantiser is turned into `q × scale × 4096`, truncated
  (`0x43e740`), where `scale` is a table of 64 doubles at ICB
  `0x4a54d8`.
- The table that picks the quantiser for each coefficient (ICB
  `0x4a53d8`, ED `0x49a3e0`) has a mistake: the coefficient at row 5,
  column 1 uses quantiser 21 (zigzag order) instead of 22. Our decoder
  keeps it.
- Three constants are set at start-up: `cos(π/4) × 64` = 45,
  `32 / cos(π/8)` = 34 and `32 / cos(3π/8)` = 83, each truncated. The
  products are shifted right by 6.
- The column pass adds 128.5 × 4096 (the level shift and rounding),
  shifts right by 12 and clamps to 0..255.

Colours (ICB `0x43f3f0`), with Cb and Cr less 128 and each term
rounded (`(k × c + 2048) >> 12`), clamped to 0..255:

| | |
|---|---|
| R | Y + 5743 × Cr |
| G | Y − (2925 × Cr + 1410 × Cb) |
| B | Y + 7258 × Cb |

The original writes the pixels straight into the background surface,
blue first.
