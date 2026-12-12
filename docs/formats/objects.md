# Game objects (`objects`)

Each session has an `objects` linked data file (`docs/formats/linked.md`).
Every item is one game object: a character, a door, a console, a trigger
area, or a helper with no body such as `scene_change`. An object's number
is its index in this file, and the engine refers to objects by that
number. The format is the same in both games. Code: `src/script/object.c`.
List a session with `icbtool objects <session>.sex`.

An object owns scripts and local variables. The engine runs the loaded
file in place, so scripts write their variables straight into the record.

## Record

All values are 32-bit little-endian. Offsets are from the record start.

| Offset | Field |
|---|---|
| 0 | Record size. |
| 4 | Offset of the variable table. |
| 8 | 0 in every record. |
| 12 | Offset of the script table, always 32. |
| 16 | Offset of the variable values. |
| 20 | Offset of the object name (the same as the item name). |
| 24 | Number of variables. |
| 28 | Number of scripts. |

The script compiler lays the rest out in this order:

1. **Script table**, 8 bytes a script: the hash of the script in the
   session's `scripts` file, then the hash of the name the script is filed
   under (`logic`, `interact`, `shot`...).
2. **Variable values**, 4 bytes each.
3. **Variable table**, 8 bytes a variable: offset of its name, then its
   type, 0 = integer, 1 = string. A string variable's value is the offset
   of a text inside the record.
4. The object name, then the byte `0xD5` (meaning unknown), then the
   variable names and the string texts.

`icbtool check` confirms this layout for all 2,431 objects of both games
(1,879 in ICB, 552 in ED), and that every script they list exists in their
session.

## Scripts and how an object runs

Every object has these three scripts first, in this order:

| Index | Name | Purpose |
|---:|---|---|
| 0 | `InitScript` | Sets the object up. Runs once, when the session starts, followed by `<object>::local_init` if there is one (`docs/engine/logic.md`). |
| 1 | `LogicContext` | Chooses the script the object should run now. |
| 2 | `InteractContext` | Chooses the script that runs when the player interacts with the object. |

The other scripts are filed under names that the context scripts, events
and other objects use: `logic` (the normal behaviour), `interact`,
`local_init`, `trigger`, and per-object reactions such as `shot`, `dead`,
`ko`, `heard_gunshot`, `lift_ascend`. ICB objects use 656 different names,
ED objects 417.

A context script is a priority list. Each step tests a condition and, if
it holds, switches to a script with the `virtual_script` token
(`docs/formats/scripts.md`). The last step is usually `1 == 1`, the
default. Kiefer's `LogicContext` in the first ICB session, disassembled:

```
push_string "dragged"
call_value fn_is_event_waiting args 1    ; an event "dragged" for me?
virtual_script 19 variant 0              ; -> dragged
push_local 1                             ; state
push_1
eq
virtual_script 8 variant 0               ; state == 1 -> dead
push_local 5                             ; ko_count
virtual_script 13 variant 0              ; -> koed
...
push_1
push_1
eq
virtual_script 3 variant 0               ; otherwise -> logic
```

`virtual_script` variant 0 calls `fn_context_chosen_logic` (ICB
`0x441890`). It changes the object's running script only if the chosen
script is not the one already running, so a running script carries on.
Variant 1, used in `InteractContext`, starts a player interaction
(ICB `0x45c210`). It always restarts the chosen script and records which
object the player is using.

Another object, or the engine, can run a script by its name:
`fn_call_socket(object, name)` hashes the name, finds it in the second
column of the script table, and runs that script at once, inside the
caller's script run (ICB `0x42d2c0`).

The engine also looks variables up by name, for example `hits` and
`cur_bullets` when a character is shot (ICB `0x425420`): it takes the
first variable in the variable table with that name.

## Open questions

- The `0xD5` byte after the object name.
- The word at offset 8, always 0 in the files. It may be written at run
  time.
