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
| Character Profiles | 18 | ten characters, Back |
| A profile | 20 | up and down move the text, Back |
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

**A save's name** can be typed once its slot is chosen: up to 22 of the
characters 32 to 122, and in El Dorado the Spanish n with its tilde. A free
slot starts with the mission's name in the menus, such as `opt_submarine`
(mission 8 has two, by the global `mission9`), and the first letter replaces
all of it. A used slot starts with the name it has. Return saves, or asks
first when the slot is used; Escape leaves it as it was.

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

## The character on the page

Code: `src/game/actor_view.c` (ICB `0x406420` to `0x406a10`, ED `0x405540`
to `0x405b50`). A character stands before a camera of its own, at
(offset + 170, offset, offset + 1800), turned half round x and a twelfth
round y, with a zoom of 2476. The frame's origin puts it at its height,
less 112.

One lamp lights it, with an ambient light of 128. It goes round the
character at a distance of 100, 10 degrees a frame, and up and down by 200.
Its red, green and blue grow and shrink each at a speed of its own. It
starts red.

- **A profile** has the character walking, a frame each 40 ms. Its facts
  are the texts `prf_<who>_name`, `_age`, `_height`, `_weight` and `_info`.
  Who holds a digit while choosing Cord (1 to 4) or Chi (1, 2) sees another
  outfit.
- **The controls page** has the player (Cord, or Tulio) drawn as lines, in
  green (3, 204, 0) or orange (250, 124, 0), lit like the polygons, doing
  what the chosen control does: up to five animations, one after the other (ICB
  `0x446680`, ED `0x44ab90`).

## Not done

- The boxes that open and move, and the pages that slide.
- How often the original moves the player on the controls page is not
  known. Here it is as often as the game, each 70 ms.
