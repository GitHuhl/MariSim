# Plain-Nix entry point (no flakes needed):
#   nix-build -A game && ./result/bin/marisim   the game
#   nix-build -A native        GDExtension (pure build)
#   nix-build -A nativeTests   C++ unit tests (build fails if a test fails)
#   nix-build -A benchCheck    fails if the C++ core got slower (docs/BENCHMARKS.md)
#   nix-build -A bench && ./result/bin/marisim-bench
#   nix-build -A smoke && ./result/bin/marisim-smoke
let
  pins = import ./nix/pins.nix;
  pkgs = import pins.nixpkgs { config = { }; overlays = [ ]; };
in
let
  project = import ./nix/project.nix { inherit pkgs; inherit (pins) godot-cpp; };
in
project // {
  # Tests of the game itself, one build each: nix-build -A gameTests.quick (or .all, .harbour, ...)
  gameTests = import ./nix/game-tests.nix { inherit pkgs; inherit (project) godot native; };
}
