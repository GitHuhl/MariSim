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
| 6. Turbulence channel + spray | **Done.** Near-field turbulent wake (foam, bubbles, induced currents) advected on the ship-wave grid from waterline/footprint/propwash sources; waterline spray from the buoyancy clipping (bow, slamming, waves running up the hull), deterministic and closed-form ballistic. GPU matches the CPU reference to 0.0004 %. See *Turbulence and spray* below. |
| 7. Obstacles | **Done.** `WakeObstacles` raster (depth, exact signed distance to shore, material) in the ship-wave grid: solids reflect, shore materials absorb (sponge band), local depth sets the dispersion (blend of solutions at 4 depths), waves break into foam in shallows and on absorbing shores; water shader flattens swell in the shallows and draws surf. GPU matches CPU to 0.0013 %. See *Obstacles* below. |
| 8. Wave particles (far field) | **Done.** Every ship emits its Kelvin cusp waves as wave particles in the physics world (deterministic): group-speed packets on Kelvin's 19.47° line, spreading and subdividing, reflecting off the obstacle field with the material's reflection; splatted on the GPU into a far-field height/slope map the water shader adds outside the focus ship's grid. Calibrated against the eWave grid. See *Wave particles* below. |
| 9. MMG + vertical slice | **Done (fictional harbour).** MMG (Yasukawa & Yoshimura 2015, KVLCC2 coefficients by default) with propeller, rudder, added mass and a crossflow model for large drift, coupled to the triangle-buoyancy hull; mooring lines, tugs, quay/fender and seabed contact. Vertical slice: `scenes/harbour_slice.tscn` — the demo coaster lets go, is pulled off by two tugs, goes to sea through the breakwaters, turns, comes back and is pushed alongside and made fast, by an autopilot pilot or by hand. Harbours are GeoJSON (OSM-compatible, [`HARBOURS.md`](HARBOURS.md)); a real port awaits network access to OSM (see below). See *Manoeuvring and harbour work*. |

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

### Turbulence and spray (step 6)

- **Turbulence channel (`ocean/turbulence.*`, GPU `wake_turbulence.glsl`).** Four channels on the ship-wave grid (same origin, scrolls with it): white foam (e-folding 10 s), bubbles (30 s), induced current x/z (8 s). One pass per wave step: scroll, semi-Lagrangian advection by the current, explicit eddy diffusion (0.05 m²/s), sources, decay. Optional advection by the ship waves' surface velocity ∇φ is **off by default**: the pressure-patch source puts the whole draft at the surface, and its near field drives steady outward surface currents that blew the foam path into a 50 m fan (seen in the render, confirmed by switching it off). Revisit with a depth-attenuated source.
- **Sources (`physics/turbulence_source.*`).** Rasterised per wave step from the body's last physics step: foam where waterline segments push into the water (bow, ∝ v_n²), pull away (stern separation) or shear (sides, weak); water under the hull footprint relaxes toward 0.25 × hull velocity (frictional wake); an actuator-disc propwash jet (`sqrt(va² + 2T/(ρA)) − va`) aft of the thrust point, foam linear in jet speed, weaker for a deep propeller. The external force stands in for the propeller until MMG (step 9); diameter defaults to 0.35 × hull depth.
- **Spray (`physics/spray.*`).** Emitted in the physics step from the waterline segments where the driving speed (hull normal speed into the water + the rate the water climbs the triangle, from the change in vertex depth between steps) exceeds 1.2 m/s; rate ∝ excess². Launch speed 2 × driving speed (water-entry run-up jets are faster than the impact), thrown outward and up, carrying 0.6 of the hull's horizontal velocity. Closed-form flight with linear air drag, lifetime = time to fall back to the emission height, so particles cost nothing per step and render at the interpolated frame time. SplitMix64 RNG: bit-identical runs. `SprayRenderer`: one MultiMesh of soft billboards fed by `SimWorld.get_spray_buffer()`.
- **Rendering.** `water.gdshader` merges turbulence into the wake channels (foam → lace density, foam + bubbles → slick, bubbles → turquoise), so the near and far (ribbon) wakes compose. The lace needs the `WakeRenderer` noise; scenes with ship waves should run both.
- **Vessel packs:** `[effects]` in `dynamics.cfg` (`SimWorld.set_body_effects`).
- **Validation.** Unit: foam decay exact, advection by U·t (1e-5 m), diffusion variance 2νt, ∇φ advection, scrolling, sources fill to rate × life, determinism; ship at rest makes no foam or spray; bow foam > 3× midships; propwash jet matches actuator-disc theory (1.3 %); spray lands at its emission height (1e-14 m), drag-free flight time 2v/g, bow-dominated, deterministic; a slamming box throws a burst. GPU vs CPU (`wake_waves_gpu`): turbulence 0.0004 % RMS. In game (`ship_waves`): bubbles 40–80 m astern, nothing ahead or 45 m abeam; (`hull_float`): waves running up the stationary hull throw spray (≈2000 particles in flight in Hs ≈ 6 m).
- **Open:** foam isn't advected by the swell (cascade orbital velocities); landing spray doesn't seed foam; spray ignores wind; the turbulence grid only covers the focus ship's 256 m (others: ribbon only); spray is drawn unshaded (too bright at night).

