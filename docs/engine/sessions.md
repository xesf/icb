# Changing sessions

Code: `game_change_session` in `src/game/start.c`, and the operations in
`src/game/opcodes.c`.

A mission is split into sessions (one `.sex` file each). The player goes
from one session to another through a door or a lift. The mission
object (ICB 0x921a8c) carries what passes between them:

| Offset | Meaning |
|---|---|
| +64 | The session to change to, in lower case. |
| +96 | The door to arrive by, a nico name in the new session. |
| +128 | The player's `hits` variable. |
| +77952 | A change is pending. |
| +77953 | The player is arriving by the door. |

## The steps

1. **The script asks.** `fn_change_session(session, door)` (ICB op 127,
   0x430760) stores the session, the door and the player's `hits`.
   Then it pauses the script.
2. **The next frame changes.** At the start of the next frame (ICB
   0x4433b0), the engine closes the session and opens the new one in
   the same mission folder: `<hash of name>.sex`. Next, it restores
   the variables and positions saved when the new session was last
   visited (0x443bc0, 0x443dd0: not reversed). It runs the init
   scripts, and then clears the arrival (0x442fe0).
3. **The init scripts read the arrival.**
   - `fn_changed_sessions()` (op 128, 0x430850) returns 1 while
     arriving. It puts the current object at the door's nico, facing
     the nico's way, and restores `hits`. `chi` is put 75 further on.
   - `fn_arrived_by(door)` (op 234, our name) returns 1 while arriving
     through that door. Doors and lifts use it to start open.

To try an arrival without playing up to a door, run:

```
icbtool run <session> <frames> -a <door>
```
