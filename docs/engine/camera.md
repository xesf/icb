# Cameras

What the logic knows of cameras. Nothing is drawn yet. The logic needs to
know which camera is in use, which props its picture shows, and where
things fall on the screen. Code: `src/game/camera.c`; the original's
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
  `fn_release_manual_camera`. Its file is named by the hash of
  `<set>\pc\<camera>`.

When the camera changes, the original runs a second logic cycle at once,
before anything is drawn. A session's first frame always does this, as
there is no camera before it. `session_frame` does the same, so 100
frames are often 101 logic cycles.

`fn_set_watch(character)` (ICB 0x4304f0, ED 0x439780) has the director
follow another character; the player's own name ends that. In In Cold
Blood the player's script waits meanwhile, and the player is only in view
when on a floor of the camera.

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
  (`fn_set_camera_hold`); see below.

## Loading a camera (ICB `0x469780`)

Every camera change loads the camera's file (`../formats/cam.md`), even
when the camera is the same as before. After the load, ICB `0x4697b0`
goes through the props (objects that are not characters):

- A prop is *on camera* if its name is in the file's list of props: the
  props drawn into the camera's picture.
- A prop held by `fn_set_camera_hold` (far mode 1) wakes when on camera,
  and sleeps when not.
- Any other sleeping prop wakes when on camera.

Doors and animators with nothing to do go to sleep while not on camera
(`logic.md`). Before the first camera, every object counts as on camera
(ICB `0x469840`).

The load also starts the background's weather. The weather draws random
numbers, and scripts see the effect (`../formats/cam.md`,
`weather.md`).

## Where things fall on the screen

The projection (ICB `0x446470`, the PlayStation GTE's "world to film")
rotates a point into the camera's frame. It takes whole units, and uses
16-bit matrices and 32-bit sums that wrap, as on the PlayStation. It then
divides x and y by the depth and multiplies by the focal length. The
screen is 640 × 480, centred: a point is on it if |x| ≤ 320 and
|y| ≤ 240. Depths are negative in front of the camera, in units; the near
depth is 100 and the far depth 8000.

- `fn_is_object_on_screen(name)` (ICB `0x42de00`): is the object's point
  on the screen, and at least 100 in front? For a character this is its
  feet, for a prop its position. The test ignores the camera's view.
- `fn_are_we_on_screen()` (ICB `0x42dfb0`): the current character must
  be in the camera's view, with its feet more than 100 in front. Then a
  box 200 wide, 200 deep and 200 high, standing at its feet, must be at
  least partly on the screen and in depth (ICB `0x401000`).
- Both answer 0 when no camera file is loaded.