### Obstacles (step 7)

- **Field (`ocean/obstacles.*`, Godot `WakeObstacles`).** World-aligned raster: water depth (≤ 0 = land/structure), signed distance to the shoreline (exact Euclidean distance transform, Felzenszwalb–Huttenlocher, in both directions) and a material; water cells take the material of the nearest solid, so the shore decides what arriving waves do. Built from polygons (`add_polygon`), cells, and `slope_shore` (a beach or bank shoaling over a run). Materials (absorption 1/s at the shore, band m): quay 0 (reflects), rubble 0.25/10 m (reflects ~13 % of the energy, measured), beach 2.5/30 m (absorbs all), rock 0.08/6 m; editable per field.
- **In the solver.** Each step derives per-cell info from the raster (water/solid, sponge rate, local depth, depth-level blend). Solids pin h = φ = 0 (reflecting walls); absorbing shores add a sponge ramping in over their band. Variable depth: eWave is spectral (one depth per mode), so the spectrum is propagated at up to 4 depths (default 0.5, 2, 8 m and the open depth) and each cell blends the two bracketing solutions by log-depth (Tessendorf's suggestion for eWave). Exact at the level depths, an approximation between them; costs one extra propagate + inverse FFT per level.
- **Breaking.** The turbulence channel adds foam where ship waves exceed H ≈ 0.8 × depth (|h| > 0.4 d) and where a shore sponge absorbs them (the sponge stands in for breaking on rubble and beaches; rate ∝ damping × h², so 5 cm ship waves leave a trace and 0.3 m waves full surf); solid cells hold no foam.
- **Rendering (`HarbourView`).** Terrain mesh of the raster coloured by material, and a shore map for the water shader: ocean displacement fades out shallower than 6 m (swell doesn't poke through land or quays), surf foam (lace) in a band shallower than 1.2 m on absorbing shores.
- **Ship-wave amplitude.** With obstacles the step-5 amplitude problem became obvious (metre-high crests from a coaster at 6 kn). The hull source is now low-passed with a Gaussian of half the hull's deepest immersion (`wave_source_smoothing`, per vessel in `[effects]`): a hull is a submerged body, not a surface pressure, and smoothing over ~T/2 attenuates short waves like depth attenuation would while keeping the displaced volume (unit-tested to 1e-5). Kelvin angle and wavelength checks still pass.
- **Validation.** Unit: distance transform exact (shoreline and a diagonal to a single cell); a deep-water packet (λ 8 m) returns 86 % of its energy from a quay, 11 % from rubble, ~0 from a beach or open water; a standing wave in 2 m water keeps ω² = g k tanh(k d) (6.5e-5); solid cells stay at rest; waves break into foam on the beach and not offshore. GPU vs CPU (`obstacles_gpu`): heights 0.0013 %, turbulence 0.0010 %; wave energy off the quay ~40 000× that off the beach. In game (`harbour.tscn`, floating origin 4.2 Mm out): the demo ship in a channel between a quay and a beach, past a breakwater.
- **Open:** the obstacle raster is a hand-built test harbour; real data (GEBCO, OSM coastlines, S-57) is step 9's vertical slice. Ship physics doesn't see obstacles yet (grounding, bank effect). Blended depth is approximate between levels (no exact refraction). Ocean (FFT) waves don't refract or reflect, they only flatten in the shallows. Wave particles for the far field: step 8.

### Wave particles (step 8)

- **Model (`ocean/wave_particles.*`).** After Yuksel et al. (2007), adapted to dispersive deep-water packets: a particle is a Gaussian-enveloped wave packet `A cos(k s + phase)` travelling at the group speed, its front widening by its spread angle (amplitude ∝ 1/√width, energy kept) and splitting into three when wider than 40 m. Phases are fixed by the emission geometry so consecutive packets join into continuous crests, stationary in the ship's frame.
- **Emission (in `World::step`, every 0.5 s, every body with `far_waves`).** The two cusp trains: direction heading ± 35.26°, wavelength (2/3)·2πU²/g, crest at the bow; packet centres then ride Kelvin's 19.47° line exactly (unit-tested to 0.001°). Amplitude 4.6 · T · (B/L) · Fr (× `wave_amplitude`), calibrated against the eWave grid at Fr 0.28 and checked at Fr 0.37 and three Wigley hull sizes (within 1–21 %); the demo coaster is within 1.5× of its own grid at 1.5–2.5 L behind the bow.
- **Reflection.** A packet reaching water shallower than 0.5 m in the obstacle field reflects about the shore normal (gradient of the signed distance), amplitude × `exp(-absorption · (2/3) band / c_g)` — the same sponge physics as the grid (rubble keeps ~0.4 of the amplitude in both), beaches absorb.
- **Rendering (`FarWaveRenderer`).** Particles as MultiMesh quads into a top-down 2 km float map (1 m texels; additive, signed values survive), sampled by `water.gdshader` outside the focus ship's eWave grid (faded across its edge). In `far_waves.tscn` (a ship with no grid, how distant ships are drawn, 80 m off a quay): 661 packets reflected off the quay, and the GPU map matches the CPU particle sum (correlation 0.99, gain 0.97). Ship-wave slopes are no longer faded with distance like the short-wave detail (they're long waves).
- **Open:** deep-water dispersion only (no refraction or shoaling); the transverse waves and the inner diverging waves are not carried (the grid has them near the focus ship); other ships don't feel the particles yet (they're deterministic and on the CPU, so they could).

