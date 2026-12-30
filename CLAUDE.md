# MariSim — notes for Claude

- Start at `docs/README.md`. Structure: `docs/ARCHITECTURE.md`. Goals and decisions: `docs/VISION.md`. How parts work: `docs/design/`.
- **Status lives only in `docs/trackers/`.** A change to what is simulated, a feature, or a known problem updates its row and the matching guide in the same commit. No totals in the trackers: pull requests would clash over them. Then run `python3 -I tools/check_docs.py` (in `nix-shell`).
- Guides describe what works now. Planned work goes in the trackers.
- Say "adding user vessels into the game", "user vessels" and "user environments". "Addon" is fine too, as in the Addon Maker's Guide (`docs/VESSELS.md`). Never call them mods.
- The author runs NixOS (stable channel). All builds and runs go through Nix: `nix/project.nix` defines everything, and `shell.nix`/`default.nix` and `flake.nix` wrap it. The author likes `nix run` for building and testing; keep the plain `nix-shell` / `nix-build -A <attr>` forms working too, and document both. Never install or use a host (non-Nix) compiler, Godot binary, or toolchain.
- Before pushing: `nix-build -A nativeTests -A native` and `nix-shell --run marisim-smoke` must pass. The smoke test renders on lavapipe, so it works without a GPU; inspect a frame in `smoke-out/` for visual changes.
- Native code: `native/` (godot-cpp, SCons). In `nix-shell`: `cd native && scons`.
- Custom code must be usable outside Godot: new simulation logic goes in Godot-free C++ (`native/src/{ocean,physics,sky}`) with a unit test.
- Physics must stay deterministic (fixed step, seeded RNG; no frame-time dependence).
- MariSim is AGPL-3.0-or-later (`LICENSE`). Keep 2Retr0's attribution and the notices for imported code in `licenses/` intact. Record changes to imported code in `docs/THIRD_PARTY.md`.
- Work happens directly on `main`.
