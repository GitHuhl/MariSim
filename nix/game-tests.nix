# Tests of the game in Godot, one Nix build per test, so they need no checkout setup, run side by
# side and are only repeated when something they use changes. The build fails if the test fails.
#
#   nix-build -A gameTests.quick      no rendering, or a few frames
#   nix-build -A gameTests.scenes     the rendered test scenes (slow without a GPU)
#   nix-build -A gameTests.harbour    one of them; its log is in result/log
#
# Rendering is on lavapipe (software Vulkan). `marisim-smoke` runs these too, and also writes
# frames to look at.
{ pkgs, godot, native }:
let
  lib = pkgs.lib;
  icd = "${pkgs.mesa}/share/vulkan/icd.d/lvp_icd.x86_64.json";

  source = lib.fileset.toSource {
    root = ../.;
    fileset = lib.fileset.unions [
      ../project.godot
      ../icon.svg
      ../icon.svg.import
      ../main.gd
      ../main.gd.uid
      ../main.tscn
      ../addons
      ../assets
      ../scenes
      ../vessels
      ../harbours
      ../tests
      ../tools
      ../native/marisim.gdextension
      ../native/marisim.gdextension.uid
    ];
  };

  # `gd` runs Godot on the project in $PWD with a private X display (Xvfb picks a free number
  # itself: xvfb-run -a can pick the same one twice when several tests start together). `check`
  # fails on any script, shader or engine error in the log, even if Godot exits with 0.
  setup = ''
    export HOME="$TMPDIR/home"
    mkdir -p "$HOME"
    export VK_DRIVER_FILES=${icd} VK_ICD_FILENAMES=${icd}
    mkfifo "$TMPDIR/display"
    Xvfb -displayfd 3 -screen 0 1280x720x24 3>"$TMPDIR/display" 2>"$TMPDIR/xvfb.log" &
    xvfb=$!
    trap 'kill $xvfb 2>/dev/null || true' EXIT
    read -r number <"$TMPDIR/display"
    export DISPLAY=":$number"
    log="$TMPDIR/log"
    gd() {
      godot4 --path "$PWD" --rendering-driver vulkan --audio-driver Dummy "$@" 2>&1 | tee -a "$log"
    }
    check() {
      # Ignored: audio playbacks still referenced when a test quits (exit-time only).
      if grep -E "SCRIPT ERROR|Parse Error|SHADER ERROR|^ERROR:" "$log" | grep -v "resources still in use at exit"; then
        echo "errors in the log (above)"
        exit 1
      fi
    }
  '';

  tools = [ godot pkgs.xorg.xorgserver ];

  # The project with the native library in place, imported.
  imported = pkgs.runCommand "marisim-test-project" { nativeBuildInputs = tools; } ''
    set -o pipefail
    ${setup}
    cp -r --no-preserve=mode ${source} "$TMPDIR/project"
    cd "$TMPDIR/project"
    install -Dm644 -t native/bin ${native}/lib/*.so
    gd --import # not --headless: the ocean's @tool scripts need a RenderingDevice
    check
    cp -r . $out
  '';

  test = name: script: pkgs.runCommand "marisim-test-${name}" { nativeBuildInputs = tools; } ''
    set -o pipefail
    ${setup}
    cp -r --no-preserve=mode ${imported} "$TMPDIR/project"
    cd "$TMPDIR/project"
    ${script}
    check
    install -Dm644 "$log" $out/log
  '';

  script = name: test name "gd --headless -s res://tests/${name}.gd";
  gpuScript = name: test name "gd --fixed-fps 30 --resolution 640x360 -s res://tests/${name}.gd";
  scene = name: test name "gd --fixed-fps 30 --resolution 640x360 res://tests/${name}.tscn";

  quick = {
    native_smoke = script "native_smoke";
    vessel_smoke = script "vessel_smoke";
    vessel_orientation = script "vessel_orientation";
    vessel_propellers = script "vessel_propellers";
    vessel_outboards = script "vessel_outboards";
    vessel_rudders = gpuScript "vessel_rudders";
    ship_cameras = script "ship_cameras";
    slice_headless = script "slice_headless";
    handover_headless = script "handover_headless";
    vessel_check = test "vessel_check" ''
      gd --headless -s res://tools/vessel_tool.gd -- check \
        "$PWD/vessels/marisim.demo_coaster" "$PWD/tests/data/bare_coaster.glb"
    '';
    ocean_gpu_vs_cpu = gpuScript "ocean_gpu_vs_cpu";
    wake_waves_gpu = gpuScript "wake_waves_gpu";
    obstacles_gpu = gpuScript "obstacles_gpu";
    restart = gpuScript "restart";
    vessel_reload = test "vessel_reload" ''
      gd --fixed-fps 30 --resolution 640x360 -s res://tests/vessel_reload.gd
      sed -i '/^ERROR: open_ocean: My Ship/d' "$log" # it breaks the ship's file on purpose
    '';
    vessel_init = test "vessel_init" ''
      ship="$TMPDIR/ship"
      gd --headless -s res://tools/vessel_tool.gd -- init "$PWD/tests/data/blender_ship.glb" "$ship"
      gd --headless -s res://tools/vessel_tool.gd -- check "$ship" >"$TMPDIR/report"
      grep "bow: *model +z axis" "$TMPDIR/report"
      grep "propulsion: *single screw" "$TMPDIR/report"
      gd --headless -s res://tools/vessel_tool.gd -- init "$PWD/tests/data/blender_outboards.glb" "$TMPDIR/boat"
      gd --headless -s res://tools/vessel_tool.gd -- check "$TMPDIR/boat" >"$TMPDIR/report"
      grep "propulsion: *outboard1" "$TMPDIR/report" # her motors, and no propeller besides
    '';
    # A frame rate that isn't a multiple of the physics rate, on purpose.
    surface_sync = test "surface_sync"
      "gd --fixed-fps 48 --resolution 640x360 res://tests/surface_sync.tscn";
    time_speed = scene "time_speed";
  };

  # Not here: the sky scene, which needs the 103 MB sky dataset (marisim-smoke runs it).
  scenes = lib.genAttrs [
    "far_waves"
    "harbour"
    "hud"
    "hull_float"
    "open_ocean"
    "ship_waves"
    "slice"
    "vessels"
    "wake"
  ] scene // {
    ship_waves_low = test "ship_waves_low" ''
      export MARISIM_WAVES_LOW=1
      gd --fixed-fps 30 --resolution 640x360 res://tests/ship_waves.tscn
    '';
  };

  group = name: tests: pkgs.linkFarm "marisim-tests-${name}" tests;
in
quick // scenes // {
  quick = group "quick" quick;
  scenes = group "scenes" scenes;
  all = group "all" (quick // scenes);
}
