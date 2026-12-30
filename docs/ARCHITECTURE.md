# Architecture

How MariSim is put together today. An architecture review is under way, so this page describes the
current structure and not a target.

## Overview

```mermaid
flowchart TD
    subgraph core["Plain C++, no Godot"]
        ocean["native/src/ocean<br/>waves, ship waves, foam, shores"]
        physics["native/src/physics<br/>hull, manoeuvring, lines, contact"]
        sky["native/src/sky<br/>sky colour, Sun, Moon, stars"]
    end
    wrap["native/src/*.cpp<br/>Godot classes, e.g. SimWorld"]
    gd["assets/**/*.gd<br/>loading, pilot, weather, cameras, interface"]
    gpu["assets/**/*.glsl, *.gdshader<br/>ocean, ship waves, water surface"]
    scenes["scenes/<br/>harbour, open ocean"]
    physics --> ocean
    wrap --> physics & ocean & sky
    gd --> wrap
    gd --> gpu
    scenes --> gd
```

An arrow means "uses".

## The parts

| Path | What it holds |
| --- | --- |
| `native/src/ocean/` | Physics sea, ship-wave reference solver, turbulence, wave particles, obstacle field |
| `native/src/physics/` | Fixed-step world, ship orders, buoyancy, manoeuvring, thrusters, shallow water, lines, tugs, contact, wake recording, spray, smoke, gusts |
| `native/src/sky/` | Sky brightness and colour, positions of the Sun, Moon and stars |
| `native/src/*.cpp` | Thin Godot classes over the above: `SimWorld`, `OceanSampler`, `WakeWaveSim`, `WakeObstacles`, `PragueSky`, `MariSimNative` |
| `native/tests/` | C++ unit tests, built without Godot |
| `assets/water/`, `assets/shaders/`, `main.*` | The rendered ocean, imported from GodotOceanWaves and [changed](THIRD_PARTY.md#changes-to-godotoceanwaves) |
| `assets/wake/` | Ship waves on the GPU, wake mask, distant ship waves |
| `assets/sky/` | Sky, sunlight, moonlight and clock |
| `assets/sim/` | Weather, harbour autopilot, harbour terrain, spray and smoke drawing |
| `assets/player/` | Cameras, walking, status bar, settings, graphics presets |
| `assets/vessels/`, `vessels/` | Ship loader, and the built-in ship |
| `assets/harbour/`, `harbours/` | Harbour loader, and the demo harbour |
| `scenes/` | The playable scenes. `ship_scene.gd` holds what they share. |
| `tests/`, `tools/` | Smoke-test scenes and scripts; the vessel tool and the demo model generator |
| `addons/imgui-godot/` | Tuning panel of the ocean viewer (third party) |
| `nix/` | Toolchain and builds |

## One frame

`ShipScene._process()` runs this loop:

1. Pass the frame's real time to `SimWorld.run_frame()`. It counts at most 0.1 s, so a slow computer
   makes the simulation run slower than real time instead of piling up work, and scales it by the
   [time speed](design/hull-physics.md#time-speed).
2. `run_frame()` runs the whole physics steps (1/120 s) that fit. Before each it calls back to let
   the autopilot give its orders. The ship-wave grid then takes one step for the whole frame, or
   one per 0.1 s simulated in fast-forward.
3. Draw everything at one moment, `SimWorld.get_render_time()`: the water, sky, ship, wake, spray, smoke
   and distant waves.
4. Update the camera and the on-screen controls.

Inside a step, C++ evaluates the sea, sums the forces on each body (buoyancy, damping,
manoeuvring, wind, wave drift, lines, tugs, contact), moves it, and records its wake, spray, smoke and
distant waves.

Physics owns time and rendering follows it. The render time falls between the last two physics steps,
and ships are interpolated to it. Anything drawn from the simulation must use it, never
`get_time()`, or it drifts out of step with the rest. The clock and the stepping loop are plain C++
(`World` in `native/src/physics/world.h`), so another engine can use them as they are.

## Two versions of the sea

The GPU draws a detailed FFT ocean. The CPU evaluates the same waves, from the same random numbers,
but only those 4 m and longer, because shorter ones hardly move a ship. No physics result depends
on the GPU, so results don't vary between graphics cards. The smoke test compares the two, down to the
water surface as drawn (`tests/surface_sync.tscn`).

Ship waves work the other way round: the GPU solver draws them, and a C++ version of the same
solver serves as the reference in tests. Ships don't feel these waves.

## Conventions

- SI units. Angles in files are degrees.
- **World:** x east, z south, y up, in double precision. The scene is drawn relative to a movable
  origin (`SimWorld.set_origin`, `water.set_origin_offset`).
- **Vessel frame:** origin on the keel at mid-length and mid-beam, +y up, +x starboard, -z toward
  the bow.
- **Repeatability:** fixed step, fixed evaluation order, seeded random numbers, no `-ffast-math`.

## What depends on Godot

The aim is that all custom code can be used outside Godot ([Vision](VISION.md#decisions)).

| Part | Today |
| --- | --- |
| Sea, ship physics, sky maths | Free of Godot: plain C++ |
| Ship-wave, foam and ocean compute shaders | GLSL, set up and run by Godot scripts |
| Water surface and sky shaders | Godot's own shader language |
| Loading and checking ships | GDScript (`assets/vessels/vessel_pack.gd`), in a Godot file format. Only the hull and stability maths is C++. |
| Loading harbours | GDScript (`assets/harbour/harbour_data.gd`). The file format, GeoJSON, is neutral. |
| Autopilot, weather presets, simulation loop | GDScript |
| Cameras, walking, on-screen controls, settings | GDScript |

## Adding something

- **A new force or simulated effect:** plain C++ in `native/src/physics/` or `ocean/`, called from
  `World::step`, with a unit test against theory or data. Then expose what the game needs in
  `sim_world.cpp`.
- **A new visual:** a node in `assets/` that reads state from `SimWorld` once a frame and never
  writes physics state except through ship controls.
- **A new ship setting:** read it in `vessel_pack.gd`, document it in [VESSELS.md](VESSELS.md), and
  report it from the checker.
- **A new smoke check:** a script or scene in `tests/`, started from `mkSmoke` in
  `nix/project.nix`.