### Manoeuvring and harbour work (step 9)

- **MMG (`physics/mmg.*`).** Yasukawa & Yoshimura (2015) standard method: hull forces as polynomials in drift and yaw rate, propeller thrust from K_T(J) with the wake fraction's drift dependence, rudder normal force with propeller slipstream and flow straightening; KVLCC2 coefficients (non-dimensional, so they scale to any L and draft) as the generic default; per-vessel overrides in `[manoeuvring]`. A low-speed guard keeps the polynomials bounded when turning on the spot. Validated on its own with KVLCC2 at full scale: service speed 8.10 m/s at 1.78 rps (published 7.97); 35° turn advance 2.83 L, tactical diameter 2.86 L (published ≈ 3.1 / 3.3 L); 10/10 zig-zag first overshoot 4.4° (published ≈ 8°). The turn is tighter and the zig-zag more stable than published; the coefficients and equations were checked, the cause isn't found yet (open).
- **Coupling to the 6-DOF hull.** MMG forces act at midship, half draft (so ships heel outward in turns: 0.8° steady for the 60 m test ship, consistent with V²(KG − T/2)/(g R GM)). Added masses m_x, m_y: horizontal momentum is carried through the step and re-projected onto the rotated axes, which produces MMG's (m + m_y)vr / (m + m_x)ur coupling; J_z is added to the yaw inertia. Kerner drag no longer counts the planar motion (each face's velocity excludes the hull's horizontal translation and yaw), so roll/pitch/heave damping stays and manoeuvring resistance isn't double-counted. This also removed the slow yaw drift of the step-5 notes: 0.1° over 150 s. Controls: engine order and helm, followed at the engine's rpm rate and the steering gear's 2.32°/s. The propeller jet (turbulence channel) uses the MMG thrust.
- **Harbour (`physics/harbour.*`).** Mooring lines (elastic, damped, winch, breaking load; holds a 50 kN push to 0.1 %, parts above its breaking load), tugs (bollard pull with rate-limited thrust and direction), and contact of hull vertices with the obstacle field: quays and rocks push out along the shore normal (quays on rubber fenders), the seabed holds a grounded ship (3.5 m draft in 2.5 m of water rests 0.15 m into soft bottom). Penalty forces with damping and Coulomb friction, deterministic.
- **Vessel packs:** `[propulsion.*]` (diameter, max_rpm, rpm_rate), `[rudder.*]` (area, max_angle, rate) and `[manoeuvring]` (coefficient overrides) switch a vessel to MMG; the demo coaster has them (12.7 kn at full ahead).
- **Ship-wave amplitude.** With the ship under its own power the step-5/7 amplitude problem was quantified: 0.46 m cusp amplitude at 1.5–2.5 L for the coaster at 9 kn, where a few tenths of a metre wave height is typical. `wave_amplitude` (default 0.4, per vessel) scales the grid source and the far-field particles alike. Order-of-magnitude, to be tuned against footage.
- **Large drift.** Tug work and berthing move a ship sideways (drift angle near 90°), where MMG's hull polynomials (fitted for drift up to ~30°) give nonsense — the X'vvvv term turned pure sway into forward thrust (1.6 m/s ahead with the engine stopped). Past 20–40° of drift (or yaw-dominated motion) the hull forces blend into strip-theory crossflow drag (C_D 0.9).
- **Contact detail.** On a 2 m raster the bilinear depth puts a quay face up to ~0.6 m late; contact now uses the exact signed distance with the solid's top from the nearest cell. Contact damping is sized for the ship's mass shared over the vertices actually touching (per hull vertex it was ~1 % of critical and a ship bounced on her fenders for minutes); fenders 1.2 MN/m per contact point. A tug takes up position for its ordered direction before it starts pushing. The crossflow drag has a linear floor (v₀ = 0.1 m/s) for the radiation/viscous damping that stops a barely-moving hull's creep.
- **Vertical slice (`scenes/harbour_slice.tscn`, `assets/sim/harbour_pilot.gd`, `harbours/demo/`).** Harbour from GeoJSON (`HarbourData`: OSM tags or `marisim:kind` for land, quays, breakwaters, beaches, rocks, dredged basins, bollards, berths, routes; WGS84 projected locally; terrain mesh built in C++). The demo harbour is fictional (open South Atlantic coordinates): a quay inside two rubble breakwaters with a 120 m entrance, a beach and rocks outside. `HarbourPilot` drives with what a crew has — engine order, helm, tug orders, lines: let go while the tugs pull her off at ~0.5 m/s holding the heading; line-of-sight path following along the route (legs switched a turning radius early, so she never orbits a waypoint she can't turn for); out through the entrance, a racetrack turn at sea, back in with a left-hand loop so she arrives heading along the berth; run-in on a line 35 m off the berth at no more than √(2·0.012·d) m/s; the tugs push her in at ≤ 0.3 m/s easing to 0.1, holding the heading with differential push; lines made fast to the nearest bollards and hove in. Keys for driving by hand: W/S engine, A/D helm, Space stop, P pilot.
- **Validation.** `tests/slice_headless.gd` (physics only, ~30 min simulated in ~30 s): every phase in order, alongside within 2 m (gap −0.05 m), < 10 m along the berth (−5 m), heading < 6° (0.1°), at rest, four lines fast (33–108 kN), none parted, deepest contact < 0.6 m (0.08 m). `tests/slice.tscn` runs the playable scene with the ocean at 300× (gap −0.05 m, 0.5°, contact 0.19 m) and renders it. Both in the smoke test.
- **Open:** a real port (OSM coastline/quays + charted depths) — the session's network policy blocked openstreetmap.org/overpass, so the importer was built against the fictional harbour; drop an OSM GeoJSON export into `harbours/<name>/` to use one. Tugs are force models with a placeholder hull drawn beside the ship (no tug hydrodynamics or towlines). No bank/ship–ship interaction or squat yet. Mooring lines are drawn as thin lines. The ship-wave grid is off in the 300× test (it can't keep up); it runs in the playable scene.
- **Views (`assets/player/ship_cameras.gd`, `ship_walker.gd`).** 1 orbit (right mouse button held + mouse; wheel, R/F, Q/E), 2 helm (the pack's `camera_bridge` node, see MODDING.md; without one, a guess a quarter length aft; right mouse button to look around), 3 on foot (first person, WASD/Shift/Space/mouse). The walker is a capsule in the vessel frame colliding with the ship's rendered triangles in a private physics space (the ship's pose is applied after, so the deck carries you as she rolls; render-side, no weight on the physics); steps ≤ 0.45 m are climbed, walls slide, overboard puts you back at the spawn point. The demo model now has a `camera_bridge` node. `tests/ship_cameras.gd` (in the smoke test) checks the helm eye, walls (mast, bridge front), sliding, jump, overboard.
- **HUD and lighting presets.** `assets/player/ship_hud.gd`: translucent bar along the top (autopilot phase or MANUAL, engine order + rpm, helm order + rudder angle, speed through the water, compass heading, view, preset), Tab hides it. `assets/player/graphics_quality.gd`: LOW / MEDIUM / HIGH, G cycles, auto HIGH on a discrete GPU (`RenderingServer.get_video_adapter_type()`), LOW on integrated/software. Godot 4.6 has no hardware ray-traced lighting, so HIGH is SDFGI (occlusion on, sky light, 5 cascades from 0.5 m cells, out to ~1 km, half-resolution GI in `project.godot`) + SSAO + SSIL; MEDIUM is SSAO + SSIL. Findings: (1) with MSAA on, SSAO/SSIL/SDFGI have no visible effect at all in 4.6 Forward+ (pixel-identical frames), so MEDIUM/HIGH switch the viewport to SMAA; (2) SSIL/SDFGI grey out the sea (SDFGI's blurred reflections replace the sharp sky reflection; the camera-following displaced water can't be in the SDF), so under MEDIUM/HIGH the water material swaps to a runtime variant of `water.gdshader` with `ambient_light_disabled` + `OWN_SKY_REFLECTION`: its own sky radiance/irradiance from the sky panorama with Godot's environment BRDF. Far-field water colour matches LOW within ~1 %. The water, wake/far-wave/spray renderers are excluded from GI; ship, tugs and lines are dynamic (receive GI, don't feed the SDF); the harbour terrain is static. Not measured on a real GPU here (lavapipe only); expected cost on an RTX 3060 at 1440p: SDFGI half-res ~2-4 ms, SSAO+SSIL ~1-2 ms.
- **Open ocean, weather, settings (F1), anti-aliasing.** `scenes/ship_scene.gd` (`ShipScene`) now holds what the playable scenes share (ship, waves/wake/spray, views, HUD, settings, controls, fixed-step loop); `harbour_slice.gd` and the new `scenes/open_ocean.tscn` extend it. Open ocean: any vessel pack (F1 > Vessel lists every pack on the search paths; the choice is remembered and the scene restarts at sea; F5 restarts), no harbour, moderate breeze. `assets/sim/weather.gd`: wind speed and direction, wave height, swell, visibility, applied to the rendered cascades, the fog and the physics sea (`SimWorld.clear_ocean_cascades()` + re-add at the current physics time: unit test shows the ship's motion stays bit-identical when the same sea is rebuilt). Presets by Beaufort, calibrated on the physics sea (Hs = 4σ): the cascades alone give Hs ~3–9 m almost regardless of wind (their 16–88 m tiles cap the wavelength), so height is set by the wave scale; heavy weather is short, steep sea. Whitecaps: the upstream pipeline computes foam from the unscaled waves (a scaled-down sea kept storm foam), so the weather shifts each cascade's whitecap threshold with the wave scale (square-root rule, tuned by eye: scattered whitecaps at Bft 4-5, streaks at a gale). The slice's `calm` is the Calm preset, value for value the old code. `assets/player/settings_panel.gd`: lighting, anti-aliasing (Auto, Off, FXAA, SMAA, TAA, TAA + SMAA, MSAA 2x/4x/8x; with MEDIUM/HIGH it warns that MSAA hides AO/GI), weather (preset, sliders, measured Hs), vessel; graphics choices persist in `user://settings.cfg`. `tests/open_ocean.tscn` (smoke): full-ahead speed trial, every AA mode, presets give their wave heights and restore the same sea.
- **Bridge, crew start and walkable geometry for vessel packs.** glTF names (MODDING.md): `camera_bridge` (helm view; on foot starts below it), `spawn_crew` (optional start point), `walk_collision*` (optional hidden walk mesh; else the rendered model), plus `[views]` keys in vessel.cfg for the points. The checker reports which were found or guessed. The demo coaster's superstructure was rebuilt as a walkable example: accommodation block, wheelhouse with windows and a starboard door to the bridge wing, stairs (12 × 0.25 m) to the main deck; `tests/ship_cameras.gd` walks from the wheelhouse out of the door and down to the deck.
- **Frame cost (laggy on an integrated GPU, reported on a Ryzen 7 7730U / Vega 8).** Profiled on lavapipe (proportions only): the GPU dominates; physics + ship-wave CPU side ~4 ms/frame. Ship-wave grid ~46 % of the frame (512², 4 depth levels: ~20 dispatches per 1/60 s step), ocean FFT at 1024² ~33 %, the two 2048² offscreen maps (wake mask, far waves), volumetric fog and the spray emitter ~2–3 % each. Fixed: both catch-up loops could spiral (a slow frame queued more work for the next): the slice's physics now catches up at most 0.1 s per frame (sim runs slower than real time instead; still fixed-step, so deterministic) and the ship-wave grid at most 2 steps per frame (was 4). Knobs if still slow: `ship_waves_enabled = false` on the slice, `water.map_size` 512/256 (note: physics samples the same cascades at that size, so it changes the felt ocean too).
- **Kelvin measurement.** With the real hull at Fr 0.19 the cusp-ridge line fit was dragged by start-up ring arcs (25.7°); the fit now rejects ridge points off the line (> 3 × median residual) and refits: 18.4° on the same field, unit-test values unchanged.

### Rendered water extent (correction)

The water mesh (`clipmap_high.obj`) is 512 m across (±256 m around the camera), not ~7.7 km as first noted (the ×15 transform belongs to the spray emitter). Vertex spacing is 0.25 m out to ~64 m, 1 m beyond. The ocean is endless (the mesh follows the camera, waves are defined everywhere).

**Horizon LOD (done).** `assets/water/horizon_mesh.gd` builds square rings from the clipmap edge (±256 m, 4 m spacing, so vertices coincide) out to `water.horizon_extent` (15 km); ring spacing grows as distance / 24 (constant angular detail, 50 rings, 20 k vertices). Rings with different vertex counts are stitched by walking both perimeters, so the mesh is watertight (checked: the only open edges are the inner 512 and the outer rim) with consistent winding. It uses the water material, so far water gets the same shading (displacement has faded with distance by then). `main.tscn`: fog depth 1.5–12 km, camera far 20 km.

Known gaps, by the step that should take them:
- Added mass is modelled only in the horizontal plane (MMG, step 9); heave/roll periods are still the dry-mass ones (real ships are 10–30 % slower).
- Water is treated as at rest: wave orbital velocities don't enter the drag terms yet (needs ∂D/∂t from the ocean; one more FFT layer).
- Kerner drag and MMG: resolved in step 9 (drag excludes the planar motion for MMG vessels).
- The renderer's GPU push constant time is float32: after ~a day of sim time, short waves jitter. Wrap or rebase wave time before long sessions.

## Changes to upstream

Changes made to the imported GodotOceanWaves code (anything not listed is unmodified upstream):

- `assets/water/wave_generator.gd`: `spectrum_modulate` gets its own uniform set built against its own shader. Upstream reused the set built for `spectrum_compute` (image `writeonly`) in a shader where it is `readonly`; Godot 4.4+ validates this and refused every dispatch.
- `assets/water/clipmap_{high,low}.obj.import`: `generate_lods=false`, `generate_shadow_mesh=false`. Godot 4.4+ added automatic mesh LOD to the OBJ importer (on by default), which would decimate the flat clipmap grid at distance and flatten displaced waves toward the horizon.
- `assets/shaders/compute/fft_compute.glsl`: threads past `map_size` no longer `return` before the `barrier()` calls (undefined behaviour). With map sizes below 1024 (128/256/512 in the UI) the FFT produced all zeros on Mesa lavapipe; other drivers may be affected too.
- `assets/water/wave_generator.gd`: displacement texture gets `TEXTURE_USAGE_CAN_COPY_FROM_BIT` so it can be read back (GPU-vs-CPU test, later the local wake sim).
- Physics clock and floating origin: `wave_cascade_parameters.gd` gains `time_offset`; `water.gd` gains `set_wave_time()` (cascade time = `time_offset` + physics time) and `set_origin_offset()` (per-cascade `map_offsets` uniform); `wave_generator.gd`'s `update()` takes `advance_time`; `water.gdshader` and `sea_spray_particle.gdshader` add `map_offsets[i]` to their texture coordinates. Without these calls everything behaves as upstream.
- Wake (step 4): `water.gdshader` gains a `wake` uniform group (mask, rect, lace noise, bubble colour, slick strength/roughness), composes wake foam/slick/bubbles, damps short cascades under the slick, and its `light()` uses the new `surface_roughness` varying instead of the material-wide `roughness`. With no mask set it renders exactly as before.
- Ship waves (step 5): `water.gdshader` gains a `ship_waves` uniform group (height/slope texture and its render-space rect); it adds the height to vertices and the slope to the normal gradient. Without a texture it renders as before. Step 6 adds `ship_turbulence` (same grid), merged into the wake foam/slick/bubble channels. Step 7 adds a `shore` group (shore map + rect): ocean displacement fades out in shallow water, surf foam on absorbing shores; without a map it renders as before.
- Horizon (`water.gd`): adds a `Horizon` child mesh (`horizon_mesh.gd`) around the clipmap, rebuilt with `mesh_quality`; `horizon_extent` export. `main.tscn`: depth fog from 1.5 to 12 km, camera far plane 20 km.
- `project.godot`: renamed to MariSim, feature tag 4.6; other `.import` / `.uid` changes are Godot's own 4.3 → 4.6 migration.
- `README.md` moved to `docs/upstream/GodotOceanWaves-README.md`.
- Lighting presets: `water.gdshader` gains an `OWN_SKY_REFLECTION` block (sky panorama radiance/irradiance as emission), compiled only in the runtime variant `GraphicsQuality` builds for MEDIUM/HIGH; the shipped shader renders exactly as before. `project.godot`: `global_illumination/gi/use_half_resolution=true` (only matters when GI is on).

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
