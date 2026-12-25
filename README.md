# In Cold Blood / El Dorado

A new engine, in C99, for two games by Revolution Software from 2000: *In Cold
Blood* and *Gold and Glory: The Road to El Dorado*. It is written from our own
study of the original programs and needs no other library.

You need your own copy of a game: the program comes without the games' files.

| | |
|---|---|
| ![Cord and Gregor outside the mine at dusk](assets/screenshots/icb-mine.jpg) | ![Miguel and Tulio read their wanted poster](assets/screenshots/ed-spain.jpg) |
| *In Cold Blood* | *Gold and Glory: The Road to El Dorado* |

## Status

- Both games start, show their movies and menus, and play with sound, saves and
  a gamepad.
- The first three of El Dorado's four missions have been played to their ends by
  a script ([what can be finished](docs/engine/walk.md)). The fourth, and In Cold
  Blood's missions, have not.
- [How much of the originals is done](docs/PROGRESS.md).

## Screenshots

### In Cold Blood

| | |
|---|---|
| ![The title screen](assets/screenshots/icb-title.jpg) | ![Two men wait beside barrels at a barred tunnel](assets/screenshots/icb-refinery.jpg) |
| ![Cord and Chi in front of the base's round door](assets/screenshots/icb-base.jpg) | ![The cable car dock with its crates](assets/screenshots/icb-dock.jpg) |
| ![The Remora's map in scan mode](assets/screenshots/icb-remora.jpg) | ![The first page of the Android app, with both games](assets/screenshots/android.jpg) |

### El Dorado

| | |
|---|---|
| ![The title screen](assets/screenshots/ed-title.jpg) | ![Miguel crosses a river on turtles and stones](assets/screenshots/ed-turtles.jpg) |
| ![The weeping woman, a waterfall from an eye of stone](assets/screenshots/ed-waterfall.jpg) | ![The two skulls that are lifts](assets/screenshots/ed-skulls.jpg) |
| ![The inventory in the jungle, with biscuits chosen](assets/screenshots/ed-inventory.jpg) | |

### Debug views

F1 to F4 show the walls, the floors, the characters and objects, and the state
of the player ([what the colours mean](docs/engine/debug.md)).

| | |
|---|---|
| ![Walls and floors of a round cell, with the characters' names](assets/screenshots/debug-cell.jpg) | ![The outlines of the stones and turtles, and the names of the jumps](assets/screenshots/debug-turtles.jpg) |
| ![The skull's hall with its levers and doors named](assets/screenshots/debug-doors.jpg) | ![Tulio, Miguel and Bibo with their rings, near the statue's tunnel](assets/screenshots/debug-tunnel.jpg) |

## Play

Make a folder called `data` next to the program and copy the games' folders into
it. One game is enough; with both, the program asks which to play.

```
icb            (icb.exe on Windows)
data/icb       In Cold Blood: the folder that holds a, c, engine, g, gmovies and m
data/eldorado  El Dorado: the same, and movies
```

You can also name the folder: `icb <the game's folder>`. Saved games go into
`saves` in the game's folder.

| | Keys | Gamepad |
|---|---|---|
| Move | Arrows: forward, back, turn | Stick: the way to go on the screen. Directions: as the arrows |
| Run | Z | B |
| Crouch | X | LB |
| Sidestep | Left Shift | LT |
| Interact | Left Control | A |
| Draw the gun (In Cold Blood) | Left Alt | RT |
| Attack (In Cold Blood) | Space | X |
| Inventory | Return | Y |
| Remora (In Cold Blood) | Delete or Tab | RB |
| Pause, save, load | Escape | Start |

The gamepad column is how Android starts. On a computer, turn the gamepad on
under Options, Controls; you can change every key and button there.

| Platform | Notes |
|---|---|
| macOS 11 or later | Intel and Apple silicon. It is not signed: open it the first time with a right click, Open |
| Linux | X11 and ALSA; x86-64 and ARM64 |
| Windows 10 or later | 64-bit and 32-bit. Alt+Enter is full screen |
| Android 8 or later | [How to copy the games to it](platforms/android/README.md) |

## Build

CMake 3.20 and a C compiler. On Linux also `libx11-dev` and `libasound2-dev`.

```
make            build/icb and the tools
make test       the unit tests
make windows    build/win-x86_64/icb.exe, with MinGW-w64
make android    platforms/android/build/icb.apk
```

`make play-icb` and `make play-ed` run the games from `data/`. The other targets
are at the top of the [Makefile](Makefile).

## Licence

GPL-3.0-or-later, see [LICENSE](LICENSE). The names and contents of the games
belong to their owners, and so does what the screenshots show.
