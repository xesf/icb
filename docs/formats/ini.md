# The settings file (icb.ini, eldorado.ini)

Code: `src/game/options.c`.

The original keeps the player's settings in `engine\icb.ini` or
`engine\eldorado.ini`. It reads the file at the start (ICB `0x454b80`, ED
`0x455c30`) and writes all of it again (ICB `0x4551e0`, ED `0x4561a0`). It
is an ordinary Windows `.ini`, read with `GetPrivateProfileInt`.

| Section | Keys | |
|---|---|---|
| `[Option Settings]` | `MusicVolume`, `SpeechVolume`, `SfxVolume` | 0 to 128 |
| `[Video Settings]` | `Subtitles`, `Semitransparency` | 0 or 1 |
| `[Controller Settings]` | `Device` | 0 keyboard, 1 joystick |
| | `Method` | 1: the stick points where to go on the screen; else as the player faces |
| `[Keyboard Mappings]` | `Up`, `Down`, `Left`, `Right`, `Sidestep`, `Run`, `Crouch`, `Interact`, `Arm`, `Attack`, `Inventory`, `Remora`, `Pause` | DirectInput scan codes. El Dorado has no `Arm`, `Attack` or `Remora` |
| `[Joystick Mappings]` | the same | 255 is none. The four ways are half axes: 0 right, 1 left, 2 down, 3 up. The rest are buttons |
| `[Extras]` | the hash of `Game Completed` | 1 opens the extras; ICB writes it only when it is set |
| `[Movie Library]` | the hash of a movie's name | 1: it was shown |

A hash is `hash_string` of the text, written in hexadecimal.

A key of the keyboard that the game has no name for is left as it was.

## What we do differently

- The game's own file is read but never written. Ours goes next to the
  saved games, in `<game>/saves/icb.ini` or `eldorado.ini`, and is read
  after the other. It has the same format.
- The original resets a volume that is missing to 0. We keep what the games
  were installed with: 100, 128 and 120.
- A control that lost its key is 0 in the file. The original does not read
  that back, so the control has its default again at the next start; ours
  stays without a key.
