# MariSim

MariSim is an open-source maritime simulator for Linux. The goal is a sea, a ship and a harbour that
react to each other the way real ones do, at a cost a game can afford: real wakes, real hull
motion, quays that reflect waves and beaches that swallow them.

It runs on Godot 4 (Vulkan). The physics is C++ and does not depend on Godot.

**State today:** one ship can be sailed at sea, or taken out of a fictional harbour and brought
back alongside with tugs and mooring lines. The water and the ship are the strong part. The world
around her is thin: no tides, currents, other ships or radar yet. The
[trackers](docs/trackers/README.md) show exactly what works and what doesn't.

![The demo coaster at sea in a moderate breeze, leaving a foaming wake](docs/images/wake-at-sea.jpg)

| Full ahead at sea | On the bridge in a gale | Moored in the demo harbour |
| --- | --- | --- |
| ![The demo coaster seen from the side in open sea](docs/images/open-sea.jpg) | ![The view over the bow from the bridge, rolling in heavy seas with spray coming over](docs/images/helm-in-a-gale.jpg) | ![The demo coaster alongside the quay](docs/images/harbour.jpg) |

These are frames from the game on the High lighting preset, with the fixed panorama sky.

## Try it

Starting the game with a single `nix run` is [in progress](docs/trackers/features.md#getting-and-starting-the-game).
For now it takes a clone and a short build.

You need Linux on x86_64, [Nix](https://nixos.org/download/) and a GPU with Vulkan. Everything
else comes from Nix.

```sh
git clone https://github.com/GitHuhl/MariSim && cd MariSim
nix-shell                      # toolchain; the first time also downloads a 103 MB sky dataset
(cd native && scons)           # build the C++ library
godot4 --path . --import       # once, and again after assets change
godot4 --path . res://scenes/harbour_slice.tscn    # the harbour
godot4 --path . res://scenes/open_ocean.tscn       # the open sea, with any ship you have added
```

In the harbour an autopilot sails first; press **P** to take over. Steer with the wheel and levers on
the screen, or with **W/S** for the engine and **A/D** for the helm. **Tab** hides and shows them,
**1/2/3** picks the outside, bridge or on-foot view, and **F1** opens the settings.
[Playing](docs/PLAYING.md) has all the controls.

## Documentation

| I want to... | Read |
| --- | --- |
| Sail | [Playing](docs/PLAYING.md) |
| Add my own ship | [Adding user vessels into the game](docs/VESSELS.md) |
| Make a harbour | [Harbours](docs/HARBOURS.md) |
| See what works, what's planned and what's broken | [Trackers](docs/trackers/README.md) |
| Build, test or change the code | [Building and testing](docs/BUILDING.md), then [Architecture](docs/ARCHITECTURE.md) |
| Know where the project is going, and why | [Vision](docs/VISION.md) |
| Know how a part works and how it was checked | [Design notes](docs/design/README.md) |

## Credits and licence

MariSim is MIT licensed. Its ocean renderer comes from
[2Retr0/GodotOceanWaves](https://github.com/2Retr0/GodotOceanWaves) by Ethan Truong (MIT, see
[`LICENSE`](LICENSE)), whose history is preserved in this repository. The sky uses the
[Prague sky model](https://cgg.mff.cuni.cz/publications/skymodel-2021/) (Wilkie et al. 2021,
Apache-2.0). [Third-party code and data](docs/THIRD_PARTY.md) lists every component, its licence
and what was changed.
