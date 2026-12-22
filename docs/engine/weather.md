# Weather

Code: `src/game/weather.c`. ICB `0x46d340`, ED `0x466d60`. The names are
ours.

A camera's file can ask for rain, snow and lightning
([cam.md](../formats/cam.md), section `+20`). In Cold Blood has 6 cameras
with rain, one of them with lightning, and 20 with snow. El Dorado has
the same code, but none of its cameras use it.

The original moves the weather as it draws it, once a cycle, after the
characters and before the [fades](fade.md). It is drawn over everything:
the scenery does not hide it.

## The particles

Up to 256 particles are in a box of 640 x 480 x 512 round the middle of
the view. One that leaves the box comes back on the other side. The box
turns with the camera's tilt, but not with its pan, and it does not move
with the camera.

Each cycle, every particle moves by the camera's wind and by a speed of
its own:

- **Rain** falls 40 to 89 a cycle. A drop is drawn as a line from where
  it is to where it was, brighter when it is near.
- **Snow** changes its speed. Each cycle has one random push of -1, 0 or
  1 to the side and in depth, and of -1 to 2 downwards. About half of
  the flakes take it. A flake moves at most 5 to a side and 9 down. In
  the far half of the box a flake is 2 x 2 pixels; in the near half it is
  one pixel.

## Lightning

In each cycle without a flash, the chance of one is 1 in 80. A flash
lasts 2 to 11 cycles. It adds the colour (160, 176, 255) to the whole
picture, with the screen overlay of the fades, and then dies away. It
does not start while the overlay is in use.

In the original, a camera change during a flash leaves the overlay on.
In the reimplementation the flash ends.

## Random numbers

The engine takes 48 random numbers each cycle for the snow, even when the
camera has no weather. Scripts take theirs from the same generator, so
the reimplementation takes them too.
