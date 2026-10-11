# Maritime Simulator — Project Context

High-performance, Linux-first maritime simulator. Goal: realistic ship/ocean/environment interaction at game-level cost.

Non-negotiable for the author: realistic wakes (Kelvin wake, bow/stern waves, turbulent wake path), and believable water/obstacle interaction. These must be done cheaply, not skipped.

## Status

| Step | State |
| --- | --- |
| 1. Repo setup | **Done.** 2Retr0 imported with history; runs on Godot 4.6.3 (nixos-26.05); GDExtension skeleton (`MariSimNative`) builds and loads; Nix flake + headless smoke test. |
| 2. CPU wave sampler | **Done.** `OceanSampler` (C++) reproduces the GPU ocean: 0.04 % RMS / 4 mm max vs. the GPU texture, checked texel by texel on every smoke run; buoys rendered on the GPU water confirm it visually. See *CPU wave sampler* below. |
| 3–9 | Not started. |

### Decisions taken

- **Builds: Nix only.** The flake (`flake.nix`) is the single source of the toolchain. Pinned to the stable channel `nixos-26.05`. Inputs use `git+https://` URLs.
- **Engine: Godot 4.6.3** (what `nixos-26.05` ships). godot-cpp `10.0.0-stable` with `api_version` derived from the Godot version in the flake, so they move together on a channel bump.
- **Godot binary: nixpkgs `godot_4`** (single precision) for now.

- **Large worlds: floating origin.** Stock single-precision Godot; the scene is rebased around the player. Physics (C++) keeps absolute world state in `double` and never sees rebased coordinates. Rejected: a double-precision Godot build (from-source rebuild on every channel bump, no binary cache).

### CPU wave sampler (step 2)

`native/src/ocean/` (pure C++, unit-tested by `nix flake check`) and its Godot wrapper `OceanSampler`.

- **Same waves as the render.** `spectrum.cpp` is a line-by-line port of `spectrum_compute.glsl` (same integer hash RNG, Box–Muller, TMA/JONSWAP, Hasselmann spread) fed the same 32-bit push-constant values, and `wave_field.cpp` evolves and packs bins exactly like `spectrum_modulate.glsl`. Conventions that had to be matched: the GPU FFT output is transposed (no second transpose), so texel `(px, py)` uses wave vector `(k_vec.y, k_vec.x)`; the shader samples bilinearly with texel centres at `(i + 0.5) / N`.
- **Long waves only.** Per cascade, bins with wavelength ≥ `min_wavelength` (default 4 m, 99.7 % of the wave variance for `main.tscn`) are inverse-FFT'd onto a small periodic grid (2× oversampled) every physics step and sampled with Catmull-Rom (0.12 % RMS interpolation error). Cost for the `main.tscn` ocean: ~0.5 ms per step for the whole ocean (all ships share it), ~1 µs per height query.
- **Height at (x, z).** FFT waves displace horizontally; `height()` solves `rest + D_xz(rest) = (x, z)` by Newton with the analytic gradient of the interpolant, falling back to fixed-point steps where the surface nearly folds. 5 iterations: median residual 1e-13 m, worst 1.4e-5 m.
- **Floating origin ready.** Inputs are absolute world `double`s; coordinates are wrapped per tile in double before use (exact periodicity verified 88 km out).
- **Deterministic.** Fixed iteration counts and evaluation order, no `-ffast-math`, double precision throughout; two instances give bit-identical results. Cross-machine bit-exactness additionally needs the same libm, which the Nix-pinned glibc gives on Linux.

Follow-ups (for step 3, when physics owns the clock):
- Drive cascade wave times from the physics clock (`time_offset_i + t_physics`) and feed the same times to the GPU, instead of the GPU's frame-delta accumulation in `water.gd`.
- Floating-origin rebase must offset the water shader's `UV = VERTEX.xz` (per cascade, wrapped mod tile length on the CPU in double) so waves don't jump on rebase.
- Physics should ignore cascades whose `displacement_scale` is 0 (it does) and the shader's 150 m visual displacement fade (it does: rendering only).

## Changes to upstream

Changes made to the imported GodotOceanWaves code (anything not listed is unmodified upstream):

- `assets/water/wave_generator.gd`: `spectrum_modulate` gets its own uniform set built against its own shader. Upstream reused the set built for `spectrum_compute` (image `writeonly`) in a shader where it is `readonly`; Godot 4.4+ validates this and refused every dispatch.
- `assets/water/clipmap_{high,low}.obj.import`: `generate_lods=false`, `generate_shadow_mesh=false`. Godot 4.4+ added automatic mesh LOD to the OBJ importer (on by default), which would decimate the flat clipmap grid at distance and flatten displaced waves toward the horizon.
- `assets/shaders/compute/fft_compute.glsl`: threads past `map_size` no longer `return` before the `barrier()` calls (undefined behaviour). With map sizes below 1024 (128/256/512 in the UI) the FFT produced all zeros on Mesa lavapipe; other drivers may be affected too.
- `assets/water/wave_generator.gd`: displacement texture gets `TEXTURE_USAGE_CAN_COPY_FROM_BIT` so it can be read back (GPU-vs-CPU test, later the local wake sim).
- `project.godot`: renamed to MariSim, feature tag 4.6; other `.import` / `.uid` changes are Godot's own 4.3 → 4.6 migration.
- `README.md` moved to `docs/upstream/GodotOceanWaves-README.md`.

---

## Stack

