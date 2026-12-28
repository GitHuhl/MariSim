# Ocean

## The rendered sea

The renderer comes from [GodotOceanWaves](../THIRD_PARTY.md). It makes waves on the GPU with an
inverse FFT of a TMA spectrum (JONSWAP with depth attenuation) in three layers, called cascades,
with tiles of 88, 57 and 16 m. Foam comes from where the surface folds.

## The physics sea

`native/src/ocean/`, wrapped by `OceanSampler` and used inside `SimWorld`.

Ships need the wave height on the CPU, repeatably, without reading back from the GPU. So the C++
code builds the same waves again:

- **Same waves.** `spectrum.cpp` ports the GPU's spectrum shader line by line, with the same random
  numbers and the same 32-bit inputs. `wave_field.cpp` evolves them like the GPU does. One trap: the
  GPU's FFT output is transposed, so texel `(px, py)` uses wave vector `(k.y, k.x)`.
- **Long waves only.** Waves of 4 m and longer are kept, which is 99.7 % of the wave energy. They
  are transformed onto a small periodic grid every physics step and sampled with Catmull-Rom
  interpolation (0.12 % RMS error).
- **Height at a point.** FFT waves also move water sideways, so the height at (x, z) is found by
  Newton iteration, with fixed-point steps where the surface nearly folds. Five iterations leave at
  most 0.014 mm.
- **Far from the origin.** Coordinates are wrapped into each tile in double precision first.

Checked: within 0.04 % RMS and 4 mm of the GPU texture, compared texel by texel in the smoke test.
Two instances give bit-identical results. The same result on another machine also needs the same
maths library, which the pinned Nix toolchain provides.

Cost: about 0.5 ms per physics step for the whole sea, shared by all ships, and 1 µs per height.

## Out to the horizon

The detailed water mesh is 512 m across and follows the camera. `horizon_mesh.gd` adds rings around
it out to 15 km, whose spacing grows with distance. They are stitched to the inner mesh without
gaps. Fog runs from 1.5 to 12 km and the camera sees 20 km.

Wave height is faded out beyond 150 m from the camera, where the mesh gets too coarse for it. The
physics doesn't do this, which is
[a known problem](../trackers/known-problems.md#distant-ships-dont-sit-in-the-water).

## Weather

`assets/sim/weather.gd` applies wind, wave height, swell and visibility to the rendered sea, the
fog, and the physics sea, which is rebuilt at the current physics time. Rebuilding an unchanged sea
leaves the ship's motion bit-identical.

The seven presets follow the Beaufort scale and were calibrated on the physics sea, taking
significant wave height as four standard deviations:

- The tiles cap wavelength at 88 m, so the wave layers alone give heights of 3 to 9 m almost
  whatever the wind. Height is therefore set mainly by a wave scale, and heavy weather is a short,
  steep sea.
- The imported renderer computes foam before scaling, so a calm sea would keep a storm's foam. The
  weather shifts each layer's whitecap threshold with the wave scale. That rule was tuned by eye.
