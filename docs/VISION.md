# Vision

A maritime simulator in which ship, sea and surroundings really interact, at the cost of a game,
on Linux first.

Two things may be made cheap but never skipped: **realistic wakes** (the V of waves, bow and stern
waves, the turbulent path astern) and **water that reacts to obstacles**.

## Single player first

The aim is a single-player game that works perfectly. Multiplayer is planned for some day but isn't
being worked on. Decisions shouldn't rule it out, and it doesn't change the current course.

## Users make their own ships and environments

MariSim is open source, so anyone who wants to change how the game works can change its code.
Everyone else should be able to make their own ships and environments with minimal hassle, without
knowing the code.

- All supported gameplay features live in the MariSim binaries. A user vessel chooses among them
  and sets their values.
- User files are data, never code, so they are safe to share. Today's ship files
  [don't meet this yet](trackers/known-problems.md#ship-files-can-run-code).
- Behind the scenes everything sits in a strict vessels/environments hierarchy.

[Features](trackers/features.md#user-vessels-and-environments) tracks how far this is.

## Decisions

| Decision | Why |
| --- | --- |
| Custom code must be usable outside Godot | The project may switch engines. New simulation logic goes in plain C++. |
| Godot 4 with Vulkan, for now | Native on Linux, and compute shaders for the ocean |
| Physics is custom, with a fixed step, and owns the clock | Rendering follows it. Results stay repeatable, so problems can be reproduced and tests can compare runs. |
| Large worlds use a floating origin | Physics keeps world positions in double precision and the scene is drawn around the player. A double-precision Godot would mean rebuilding the engine on every update. |
| All builds go through Nix | One pinned toolchain. nixpkgs on the stable channel. |
| Linux only for now | Windows can come later. |
| Demo art stays small | No disproportionately large model files as dependencies |

## Where the simulation is heading

These are goals from the original plan that aren't built. The
[simulation tracker](trackers/simulation.md) has their status.

- **World:** GEBCO depths, OpenStreetMap coastlines, NOAA S-57 charts with buoys and lights, tides
  and currents.
- **Instruments:** radar with sea and rain clutter, AIS, charts, and NMEA output so that OpenCPN
  can connect.
- **Ships:** interaction between ships, damage and flooding.
- **Many ships cheaply:** the player's ship gets the full wake grid. Nearby ships share it.
  Distant ones get only a wake ribbon and wave particles.

Known limit of the approach: waves are linear and breaking is faked, so steep breaking over rocks
isn't simulated.
