# Known problems

13 open. Each says how it is known: **seen** (reproduced or measured) or **read** (found in the
code, not yet observed). Missing features are in the [simulation](simulation.md) and
[feature](features.md) trackers instead.

## Sea and picture

### Half of a hull can be invisible

*Seen. Fix in progress.*

Hull plating is drawn from one side only, so on open models you see straight through the far side.
Until it is fixed, see [Common problems](../VESSELS.md#common-problems).

### Short waves jitter after about a day

*Read.*

The GPU gets wave time as a 32-bit number, which gets too coarse for short waves after about a day of
simulated time.

### The wind sound fades as the wind rises

*Read.*

`main.gd` turns the wind loop down, from +5 to −30 dB, as wind speed goes up. The ocean loop goes the
right way.

## Ships

### The autopilot berths crooked

*Seen.*

`tests/slice_headless.gd` fails, and with it the smoke test. The autopilot returns to the berth, but
stops 16 m along it and 13.7° off the heading, still drifting at 0.12 m/s with slack lines. The test
allows 10 m and 6°. The cause hasn't been looked for.

### Ship files can run code

*Seen, in a separate test project on the same Godot version.*

`vessel.cfg` and `dynamics.cfg` use Godot's ConfigFile format, which can create script objects while a
file is being read. MariSim reads these files for every ship it lists. **Only install ship folders
from people you trust.** The proposed fix is a plain data format:
[Features](features.md#user-vessels-and-environments).

### Broken and duplicate ships disappear without a message

*Read.*

A ship that fails to load is left out of the list. If two have the same `id`, the later one replaces
the earlier. `marisim-vessel check` explains a broken ship. Nothing reports a duplicate.

### Listing ships loads every model

*Read.*

The open-ocean scene fully loads every installed ship at each start, just to show names.

### Deck height is wrong when the model is scaled

*Seen.*

`deck_height` in `vessel.cfg` is multiplied by `scale`, but the setup tool writes it in metres. With
`scale=2.0` and `deck_height=7.0` the hull comes out 14 m deep.

### Estimates are saved as if they were real

*Read.*

`marisim-vessel init` writes its guesses into `dynamics.cfg`, and the checker then no longer lists
them as estimated.

### The reference tanker turns too tightly

*Seen.*

KVLCC2 turns in 2.86 lengths instead of about 3.3, and her zig-zag overshoot is 4.4° instead of about
8°. The equations and coefficients were checked and the cause wasn't found.
[Ship handling](../design/manoeuvring.md#checks) has the figures.

## Building and sharing

### The vessel tool fails before the first import

*Seen.*

In a fresh clone, `marisim-vessel` prints a page of script errors ("VesselPack not declared") because
Godot hasn't scanned the project yet. Run `godot4 --path . --import` once first.

### The sky dataset comes from Google Drive

*Seen.*

`nix-shell`, the unit tests and the smoke test all download it. Where Google Drive is blocked, none of
them work, although only the sky needs the file.
[Building](../BUILDING.md#the-sky-dataset) has a way round it.

### Licences to settle before a release

*Read.*

`addons/imgui-godot/` lacks its licence file (MIT, Patrick Dawson). The terms for passing on the sky
dataset need checking with its authors.
