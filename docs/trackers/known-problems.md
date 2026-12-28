# Known problems

18 open. Each says how it is known: **seen** (reproduced or measured) or **read** (found in the
code, not yet observed). Missing features are in the [simulation](simulation.md) and
[feature](features.md) trackers instead.

## Sea and picture

### Ocean and ship are slightly out of sync

*Seen. Fix prototyped, waiting for the architecture review.*

The water runs on its own timer, 50 updates a second, and spreads the wave layers over several
frames. At 60 frames per second its main waves move only every second frame, while the ship moves on
every one. The scenes also step physics in a way that never interpolates the ship, so she is drawn
one step behind.

The prototype gives ship and water one shared render time. Measured offsets were zero at 60, 144 and
240 frames per second. Its GPU cost hasn't been measured.

### Distant ships don't sit in the water

*Seen.*

The water shader fades wave height beyond 150 m from the camera, to 35 % at 300 m. Physics doesn't.
In a gale, a ship 300 m away visibly hangs in the air.

### Ship and water disagree in shallow water

*Read.*

The shader flattens waves in water shallower than 6 m. The ship still rides them at full height. The
demo basin is 9 m deep, so this should show only near the beach and shoals.

### Half of a hull can be invisible

*Seen. Fix in progress.*

Hull plating is drawn from one side only, so on open models you see straight through the far side.
Until it is fixed, see [Common problems](../VESSELS.md#common-problems).

### Waves run against the wind

*Seen.*

The sea travels toward where the wind comes from, about 180° the wrong way. It showed with the wind
from two directions, and in each of the two wave layers that move the ship. The picture matches the
physics, so it is wrong on screen too. The likely cause is the sign of the time term in
`spectrum_modulate.glsl`, which came with the imported ocean, and its copy in `wave_field.cpp`.

The demo coaster shows the effect at full ahead. She makes 12.2 kn in calm water. With a gale (preset
5) behind her she makes 0.9 kn, because she is meeting the waves. With the gale ahead she makes
11.0 kn. Each run started with a fresh ship held on a fixed heading, and speed is distance made good
over 3 minutes after 3 minutes of settling.

The wind-driven drift force pushes the right way, so today it works against the waves. Fix the waves
in the shader and the C++ together, or the ship and the picture will disagree.

### Short waves jitter after about a day

*Read.*

The GPU gets wave time as a 32-bit number, which gets too coarse for short waves after about a day of
simulated time.

### The wind sound fades as the wind rises

*Read.*

`main.gd` turns the wind loop down, from +5 to −30 dB, as wind speed goes up. The ocean loop goes the
right way.

## Ships

### Waves carry a ship along too fast

*Seen. Cause not found.*

With the engine stopped, and wind and the separate drift force switched off, the demo coaster is
carried along by the waves at 2.4 kn in a moderate breeze (waves 1.5 m high) and 5.6 to 6.9 kn in a
near gale (3.3 m). That looks several times too fast. No reference figure has been checked yet. The
push comes from the water pressure on the hull. The hull model ignores the water's own motion inside
a wave, which is one place to look.

With waves and wind lined up in a gale, she averages 18.9 kn at full ahead and peaks at 27.9 kn, so
this gets more visible once the wave direction is fixed.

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
