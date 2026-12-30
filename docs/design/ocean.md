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
- **Direction.** Waves run the way the wind blows. The transform sums exp(+i k·x), so each wave turns
  with exp(−iωt), in `spectrum_modulate.glsl` and `wave_field.cpp` alike.
- **Below the surface.** Hulls also need the waves' pressure and vertical motion at depth, which fade
  as linear wave theory says: short waves first, and no vertical motion at the 20 m seabed. Each layer
  is transformed again at 2, 5 and 12 m and at the seabed, on ever smaller grids, and interpolated
  between. Within about 5 % of exact, relative to the size at the surface.
- **Height at a point.** FFT waves also move water sideways, so the height at (x, z) is found by
  Newton iteration, with fixed-point steps where the surface nearly folds. Five iterations leave at
  most 0.014 mm.
- **Near the shore.** Waves are scaled by a smooth ramp from full height at 6 m of water to nothing on
  land, in the physics sea (`ShoreFade`) and in the water shader alike.
- **Any resolution.** The pattern depends on the wave, not on the map size, so `map_size` is purely a
  graphics setting. Every size shows the waves of the 1024 map.
- **Far from the origin.** Coordinates are wrapped into each tile in double precision first.

Checked: within 0.04 % RMS and 4 mm of the GPU texture, compared texel by texel in the smoke test.
`tests/surface_sync.tscn` also draws the water's height and compares it with the physics sea: 0.10 m
RMS apart at 100 m from the camera, 0.21 m at 300 m and 0.51 m at 700 m in a gale, which is under
about a pixel at 1080p each time.
Two instances give bit-identical results. The same result on another machine also needs the same
maths library, which the pinned Nix toolchain provides.

Cost: about 0.5 ms per physics step for the whole sea, shared by all ships, and 1 µs per height.

## In step with the ships

Each frame, every wave layer that moves the surface is computed for the frame's render time
(`water.set_wave_time(sim.get_render_time())`), so water and ships always show the same moment. Layers
that only add ripples keep to `updates_per_second` (50) to save graphics time. Foam and the whitecap
spray age by the time the waves moved, so they pause and speed up with them.

## Out to the horizon

The detailed water mesh follows the camera: 512 m across, or 128 m with the low mesh quality.
`horizon_mesh.gd` adds rings around it out to 15 km, whose spacing grows with distance. They are
stitched to the inner mesh without gaps. Fog runs from 1.5 to 12 km and the camera sees 20 km.

Waves keep their full height out to 800 m from the camera, the furthest the orbit view zooms out, and
are gone at 1200 m. Up to there the rings are finer (spacing 1/64 of the distance, or 1/48 with
the low mesh, then 1/24). They still round crests off a little: at 700 m about 12 % of the height is
lost, or 19 % with the low mesh.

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
