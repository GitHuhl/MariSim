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

Low and Medium compute the wave maps at 512², High at 1024². The sea is the same at every size and so
is the ship's motion (see [the ocean](ocean.md)). A smaller map leaves out the finest ripples and flecks
of foam. 256² was tried too: up close the water looks smooth and the foam blurred.

On a Radeon integrated graphics chip (RADV RENOIR), one layer at 1024² takes 9.1 ms, and three are
updated per frame below 50 frames per second. 512² has a quarter of the texels; it hasn't been timed
there yet.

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

- **Coarser sea mesh on Low.** 1 m vertex spacing near the camera instead of 0.25 m: 86 000 vertices
  out to the horizon instead of 394 000. (The table was measured with an earlier, slightly lighter one.) The fine mesh has triangles of about a pixel, which are the slowest kind to draw.
- **No reads that are thrown away.** The water shader read each wave layer five times and discarded
  four of them at 1024². It also read layers beyond 700 m, where they had faded to about 1 %.
- **3D resolution.** 67 % per axis on Low, scaled up with FSR: 45 % of the pixels.
- **Wake mask and distant-wave map take turns.** Each is 2048², and each is now drawn every other frame.

Two loops could spiral, with a slow frame causing more work for the next. Physics catches up at most
0.1 s per frame, and fast-forward may use half of the time at most; after that the simulation runs slower than real time and stays repeatable. The
followed ship's own waves take one step per frame, as long as the frame was (at most 0.1 s). They
used to take one per 1/60 s, up to six a frame, which hit harbours hardest: near a coast a step does
its Fourier transforms for four water depths, and costs about 2.3 times as much as at sea. Low also
runs them on 256 x 256 cells of 1 m instead of 512 x 512 of 0.5 m. With both, the wake still has the
angle and wavelength of theory (`ship_waves_low` in the [tests](../BUILDING.md)).

**Medium** is meant to be a step, not a jump. It used to turn on everything but global illumination,
and took about three times as long as Low to draw. Measured one setting at a time on software
rendering, the fine sea mesh was about half of the difference, full resolution about a fifth and
screen-space bounced light a little less. All three now belong to High, and Medium takes about 1.5
times as long as Low.

To go further: turn off `ship_waves_enabled` on the scene, or lower `map_size` on the water to 256.
Neither changes the sea the ship feels.
