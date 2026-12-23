# Over the scene: lines, menus and gauges

Code: `src/game/hud.c` (what is drawn), `src/gfx/bitmap.c` (pictures and
text; see [bitmap.md](../formats/bitmap.md)). Function names are ours
unless the executable has them.

The original draws in this order (ICB 0x445510): the scene, the
[weather](weather.md), the [fades and bars](fade.md), the spoken line, the icon menu, then the gauges and the pickup.

While the [Remora](remora.md) is up, it is drawn instead of the scene and
the spoken line, and the pickup is not drawn.

The original moves its menus and gauges as it draws them, once a logic
cycle. The reimplementation's window redraws more often, so `hud_move`
does this after each cycle, and `hud_draw` changes nothing.

## Text

`text_sprite` (ICB 0x47d990) breaks a text into lines and draws it into a
picture, which is then copied to the screen.

- A line can start with `&` and with its number in braces, `{2013}`.
  Neither is shown.
- Words go on a line while it is no wider than the limit. There are at
  most 48 lines (0x47db10, `AnalyseSentence`).
- The text is placed from a point (0x47d7c0, `GetRenderCoords`): 2 stands
  it on the point, centred; 5 puts its top left corner there; 3 the middle of its left
  side; 0 the middle of its top. It is then
  moved to be at least a margin from the edges of the screen.
- The original treats two spaces together as an error and shows nothing.
  The reimplementation shows the text.

| | Font | Width | Between lines | Between letters | Margin |
|---|---|---:|---:|---:|---:|
| Spoken line | `font` | 300 | 0 | 0 | 5, ED 30 |
| Icon's label | `futura` | 600 | 3 | 2 | 2 |
| Icon's count | `futura` | 60 | 3 | 2 | 2 |

`fn_speak` places a line when it starts, so it does not follow the
speaker: 200 above a character's feet, or at a prop that has a place. A
voice with no place is at (20, 400), or (20, 20) in El Dorado.

## Health and bullets

In Cold Blood only. They are drawn while the gun is out, and the health
bar also for 12 cycles after a health pack is used or the player is shot
(session +24928).

- **The bar** (0x43af10) is 10 pixels long for each of the player's
  `hits`, from red (0 to 2 hits) through yellow (6) to green (10). When
  the hits change, it slides by a sixth of the difference a cycle. The
  part just lost or won is half transparent.
- **The counts** (0x43d4f0): the bullets in the gun, and the spare clips,
  each with the global `bullets_per_clip` as its most.

## Pickups

A health pack, a clip or a mail flashes in the bottom right corner (570,
420; 0x43c330 and 0x43d3c0): 5 cycles on and 5 off, once for each. A mail
flashes once every 110 cycles until `fn_clear_mail`, and the icon menu
then has one place fewer.

The timer and the game over screen are in [missions.md](missions.md).
