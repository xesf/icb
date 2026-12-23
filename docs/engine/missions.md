# Missions

Code: `src/game/mission.c`, and the loop in `src/main.c`.

A game is a list of missions with movies between them. A mission is a
folder of `m/`, split into sessions ([sessions.md](sessions.md)).

## The game script

The item `gamescript` of the cluster `g/g` is a text with one command a
line. `gamescript_run` carries commands out until the game is to be played
(ICB `0x4328d0`, ED `0x43b5a0`).

| Command | What it does |
|---|---|
| `B name` | A bookmark: the mission menu and the game over screen go to it. |
| `C n` | The number of the disc, 1 to 3. |
| `D` | Turns the debug text on. In neither script. |
| `G name value` | Sets a global variable. |
| `L mission session` | Loads a mission and runs its first cycle, behind the movie that follows. |
| `M mission session` | Loads a mission and plays it. In neither script. |
| `P` | Plays the mission that is loaded. |
| `R` | Goes back to the start, with new globals. |
| `S movie fade` | Shows a movie, `movies/<movie>.bik` or else `gmovies/<movie>.bik`. With `fade` 1, the last picture goes to black first. |
| `T text movie frame` | The credits: a text over a movie, from this frame on. |
| `X` | The title screen. "New game" goes on from here. |
| `Z` | Unlocks the menu's extras. |

In Cold Blood has nine missions in its script. `m08` and `m09` share the
folder `m08_entering_island_base`; the global `mission9` tells them apart.
El Dorado plays `telling_the_tale`, a short scene, before and after each of
its missions.

To see the whole list, with some frames of each mission, run:

```
icbtool missions <game folder> [frames]
```

## The end of a mission

`fn_end_mission()` (ICB op 245, ED op 186, our name) marks the mission as
over (mission +484, ED +432). After that frame, the game reads the player's
variable `state` (ICB `0x455fa0`, ED `0x456ea0`):

- **0**: the mission is done. The game deletes it with everything the
  player carried, and the game script goes on.
- **1**: the player is dead. The game over screen comes up.
- **2**: the mission failed in another way, for example when the bomb on
  the train goes off. The game over screen comes up over black.

The global `missionelapsedtime` counts the frames played.

## The game over screen

In Cold Blood only: El Dorado's says "Gameover stub should be redundant for
El Dorado as you can't die."

The last picture stays, in red (ICB `0x4525a0`), and a voice says one of
the lines `player_death1` to `player_death4`, not one already heard while
there are others. The last two missions always have `player_death5`.

| Choice | What it does |
|---|---|
| Load Game | The list of saved games ([menus.md](menus.md)); Back returns here. |
| Restart Mission | The first session of the mission, with new globals. `demo`, `mission9` and `missionelapsedtime` keep their values. |
| Quit | To the title screen. The original asks first; ours does not. |

The original starts on Load Game. Ours starts on Restart Mission.

## Movies

Code: `src/movie/cinema.c`; the format is in
[bink.md](../formats/bink.md). A movie is shown in the middle of the screen
over black (ICB `0x445b90`, `0x445d20`), and no other sound is heard
meanwhile. With a fade, the last picture first loses 4 of each colour at a
time, 62 times. Escape, Space or Return end a movie.

`fn_play_movie(name, fade)` (ICB op 287, ED op 217, our name) shows a movie
before the next frame, and the script then goes on.

The title screen has the film `title` behind it, round and round.

## The credits

Code: `src/game/credits.c` (ICB `0x453d90`, `0x4540a0`). The text is an item
of `g/g`, `english.crd` in both games. It climbs one point for each frame of
the movie, between two black bars, starting at the frame the command names.
When the movie ends first, its last picture stays until the text has passed.

The first letter says what a line is:

| Letter | Line |
|---|---|
| `*` | A role, in grey on the left. The first name is beside it. |
| `!` | In the middle. |
| `+` | Left out: it is for the consoles. |
| `-` | For the PC. The next letter counts. |
| none | A name, on the right. |

The original's own pace is not certain: it depends on how fast its window's
loop runs. One point a frame is our choice. With it, El Dorado's text ends
11 seconds before its movie does.

## The timer

`fn_activate_timer(global, per_second, low)` (ICB op 357, ED op 273) shows a
global variable as minutes and seconds in the bottom right corner, in
strokes like a digital watch (ICB `0x47e420`). A script counts the variable
down. The digits are green, and red below `low`; the colon blinks once a
second. `fn_stop_timer()` (ICB op 358, ED op 274, our name) takes it away,
and so does the end of the mission.

## Starting in the middle

The game can start from any session (`icb <session>.sex`). It then finds the
mission in the game script, sets the globals of the commands before it, and
goes on from there when the mission ends. The original has no such start:
what an earlier session would have set is missing. For example, on the
train, all cars but the first set off the bomb at once.

## Not done

- The question before Quit on the game over screen.
