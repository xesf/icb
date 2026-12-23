# In Cold Blood / El Dorado

A new engine, in C99, for two games by Revolution Software from 2000: *In Cold
Blood* and *Gold and Glory: The Road to El Dorado*. It is written from our own
study of the original programs and needs no other library.

You need your own copy of a game. Nothing of the games is here.

## Status

- Both games start, show their movies and menus, and play with sound, saves and
  a gamepad.
- The first three of El Dorado's four missions have been played to their ends by
  a script ([what can be finished](docs/engine/walk.md)). The fourth, and In Cold
  Blood's missions, have not.
- [How much of the originals is done](docs/PROGRESS.md).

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
| Move | Arrows | Left stick or directions |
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
belong to their owners.
