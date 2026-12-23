# The title screen, the pause menu, the options and the extras

Code: `src/game/menu.c`; the loop that runs them is in `src/main.c`. The
original's options manager (ICB `0x448350` to `0x4540a0`) has a number for
each page, which we keep.

| Page | Number | What it has |
|---|---:|---|
| Paused | 0 | Continue, Save Game, Load Game, Options, Quit |
| Options | 1 (11 from the title) | Video Settings, Audio Settings, Configure Controls, Back |
| Audio Settings | 2 (12) | three volumes, Back |
| Video Settings | 3 (13) | Subtitles, Semi-transparency, Back |
| Save Game | 4 | four saved games, Back |
| Overwrite? | 5 | Yes, No |
| Load Game | 6 (10 from the title, 22 from the game over screen) | four saved games, Back |
| Configure Controls | 7 (14) | device, method, the controls, Set Defaults, Back |
| Quit | 8 | Yes, No: to the title screen |
| Title | 9 | New Game, Load Game, Options, Extras, Exit Game |
| Extras | 15 | Movies, Slideshow, Play Mission, Character Profiles, Credits, Back |
| Movies | 16 (ED 15) | twelve pictures, two arrows, Back |
| Play Mission | 17 | the nine missions (ED: four), Back |
| Exit Game | 19 | Yes, No |

Up and down go round the items, past what cannot be chosen. On the lists of
saved games, left and right go four slots back or on. A list opens at the
game saved last.

**El Dorado has no Extras page.** Its title screen has Movies and Credits
instead, and Credits becomes Play Mission once the game was completed.

**Behind the pause menu** is the picture at that moment, 80 darker on each
colour (ICB `0x4524f0`). Its box is round (320, 180), as wide as its widest
line and 30.

**Saving is not always possible.** The item is grey unless the player's own
logic ran in the last frame (session +0). So the game cannot be saved during
a conversation, or while a script moves the player.

**A new save's name** is the mission's name in the menus, such as
`opt_submarine`. Mission 8 has two, by the global `mission9`.

**Two sounds** of `g/samples.clu` go with the menus: `options_select.wav`
when another item is chosen, `options_choose.wav` when something happens.

What a save holds is in [save.md](../formats/save.md). The options are kept
in the file that [ini.md](../formats/ini.md) describes.

## The options

- **A volume** changes by one a frame for as long as left or right is held.
  The music, a line and a movie that play take it at once. Movies have the
  music's volume.
- **Subtitles** off leaves out the spoken lines, also on the Remora.
- **Semi-transparency** off leaves out the tiles of a scene that only
  colour the characters behind them: haze, glass, shadows (ICB `0x476450`,
  the test of `0x92237a`).

## Configure Controls

The controls are in two halves, which left and right change between. A
control that is chosen loses its key and waits; its value blinks. The next
key or button is its own, and is taken from the control that had it. The
key of Pause cannot be taken.

**Device** is the joystick only when there is one. To change it sets all
controls to their defaults. The original has four sets of default buttons,
by the name of the joystick. We use the first, the "Gravis Xterminator"'s,
for every controller, in the order A, B, X, Y, LB, RB, LT, RT, Select,
Start.

**Method** matters only to a joystick; the original never lets the keyboard
have it. What it does is in [player.md](player.md#the-joystick).

## The extras

- **Movies** has the pictures of the movies seen, `images\pc\movieNN.thb`
  (100 x 56 pixels of 4 bytes), without colours but for the one chosen. A
  movie counts as seen when a script or the game script shows it. El
  Dorado's introduction does from the start.
- **Slideshow** shows `images\pc\slide_NN.bink`, each a Bink movie of one
  picture. Its first point's colour goes round a picture that is smaller
  than the screen.
- **Play Mission** goes to the bookmark (`B`) of the game script with the
  mission's name, with the globals as at the start of the game.
- **Credits** run over the film of the title screen.

Slideshow, Play Mission and Character Profiles are grey until the game was
played to its end (the game script's `Z`).

Two words can be typed, as in the original (ICB `0x452e30`), with less than
20 frames between two letters: TESTBREAKDOWN on the title screen shows all
movies, and CA5248 on the extras page opens the extras. It has three more,
for a movie at double size, a viewer in the profiles, and two more video
options (the shadows and the most frames a second).

## Not done

- The character profiles, and the player who shows each control on the
  controls page. Both need the original's viewer of models (ICB `0x406420`
  to `0x406640`).
- Typing another name for a save.
- The boxes that open and move, and the pages that slide.
