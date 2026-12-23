# Debug views

`src/game/debug.c` draws what the engine knows of a scene over the picture. The
views are ours; the originals' own debugging pages are not reimplemented.

| Key | Number | View |
|---|---|---|
| F1 | 1 | Walls at the player's height: red; orange those of props, as the props stand now (`barriers.md` in `docs/formats`); purple those for the player only and those that push it aside. Blue: the foot of stairs and ladders |
| F2 | 2 | Floors: the rectangle and the name of each at that height |
| F3 | 4 | Characters and things to use near the player. A character has a ring of its radius (20), a line the way it faces, and the route it walks. The player and its target are yellow |
| F4 | 8 | The session, the camera, and the player's position, pan, floor, state, target and number of walls near |

The keys work in the game unless the options give them to a control. In
`icbtool walk`, `debug <numbers added>` sets the views for `picture`:

```
debug 15
picture scene.png
```

Lines are drawn over everything, also what is behind a wall. Other keys to look
around: P freezes the game, N then runs one cycle, [ and ] show the session's
other cameras, M goes back to the game's camera.
