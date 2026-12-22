# El Dorado's map

Code: `map` in `src/game/player_ed.c`, `draw_map` in `src/game/hud.c`.
The original's `_map` is a global (ED 0x5a7dc8), closed by a new session.

Choosing the icon `map` or `spainmap` in the inventory opens the map, if
the player has nothing in reach to use it on and nobody is talking. The
player is then in state 10. Interact or inventory closes it, and so does
a conversation that the player begins or joins, or `fn_close_map` (ED op
348, our name).

The map is drawn instead of the scene:

- `remora\pc\eldorado_map.bitmap_pc`, the whole screen;
- from `remora\pc\map_locations.bitmap_pc`, a picture for each place
  reached. The global `location` says how many, 1 to 5; the fifth brings a
  sixth picture. Each picture's frame holds where it goes, and its
  palette's entry 0 is not drawn.
