# Performance benchmarks, separate from the functional tests. See docs/BENCHMARKS.md.
#   nix run <flake>#bench       time the core and the graphics on this machine, against the last run
#   nix-build -A benchCheck     fails if the core needs clearly more CPU instructions than
#                               native/bench/baseline.tsv says
#   nix-build -A benchCounts    the counts of this version, to copy into baseline.tsv
{ pkgs, godot, gameData, withGraphics }:
let
  lib = pkgs.lib;

  # Percent a workload's instruction count may grow before the check fails. The counts repeat
  # exactly; this leaves room for harmless edits.
  tolerance = 5;

  benchCore = pkgs.stdenv.mkDerivation {
    pname = "marisim-bench-core";
    version = "0.1.0";
    src = lib.fileset.toSource {
      root = ../native;
      fileset = lib.fileset.unions [ ../native/src/ocean ../native/src/physics ../native/bench/bench_core.cpp ];
    };
    buildInputs = [ pkgs.valgrind.dev ]; # valgrind/callgrind.h: does nothing outside valgrind
    buildPhase = ''
      runHook preBuild
      for f in src/ocean/*.cpp src/physics/*.cpp bench/bench_core.cpp; do echo "$f"; done \
        | xargs -P "$NIX_BUILD_CORES" -I{} sh -c \
          '$CXX -std=c++17 -O2 -fno-exceptions -Wall -Wextra -Werror -Isrc -c "$1" -o "$(basename "$1" .cpp).o"' _ {}
      $CXX *.o -o bench_core
      runHook postBuild
    '';
    installPhase = "install -Dm755 -t $out/bin bench_core";
  };

  # Instructions per workload. Independent of the machine's speed and load; the settings below
  # also stop glibc from picking different maths and memory routines on different processors.
  benchCounts = pkgs.runCommand "marisim-bench-counts" { nativeBuildInputs = [ pkgs.valgrind ]; } ''
    mkdir work && cd work
    export GLIBC_TUNABLES=glibc.cpu.hwcaps=-AVX_Fast_Unaligned_Load,-AVX,-AVX2,-FMA,-FMA4,-AVX512F,-AVX512VL,-AVX512BW,-ERMS,-FSRM,-SSE4_1,-SSE4_2,-SSSE3:glibc.cpu.x86_non_temporal_threshold=0x1000000:glibc.cpu.x86_rep_movsb_threshold=0x1000000:glibc.cpu.x86_rep_stosb_threshold=0x1000000
    valgrind --tool=callgrind --instr-atstart=no --callgrind-out-file=out ${benchCore}/bin/bench_core --count
    mkdir $out
    for f in $(ls out.* | sort -t. -k2 -n); do
      awk -F': ' '/^desc: Trigger: Client Request/ { name = $NF } /^totals/ { if (name) print name "\t" $2 }' "$f"
    done > $out/counts.tsv
    test -s $out/counts.tsv
    cat $out/counts.tsv
  '';

  benchCheck = pkgs.runCommand "marisim-bench-check" { } ''
    mkdir $out
    awk -F'\t' -v tolerance=${toString tolerance} -f ${../native/bench/compare.awk} \
      ${../native/bench/baseline.tsv} ${benchCounts}/counts.tsv | tee $out/report.txt
    exit "''${PIPESTATUS[0]}"
  '';

  # rev: which version this is, shown beside the results.
  mkBench = rev: pkgs.writeShellApplication {
    name = "marisim-bench";
    runtimeInputs = [ godot pkgs.coreutils pkgs.gawk ];
    text = ''
      usage() {
        cat <<'EOT'
      usage: marisim-bench [--core] [--frames N]
        Times the physics and the graphics on this machine and compares with the last run.
        --core      physics only (a few seconds, opens no window)
        --frames N  frames measured per scene and lighting preset (default 300)
      EOT
      }
      graphics=1
      extra=()
      while [ $# -gt 0 ]; do
        case "$1" in
          -h|--help) usage; exit 0 ;;
          --core) graphics=0; shift ;;
          --frames|--warmup|--scene|--level)
            [ $# -ge 2 ] || { usage >&2; exit 2; }
            extra+=("$1" "$2"); shift 2 ;;
          *) echo "marisim-bench: unknown argument: $1" >&2; usage >&2; exit 2 ;;
        esac
      done
      state="''${XDG_STATE_HOME:-$HOME/.local/state}/marisim/bench"
      mkdir -p "$state"
      now="$(mktemp -d)"
      trap 'rm -rf "$now"' EXIT

      echo "MariSim ${rev}: timing the physics..."
      ${benchCore}/bin/bench_core --tsv 2>/dev/null | awk -F'\t' '{ print $1 "\t" $2 "\tms" }' > "$now/result"
      if [ "$graphics" = 1 ]; then
        echo "Timing the graphics. A window opens; leave it alone until it closes..."
        # A fixed sky, and settings kept apart from the game's, so every run draws the same.
        draw() { # draw <result file> <godot and script options>...
          out="$1"; shift
          if ! MARISIM_SKY_DATASET=/nonexistent XDG_DATA_HOME="$state/godot" \
              ${lib.getExe withGraphics} godot4 --path ${gameData}/share/marisim -s ${../bench/graphics.gd} \
                --windowed --resolution 1920x1080 --disable-vsync --audio-driver Dummy \
                "$@" > "$now/log" 2>&1 || [ ! -s "$out" ]; then
            tail -n 40 "$now/log" >&2
            echo "marisim-bench: the graphics benchmark failed" >&2; exit 1
          fi
          cat "$out" >> "$now/result"
        }
        # First as a player gets it, in real time; then every preset, frame by frame.
        draw "$now/play" -- --out "$now/play" --play 8
        draw "$now/graphics" --fixed-fps 60 -- --out "$now/graphics" "''${extra[@]}"
        grep -E '^graphics card:' "$now/log"
      fi

      # Compare with the newest earlier run, then keep this one.
      last="$(find "$state" -maxdepth 1 -name '*.tsv' | sort | tail -n 1)"
      [ -z "$last" ] || echo "Compared with $(basename "$last" .tsv):"
      awk -F'\t' '
        FILENAME == ARGV[1] && ARGC > 2 { old[$1] = $2; next }
        {
          printf "  %-38s %10.3f %-6s", $1, $2, $3
          if (($1 in old) && old[$1] > 0) printf " %+7.1f%%", 100 * ($2 / old[$1] - 1)
          print ""
        }' ''${last:+"$last"} "$now/result"
      saved="$state/$(date +%Y-%m-%d-%H%M%S)-${rev}.tsv"
      cp "$now/result" "$saved"
      echo "Saved as $saved"
    '';
  };
in
{
  inherit benchCore benchCounts benchCheck mkBench;
}
