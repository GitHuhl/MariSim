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

## A true-to-life sky

The Sun, the Moon and 9096 real stars stand where they do for any date, time and place on Earth, and
the clock runs as you sail. The aim is a sky you can navigate by. Checked against
[Astropy](https://www.astropy.org/) for 2026 to 2029, the calculated Sun and Moon are within one
arcminute and seven bright navigation stars within two, before refraction.

Taking a real fix isn't possible yet: the sky's place is set by hand and doesn't follow the ship,
stars low in the sky lack refraction, and there is no sextant.
[Sky](docs/design/sky.md#accuracy) has the numbers.

## Try it

You need Linux on x86_64, [Nix](https://nixos.org/download/) with flakes enabled, and a GPU with
Vulkan. Everything else comes from Nix.

```sh
nix run github:GitHuhl/MariSim             # the harbour
nix run github:GitHuhl/MariSim -- ocean    # the open sea, with any ship you have added
nix run github:GitHuhl/MariSim#vessel -- init ~/my_ship.glb    # add your own ship
```

The first start builds the game, which takes a few minutes, and downloads 103 MB of sky data. If that
download fails, the game starts with a fixed panorama sky instead. Without flakes, or to change the
code, see [Building and testing](docs/BUILDING.md).

In the harbour an autopilot sails first; press **P** to take over. **W/S** is the engine, **A/D**
the helm, **1/2/3** the outside, bridge and on-foot views, **F1** the settings.
You can also steer with the wheel and levers on the screen, which **Tab** hides and shows.
[Playing](docs/PLAYING.md) has all the controls.

## Documentation

| I want to... | Read |
| --- | --- |
| Sail | [Playing](docs/PLAYING.md) |
| Add my own ship | [Addon Maker's Guide](docs/VESSELS.md) |
| Make a harbour | [Harbours](docs/HARBOURS.md) |
| See what works, what's planned and what's broken | [Trackers](docs/trackers/README.md) |
| Build, test or change the code | [Building and testing](docs/BUILDING.md), then [Architecture](docs/ARCHITECTURE.md) |
| Know where the project is going, and why | [Vision](docs/VISION.md) |
| Know how a part works and how it was checked | [Design notes](docs/design/README.md) |

## Credits and licence

MariSim is free software under the [GNU Affero General Public License, version 3 or later](LICENSE)
(AGPL-3.0-or-later). If you pass on MariSim or a changed version, or let people use a changed version over a
network, you must offer them its source under the same licence. It comes with no warranty.

Imported parts keep their own licences. The ocean renderer comes from
[2Retr0/GodotOceanWaves](https://github.com/2Retr0/GodotOceanWaves) by Ethan Truong (MIT, see
[its licence](licenses/GodotOceanWaves.txt)), whose history is preserved in this repository. The sky uses the
[Prague sky model](https://cgg.mff.cuni.cz/publications/skymodel-2021/) (Wilkie et al. 2021,
Apache-2.0). [Third-party code and data](docs/THIRD_PARTY.md) lists every component, its licence
and what was changed.
