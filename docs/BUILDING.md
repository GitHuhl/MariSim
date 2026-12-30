# Building and testing

Everything goes through Nix. Don't use a compiler, Godot or other tool from the host system:
`nix/project.nix` defines the whole toolchain, and the plain-Nix files (`shell.nix`,
`default.nix`) and the flake are thin wrappers around it.

The target is x86_64 Linux.

## Commands

Run these from a clone. Both columns do the same thing. The `nix run` commands also work without a
clone: write `github:GitHuhl/MariSim` in place of the `.`.

| Task | Flake | Plain Nix |
| --- | --- | --- |
| Start the game | `nix run .` | `nix-build -A game && ./result/bin/marisim` |
| Smoke test | `nix run .#smoke` | `nix-shell --run marisim-smoke` |
| C++ unit tests (the build fails if a test fails) | `nix flake check` (also builds the library) | `nix-build -A nativeTests` |
| Build the C++ library in a sandbox | `nix build .#native` | `nix-build -A native` |
| [Check the C++ core got no slower](BENCHMARKS.md) | `nix build .#checks.x86_64-linux.bench` | `nix-build -A benchCheck` |
| [Time it on this machine](BENCHMARKS.md) | `nix run .#bench` | `nix-build -A bench && ./result/bin/marisim-bench` |
| Development shell | `nix develop` | `nix-shell` |

The game command takes the options in [Playing](PLAYING.md); after `nix run .`, put `--` before them.
It runs a packaged copy: Nix compiles the library and imports the assets, so it needs neither `scons`
nor the Godot editor. In a clone, Nix only sees files that git tracks.

`nix run .#smoke` tests that packaged copy, or a project folder if you name one, where it installs a
Nix-built library if `native/bin/` is empty. `marisim-smoke` in the shell tests the current folder
with the library you built, so run `scons` first and rebuild after changing C++.

### Inside the shell

| Command | What it does |
| --- | --- |
| `(cd native && scons)` | Incremental build to `native/bin/` |
| `godot4 -e` | Open the Godot editor |
| `godot4 --path . --import` | Import assets without opening the editor |
| `marisim-smoke` | The smoke test |
| `marisim-vessel list \| check \| init` | [Check and set up user vessels](VESSELS.md), using the current folder. `nix run .#vessel` is the packaged one. |

The shell also has clangd, gdb and the Vulkan tools. It copies godot-cpp to `native/.godot-cpp`,
because SCons writes generated files into it.

### The sky dataset

The shell, the unit tests and the smoke test need a 103 MB file with the sky model's coefficients.
The game fetches it itself on its first start and runs without it. For the others, Nix downloads it
from the authors' Google Drive and checks its hash. If the download is refused,
fetch the file by hand and add it:

```sh
nix-store --add-fixed sha256 PragueSkyModelGround.dat
```

`nix-build -A native` and `nix-build -A game` work without it.

## Before pushing

```sh
nix-build -A nativeTests -A native
nix-shell --run marisim-smoke
```

Both must pass. For a visual change, look at the frames in `smoke-out/`.

## What the tests cover

**Unit tests** (`native/tests/`) build the C++ without Godot and check it against theory, published
data or a brute-force reference: `test_ocean`, `test_physics`, `test_wake_waves`, `test_sky`.

**The smoke test** runs the real project on software Vulkan (lavapipe) under Xvfb, so it needs no
GPU. It fails on any script, shader or engine error. In order:

