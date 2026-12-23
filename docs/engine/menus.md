# The title screen and the pause menu

Code: `src/game/menu.c`; the loop that runs them is in `src/main.c`. The
original's options manager (ICB `0x448350` to `0x4540a0`) has a number for
each page, which we keep.

| Page | Number | What it has |
|---|---:|---|
| Paused | 0 | Continue, Save Game, Load Game, Options, Quit |
| Save Game | 4 | four saved games, Back |
| Overwrite? | 5 | Yes, No |
| Load Game | 6 (10 from the title, 22 from the game over screen) | four saved games, Back |
| Quit | 8 | Yes, No: to the title screen |
| Title | 9 | New Game, Load Game, Options, Extras, Exit Game |
| Exit Game | 19 | Yes, No |

Up and down go round the items, past what cannot be chosen. On the lists of
saved games, left and right go four slots back or on. A list opens at the
game saved last.

**Behind the pause menu** is the picture at that moment, 80 darker on each
colour (ICB `0x4524f0`). Its box is round (320, 180), as wide as its widest
line and 30.

**Saving is not always possible.** The item is grey unless the player's own
logic ran in the last frame (session +0). So the game cannot be saved during
a conversation, or while a script moves the player.

**A new save's name** is the mission's name in the menus, such as
`opt_submarine`. Mission 8 has two, by the global `mission9`.

What a save holds is in [save.md](../formats/save.md).

## Not done

- The options (sound, video, controls) and the extras. They are grey.
- Typing another name for a save.
- The film behind the title screen, and the boxes that open and move.
- The sounds of the menu.
