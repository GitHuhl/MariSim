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

A low sun makes flat surfaces shadow themselves in stripes, because one texel of the shadow map then
covers a long, sloping strip of deck. `shadow_normal_bias` lifts the lookup off the surface to prevent
it. At 0.8 decks and quays were striped with the Sun 5 to 30° up. At 2 a faint pattern was left on the
foredeck, and at 3 it is gone and shadows still meet what casts them. It costs no frame time.

## Views

`assets/player/ship_cameras.gd` and `ship_walker.gd`

The walker is a capsule moving in the ship's own frame against her triangles, in a private physics
space. The ship's motion is applied afterwards, so the deck carries you as she rolls. People have no
weight in the ship physics.

## Frame cost

Measured on software rendering, so only the proportions mean anything. It hasn't been measured on a
real graphics card.

| Part | Share of the frame |
| --- | --- |
| Ship-wave grid | About 46 % |
| Ocean FFT at 1024² | About 33 % |
| Wake mask, distant-wave map, volumetric fog, spray | 2 to 3 % each |

Two loops could spiral, with a slow frame causing more work for the next. Physics now catches up at
most 0.1 s per frame, and the ship-wave grid at most 2 steps. After that the simulation runs slower
than real time and stays repeatable.

To make it faster: turn off `ship_waves_enabled` on the scene, or lower `map_size` on the water to 512
or 256. The second one also changes the sea the ship feels.