| Check | Script or scene in `tests/` |
| --- | --- |
| The C++ library loads | `native_smoke.gd` |
| A ship from Blender loads with the right end forward (`gameTests` only) | `vessel_orientation.gd` |
| Propellers in the model become engines and turn (`gameTests` only) | `vessel_propellers.gd` |
| Outboards steer by turning, and rudders steer without an engine (`gameTests` only) | `vessel_outboards.gd`, `vessel_rudders.gd` |
| Setting up a ship from a bare model gives one that sails (`gameTests` only) | `tools/vessel_tool.gd` |
| F5 reads a changed ship from disk again (`gameTests` only) | `vessel_reload.gd` |
| The physics sea equals the rendered sea, texel by texel | `ocean_gpu_vs_cpu.gd` |
| The ocean viewer renders | `main.tscn` (project root) |
| Buoys sit on the rendered water | `ocean_buoys.tscn` |
| A ship floats and throws spray, 7700 km from the origin | `hull_float.tscn` |
| The sea as drawn is the sea the ship feels, at every frame, near, far and over a beach | `surface_sync.tscn` |
| Ship, sea, sky and wake keep the same time at real time, 10x and paused | `time_speed.tscn` |
| The wake mask matches the recorded wake | `wake.tscn` |
| The vessel checker accepts the demo ship and a bare model | `tools/vessel_tool.gd` |
| Smoke comes from the model's smoke points, follows engine power and blows downwind (`gameTests` only) | `vessel_smoke.gd` |
| Vessels spawn, and their hidden hulls stay hidden | `vessels.tscn` |
| GPU ship waves equal the CPU reference | `wake_waves_gpu.gd` |
| A ship's wake has the angle and wavelength of theory (`gameTests` also tries Low's coarser grid) | `ship_waves.tscn` |
| Quays reflect and beaches absorb, GPU against CPU | `obstacles_gpu.gd` |
| Distant ship waves reflect off a quay | `far_waves.tscn` |
| The autopilot leaves harbour and berths again, physics only | `slice_headless.gd` |
| Taking over from the autopilot stops the tugs, and it can carry on afterwards | `handover_headless.gd` |
| Bridge view, and walking, jumping and falling overboard | `ship_cameras.gd` |
| The same harbour trip, rendered | `slice.tscn` |
| Speed trial, weather changes and anti-aliasing modes | `open_ocean.tscn` |
| The wheel, levers and keys, and taking over from the autopilot | `hud.tscn` |
| The sky from noon to night, full Moon and new Moon | `sky.tscn` |
| Ship waves, surf and wake in a harbour channel | `harbour.tscn` |
| Restarting a scene gives the same sea and fog (`gameTests` only) | `restart.gd` |

Frames land in `smoke-out/`; set `MARISIM_SMOKE_OUT` to change that. The arguments are the project
folder and the number of frames for the simple scenes: `marisim-smoke . 60`.

## On GitHub

Every push to `main` and every pull request runs these builds, and so can you. None of them needs the
sky dataset, so the sky's own tests aren't included.

| Build | What it runs |
| --- | --- |
| `nix-build -A nativeTests.withoutSky` | The unit tests, except the sky model's |
| `nix-build -A gameTests.quick` | The checks above that render nothing, or only a few frames |
| `nix-build -A gameTests.scenes` | The rendered test scenes |
| `nix-build -A benchCheck` | The [speed check](BENCHMARKS.md) of the C++ core |

Each test in `nix/game-tests.nix` is a build of its own, for example `nix-build -A gameTests.harbour`,
with its output in `result/log`. The workflow is `.github/workflows/checks.yml`.

## Pinned versions

`flake.lock` pins nixpkgs (`nixos-26.05`, which has Godot 4.6.3) and godot-cpp (`10.0.0-stable`).
Plain Nix reads the same file through `nix/pins.nix`, so both ways use identical sources. The
godot-cpp API version follows the Godot version automatically. Update with `nix flake update`.

## Rules for changes

- Physics stays deterministic: fixed step, seeded random numbers, nothing that depends on frame
  time.
- New simulation code goes in the Godot-free part of `native/src/`, with a unit test. See
  [Architecture](ARCHITECTURE.md).
- A change to imported ocean code is recorded in [Third-party code](THIRD_PARTY.md).
- A change in behaviour updates the matching guide and [tracker](trackers/README.md) in the same
  commit.
