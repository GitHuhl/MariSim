# MariSim

High-performance, Linux-first maritime simulator: realistic ship / ocean / environment
interaction at game-level cost. Built on Godot 4 (Vulkan) with performance-critical code
in C++ via GDExtension. See [`docs/PLAN.md`](docs/PLAN.md) for the full design and build order.

## Building (Nix only)

Everything is built through Nix; no host toolchain is assumed. Plain Nix (no flakes needed):

```sh
nix-shell                        # Godot 4.6.x, scons, godot-cpp, clangd, gdb, Vulkan tools
(cd native && scons)             # builds native/bin/libmarisim.linux.template_debug.x86_64.so
godot4 -e                        # open the editor (or `godot4` to run)
marisim-smoke                    # GPU-free smoke test (see below)
marisim-vessel init ship.glb     # turn a ship model into a vessel pack (docs/MODDING.md)
godot4 --path . res://scenes/harbour_slice.tscn   # the vertical slice: harbour, tugs, lines
godot4 --path . res://scenes/open_ocean.tscn      # any vessel pack alone at sea (sea trials)
```

In the slice: **1** orbit view (hold the right mouse button and move to orbit, wheel or R/F for
distance), **2** helm view from the bridge (right mouse button to look around), **3** on foot
aboard (WASD, Shift to run, Space to jump, mouse to look; Esc frees the mouse). Ship: drag the
wheel and levers on the screen, or use the keys: W/S engines (Shift port, Ctrl starboard), A/D
helm, Z/C bow thruster, X thrusters stop, Space stop all. White is what you ordered, blue what the
ship is doing. P turns the autopilot on and off; giving any order yourself also takes over from
it. L lets go the mooring lines. The ship keys pause while you walk.
**Tab** hides the HUD, **G** cycles lighting: LOW (2x MSAA, no GI), MEDIUM (SSAO + SSIL,
SMAA), HIGH (MEDIUM + SDFGI global illumination); it starts on HIGH with a discrete GPU, LOW
otherwise. **F1** opens settings: lighting and anti-aliasing (Auto, Off, FXAA, SMAA, TAA,
TAA + SMAA, MSAA 2x/4x/8x; remembered in `user://settings.cfg`), weather (sea state preset,
wind speed and direction, wave height, swell, visibility; the ship feels the new sea too) and,
in the open-ocean scene, which vessel pack to sail (F5 restarts at sea).

