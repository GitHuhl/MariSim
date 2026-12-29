# Rendering

## Lighting presets

`assets/player/graphics_quality.gd`. [Playing](../PLAYING.md#settings-f1) lists what each preset adds.
MariSim uses no hardware ray tracing. SDFGI is the engine's real-time global illumination for large
scenes.

Findings on Godot 4.6 that shaped them:

- With MSAA on, ambient occlusion and both kinds of bounced light have no visible effect at all: the
  frames are pixel-identical. Medium and High therefore use SMAA.
- Those effects grey out the sea. With Medium and High the water uses a variant of its shader that
  takes its light and reflections straight from the sky. Distant water matches Low within about 1 %.
- The water follows the camera, so it is left out of global illumination. Ships and tugs receive
  bounced light and don't cause any.

## Shadows

The sea receives shadows from ships and quays and casts none. The Sun and Moon both cast them: four
cascades over 400 m, or two over 200 m on Low.

## Views

`assets/player/ship_cameras.gd` and `ship_walker.gd`

The walker is a capsule moving in the ship's own frame against her triangles, in a private physics
space. The ship's motion is applied afterwards, so the deck carries you as she rolls. People have no
weight in the ship physics.

## Frame cost

On an integrated GPU (AMD Renoir, Low, 1920x1080, open sea, 29 December 2026, before the changes
below) a frame took 76 ms: 50 ms for the view, about 14 ms for the ocean FFT and 12 ms for everything
else, mainly the two ship-wake maps and the ship-wave grid. In real play the FFT costs about twice that,
because every slow frame recomputes all three wave layers.

Nearly all of the view is the water. Shares on software rendering, so only the proportions mean
anything (`godot4 --gpu-profile` prints them):

| Part of the view (Low) | Before | After |
| --- | --- | --- |
| Opaque pass | 521 | 140 |
| Depth pass | 88 | 29 |
| Whole frame, without the wave solvers | 762 | 335 |

What changed it:

- **Coarser sea mesh on Low.** 1 m vertex spacing near the camera instead of 0.25 m: 24 000 vertices
  instead of 329 000. The fine mesh has triangles of about a pixel, which are the slowest kind to draw.
- **No reads that are thrown away.** The water shader read each wave layer five times and discarded
  four of them at 1024². It also read layers beyond 700 m, where they had faded to about 1 %.
- **3D resolution.** 67 % per axis on Low, scaled up with FSR: 45 % of the pixels.
- **Wake mask and distant-wave map take turns.** Each is 2048², and each is now drawn every other frame.

Two loops could spiral, with a slow frame causing more work for the next. Physics catches up at most
0.1 s per frame, and the ship-wave grid is meant to take at most 2 steps. After that the simulation
runs slower than real time and stays repeatable.

To go further: lower `map_size` on the water to 512 or 256 (this also changes the sea the ship feels),
or turn off `ship_waves_enabled` on the scene.
