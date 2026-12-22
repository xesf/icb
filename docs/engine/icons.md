# Icon lists

Code: `src/game/icons.c`. The original's `_icon_list_manager` is a global
(ICB 0x8d7988), so the lists last from one session to the next. They
hold what the player carries, the Remora's icons, and the choices of a
conversation ("m01" for the first menu, "m02" for one inside it).

## A list

There are 8 list slots. A slot is an `_icon_list` of 604 bytes:

| Offset | What |
|---|---|
| +0 | The list's name; "DELETED_LIST" when the slot is free. The original keeps a pointer to the name; the reimplementation keeps a copy, because the lists outlive the session's scripts |
| +8 | Up to 16 icon name hashes |
| +72 | How many of each icon, up to 99 |
| +88 | The icon names, 32 bytes each |
| +600 | How many icons are in the list |
| +601 | Whether the list counts more than one of an icon (1 at start) |

The scripts name three lists: `icon_list_inventory`, `icon_list_arms`
and `icon_list_remora`.

## Changing a list

- **Adding** an icon (`_icon_list::AddItem`, 0x43b570): a new icon goes
  at the end with a count of 1. An icon already there counts one more,
  if the list counts duplicates and the icon is not "return" or
  "goback". An "empty" icon alone in the list is dropped first. Adding
  to a list that does not exist makes it in the first free slot.
- **Removing** an icon (0x43b6e0) counts one fewer. At none, the icon
  leaves the list and the ones after it move up.
- **Resetting** a list (0x43bd80) empties it.
- **Destroying** a list (`DestroyList`) only frees its slot.

## Script calls

All of these are "our names".

| Op | Call |
|---|---|
| 43, 44 | `fn_add_inventory_item(item)`, `fn_remove_inventory_item(item)` |
| 45, 178 | `fn_is_carrying(item)`, `fn_carrying_how_many(item)` |
| 116, 117 | `fn_add_icon_to_icon_list(list, icon)`, `fn_remove_icon_from_icon_list(list, icon)` |
| 119, 240 | `fn_destroy_icon_list(list)`, `fn_reset_icon_list(list)` |
| 136, 139 | `fn_add_remora_icon(icon)`, `fn_remora_choose()`; see [remora.md](remora.md) |
| 137, 138 | `fn_remove_remora_icon(icon)`, `fn_reset_remora_icons()` |
| 242 | `fn_interact_choose(list)`: the player chooses an icon (the engine's name) |
| 59 | `fn_chose_icon(icon)`: is this the icon chosen? |
| 60, 61 | Clear and read the icon menu's "an icon was chosen" flag (0x914710) |
| 118, 120, 204 | `fn_is_mail_waiting()`, `fn_send_mail(name)`, `fn_clear_mail()` |

El Dorado's scripts name the list in every call. Each character has a
list of their own: for example, "miguel" carries "sword" and "map". ED
ops 41 and 42 add and remove ("our names" `fn_add_item_to_list` and
`fn_remove_item_from_list`); they close an open icon menu first. ED ops
43 and 140 are `fn_is_carrying_in_list` and
`fn_carrying_how_many_in_list`. ED ops 97, 98, 100 and 182 are the same
as In Cold Blood's ops 116, 117, 119 and 240, and ED ops 184, 55, 56 and
57 the same as 242, 59, 60 and 61. ED op 344, `fn_close_icon_menu()`,
closes the menu.

Asking about a list that does not exist logs "list %s not found" and
then reads the slot before the first one. The reimplementation returns
0 instead.

## The icon menu

Code: `src/game/iconmenu.c`. One `_icon_menu` (ICB 0x914540, ED 0x5e6f50)
shows a list as a row of icons at the foot of the screen. The inventory,
`fn_interact_choose` and the choices in conversations all use it.
Drawing is in `src/game/hud.c`.

| ICB | ED | What |
|---|---|---|
| +0 | +0 | It is open |
| +4 | +4 | The list |
| +8 | +8 | The chosen icon's place in the list |
| +12 | +12 | The cursor's place |
| +32 | +32 | How many of each icon, when it opened |
| +200 | +188 | Its height on the screen |
| +464 | +452 | An icon was chosen |
| +465 | +453 | The buttons must be let go before they count |
| +467 | +455 | The inventory button closes it |
| +468 | +456 | It has arrows: more icons than fit |
| +469 | +457 | How far it has scrolled |
| +470 | +458 | The first icon before it scrolled |
| +471 | +459 | Scrolling: 1 to the next icon, 2 to the one before |
| +472 to +476 | | Pickups that flash ([hud.md](hud.md)) |
| +477 | +460 | How many places it has: 10, or 9 with a mail waiting |

**Opening** (0x43b890, 0x43c5b0). An empty list gets the icon "empty",
which cannot be chosen. In Cold Blood's inventory also shows the clips
("ammo") and the health packs, even when there are none, and starts on
the health packs. The row slides up 15 lines a cycle.

**Each cycle** (0x43bf30, ED 0x440d20) reads the player's controls:

- **Left and right** move the cursor, round the ends. The icon with the
  cursor is always the first one shown, so the row scrolls: 15 pixels a
  cycle to 60. The rest of the row is drawn at half its brightness.
- **Interact** chooses the icon and closes the menu.
- **Inventory** closes a menu that allows it, with no choice. In one that
  does not, it puts the cursor on "return" or "goback", if the list has
  one, and chooses that when the button is let go.

**The choice** stays until a script clears it. The engine also forgets it
at the start of a cycle when the player has no target (0x43c310).

**Using an icon.** The player's inventory state then acts on the choice:

- "ammo" (In Cold Blood) loads the gun, when the player has one that is
  not full. "health_pack" gives back 5 of the player's `hits`, up to 10.
  "gun" does nothing.
- "tulio" or "miguel" (El Dorado) is the friend not being played: the
  engine sets `run_swap_player` in the player's object, whose script
  changes over.
- Any other icon runs the interaction script of the player's target. The
  script asks which icon it was with `fn_chose_icon`.

El Dorado's icons "map" and "spainmap" then open the map, which is not
done yet.
