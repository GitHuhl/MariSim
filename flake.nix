{
  description = "MariSim - maritime simulator (Godot 4 + C++ GDExtension)";

  inputs = {
    # Stable channel. Godot here is 4.6.x; keep `apiVersion` below in step with it.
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
      lib = pkgs.lib;

      godot = pkgs.godot_4;
      apiVersion = lib.versions.majorMinor godot.version;

      # Software Vulkan (Mesa lavapipe) for running the GPU ocean without a GPU.
      lavapipeIcd = "${pkgs.mesa}/share/vulkan/icd.d/lvp_icd.x86_64.json";

      sconsFlags = [ "api_version=${apiVersion}" "platform=linux" "arch=x86_64" ];

      # Pure build of the GDExtension; `nix flake check` builds it.
      native = pkgs.stdenv.mkDerivation {
        pname = "marisim-native";
        version = "0.1.0";
        src = lib.fileset.toSource {
          root = ./native;
          fileset = lib.fileset.unions [ ./native/SConstruct ./native/src ];
        };
        nativeBuildInputs = [ pkgs.scons pkgs.python3 ];
        buildPhase = ''
          runHook preBuild
          cp -r --no-preserve=mode ${godot-cpp} godot-cpp
          scons -j$NIX_BUILD_CORES ${lib.escapeShellArgs sconsFlags} \
            target=template_debug godot_cpp=$PWD/godot-cpp
          runHook postBuild
        '';
        installPhase = ''
          runHook preInstall
          install -Dm644 -t $out/lib bin/*.so
          runHook postInstall
        '';
      };

      # Pure C++ unit tests for native/src/ocean (no Godot needed).
      oceanTests = pkgs.stdenv.mkDerivation {
        pname = "marisim-ocean-tests";
        version = "0.1.0";
        src = lib.fileset.toSource {
          root = ./native;
          fileset = lib.fileset.unions [ ./native/src/ocean ./native/tests ];
        };
        buildPhase = ''
          runHook preBuild
          $CXX -std=c++17 -O2 -fno-exceptions -Wall -Wextra -Werror -Isrc \
            src/ocean/*.cpp tests/test_ocean.cpp -o test_ocean
          ./test_ocean | tee test_ocean.log
          runHook postBuild
        '';
        installPhase = ''
          install -Dm644 test_ocean.log $out/test_ocean.log
        '';
      };

      # Smoke test without a GPU, on lavapipe under Xvfb. Imports the project,
      # checks the GDExtension loads, compares the CPU ocean against the GPU
      # render texel by texel, and renders the main scene and the buoy scene to
      # frames in $MARISIM_SMOKE_OUT (default ./smoke-out). Fails on any
      # script/shader/engine error. If native/bin has no library yet, the
      # Nix-built one is installed there (a local scons build is never replaced).
      smoke = pkgs.writeShellApplication {
        name = "marisim-smoke";
        runtimeInputs = [ godot pkgs.xvfb-run pkgs.gnugrep pkgs.coreutils ];
        text = ''
          project="''${1:-$PWD}"
          frames="''${2:-120}"
          out="''${MARISIM_SMOKE_OUT:-$PWD/smoke-out}"
          log="$(mktemp)"
          mkdir -p "$out"
          export VK_DRIVER_FILES=${lavapipeIcd}
          export VK_ICD_FILENAMES=${lavapipeIcd}
          gd() {
            xvfb-run -a -s "-screen 0 1280x720x24" \
              godot4 --path "$project" --rendering-driver vulkan --audio-driver Dummy "$@"
          }

          # Not --headless: @tool scripts (the ocean) need a RenderingDevice.
          echo ">> importing $project"
          gd --import 2>&1 | tee "$log"

          lib="$project/native/bin/libmarisim.linux.template_debug.x86_64.so"
          if [ ! -e "$lib" ]; then
            echo ">> no local native build; installing the Nix-built library"
            install -Dm644 ${native}/lib/libmarisim.linux.template_debug.x86_64.so "$lib"
          fi

          echo ">> loading GDExtension"
          godot4 --headless --path "$project" -s res://tests/native_smoke.gd 2>&1 | tee -a "$log"

          echo ">> comparing CPU ocean with GPU render"
          gd -s res://tests/ocean_gpu_vs_cpu.gd 2>&1 | tee -a "$log"

          echo ">> rendering main scene for $frames frames (lavapipe) -> $out"
          gd --resolution 1280x720 --fixed-fps 30 --quit-after "$frames" \
            --write-movie "$out/frame.png" 2>&1 | tee -a "$log"

          echo ">> rendering buoy scene (CPU-sampled heights on GPU water) -> $out/buoys"
          mkdir -p "$out/buoys"
          gd --resolution 1280x720 --fixed-fps 30 --quit-after "$frames" \
            --write-movie "$out/buoys/frame.png" res://tests/ocean_buoys.tscn 2>&1 | tee -a "$log"

          # Ignored: the ambient audio loops' WAV playbacks are still referenced
          # when --quit-after exits on the dummy audio driver (exit-time only).
          if grep -E "SCRIPT ERROR|Parse Error|SHADER ERROR|^ERROR:|MariSimNative not registered" "$log" \
              | grep -v "resources still in use at exit"; then
            echo ">> FAIL: errors above"; exit 1
          fi
          echo ">> OK"
        '';
      };
    in
    {
      packages.${system} = {
        inherit native smoke;
        default = native;
      };

      apps.${system}.smoke = {
        type = "app";
        program = lib.getExe smoke;
      };

      checks.${system} = {
        inherit native;
        ocean-tests = oceanTests;
      };

      devShells.${system}.default = pkgs.mkShell {
        packages = [
          godot
          smoke
          pkgs.scons
          pkgs.python3
          pkgs.clang-tools # clangd
          pkgs.gdb
          pkgs.vulkan-tools
          pkgs.xvfb-run
        ];

        GODOT_API_VERSION = apiVersion;
        LAVAPIPE_ICD = lavapipeIcd;

        # SCons writes generated bindings into the godot-cpp tree, so give it a
        # writable copy (hidden dir: Godot's importer skips it).
        shellHook = ''
          gcpp="$PWD/native/.godot-cpp"
          if [ "$(cat "$gcpp/.nix-src" 2>/dev/null)" != "${godot-cpp}" ]; then
            rm -rf "$gcpp"
            cp -r --no-preserve=mode ${godot-cpp} "$gcpp"
            echo "${godot-cpp}" > "$gcpp/.nix-src"
          fi
          export GODOT_CPP_PATH="$gcpp"
          echo "MariSim shell: Godot ${godot.version}, godot-cpp api_version=${apiVersion}"
          echo "  build native:  (cd native && scons)"
          echo "  smoke test:    marisim-smoke"
        '';
      };
    };
}
