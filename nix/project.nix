# Everything MariSim builds, shared by shell.nix / default.nix (plain Nix, what the author
# uses) and flake.nix. Pinned inputs come from flake.lock in both cases (see nix/pins.nix).
{ pkgs, godot-cpp }:
let
  lib = pkgs.lib;

  godot = pkgs.godot_4;
  apiVersion = lib.versions.majorMinor godot.version;

  # Software Vulkan (Mesa lavapipe) for running the GPU ocean without a GPU.
  lavapipeIcd = "${pkgs.mesa}/share/vulkan/icd.d/lvp_icd.x86_64.json";

  sconsFlags = [ "api_version=${apiVersion}" "platform=linux" "arch=x86_64" ];

  # Prague sky model coefficients (Wilkie et al. 2021), ground-level version (103 MB, sea
  # level only, no polarisation), from the authors' link in github.com/PetrVevoda/pragueskymodel.
  # Not in git; pinned by hash. If Google Drive refuses the download, fetch the file by hand and
  # add it: nix-store --add-fixed sha256 PragueSkyModelGround.dat
  skyUrl = "https://drive.usercontent.google.com/download?id=1IflyFZTJxC_N298yXq_2GK4ycIsVJZk6&export=download&confirm=t";
  skySha256 = "76bd619dc6dfcbc900c2996436dd6cf68197c03e3982fe5580f2b109ce1c71c2";
  skyDataset = pkgs.fetchurl {
    name = "PragueSkyModelGround.dat";
    url = skyUrl;
    sha256 = skySha256;
  };

  # Pure build of the GDExtension.
  native = pkgs.stdenv.mkDerivation {
    pname = "marisim-native";
    version = "0.1.0";
    src = lib.fileset.toSource {
      root = ../native;
      fileset = lib.fileset.unions [ ../native/SConstruct ../native/src ../native/thirdparty ];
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

  # Pure C++ unit tests for native/src/{ocean,physics} (no Godot needed).
  # nativeTests.withoutSky leaves out the checks that need the sky dataset, and its download.
  nativeTests = mkNativeTests skyDataset // { withoutSky = mkNativeTests "--no-dataset"; };
  mkNativeTests = sky: pkgs.stdenv.mkDerivation {
    pname = "marisim-native-tests";
    version = "0.1.0";
    src = lib.fileset.toSource {
      root = ../native;
      fileset = lib.fileset.unions [ ../native/src/ocean ../native/src/physics ../native/src/sky ../native/thirdparty ../native/tests ];
    };
    buildPhase = ''
      runHook preBuild
      flags="-std=c++17 -O2 -fno-exceptions -Wall -Wextra -Werror -Isrc"
      $CXX $flags src/ocean/*.cpp tests/test_ocean.cpp -o test_ocean
      $CXX $flags src/ocean/*.cpp src/physics/*.cpp tests/test_physics.cpp -o test_physics
      $CXX $flags src/ocean/*.cpp tests/test_wake_waves.cpp -o test_wake_waves
      # The sky model throws exceptions: it and its wrapper are built with them on.
      $CXX -std=c++17 -O2 -fexceptions -w -c thirdparty/pragueskymodel/PragueSkyModel.cpp -o psm.o
      for f in src/sky/*.cpp; do $CXX ''${flags/-fno-exceptions/-fexceptions} -c "$f" -o "$(basename "$f" .cpp).o"; done
      $CXX $flags tests/test_sky.cpp sky.o astro.o stars.o psm.o -lpthread -o test_sky
      ./test_ocean | tee test_ocean.log
      ./test_physics | tee test_physics.log
      ./test_wake_waves | tee test_wake_waves.log
      ./test_sky ${sky} | tee test_sky.log
      runHook postBuild
    '';
    installPhase = ''
      install -Dm644 -t $out test_ocean.log test_physics.log test_wake_waves.log test_sky.log
    '';
  };

  # Smoke test without a GPU, on lavapipe under Xvfb. Imports the project,
  # checks the GDExtension loads, compares the CPU ocean against the GPU
  # render texel by texel, and renders the main scene, the buoy scene and
  # the floating-hull scene (which asserts the ship floats) and the wake scene
  # (which checks the wake mask against the ribbon model), runs the vessel-pack
  # checker, the vessel-pack scene, the GPU ship-wave test and the ship-wave scene
  # (which checks a real ship's Kelvin and turbulent wake), the obstacle GPU test and
  # the harbour scene (quay reflects, beach absorbs), the vertical slice (physics only, then
  # rendered), writing frames to
  # $MARISIM_SMOKE_OUT (default ./smoke-out). Fails on any
  # script/shader/engine error.
  # withNative (for `nix run`): without a project argument, tests a throwaway copy of the packaged
  # game with the Nix-built library, so it needs no checkout and can't pick up a stale local
  # build. The dev shell's copy tests the checkout and its scons build instead, so a C++ compile
  # error never blocks entering the shell.
  mkSmoke = withNative: pkgs.writeShellApplication {
    name = "marisim-smoke";
    runtimeInputs = [ godot pkgs.xvfb-run pkgs.gnugrep pkgs.coreutils ];
    text = ''
      project="''${1:-${if withNative then "" else "$PWD"}}"
      ${lib.optionalString withNative ''
      # No checkout needed: test a throwaway copy of the packaged game (`nix run <flake>#smoke`).
      if [ -z "$project" ]; then
        project="$(mktemp -d)"
        trap 'rm -rf "$project"' EXIT
        cp -r --no-preserve=mode ${gameData}/share/marisim/. ${testSource}/. "$project"
      fi
      ''}
      frames="''${2:-120}"
      out="''${MARISIM_SMOKE_OUT:-$PWD/smoke-out}"
      log="$(mktemp)"
      mkdir -p "$out"
      # Frames and the movie's audio track land here; keep Godot from importing them.
      touch "$out/.gdignore"
      export VK_DRIVER_FILES=${lavapipeIcd}
      export MARISIM_SKY_DATASET="''${MARISIM_SKY_DATASET:-${skyDataset}}"
      export VK_ICD_FILENAMES=${lavapipeIcd}
      gd() {
        xvfb-run -a -s "-screen 0 1280x720x24" \
          godot4 --path "$project" --rendering-driver vulkan --audio-driver Dummy "$@"
      }

      lib="$project/native/bin/libmarisim.linux.template_debug.x86_64.so"
      if [ ! -e "$lib" ]; then
        ${if withNative then ''
        echo ">> no local native build; installing the Nix-built library"
        install -Dm644 ${native}/lib/libmarisim.linux.template_debug.x86_64.so "$lib"
        '' else ''
        echo ">> FAIL: $lib missing; build it first: (cd native && scons)"; exit 1
        ''}
      fi

      # Not --headless: @tool scripts (the ocean) need a RenderingDevice.
      echo ">> importing $project"
      gd --import 2>&1 | tee "$log"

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

      echo ">> drawn sea vs physics sea: same moment at 48 fps, same height near, far and over a beach"
      gd --resolution 640x360 --fixed-fps 48 res://tests/surface_sync.tscn 2>&1 | tee -a "$log"

      echo ">> the speed of time: ship, sea and sky together at 1x, 10x and paused"
      gd --resolution 640x360 --fixed-fps 30 res://tests/time_speed.tscn 2>&1 | tee -a "$log"

      echo ">> hull scene: ship on physics-driven waves, 7700 km from the origin -> $out/hull"
      mkdir -p "$out/hull"
      gd --resolution 1280x720 --fixed-fps 30 --quit-after 1000 \
        --write-movie "$out/hull/frame.png" res://tests/hull_float.tscn 2>&1 | tee -a "$log"

      echo ">> wake scene: ribbon + slick, mask checked against the model -> $out/wake"
      mkdir -p "$out/wake"
      gd --resolution 1280x720 --fixed-fps 30 --quit-after 1000 \
        --write-movie "$out/wake/frame.png" res://tests/wake.tscn 2>&1 | tee -a "$log"

      echo ">> vessel packs: checker on the demo pack and a bare glb"
      godot4 --headless --path "$project" -s res://tools/vessel_tool.gd -- check \
        "$project/vessels/marisim.demo_coaster" "$project/tests/data/bare_coaster.glb" 2>&1 | tee -a "$log"

      echo ">> vessels scene: packs spawned, collision hull hidden, cfg round trip -> $out/vessels"
      mkdir -p "$out/vessels"
      gd --resolution 1280x720 --fixed-fps 30 --quit-after 1000 \
        --write-movie "$out/vessels/frame.png" res://tests/vessels.tscn 2>&1 | tee -a "$log"

      echo ">> ship waves: GPU solver vs CPU reference, Kelvin angle and wavelength"
      gd -s res://tests/wake_waves_gpu.gd 2>&1 | tee -a "$log"

      echo ">> ship waves scene: demo ship's own Kelvin wake on the water -> $out/ship_waves"
      mkdir -p "$out/ship_waves"
      gd --resolution 1280x720 --fixed-fps 30 --quit-after 1000 \
        --write-movie "$out/ship_waves/frame.png" res://tests/ship_waves.tscn 2>&1 | tee -a "$log"

      echo ">> ship waves with obstacles: GPU vs CPU, quay reflects, beach absorbs"
      gd -s res://tests/obstacles_gpu.gd 2>&1 | tee -a "$log"

      echo ">> far-field waves: wave particles off a quay, GPU map vs CPU -> $out/far_waves"
      mkdir -p "$out/far_waves"
      gd --resolution 1280x720 --fixed-fps 30 --quit-after 1000 \
        --write-movie "$out/far_waves/frame.png" res://tests/far_waves.tscn 2>&1 | tee -a "$log"

      echo ">> vertical slice, physics only: the pilot takes the demo ship to sea and back alongside"
      godot4 --headless --path "$project" -s res://tests/slice_headless.gd 2>&1 | grep -v "^  t " | tee -a "$log"

      echo ">> taking over from the pilot: the tugs stop, and it can carry on afterwards"
      godot4 --headless --path "$project" -s res://tests/handover_headless.gd 2>&1 | tee -a "$log"

      echo ">> ship views: helm viewpoint, walking on deck (walls, jump, overboard)"
      godot4 --headless --path "$project" -s res://tests/ship_cameras.gd 2>&1 | tee -a "$log"

      echo ">> vertical slice rendered: tugs, lines, harbour, wakes at 300x -> $out/slice"
      mkdir -p "$out/slice"
      gd --resolution 1280x720 --fixed-fps 30 --quit-after 1000 \
        --write-movie "$out/slice/frame.png" res://tests/slice.tscn 2>&1 | tee -a "$log"

      echo ">> open ocean: full ahead, weather presets rebuild the physics sea, settings panel -> $out/ocean"
      mkdir -p "$out/ocean"
      gd --resolution 1280x720 --fixed-fps 30 --quit-after 1000 \
        --write-movie "$out/ocean/frame.png" res://tests/open_ocean.tscn 2>&1 | tee -a "$log"

      echo ">> on-screen controls: wheel, levers, keys, taking over from the autopilot -> $out/hud"
      mkdir -p "$out/hud"
      MARISIM_HUD_OUT="$out/hud" gd --resolution 1280x720 --fixed-fps 30 res://tests/hud.tscn 2>&1 | tee -a "$log"

      echo ">> physical sky: Prague sky model through a day (noon to night) -> $out/sky"
      mkdir -p "$out/sky"
      MARISIM_SKY_OUT="$out/sky" gd --resolution 1280x720 res://tests/sky.tscn 2>&1 | tee -a "$log"

      echo ">> harbour scene: ship waves, surf and wake between a quay and a beach -> $out/harbour"
      mkdir -p "$out/harbour"
      gd --resolution 1280x720 --fixed-fps 30 --quit-after 1000 \
        --write-movie "$out/harbour/frame.png" res://tests/harbour.tscn 2>&1 | tee -a "$log"

      # Ignored: the ambient audio loops' WAV playbacks are still referenced
      # when --quit-after exits on the dummy audio driver (exit-time only).
      if grep -E "SCRIPT ERROR|Parse Error|SHADER ERROR|^ERROR:|MariSimNative not registered" "$log" \
          | grep -v "resources still in use at exit"; then
        echo ">> FAIL: errors above"; exit 1
      fi
      echo ">> OK"
    '';
  };

  # The game's own files (no tests or C++ sources), and the tool that sets up user vessels.
  gameSource = lib.fileset.toSource {
    root = ../.;
    fileset = lib.fileset.unions [
      ../project.godot
      ../icon.svg
      ../icon.svg.import
      ../main.gd
      ../main.gd.uid
      ../main.tscn
      ../LICENSE
      ../licenses
      ../native/thirdparty/pragueskymodel/LICENSE.txt
      ../addons
      ../assets
      ../scenes
      ../vessels
      ../harbours
      ../native/marisim.gdextension
      ../native/marisim.gdextension.uid
      ../tools/vessel_tool.gd
    ];
  };

  # What the smoke test needs on top of the game.
  testSource = lib.fileset.toSource {
    root = ../.;
    fileset = lib.fileset.unions [ ../tests ../tools ];
  };

  # The project with the GDExtension in place and Godot's import cache (.godot) already built,
  # so it runs from the read-only Nix store. Importing needs a RenderingDevice (@tool scripts:
  # the ocean), hence lavapipe under Xvfb instead of --headless.
  gameData = pkgs.stdenvNoCC.mkDerivation {
    pname = "marisim-data";
    version = "0.1.0";
    src = gameSource;
    nativeBuildInputs = [ godot pkgs.xvfb-run ];
    buildPhase = ''
      runHook preBuild
      export HOME="$TMPDIR/home"
      mkdir -p "$HOME"
      install -Dm644 -t native/bin ${native}/lib/*.so
      export VK_DRIVER_FILES=${lavapipeIcd} VK_ICD_FILENAMES=${lavapipeIcd}
      xvfb-run -a -s "-screen 0 1280x720x24" \
        godot4 --path "$PWD" --rendering-driver vulkan --audio-driver Dummy --import 2>&1 | tee import.log
      if grep -E "SCRIPT ERROR|Parse Error|SHADER ERROR|^ERROR:" import.log; then
        echo "importing the project failed"; exit 1
      fi
      rm import.log
      runHook postBuild
    '';
    installPhase = ''
      runHook preInstall
      mkdir -p $out/share/marisim
      cp -r . $out/share/marisim
      runHook postInstall
    '';
    dontFixup = true; # prebuilt add-on libraries: keep them as they are in the repository
  };

  # Runs a command with a Vulkan driver that loads. The system's driver comes first (it knows the
  # hardware, and NVIDIA's exists nowhere else), but it is built for the system's glibc: on a system
  # newer than our nixpkgs, or not NixOS, it can refuse to load into our Godot. Then Mesa from our
  # nixpkgs takes over, and lavapipe if there is no graphics card. A driver chosen by the user with
  # VK_DRIVER_FILES or VK_ICD_FILENAMES is left alone.
  withGraphics = pkgs.writeShellApplication {
    name = "marisim-with-graphics";
    runtimeInputs = [ pkgs.vulkan-tools pkgs.gnugrep pkgs.coreutils ];
    text = ''
      # Is there a graphics card (not a software renderer) that Vulkan can open?
      has_card() {
        local devices
        devices="$(timeout 20 vulkaninfo --summary 2>/dev/null)" || true
        grep -qE 'PHYSICAL_DEVICE_TYPE_(INTEGRATED|DISCRETE|VIRTUAL)_GPU' <<< "$devices"
      }
      # Our fonts too: a newer system's font settings make our fontconfig print warnings.
      export FONTCONFIG_FILE=${pkgs.makeFontsConf { fontDirectories = [ pkgs.dejavu_fonts ]; }}
      if [ -z "''${VK_DRIVER_FILES:-}''${VK_ICD_FILENAMES:-}" ] && ! has_card; then
        icds=(${pkgs.mesa}/share/vulkan/icd.d/{radeon,intel,intel_hasvk,nouveau,virtio}_icd.x86_64.json)
        VK_DRIVER_FILES="$(IFS=:; echo "''${icds[*]}")"
        export VK_DRIVER_FILES
        if has_card; then
          echo "marisim: the system's Vulkan driver doesn't load here; using the one that comes with MariSim" >&2
        else
          export VK_DRIVER_FILES=${lavapipeIcd}
          echo "marisim: no graphics card with a working Vulkan driver found; drawing on the processor, which is very slow" >&2
        fi
      fi
      exec "$@"
    '';
  };

  # The game: `nix run` (flake) or `nix-build -A game && ./result/bin/marisim`.
  game = pkgs.writeShellApplication {
    name = "marisim";
    runtimeInputs = [ godot pkgs.coreutils pkgs.curl ];
    text = ''
      usage() {
        cat <<'EOF'
      usage: marisim [harbour|ocean] [--vessels <folder>]
        harbour   the demo harbour, with tugs and mooring lines (default)
        ocean     open sea, with any of your vessels (F1 > Vessel)
        --vessels also look for vessels in this folder
      EOF
      }
      scene=harbour_slice
      case "''${1:-}" in
        harbour) shift ;;
        ocean) scene=open_ocean; shift ;;
      esac
      args=()
      while [ $# -gt 0 ]; do
        case "$1" in
          -h|--help) usage; exit 0 ;;
          --vessels)
            [ $# -ge 2 ] || { usage >&2; exit 2; }
            # Godot runs from the game's own folder: make the path absolute first.
            args+=(--vessels "$(realpath -m -- "$2")"); shift 2 ;;
          *) echo "marisim: unknown argument: $1" >&2; usage >&2; exit 2 ;;
        esac
      done
      # The sky model's data (103 MB) is fetched here, once, and not by the Nix build: if the
      # download fails the game still starts, with the fixed panorama.
      sky="''${XDG_DATA_HOME:-$HOME/.local/share}/marisim/sky/PragueSkyModelGround.dat"
      if [ ! -e "''${MARISIM_SKY_DATASET:-$sky}" ]; then
        echo "marisim: downloading the sky data (103 MB, first start only)..."
        mkdir -p "$(dirname -- "$sky")"
        if curl -fL --connect-timeout 15 --progress-bar -o "$sky.part" '${skyUrl}' \
            && echo "${skySha256}  $sky.part" | sha256sum --check --status; then
          mv "$sky.part" "$sky"
        else
          rm -f "$sky.part"
          echo "marisim: no sky data this time; starting with the fixed sky" >&2
        fi
      fi
      exec ${lib.getExe withGraphics} godot4 --path ${gameData}/share/marisim "res://scenes/$scene.tscn" -- "''${args[@]}"
    '';
  };

  # marisim-vessel: vessel pack checker / initialiser (tools/vessel_tool.gd), headless.
  # `nix run .#vessel` uses the packaged game; the one in the shell uses the checkout.
  mkVesselTool = root: pkgs.writeShellApplication {
    name = "marisim-vessel";
    runtimeInputs = [ godot pkgs.coreutils ];
    text = ''
      root="${root}"
      if [ ! -f "$root/project.godot" ]; then
        echo "marisim-vessel: no MariSim project in '$root' (set MARISIM_ROOT)" >&2; exit 2
      fi
      # Godot runs from the project directory: make the paths after the command absolute first.
      args=("''${@:1:1}")
      for a in "''${@:2}"; do
        case "$a" in --*) args+=("$a") ;; *) args+=("$(realpath -m -- "$a")") ;; esac
      done
      exec godot4 --headless --no-header --path "$root" -s res://tools/vessel_tool.gd -- "''${args[@]}"
    '';
  };
  vesselTool = mkVesselTool "${gameData}/share/marisim";

  smoke = mkSmoke true;
  smokeDev = mkSmoke false;
  shell = pkgs.mkShell {
    packages = [
      godot
      smokeDev
      (mkVesselTool "\${MARISIM_ROOT:-$PWD}")
      pkgs.scons
      pkgs.python3
      pkgs.clang-tools # clangd
      pkgs.gdb
      pkgs.vulkan-tools
      pkgs.xvfb-run
      pkgs.git
    ];

    GODOT_API_VERSION = apiVersion;
    LAVAPIPE_ICD = lavapipeIcd;
    # The game looks here for the sky model's dataset (assets/sky/sky_system.gd).
    MARISIM_SKY_DATASET = skyDataset;

    # SCons writes generated bindings into the godot-cpp tree, so give it a
    # writable copy (hidden dir: Godot's importer skips it).
    shellHook = ''
      root="$(git rev-parse --show-toplevel 2>/dev/null || pwd)"
      gcpp="$root/native/.godot-cpp"
      if [ "$(cat "$gcpp/.nix-src" 2>/dev/null)" != "${godot-cpp}" ]; then
        rm -rf "$gcpp"
        cp -r --no-preserve=mode ${godot-cpp} "$gcpp"
        echo "${godot-cpp}" > "$gcpp/.nix-src"
      fi
      export GODOT_CPP_PATH="$gcpp"
      export MARISIM_ROOT="$root"
      echo "MariSim shell: Godot ${godot.version}, godot-cpp api_version=${apiVersion}"
      echo "  build native:  (cd native && scons)"
      echo "  smoke test:    marisim-smoke"
      echo "  vessel packs:  marisim-vessel list | check <pack> | init <model.glb>"
    '';
  };

  # Performance benchmarks (nix/bench.nix).
  benches = import ./bench.nix { inherit pkgs godot gameData withGraphics; };
in
{
  inherit native nativeTests game gameData withGraphics smoke smokeDev vesselTool shell godot skyDataset;
  inherit (benches) benchCounts benchCheck mkBench;
  bench = benches.mkBench "local";
}
