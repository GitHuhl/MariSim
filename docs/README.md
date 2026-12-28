# MariSim documentation

**For players and ship makers**

- [Playing](PLAYING.md): scenes, controls and settings
- [Adding user vessels into the game](VESSELS.md): from a 3D model to a ship that sails
- [Harbours](HARBOURS.md): the harbour file format

**Trackers** ([overview](trackers/README.md))

- [Simulation completeness](trackers/simulation.md): how fully each part of the real world is simulated
- [Features](trackers/features.md): the program itself, from the renderer to the planned ship editor
- [Known problems](trackers/known-problems.md): bugs and limits, with what is known about each

**For developers**

- [Vision](VISION.md): goals, scope and decisions
- [Building and testing](BUILDING.md): Nix commands, tests, the smoke test
- [Performance benchmarks](BENCHMARKS.md): catching changes that make it slower
- [Architecture](ARCHITECTURE.md): how the program is put together today
- [Design notes](design/README.md): how each part works, and what it was checked against
- [Third-party code and data](THIRD_PARTY.md): licences, and changes to imported code

## Keeping it true

- A change that alters behaviour updates the matching page and tracker row in the same commit.
- Guides describe what the program does now. Planned work goes in the trackers, not the guides.
- Status lives only in the trackers. Other pages link there instead of repeating it.
- Ships and environments that users make are "user vessels" and "user environments".
