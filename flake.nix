{
  description = "MariSim - maritime simulator (Godot 4 + C++ GDExtension)";

  # The author uses plain Nix (shell.nix / default.nix); this flake is a thin wrapper over the
  # same nix/project.nix. Both pin the inputs below via flake.lock.
  inputs = {
    # Stable channel. Godot here is 4.6.x; the godot-cpp api_version follows it.
    nixpkgs.url = "git+https://github.com/NixOS/nixpkgs?ref=nixos-26.05&shallow=1";

    # godot-cpp v10+ is versioned independently of Godot and targets 4.3+ via `api_version`.
    godot-cpp = {
      url = "git+https://github.com/godotengine/godot-cpp?ref=refs/tags/10.0.0-stable&shallow=1";
      flake = false;
    };
  };

  outputs = { self, nixpkgs, godot-cpp }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
      p = import ./nix/project.nix { inherit pkgs godot-cpp; };
    in
    {
      packages.${system} = {
        inherit (p) native smoke game;
        vessel = p.vesselTool;
        default = p.game;
      };
      # `nix run` starts the game, `nix run .#vessel` sets up and checks user vessels,
      # `nix run .#smoke` is the smoke test, `nix run .#bench` the benchmarks.
      apps.${system} = {
        default = {
          type = "app";
          program = pkgs.lib.getExe p.game;
        };
        vessel = {
          type = "app";
          program = pkgs.lib.getExe p.vesselTool;
        };
        smoke = {
          type = "app";
          program = pkgs.lib.getExe p.smoke;
        };
        bench = {
          type = "app";
          program = pkgs.lib.getExe (p.mkBench (self.shortRev or "local"));
        };
      };
      checks.${system} = {
        inherit (p) native;
        native-tests = p.nativeTests;
        bench = p.benchCheck;
      };
      devShells.${system}.default = p.shell;
    };
}
