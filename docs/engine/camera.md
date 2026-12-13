# Cameras

What the logic knows of cameras. Nothing is drawn yet; the logic only needs
to know which camera is in use. Code: `src/game/camera.c`; the original's
are at ICB `0x40da90`..`0x40ead0` and are the same in El Dorado
(`0x40cb70`..), less the walkareas.

## The camera table

Each floor of `pxwgfloors` names the camera that shows it (`world.md`).
At session start (ICB `0x40db80`, `Build_camera_table`) floors with the
same camera path get the same camera number. Scripts can add floors to a
camera's view with `fn_floor_and_floor_camera_linked`, which links both
ways, at most 12 per camera.

A floor is *in the view* of a camera if the camera is its own or the floor
is linked to it.

## The director (ICB `0x40ded0`)

Once per frame, after the logic cycle, the director picks the camera in
use from where the player stands:

- Normally the camera of the player's floor. It keeps the camera while
  the player stays within 30 units of the floor that chose it, at the same
  height, so the view does not flicker at the edge of two floors.
- In In Cold Blood, a *walkarea* (the `walkarea` file) overrides this:
  while the player stands inside its polygon, on its floor, its own camera
  is shown. The player must move 30 units before the director looks again,
  after entering or leaving one.
- `fn_switch_to_manual_camera` fixes the camera until
  `fn_release_manual_camera`.

When the camera changes, the original runs a second logic cycle at once,
before anything is drawn. A session's first frame always does this, as
there is no camera before it. `session_frame` does the same, so 100
frames are often 101 logic cycles.

## What the logic does with it

- After each character's logic (ICB `0x46aef0`) the engine checks whether
  it is on a floor in the player's view: the camera in use, or linked to the
  player's floor's camera. When it comes into view it gets an `on_floor`
  event from the player. Not in a session's first cycle, nor for the
  player.
- Characters held out of view sleep (logic modes 2 to 4, `logic.md`) and
  wake when they come into view.
- `fn_is_object_on_our_floor`, `fn_hold_if_off_screen` and others ask
  about views.
- Props can be held to sleep while their camera is not in use
  (`fn_set_camera_hold`). Which props a camera shows comes from the camera
  files, not loaded yet, so every prop counts as in view.
