# Saved games (`saves/ICBgame00.index`)

Written by ICB `0x444000`, read by `0x444d70` and `0x444a40`. Code:
`src/game/save.c`. A game has 100 slots, `ICBgame00` to `ICBgame99`, each
with an `.index` (the game) and a `.thumb` (its small picture), in the
folder `saves` of the game. El Dorado's are named `EDgame00` and so on, and
are laid out in another way (below).

A save does not hold the whole state of the session. It keeps the globals,
what the player carries, and the micro sessions (`docs/engine/sessions.md`):
each object's integer variables and status, and where the characters are.
Loading opens the session again and puts those back. What somebody was in
the middle of doing is lost.

Numbers are little endian. A *name* is a u32 length that counts the closing
0, then the text and the 0.

| Size | What |
|---|---|
| 24 | The save's name, filled with 0. |
| u32 | The time played, in seconds: `missionelapsedtime` / 12. |
| u8 | The version, 17. |
| name | The mission, such as `m02_security_hq`. |
| name | The session, such as `basement`. |
| u8, i32 each | The globals: how many, then their values in the order of their hashes. The number must be the game's own. |
| u32 | How many different icons the inventory holds. For each: its name, the name's hash (u32), how many (u8). |
| u32 | How many micro sessions, at most 5 (below). |
| u8 | 1 when Chi is on her way after the player; then x, y, z (i32): the player's last crumb. |
| 3 x u8 | Bullets, clips, health packs. |
| u8 | 1 when a script holds the camera; then the camera's path (256 bytes) and the number of the camera it stands for (i32). |
| u32 | Where the game script goes on. |
| u32 | How many event timers run, at most 4. For each, 36 bytes: sender, start, end, interval, now (32 bits each), the event's name (16 bytes). |
| 12 | The mail that waits in the Remora, or 0. |
| 16, 4, i32 | The bars: left, top, right, bottom; red, green, blue, alpha; mode. |
| i32, 7 | The fade: mode; two colours; alpha. |

## El Dorado's

Written by ED `0x448a70`, read by `0x449680`. The same as In Cold Blood's,
with the same version number, but:

- There are two inventories, Miguel's and then Tulio's. Each is a u8, how
  many different icons, then for each: the length of its name with the
  closing 0 (u8), the name, its hash (u32), how many (u8).
- There is one micro session, the one that runs. Its name and the number of
  micro sessions are left out, and it has room for 16 characters, not 24.
- There are no bullets, clips and health packs, and no mail.

El Dorado keeps nothing of a session it leaves for another (ED `0x448130`);
only a saved game has a micro session.

Saves that this project wrote for El Dorado before it had this layout can
still be read. They have no inventories.

## A micro session

| Size | What |
|---|---|
| name | The session. |
| 96 x i32 | x, y, z and pan x 4096 of up to 24 characters. |
| u32 | How many objects. |
| 2 x u8 each | Its status, and how many variables. |
| u8 | 1: the variables are packed; 0: each is an i16. |
| | The variables of all the objects, one after the other. |

Packed, a variable is 14 bits: the value plus 8192, the high bits first.
Four of them make 7 bytes; the last group is filled up. One value outside
-8192..8191 in any session leaves them all unpacked. A variable never keeps
more than 16 bits.

## What we add

After the data come 8 bytes: `CSB1`, then an FNV-1a sum of everything
before. The original does not read that far. With it, a damaged save is
refused. A save without the mark is taken as it is.

Not compared with a file written by the original.

A session started by its file (`icb <session>.sex`) can be unknown to the
game script. Its hashed file name then stands for its name in the save. The
original cannot load such a save.

## The small picture

64 x 48 points of 4 bytes, blue first. Each is the mean of 10 x 10 points
of the screen when the game was paused (ICB `0x448630`).
