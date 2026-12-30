# Performance benchmarks

These catch changes that make MariSim slower. They are separate from the functional tests: a
failure here means "slower", never "wrong".

## The automatic check

    nix-build -A benchCheck

It runs the C++ core (`native/src/ocean`, `native/src/physics`; no Godot) through the work the
game does while playing and loading, and counts the CPU instructions each piece needs. Counts,
unlike times, come out the same on every run and on a busy machine. It fails when a count is
more than 5% above `native/bench/baseline.tsv`, and prints the whole table either way.

When a change is meant to cost more (or made something faster), put the new counts in the same
commit, so the diff shows the price:

    cp $(nix-build -A benchCounts --no-out-link)/counts.tsv native/bench/baseline.tsv

A new nixpkgs revision can bring another compiler and move every count; update the baseline in
that commit too.

What it can't see: memory and cache behaviour, and anything on the graphics card.

| Workload | What it is | How often the game does it |
|---|---|---|
| `sea_update` | the physics sea moved to a new time | every physics step (120 per second) |
| `sea_height_x1000` | 1000 height lookups from scratch | buoys, cameras |
| `ship_at_sea_x12_steps` | 12 physics steps, one ship in a moderate breeze | 10 times a second |
| `eight_ships_x12_steps` | the same with eight ships | 10 times a second |
| `alongside_quay_x12_steps` | the same, on lines and tugs against a quay | 10 times a second |
| `ship_wave_sources` | what one hull feeds into its wake | 60 times a second |
| `far_waves_update` | the distant wake of a ship five minutes under way | twice a second |
| `load_build_sea` | building the sea | loading, changing the weather |
| `load_build_harbour` | distances to the shore, 600 x 600 cells | loading a harbour |
| `load_hull_from_model` | a physics hull from a 3D model | loading a vessel |

## On your own machine

    nix run github:GitHuhl/MariSim#bench

Times the same core workloads, then opens a window and times the game's ocean and harbour
scenes at 1920x1080: first as a player gets them, then with each lighting preset. It prints the results next to those of your last
run and keeps them in `~/.local/state/marisim/bench/`. To compare a branch with main, run main's
first and then the branch's (`nix run github:GitHuhl/MariSim/<branch>#bench`).
Add `-- --core` to skip the graphics.

Except for the `play_*` lines, both runs draw the same frames: the game advances exactly 1/60 s per frame, however long the
frame takes to draw. The sky is the fixed one, so the 103 MB sky data isn't needed.

| Result | What it is |
|---|---|
| `play_*`, `play_*_slowest_1pc` | frames per second as the game starts on this machine, in real time, and in the slowest 1% of frames |
| `*_frame` | time per frame, typical; 16.7 ms is 60 frames per second |
| `*_frame_slowest_1pc` | 99% of frames are faster than this: stutter |
| `*_view_gpu` | graphics card time to draw the view |
| `*_scripts` | scripts and physics, per frame |
| `*_wave_layer_updates` | how many wave layers the graphics card recomputes per second |
| `wave_layer_update_gpu` | graphics card time of one of those with 1024² wave maps (High) |
| `wave_layer_update_gpu_512` | the same with 512² maps (Low, Medium) |
| `ship_waves_*_gpu` | graphics card time of the ship's own waves, once per frame: on Low's grid (`low`) and the finer one (`high`), in open water (`sea`) and near a shore (`coast`) |

Times vary by a few percent between runs. Without a graphics card (software rendering) only
`*_wave_layer_updates` means anything.

## Where it lives

`native/bench/` (the C++ workloads, the baseline and the comparison), `bench/graphics.gd`,
`nix/bench.nix`.
