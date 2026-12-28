# Known problems

16 open. Each says how it is known: **seen** (reproduced or measured) or **read** (found in the
code, not yet observed). Missing features are in the [simulation](simulation.md) and
[feature](features.md) trackers instead.

## Sea and picture

### Short waves jitter after about a day

*Read.*

The GPU gets wave time as a 32-bit number, which gets too coarse for short waves after about a day of
simulated time.

### The wind sound fades as the wind rises

*Read.*

`main.gd` turns the wind loop down, from +5 to −30 dB, as wind speed goes up. The ocean loop goes the
right way.

### Waves run against the wind

*Seen. Fix held back until the drift problem is solved.*

The sea travels upwind, about 180° wrong, in the picture and the physics alike. Turning it round alone
would push a ship astern at full ahead in a gale, because
[waves carry a ship along too fast](#waves-carry-a-ship-along-too-fast).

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

### Waves carry a ship along too fast

*Seen. Cause found, fix tried only in a test program.*

With the engine stopped, and wind and the separate drift force switched off, waves carry the demo
coaster along at 2.4 to 2.5 kn when they are 1.5 m high, and at 3.6 to 6.9 kn when they are 3.3 m high.

Some drift is real. In regular waves of about the ship's own length, though, a stopped 60 m hull
takes in all the wave energy passing over a width of about 70 m. She is 12 m wide, and theory for
simple floating bodies puts the limit near 20 to 30 m at those lengths. The push is that energy
divided by the wave speed. With damping switched off it disappears.

There are two causes, both in `hydro.cpp`:

- Wave pressure does not fade with depth, so short waves move the hull too much.
- Damping is worked out against still water instead of the water moving in the wave.

Correcting both in the test program cut the push by 70 to 76 % in those waves. In mixed seas it cut
the drift by about a third to a half. How fast a real ship of this size drifts has not been checked.

## Building and sharing

### The vessel tool fails before the first import

*Seen.*

In a fresh clone, `marisim-vessel` prints a page of script errors ("VesselPack not declared") because
Godot hasn't scanned the project yet. Run `godot4 --path . --import` once first.

### The sky dataset comes from Google Drive

*Seen.*

`nix-shell`, the unit tests and the smoke test all download it. Where Google Drive is blocked, none of
them work, although only the sky needs the file. The game itself starts without it, with the fixed
panorama.
[Building](../BUILDING.md#the-sky-dataset) has a way round it.

### Licences to settle before a release

*Read.*

`addons/imgui-godot/` lacks its licence file (MIT, Patrick Dawson). The terms for passing on the sky
dataset need checking with its authors.
