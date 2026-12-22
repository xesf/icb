# The Remora

Code: `src/game/remora.c` (its state) and `src/game/remora_draw.c` (its
screen). In Cold Blood only. The original's `_remora` is a global (ICB
0x8ea500), which a new session resets (0x45e9f0). Names are ours unless
the executable has them.

The Remora is the player's hand-held computer. The engine draws a map
with a motion scanner, and pages of text. What the pages say, and which
icons lead where, is up to the scripts of the session's `remora` object.

## Up and away

`+0` is 0 when it is away, 1 opening, 2 up and 3 closing.

- **The player's button** (0x456310) brings it up on the scanner, wakes
  all doors so that the map shows them as they are, and puts the player
  in state 20. The same button puts it away, but only while icons are
  offered (0x45eab0).
- **A script** brings it up with `fn_remora_script_activate(mode)`. The
  player's script then calls op 207 until the player puts it away.
- **While it is up** the game goes on, but the scene is not drawn, and
  neither is its weather. The weather's random numbers are not taken.
- **When it goes away** the `remora` object gets `logic_rerun`, and its
  script waits in `fn_wait_for_remora` for the next time.

`_remora::CycleRemoraLogic` (0x45ecb0) is one cycle with the player's
controls.

## Modes (+4)

| Mode | What is shown |
|---:|---|
| 1 | the scanner |
| 2 | a page, with a signal between two boxes. The scripts use it for the infrared link |
| 3 | a page, with the player's pulse. The database |
| 4 | as 2. The messages |
| 5 | nothing. The scripts have it for an icon, `remora_map`, that they never offer |
| 6 | the locator: a fixed map with twelve numbered doors. One session uses it |

When the mode changes, the old one is drawn once more (+1024).

## The scanner

The map (0x460a50) has the player in the middle, and up is where the
player faced when the Remora came up.

- **Forward and back** zoom by 7 a cycle. The zoom (+752) is 200 at
  first, within 100 and 512 or the limits a script sets. A pixel is
  2048 / zoom units.
- **Sidestep with left or right** turns the map by 0.005 of a turn.
- **Attack** goes through three sets of colours (blue, green, amber;
  0x4a59e0), one a cycle. The choice stays for the next session.

What it shows:

- **Which height:** the slice of the line of sight map that the player is
  on, or all slices of the range that has it, for sessions that set
  ranges (op 307, up to 4 slices in each).
- **Walls** come from the line of sight map's squares. A wall in several
  squares is drawn once for each and is the brighter for it.
- **The walls of props**, such as doors, are drawn as they stand. Only
  the first 24 routing boxes of a slice are looked at.
- **Floors** are half-transparent rectangles.
- **Marks** (0x45feb0) depend on the object's kind (logic +124):

| Kind | Mark |
|---|---|
| the player | a white triangle |
| 4 | a red square; dark red if its variable `state` is 1 |
| 3, 5 | a blue disc; dark blue if `state` is 1 |
| 2, a mine | a square; it flashes if its variable `set_mine` is 1 |
| 1, 7, doors | O open, X shut |

All set mines share one flag, which changes for each one drawn: one mine
alone flashes, and two take turns.

Op 201 puts static on the scanner for 6 cycles: 5000 short green lines,
which take 15000 random numbers a cycle.

## Pages

A page has up to 48 rows and shows 12, from y 115. The font's height is a
row. `_remora::SetText` (0x45f150) breaks a text into rows 340 pixels
wide, less 20 for each tab.

| Call | Row |
|---|---|
| `fn_remora_main_heading(text)` (258) | starts a new page; the row is the page's title, which does not scroll |
| `fn_remora_sub_heading(n, text)` (259) | in the title's colour |
| `fn_remora_paragraph_text(n, text)` (257) | one tab in |
| `fn_remora_option_text(n, text)` (260) | |
| `fn_remora_warning_text(n, text)` (261) | white, centred |
| `fn_remora_blank_line()` (381) | |
| `fn_remora_picture(n, x, name)` (122) | a picture of `remora\pc\`, with as many rows as it is high; one a page |

`text` is the hash of a text's name, in the session's `text` or in the
game's `english.ttpc`. `n` is not read.

A longer page scrolls a row in 4 cycles with forward and back, in modes 2
and 3. Arrows flash while there is more.

A line spoken (0x45eb60) lasts as long as its sound, or 36 cycles without
it, which is always so here. Attack skips it.

## Menus

Where the player is in the menus is in the `remora` object's variables
`menu_level_1` to `menu_level_5`. Its logic context picks the script for
that page. To go to another page, a call sets the variables, clears the
page and the icons, and has the context run again (0x42a3c0).

| Op | Call |
|---:|---|
| 136 | `fn_add_remora_icon(icon)`: to `icon_list_remora` |
| 139 | `fn_remora_choose()`: offers those icons |
| 166 | `fn_remora_go_to(level1, ..., level5)` |
| 121 | `fn_remora_back(levels)` |
| 165 | `fn_remora_choose_go_to(level1, ..., level5, icon, line)` |
| 232 | `fn_remora_choose_back(levels, icon, line)` |
| 180 | `fn_remora_choose_mode(icon, mode, line)` |

The last three offer one icon. When the player takes it, the line is
spoken, and then the page changes.

## Other calls

| Op | Call |
|---:|---|
| 65 | `fn_is_remora_up()` |
| 91, 92 | `fn_get_remora_mode()`: -1 when away; `fn_set_remora_mode(mode)` |
| 123 | `fn_clear_remora_page()` |
| 129, 246, 247 | the zoom, its most and its least |
| 201 | `fn_remora_noise()` |
| 202 | `fn_is_mail(name)`; not used |
| 206 | `fn_remora_fix_motion_scan_xz()`: does nothing |
| 207 | `fn_use_remora()` |
| 208, 209 | `fn_remora_script_activate(mode)`, `fn_remora_script_deactivate()` |
| 215 | `fn_wait_for_remora()` |
| 233 | `fn_remora_speak(who, line)`: waits for the line's end; `who` is not read |
| 307, 308 | `fn_add_remora_floor_range(from, to)`, `fn_clear_remora_floor_ranges()` |
| 367 | `fn_remora_progress(cycles)`: a bar that fills up |

`fn_set_watch` puts a Remora that is up away, and brings it back in the
same mode when the camera returns to the player.

## Different from the original

- **The spoken line** is drawn over the case. The original draws it
  first, and the case then hides it.
- **A page of more than 48 rows** is cut. The original writes past its
  memory.
- **A guard or mine without its variable** counts as 0. The original
  reads something else.

Not done: the sounds (`remora_enter`, `remora_exit` and the spoken
lines), and op 332, `fn_make_remora_beep`, which no script uses.