The sky is physical: the [Prague sky model](https://cgg.mff.cuni.cz/publications/skymodel-2021/)
(Wilkie et al. 2021), baked from the sun position (time of day, date, latitude), air clarity and
sea albedo, and it drives the sun light, fog colour and water reflections; the clock follows the
simulation. The Sun, the Moon (phase, distance, its light and glitter path on the water) and
the stars (Yale Bright Star Catalogue) are where they are for the date, time and place; F1 > Sky
sets local time, time speed, date, year, latitude, longitude ("Now" takes your computer's clock),
air clarity, albedo and exposure, or switches back to the fixed panorama. Its 103 MB dataset is fetched by Nix (pinned, not in git)
the first time you enter `nix-shell`; outside it, put `PragueSkyModelGround.dat` in
`~/.local/share/marisim/sky/`.

Other entry points:

| Command | What it does |
| --- | --- |
| `nix-build -A native` | Pure, sandboxed build of the GDExtension |
| `nix-build -A nativeTests` | C++ unit tests (`native/tests/`); the build fails if a test fails |
| `marisim-smoke` (in `nix-shell`) | On software Vulkan (lavapipe) under Xvfb, no GPU needed: imports the project, checks the GDExtension loads, compares the CPU ocean with the GPU render texel by texel, renders the main scene, the buoy scene (`tests/ocean_buoys.tscn`) and a ship floating 7700 km from the origin (`tests/hull_float.tscn`, asserts it floats and throws spray) its wake (`tests/wake.tscn`, checks the wake mask against the model) vessel packs (`tests/vessels.tscn`: demo pack, bare glb, hidden collision hull, cfg round trip) a ship's Kelvin and turbulent wake (`tests/ship_waves.tscn`, checked against theory), far-field wave particles reflecting off a quay (`tests/far_waves.tscn`, GPU map vs CPU) a harbour channel (`tests/harbour.tscn`: quay reflects, beach absorbs) the vertical slice (`tests/slice_headless.gd` physics only, then `tests/slice.tscn` rendered: a ship taken to sea and back alongside by the pilot) the ship views (`tests/ship_cameras.gd`: helm viewpoint, walking from the bridge down to the deck) the open-ocean scene (`tests/open_ocean.tscn`: speed trial, weather rebuilds the physics sea) and the physical sky through a day (`tests/sky.tscn`, frames in `smoke-out/sky`) to `smoke-out/`; also runs the vessel checker and the GPU-vs-CPU ship-wave tests (open water and with obstacles), and fails on any script/shader/engine error. |

The same targets exist as a flake for those who use flakes (`nix develop`, `nix flake check`,
`nix run .#smoke`); `flake.nix`, `shell.nix` and `default.nix` all build from `nix/project.nix`.

Pinned versions live in `flake.lock` (read by `nix/pins.nix` for plain Nix too): nixpkgs `nixos-26.05` (Godot 4.6.3) and godot-cpp
`10.0.0-stable` built with `api_version` matching the Godot minor version.

## Layout

| Path | |
| --- | --- |
| `assets/`, `main.*`, `addons/imgui-godot/` | Ocean renderer imported from GodotOceanWaves (see below) |
| `native/` | C++ GDExtension (`SConstruct`, `src/`, `marisim.gdextension`); `src/ocean/` (CPU ocean) and `src/physics/` (hull physics) are Godot-free, `tests/` holds their unit tests |
| `tests/` | Godot test scripts and scenes used by the smoke test |
| `assets/wake/`, `assets/sim/`, `assets/vessels/` | Wake mask (ribbon, slick) and ship waves (GPU eWave solver, `ShipWaves`); simulation helpers; vessel pack loader |
| `vessels/` | Built-in vessel packs (same format as user packs) |
| `harbours/`, `assets/harbour/` | Harbours as GeoJSON (`docs/HARBOURS.md`; the demo is fictional) and their loader |
| `scenes/` | Playable scenes: `harbour_slice.tscn` (the vertical slice) |
| `tools/` | `vessel_tool.gd` (behind `marisim-vessel`), `make_test_models.gd` (regenerates the test/demo glTF models) |
| `nix/` | Build definitions (`project.nix`) and the pinned sources for plain Nix (`pins.nix`) |
| `docs/` | Design plan, vessel modding design (`MODDING.md`), harbour format (`HARBOURS.md`); upstream README kept for reference |

## Attribution

The ocean renderer is imported from **[2Retr0/GodotOceanWaves](https://github.com/2Retr0/GodotOceanWaves)**
by Ethan Truong, used under the MIT license (see [`LICENSE`](LICENSE)). Its original README,
including its references and third-party credits, is kept at
[`docs/upstream/GodotOceanWaves-README.md`](docs/upstream/GodotOceanWaves-README.md).
The upstream history is preserved in this repository; track it with:

```sh
git remote add upstream https://github.com/2Retr0/GodotOceanWaves
```

Other third-party components:

- [imgui-godot](https://github.com/pkdawson/imgui-godot) by Patrick Dawson (MIT), bundled under `addons/imgui-godot/` by upstream.
- [godot-cpp](https://github.com/godotengine/godot-cpp) (MIT), fetched by the flake, not vendored.
- Skybox: *Evening Road 01 (Pure Sky)* by Jarod Guest, Poly Haven (CC0).
- OTFFT DIT Stockham algorithm by Takuya Okahisa (MIT), used in the FFT compute shaders.

Changes made to the imported code are listed in [`docs/PLAN.md`](docs/PLAN.md#changes-to-upstream).
