# MariSim — notes for Claude

- Design, build order and decisions: `docs/PLAN.md`. Update its Status / Changes-to-upstream sections when finishing a step or touching imported 2Retr0 code.
- The author runs NixOS (stable channel). **All builds and runs go through the flake** — `nix develop`, `nix build`, `nix flake check`, `nix run .#smoke`. Never install or use a host (non-Nix) compiler, Godot binary, or toolchain.
- Before pushing: `nix flake check` and `nix develop -c marisim-smoke` must pass. The smoke test renders on lavapipe, so it works without a GPU; inspect a frame in `smoke-out/` for visual changes.
- Native code: `native/` (godot-cpp, SCons). In the dev shell: `cd native && scons`.
- Physics must stay deterministic (fixed step, seeded RNG; no frame-time dependence).
- Keep 2Retr0's MIT `LICENSE` and attribution intact.
- Work happens directly on `main`.
