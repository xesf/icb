# Playing by a list of steps

Code: `src/tools/walk.c`. It plays a mission with the player's controls only,
to see whether the mission can be finished:

```
icbtool walk <game folder> <mission> <steps>
make walk
```

The mission is a bookmark of the [game script](missions.md), such as
`m01_spain`. The files of steps are in `walks/`. The program stops at the first
step that fails and returns 1. It draws nothing and does not wait, so an hour
of play takes about a second.

| Step | What it does |
|---|---|
| `use <object>` | Goes to it, faces it and presses interact |
| `give <icon> <object>` | The same with an icon of the inventory |
| `choose <icon>` | Chooses it from the menu that is open, or opens next |
| `swap` | El Dorado: plays the other friend |
| `goto <x> <z>`, `near <object> [distance]` | Goes there, by stairs and ladders if it must |
| `cross <x> <z>` | El Dorado: the same over the stepping stones |
| `aim <object>`, `face <pan>` | Only faces it |
| `free [frames]` | Waits until the player can be moved again |
| `wait <frames>`, `until <what> [frames]` | Waits, or fails |
| `expect <what>` | Fails when it does not hold |
| `hold <keys> <frames>`, `tap <keys>` | Holds controls, such as `crouch+up` |
| `sneak on`, `sneak off` | Crouches all the time |
| `only <what>` | From here the player moves only while this holds; alone, always |
| `try <frames> <step>` | A step that may fail, in at most so many frames |
| `if <what> <step>` | A step to do only when that holds |
| `dice` | Plays El Dorado's dice game to its end |
| `mission` | Goes on to the next mission |
| `where`, `around`, `stairs`, `floors`, `map`, `tell <object>`, `trace [object]`, `debug <views>`, `picture <file>`, `loud`, `quiet` | To find out what to do |

*What* can be `object.variable=value`, `global.name=value`, `has=<icon>`,
`player=<object>`, `session=<file>`, `camera=<file>`, `free`, `menu`, `asked` (a script waits for a key) or `over`.
A `!` before it turns it round, and `&` between two asks for both.

A step may take 6000 frames, which is 7 minutes of play.

It finds its way on a grid of the floors at the player's height, 8 units a
cell, with what is within 21 of a wall shut. When there is no such way, it
also tries gaps that are just wide enough (a person needs 40) and goes through
their middle. The engine's own
[route builder](route.md) looks only at the walls between two near points.

## What can be finished

| Mission | |
|---|---|
| El Dorado, `m01_spain` | to its end, about 43 minutes of play |
| El Dorado, `m02_ship` | to its end, about 17 minutes |
| El Dorado, `m03_jungle` | to its end, about 27 minutes |
