# MariSim — notes for Claude

- Design, build order and decisions: `docs/PLAN.md`. Update its Status / Changes-to-upstream sections when finishing a step or touching imported 2Retr0 code.
- The author runs NixOS (stable channel) and uses **plain Nix, not flakes**: `nix-shell`, `nix-build -A <attr>`. All builds and runs go through Nix (`nix/project.nix` defines everything; `shell.nix`/`default.nix` and `flake.nix` wrap it). Never install or use a host (non-Nix) compiler, Godot binary, or toolchain. Document commands in `nix-shell` / `nix-build` form.
- Before pushing: `nix-build -A nativeTests -A native` and `nix-shell --run marisim-smoke` must pass. The smoke test renders on lavapipe, so it works without a GPU; inspect a frame in `smoke-out/` for visual changes.
- Native code: `native/` (godot-cpp, SCons). In `nix-shell`: `cd native && scons`.
- Physics must stay deterministic (fixed step, seeded RNG; no frame-time dependence).
- Keep 2Retr0's MIT `LICENSE` and attribution intact.
- Work happens directly on `main`.
