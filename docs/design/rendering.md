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

## Wave map size

Low computes the wave maps at 512², Medium and High at 1024². The sea is the same at every size and so
is the ship's motion (see [the ocean](ocean.md)). A smaller map leaves out the finest ripples and flecks
of foam. 256² was tried too: up close the water looks smooth and the foam blurred.

On a Radeon integrated graphics chip (RADV RENOIR), one layer at 1024² takes 9.1 ms, and three are
updated per frame below 50 frames per second. 512² has a quarter of the texels; it hasn't been timed
there yet.

## Shadows

The sea receives shadows from ships and quays and casts none. The Sun and Moon both cast them: four
cascades over 400 m, or two over 200 m on Low.

## Views

`assets/player/ship_cameras.gd` and `ship_walker.gd`

The walker is a capsule moving in the ship's own frame against her triangles, in a private physics
space. The ship's motion is applied afterwards, so the deck carries you as she rolls. People have no
weight in the ship physics.

## Frame cost

Measured on software rendering, so only the proportions mean anything. It hasn't been measured on a
real graphics card.

These shares were measured before the wave layers were updated every frame, which costs more.

| Part | Share of the frame |
| --- | --- |
| Ship-wave grid | About 46 % |
| Ocean FFT at 1024² | About 33 % |
| Wake mask, distant-wave map, volumetric fog, spray | 2 to 3 % each |

Two loops could spiral, with a slow frame causing more work for the next. Physics now catches up at
most 0.1 s per frame, and the ship-wave grid at most 2 steps. After that the simulation runs slower
than real time and stays repeatable.

To make it faster: turn off `ship_waves_enabled` on the scene, or lower `map_size` on the water.
Neither changes the sea the ship feels.
