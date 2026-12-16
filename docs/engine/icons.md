# Icon lists

Code: `src/game/icons.c`. The original's `_icon_list_manager` is a global
(ICB 0x8d7988), so the lists last from one session to the next. They
hold what the player carries and the Remora's icons. The speech menus
have their own simple lists for now (speech.c).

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
| 137, 138 | `fn_remove_remora_icon(icon)`, `fn_reset_remora_icons()` |
| 60, 61 | Clear and read the icon menu's "an icon was chosen" flag (0x914710) |

El Dorado's scripts name the list in every call. Each character has a
list of their own: for example, "miguel" carries "sword" and "map". ED
ops 41 and 42 add and remove ("our names" `fn_add_item_to_list` and
`fn_remove_item_from_list`); they close an open icon menu first. ED ops
43 and 140 are `fn_is_carrying_in_list` and
`fn_carrying_how_many_in_list`. ED ops 97, 98, 100 and 182 are the same
as In Cold Blood's ops 116, 117, 119 and 240.

When the original adds an icon, it also loads the icon's picture
(`inventory_icon\pc\`). There is no icon menu to draw it in yet.

Asking about a list that does not exist logs "list %s not found" and
then reads the slot before the first one. The reimplementation returns
0 instead.
