# Maritime Simulator — Project Context

High-performance, Linux-first maritime simulator. Goal: realistic ship/ocean/environment interaction at game-level cost.

Non-negotiable for the author: realistic wakes (Kelvin wake, bow/stern waves, turbulent wake path), and believable water/obstacle interaction. These must be done cheaply, not skipped.

## Status

| Step | State |
| --- | --- |
| 1. Repo setup | **Done.** 2Retr0 imported with history; runs on Godot 4.6.3 (nixos-26.05); GDExtension skeleton (`MariSimNative`) builds and loads; Nix flake + headless smoke test. |
| 2. CPU wave sampler | **Done.** `OceanSampler` (C++) reproduces the GPU ocean: 0.04 % RMS / 4 mm max vs. the GPU texture, checked texel by texel on every smoke run; buoys rendered on the GPU water confirm it visually. See *CPU wave sampler* below. |
| 3. Triangle-buoyancy hull | **Done.** `SimWorld` (C++): fixed-step physics that owns the clock, Kerner-style triangle hull forces, floating origin end to end. Matches closed-form hydrostatics (see *Hull physics* below); a 60 m ship floats in the scene's Hs ≈ 6 m sea 7700 km from the origin. |
| 4. Ribbon wake + slick | **Done.** Wake ribbons recorded by physics, drawn into a wake mask the water shader reads: foam that ages into lace, glassy slick (short-wave normals, whitecaps and roughness suppressed), turquoise bubbles. Mask checked numerically against the ribbon model in the smoke test. See *Wake* below. |
| Vessel packs | **Loader done** (ahead of the build order, so later steps test on real packs): drop-in folders or bare `.glb` files, `.cfg` overrides, physics hull from a `physics_hull` node (hidden from rendering) or lofted from any game model, loading estimated from the hull, `marisim-vessel list/check/init`. See [`MODDING.md`](MODDING.md). |
| 5. Ship waves (Kelvin) | **Done.** eWave solver (exact dispersion) on a 512² × 0.5 m GPU grid following the ship, driven by hull pressure patches; Kelvin half-angle and transverse wavelength 2πU²/g validated on the CPU reference, on the GPU (matches the CPU to 0.003 %), and end to end for the demo ship. See *Ship waves* below. |
| Horizon LOD | **Done.** `HorizonMesh` rings around the 512 m clipmap out to 15 km (spacing grows with distance, stitched watertight to the clipmap's 4 m edge), fog and camera far plane moved out. See *Rendered water extent* below. |
| 6–9 | Not started. |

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

### Hull physics (step 3)

`native/src/physics/` (pure C++, unit-tested by `nix flake check`) and its Godot wrapper `SimWorld`.

- **Clock.** Fixed step (default 1/120 s), `time = step_count * dt` exactly. Each step evaluates the CPU ocean at `time_offset_i + time` and the renderer is handed the same time (`water.set_wave_time`), so the GPU waves follow physics instead of accumulating frame deltas. `advance(delta)` runs whole steps from real time; render transforms are interpolated between the last two steps.
- **Rigid body.** Double precision; semi-implicit Euler on linear and angular momentum, quaternion orientation. Mass, centre of gravity and radii of gyration are given explicitly (ship loading, not the hull's volume).
- **Hydrostatics.** Every hull triangle is clipped at the waterline using the surface height at its vertices; on the submerged part depth is linear, so pressure force and moment are integrated in closed form (exact buoyancy and centre of pressure, no sub-triangle splitting).
- **Damping.** Kerner pressure drag / suction (stand-in for wave radiation damping; defaults give heave damping ratio ≈ 0.17), ITTC-57 skin friction, slamming from the growth of swept submerged volume.
- **Floating origin.** `SimWorld.set_origin` + `water.set_origin_offset`: render space is world minus origin; the water and spray shaders add a per-cascade UV offset wrapped to the tile in double, so waves stay put in world space.
- **Hulls.** `make_ship_hull` (parametric U/V sections, transom stern; 610 triangles, Cb ≈ 0.68), `make_box_hull`, `get_displaced_volume` to load to a draft. Winding is counter-clockwise from outside; flip for Godot rendering.

Verified (unit tests): buoyancy and its moment vs. voxel integration of a heeled, trimmed box (≤ 1e-5); equilibrium draft; heave period 2π√(T/g) (3.475 s, exact); roll period 2πk/√(g·GM) (9.09 vs 9.10 s); negative GM settles at the wall-sided angle of loll (25.7°, exact); damping ratio; bit-identical determinism; identical motion 100 km from the origin (1e-9 m). Cost: 0.85 ms per step for a 610-triangle ship including the ocean.

Visual / integration (`tests/hull_float.tscn`, in the smoke test): ship and buoys sit in the rendered waves 7700 km from the origin; a control run without the shader origin offset visibly fails (hull in the air, buoys off the surface).

### Wake (step 4)

- **Recording (C++, `physics/wake.*`).** Each body keeps a ribbon of stern positions (every 2 m or 0.5 s while moving; nothing while at rest) with emission time, along-track distance and intensity (speed / 6 m/s until propellers exist). Width `w0 + spread * sqrt(age)` (defaults 0.7 B and 0.3 B per √s), samples expire after 240 s. Deterministic, recorded in the physics step, so distant ships keep wakes for free. `SimWorld.get_body_wake_arrays()` returns the strip in render space.
- **Mask (`assets/wake/`).** `WakeRenderer` draws all ribbons top-down (orthographic SubViewport, 2048 px over 2 km, snapped to texels around the camera, linear HDR target, own black environment so scene fog/tonemapping can't leak in) with additive blending: R foam density (e-folding 40 s, centred), G slick (150 s, full width, floor 0.4 even when slow), B bubbles (18 s). The same mask is where step 6's turbulence channel will go.
- **Water shader.** Slick damps cascades by tile length (< 20 m fully, > 80 m untouched), cuts Jacobian whitecap foam, and lowers roughness; the custom `light()` now uses a per-fragment `surface_roughness` so the slick actually reads as glassy. Foam density is thresholded against world-anchored noise, so wake foam breaks into lace and disappears as it ages. Bubbles tint toward turquoise.
- Limits: mask resolution is 1 m/texel (lace detail comes from the shader noise, so it stays sharp); foam doesn't yet move with wave orbital motion beyond following the surface; intensity is speed-based until propulsion exists.

### Ship waves (step 5)

- **Solver (`ocean/wake_sim.*`, GPU `assets/wake/`).** eWave (Tessendorf): height h and velocity potential φ, each Fourier mode advanced exactly over dt (`ω² = g k tanh(k·depth)`), so dispersion is exact at every resolved wavelength and any dt is stable. Hull pressure enters φ in real space, a sponge border absorbs outgoing waves, weak viscosity damps the shortest waves. The grid scrolls by whole cells (waves stay fixed in world space). GPU passes: scroll+source+sponge, forward FFT (rows, transpose, rows; spectrum stays transposed), propagate, inverse FFT, normalise + write height/slope texture. All barrier-using shaders keep threads in uniform control flow.
- **Source (`hull_pressure_patch`).** Hull immersion depth `d` rasterised onto world cells (4×4 supersampled, deepest point per sample), `p = ρ g d`. Depth is measured against a plane fitted to the ambient surface over the hull, so swell passing under a ship isn't re-radiated (a unit test pins a hull in Hs ≈ 6 m seas: only 3 % of the source change is non-planar). Forward speed, heave, pitch and roll all radiate; at rest the hull settles into a static dent of its draft (hidden under the hull).
- **Rendering.** `ShipWaves` steps the GPU solver on the physics clock (60 Hz) for tracked bodies, grid centred 64 m behind the focus ship; `water.gdshader` adds height and slope. Ships never feel their own waves.
- **Validation.**
  - CPU (unit tests): exact standing-wave dispersion (4e-14), scrolling exact, bit-identical runs, dent = draft, Wigley hull at Fr 0.28: **half-angle 19.18° (Kelvin 19.47°), transverse wavelength 5.763 m (theory 5.764 m)**; a small fast source (Fr 1.17) is narrower (16.9°), the Rabaud–Moisy effect.
  - GPU vs CPU (`tests/wake_waves_gpu.gd`, smoke): 0.003 % RMS after 875 steps; GPU wake 19.59°, 5.746 m.
  - End to end (`tests/ship_waves.tscn`, smoke): the demo coaster under thrust in calm water, at 4.78 m/s: **20.17°, 14.60 m (theory 14.61 m)**.
  - The cusp-line angle is measured as the slope of a line through the outermost strong amplitude ridge (independent of where along the hull the V starts); the wavelength as the dominant centreline component.
- **Lessons recorded:** the measured "Kelvin angle" is the cusp envelope only at low Froude number (bright cusps close in at high Fr); a Gaussian source barely makes waves at low Fr (real hulls have sharp ends); ships in a seaway make legitimately unsteady wakes, so theory is checked in calm water; the wave solver must see the hull move every wave step (fast-forward by interleaving physics and wave steps).
- **Open:**
  - Amplitude: the pressure-patch model puts the full draft at the surface, so short diverging waves are probably too high. `ShipWaves.amplitude` scales it; a depth-attenuated source (e^(-k·T) style) would be more faithful. Tune against footage.
  - Nested fine grid near the hull (plan: 0.2 m) not yet; one 0.5 m grid of 256 m.
  - Other ships feeling these waves needs GPU readback, which would make physics depend on the GPU (non-deterministic across hardware). For multiplayer, run a coarse CPU copy (`WakeSim`) for interaction instead. Not done yet.
  - Under a centreline thrust the demo ship slowly turns (~0.4° per 25 s): a small physics asymmetry to look at (lofted/kept hull symmetry, integration).

### Rendered water extent (correction)

The water mesh (`clipmap_high.obj`) is 512 m across (±256 m around the camera), not ~7.7 km as first noted (the ×15 transform belongs to the spray emitter). Vertex spacing is 0.25 m out to ~64 m, 1 m beyond. The ocean is endless (the mesh follows the camera, waves are defined everywhere).

**Horizon LOD (done).** `assets/water/horizon_mesh.gd` builds square rings from the clipmap edge (±256 m, 4 m spacing, so vertices coincide) out to `water.horizon_extent` (15 km); ring spacing grows as distance / 24 (constant angular detail, 50 rings, 20 k vertices). Rings with different vertex counts are stitched by walking both perimeters, so the mesh is watertight (checked: the only open edges are the inner 512 and the outer rim) with consistent winding. It uses the water material, so far water gets the same shading (displacement has faded with distance by then). `main.tscn`: fog depth 1.5–12 km, camera far 20 km.

Known gaps, by the step that should take them:
- Added mass is not modelled (heave/roll periods are the dry-mass ones; real ships are 10–30 % slower). Add with step 9 (MMG uses it too).
- Water is treated as at rest: wave orbital velocities don't enter the drag terms yet (needs ∂D/∂t from the ocean; one more FFT layer).
- Kerner pressure drag also resists surge/sway/yaw; when MMG lands (step 9) restrict it to the vertical modes or retune, to avoid double-counting manoeuvring resistance.
- The renderer's GPU push constant time is float32: after ~a day of sim time, short waves jitter. Wrap or rebase wave time before long sessions.

## Changes to upstream

Changes made to the imported GodotOceanWaves code (anything not listed is unmodified upstream):

- `assets/water/wave_generator.gd`: `spectrum_modulate` gets its own uniform set built against its own shader. Upstream reused the set built for `spectrum_compute` (image `writeonly`) in a shader where it is `readonly`; Godot 4.4+ validates this and refused every dispatch.
- `assets/water/clipmap_{high,low}.obj.import`: `generate_lods=false`, `generate_shadow_mesh=false`. Godot 4.4+ added automatic mesh LOD to the OBJ importer (on by default), which would decimate the flat clipmap grid at distance and flatten displaced waves toward the horizon.
- `assets/shaders/compute/fft_compute.glsl`: threads past `map_size` no longer `return` before the `barrier()` calls (undefined behaviour). With map sizes below 1024 (128/256/512 in the UI) the FFT produced all zeros on Mesa lavapipe; other drivers may be affected too.
- `assets/water/wave_generator.gd`: displacement texture gets `TEXTURE_USAGE_CAN_COPY_FROM_BIT` so it can be read back (GPU-vs-CPU test, later the local wake sim).
- Physics clock and floating origin: `wave_cascade_parameters.gd` gains `time_offset`; `water.gd` gains `set_wave_time()` (cascade time = `time_offset` + physics time) and `set_origin_offset()` (per-cascade `map_offsets` uniform); `wave_generator.gd`'s `update()` takes `advance_time`; `water.gdshader` and `sea_spray_particle.gdshader` add `map_offsets[i]` to their texture coordinates. Without these calls everything behaves as upstream.
- Wake (step 4): `water.gdshader` gains a `wake` uniform group (mask, rect, lace noise, bubble colour, slick strength/roughness), composes wake foam/slick/bubbles, damps short cascades under the slick, and its `light()` uses the new `surface_roughness` varying instead of the material-wide `roughness`. With no mask set it renders exactly as before.
- Ship waves (step 5): `water.gdshader` gains a `ship_waves` uniform group (height/slope texture and its render-space rect); it adds the height to vertices and the slope to the normal gradient. Without a texture it renders as before.
- Horizon (`water.gd`): adds a `Horizon` child mesh (`horizon_mesh.gd`) around the clipmap, rebuilt with `mesh_quality`; `horizon_extent` export. `main.tscn`: depth fog from 1.5 to 12 km, camera far plane 20 km.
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