* Engine: Godot 4 (Vulkan, native Linux). Use a double-precision build or floating origin for large worlds; decide early.
* Base: fork/import of [2Retr0/GodotOceanWaves](https://github.com/2Retr0/GodotOceanWaves) (MIT — keep license + attribution). Repo is private, so it is an import, not a GitHub fork; keep 2Retr0 as an `upstream` remote.
* Performance-critical code: C++ via GDExtension (physics, CPU wave sampler). GPU sims via RenderingDevice compute shaders (same pipeline style as the FFT).
* Physics: custom, fixed step 60–120 Hz, decoupled from render. Do not rely on Godot damping for hydrodynamics. Physics owns the clock; rendering approximates it.

## Ocean: "the ocean you see" vs "the ocean you feel"

* Rendering: 2Retr0 GPU FFT, TMA spectrum (JONSWAP × depth attenuation; inputs: wind speed, fetch, depth), multiple cascades, Jacobian foam, GPU particle spray.
  * Missing upstream: horizon LOD. Add a clipmap (~8 km; ManickYoj's fork did this — reference only, its buoyancy is not used).
  * Upstream has an update-rate / cascade load-balancing feature: rendered waves may lag true time. Physics time is authoritative.
* Physics sampler (CPU, deterministic): port spectrum + seeded Gaussian initial state to C++ with the SAME seed/RNG; run a small CPU FFT (~64×64) of the largest cascade only, or sum the top-N energetic components. Long waves drive ships; chop doesn't matter.
  * FFT oceans displace horizontally: invert with a few fixed-point iterations to get height at (x,z).
  * Avoid GPU readback for ocean physics (2Retr0 found CPU↔GPU texture transfer too costly). Small async patch readbacks (~64×64) for the local wake sim are OK.

## Ship physics (two models stacked)

1. Seakeeping (heave/pitch/roll): per-triangle buoyancy on a low-poly physics hull (200–1000 tris): clip at waterline, integrate hydrostatic pressure, add viscous drag, pressure drag, slamming (Kerner-style boat physics).
2. Manoeuvring (surge/sway/yaw): MMG model (hull + propeller + rudder terms; KVLCC2-type published coefficients as reference).

Plus: added mass, shallow-water effects (squat, resistance, sluggish turning), bank and ship–ship interaction (empirical), grounding vs bathymetry, rock collision, damage/flooding feeding buoyancy.

## Wake & obstacle system (split into 4 phenomena)

1. Waves (Kelvin wake, bow/stern waves): dispersive height-field sim — iWave / eWave (Tessendorf) — on a scrolling GPU grid around the player (nested: ~0.2 m near hull, ~1 m out to ~500 m). Source term = pressure / dV/dt splatted from the hull's submerged triangles (already computed for buoyancy). Wake is emergent, not authored.
   * Validate: Kelvin half-angle ≈ 19.47°, transverse wavelength ≈ 2πU²/g.
   * A ship must not feel its own sim waves (wave resistance already in MMG → double-count/instability). Other ships, and crossing its own old wake, do.
2. Turbulent wake (white/turquoise path, propwash): advected scalar, not waves.
   * Near: second grid channel; inject at props (RPM/thrust) and waterline; advect, diffuse, exponential decay; propwash boils.
   * Far: ribbon of past positions (age, speed, RPM), decal width ∝ √age, fades over minutes.
   * Realism cues: suppress short-wave normal detail inside the wake (glassy slick); foam aging (white → lace → gone); turquoise subsurface from bubbles.
3. Bow spray / breaking: spawn particles along hull waterline segments (from buoyancy clipping) where hull-relative speed or sim steepness exceeds a threshold; bursts on slamming impulses.
4. Obstacles: coastline/rock SDF + bathymetry depth map.
   * In grid: boundary cells with per-material sponge absorption (rubble absorbs, quay reflects); depth-dependent wave speed; break/foam where depth < ~0.8 × wave height.
   * Beyond grid: convert outgoing energy to wave particles (Yuksel et al.) that travel far and bounce off the coastline SDF.
   * Option to research: Jeschke & Wojtan, "Water Wave Packets" (SIGGRAPH 2017).

Known limit: linear waves + faked breaking; truly steep breaking over rocks isn't simulated.

## LOD budget

* Player ship: nested grids + turbulence channel + ribbon + spray.
* Nearby AI ships: splat into the same grids + own ribbon.
* Distant ships: ribbon + wave particles only.

## World & environment

GEBCO bathymetry, OpenStreetMap coastlines/harbors, NOAA S-57 ENC charts (buoys, lights, channels). Wind ↔ sea state consistency, tides/currents, fog/rain/night. Instruments: radar (sea/rain clutter), AIS, ECDIS-style charts; NMEA 0183/2000 output over a socket so OpenCPN can connect.

## Build order

1. Repo setup: import 2Retr0, verify on current Godot 4, GDExtension skeleton.
2. CPU wave sampler matching the GPU spectrum (verify visually against render).
3. One triangle-buoyancy hull floating correctly.
4. Ribbon wake + slick normal suppression (quick visual win).
5. GPU iWave grid with hull-pressure splats; validate Kelvin angle/wavelength.
6. Turbulence channel + waterline spray.
7. Obstacle masks + sponge coefficients.
8. Wave particles for far field / coastline bounces.
9. MMG manoeuvring, then the vertical slice: one ship, one real harbor, leave port and return to berth with tugs and mooring lines.

Keep physics deterministic from day one (possible future multiplayer).

## Licensing notes

* 2Retr0/GodotOceanWaves: MIT — preserve LICENSE and attribution.
* imgui-godot ships in `addons/imgui-godot/` without its LICENSE file; add it (MIT, Patrick Dawson) before any redistribution.
* Check licenses of any third-party models (e.g. the Sketchfab ferry in ManickYoj's fork) before redistributing.
