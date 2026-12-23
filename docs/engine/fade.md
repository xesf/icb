# Screen fades

Code: `src/game/fade.c`. The operation names are our names.

The stage has a screen overlay: a blend, two colours and an alpha
(ICB 0x921d28 +72..+82, ED 0x5f49f8 +72..+86).
The [weather](weather.md)'s lightning flashes it, and the fade operations below
change it over a number of cycles. A fade is one global, so two scripts
that fade at once share the same step.

| ICB op | ED op | Name | Blend |
|---|---|---|---|
| 310, 311 | 232, 233 | `fn_fade_to_colour`, `fn_fade_from_colour` | 0 |
| 323, 324 | 244, 245 | `fn_fade_to_colour_1`, `fn_fade_from_colour_1` | 1 |
| 325, 326 | | `fn_fade_to_colour_2`, `fn_fade_from_colour_2` | 2 |
| | 246, 247 | `fn_fade_to_inverse_colour`, `fn_fade_from_inverse_colour` | 1 |
| 327 | 248 | `fn_fade_to_two_colours` | 3 |
| 322 | | `fn_fade`: blend and direction as arguments | any |

The ops take (r, g, b, cycles), and the script repeats the call until
the fade ends:

- On the first call, the step is 255 / cycles (255 for 0 cycles), and
  the alpha starts at 0 (to) or 255 (from).
- **To** raises the alpha by the step each cycle and ends at 255,
  leaving the overlay on.
- **From** lowers the alpha and ends by turning the overlay off.
- El Dorado's inverse ops use 255 minus each component.
- Blend 3 takes a second colour first: (r2, g2, b2, r, g, b, cycles).

## What the overlay does

It is drawn after the characters and the weather, before the lines and
menus (ICB `0x47c2b0`, ED `0x476290`). The mode (+72) is the blend plus 1:

| Blend | The picture becomes |
|---:|---|
| 0 | the picture plus a colour, at most 255 |
| 1 | the picture minus a colour, at least 0 |
| 2 | a mix of the picture and the colour, by the alpha |
| 3 | one colour, and the picture is not seen |

For blends 0, 1 and 3 the colour goes from the second colour at alpha 0
to the first at 255.

El Dorado fades a still ("Screen Fade"), except with blend 3: it copies
the picture when the fade starts, and shows only that until the overlay
is off. In Cold Blood fades the moving picture.

A new mission starts without an overlay and without bars (ICB `0x479dc0`,
ED `0x473b40`, from `___init_mission`). El Dorado needs it: the tales told
between its missions end on a fade to black.

## Screen bars

ICB ops 203 (`fn_widescreen(on)`) and 312 (`fn_screen_bars(mode, r, g,
b, percent, cycles)`) move bars over the top and bottom of the screen
(ICB 0x427300; 0x921d28 +48..+68).

- **Size.** Each bar is `480 * percent / 200` lines. `fn_widescreen`
  uses black bars of 27% (64 lines) in 6 cycles, or 0 to take them
  away.
- **Mode 0.** The bars slide at full alpha.
- **Mode 1.** The bars slide and fade in, or fade out.
- **Mode 2.** The bars are put in place at once and fade.
- **Before a camera is loaded,** the change takes one cycle.

The bars are drawn after the overlay (El Dorado: `0x475f60`). In In Cold
Blood they are not drawn while blend 2 is in use. In modes 1 and 2 the
original puts the lower bar at four times its place, past the end of the
picture. No script in the data uses those modes, and the
reimplementation puts it where it belongs.
