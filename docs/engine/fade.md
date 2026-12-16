# Screen fades

Code: `src/game/fade.c`. The operation names are our names.

The stage has a screen overlay: a blend, two colours and an alpha
(ICB 0x921d28 +72..+82, ED 0x5f49f8 +72..+86). Nothing draws it yet.
The weather's lightning flashes it, and the fade operations below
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
