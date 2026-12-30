# Adding user vessels into the game

You need a 3D model of the ship as a `.glb` file (glTF 2.0; Blender exports it). MariSim works out
the rest, and you replace its guesses with real numbers where you have them. No compiling and no
Godot editor.

This page describes what works today. Doing the same in an editor instead of text files is
[planned](trackers/features.md#user-vessels-and-environments), and the file format is expected to
change with it.

> [!WARNING]
> Only install ship folders from people you trust. A ship's `.cfg` file
> [can run hidden code](trackers/known-problems.md#ship-files-can-run-code) when MariSim reads it.

## Quick start

The ship checker still needs a [built clone](BUILDING.md#inside-the-shell) with its assets imported. From
its folder:

```sh
nix-shell
marisim-vessel init ~/models/my_ship.glb
```

This copies the model into a new folder, `~/.local/share/marisim/vessels/my_ship/`, and writes two
text files next to it. The report tells you what it measured and what it guessed:

```
My Ship (local.my_ship)
  model:         my_ship.glb
  physics hull:  lofted from the visual model (add a 'physics_hull' mesh to control it); 960 triangles, closed: yes
  dimensions:    L 60.0 m, B 12.0 m, D 7.0 m (keel to deck), model height 19.0 m
  bow:           model +x axis
  loading:       draft 3.83 m, displacement 1694 t, KG 4.40 m, GM 0.96 m, roll period 9.3 s
  estimated:     draft, centre_of_gravity, gyration (write dynamics.cfg to set them)
  propulsion:    none (drifts)
  ...
  wrote:         vessel.cfg, dynamics.cfg
  result:        OK
```

1. Read the warnings. The usual fixes are `scale` (the model wasn't in metres) and `bow_axis` (the
   ship sails backwards).
2. Edit `dynamics.cfg`. Put in the real draft if you know it, and add an engine and rudder: without a
   [`[propulsion]`](#engines-propulsionname) section she only drifts.
3. Check again: `marisim-vessel check ~/.local/share/marisim/vessels/my_ship`
4. Sail her: start the open-ocean scene and choose her under **F1 > Vessel**.

`init` never overwrites `vessel.cfg` or `dynamics.cfg`. The values it writes are estimates, so
delete any line you'd rather have MariSim keep estimating.

`marisim-vessel list` shows every ship that loads. A ship with errors is left out of the list and
of the game without a message; run `check` on it to see why.

## Where ships live

MariSim looks in these folders. If two ships have the same `id`, the later one wins.

1. `vessels/` in the MariSim folder: the built-in ship
2. `~/.local/share/marisim/vessels/` (or `$XDG_DATA_HOME/marisim/vessels/`): yours
3. A folder given with `--vessels <dir>`, for example
   `nix run github:GitHuhl/MariSim -- ocean --vessels ~/my_ships`

```
my_ship/
├── vessel.cfg        who made it, which model, which way it faces   (optional)
├── dynamics.cfg      how it floats, steers and is powered           (optional)
└── model/my_ship.glb
```

Both text files are optional. A folder with nothing but the `.glb` also loads, on estimates alone.
The built-in ship, [`vessels/marisim.demo_coaster/`](../vessels/marisim.demo_coaster/), is a
complete example.

## `vessel.cfg`

The format is INI-like: sections in brackets, `;` starts a comment, text in quotes.

```ini
[vessel]
format_version=1
id="jdoe.harbour_tug"         ; unique; your name first keeps it so
name="Harbour Tug Stevedore"
author="Jane Doe"
license="CC-BY-4.0"           ; the checker warns if this is missing
version="1.0.0"
category="tug"

[model]
visual="model/tug.glb"
scale=1.0                     ; model units to metres
bow_axis="+z"                 ; model axis the bow points along: +x, -x, +z or -z
; deck_height=4.2             ; where the hull ends, above the keel; detected if left out

[views]                       ; only needed without the matching points in the model
; camera_bridge=Vector3(0, 11.4, 18.6)
; spawn_crew=Vector3(0, 8.4, 12.0)
```

`deck_height` is in model units: it is
[multiplied by `scale`](trackers/known-problems.md#deck-height-is-wrong-when-the-model-is-scaled).

## `dynamics.cfg`

SI units, and degrees for angles. Positions are in the **vessel frame**: metres from a point on the
keel at mid-length and mid-beam, as `Vector3(starboard, up, aft)`. The bow is at negative *aft*.

### Floating: `[hydrostatics]`

| Setting | Meaning | If left out |
| --- | --- | --- |
| `draft` | Metres of hull under water at design load | From `mass`, else 55 % of the hull's depth |
| `mass` | kg. Used only without `draft`. | From the draft and the hull's shape |
| `centre_of_gravity` | Position. Height decides how stiffly she rolls and whether she capsizes. | Placed for a safe GM (stability) and no trim |
| `gm` | GM in metres to aim for. Used only without `centre_of_gravity`. | 8 % of the beam, between 0.3 and 3 m |
| `gyration` | Radii of gyration about the pitch, yaw and roll axes, m | 0.25 L, 0.26 L, 0.38 B |

### Engines: `[propulsion.<name>]`

A ship without any of these sections drifts. The name is yours; use one section per unit.

| `type` | Settings |
| --- | --- |
| `"propeller"` (default) | `diameter` (m), `max_rpm`, `rpm_rate` (rpm per second). Estimated from the ship's length if left out. |
| `"tunnel"`: bow or stern thruster | `position`, `max_thrust` (kN, default 30), `rate` (share of full thrust per second) |
| `"azimuth"`: steerable pod or Z-drive | As for tunnel, plus `turn_rate` (degrees per second) |

- **Twin screws:** two propeller sections with positions either side of the centreline, for example
  `position=Vector3(-2.5, 1.2, 14.5)` and `position=Vector3(2.5, 1.2, 14.5)`. Both take their
  diameter and rpm from the first section.
- **Pods only:** with no propeller section, the helm turns the pods and the levers drive them.
- The game draws a lever for each engine or pod and a slider for each tunnel thruster by itself. There
  is nothing to set for the screen.
- A tunnel thruster loses its effect as the ship speeds up: half at 1 m/s, a fifth at 2 m/s.

```ini
[propulsion.main]
type="propeller"
diameter=2.4
max_rpm=280

[propulsion.bow]
type="tunnel"
position=Vector3(0, 1.5, -26)
max_thrust=30
```

### Steering: `[rudder.<name>]`

`area` (m²), `max_angle` (default 35°) and `rate` (default 2.32° per second). Only the first rudder
section is used.

### Wind: `[wind]`

`lateral_area` and `frontal_area` (m² above the waterline, from the side and from ahead) and
`centre` (position). Measured from the model if left out.

### Fine tuning

`[manoeuvring]` replaces single coefficients of the [MMG model](design/manoeuvring.md), which are
otherwise estimated from the ship's dimensions. Names: `R0 Xvv Xvr Xrr Xvvvv Yv Yr Yvvv Yvvr Yvrr
Yrrr Nv Nr Nvvv Nvvr Nvrr Nrrr mx my Jz tP wP0 k0 k1 k2 xP tR aH xH epsilon kappa lR gamma_neg
gamma_pos xR aspect`.

`[wake]` shapes the foam path astern: `start_width` (m, default 0.7 × beam), `spread` (m per √s,
default 0.3 × beam) and `max_age` (s, default 240).

`[effects]` controls foam, ship waves, smoke and spray:

| Setting | Default | Meaning |
| --- | --- | --- |
| `bow_foam`, `stern_foam`, `side_foam`, `prop_foam` | 2.0, 1.0, 0.06, 0.8 | Foam made per second at each place |
| `prop_diameter` | The propeller's, else 0.35 × hull depth | Width of the propeller wash, m |
| `wake_fraction` | 0.25 | How strongly water under the hull is dragged along |
| `wave_amplitude` | 0.4 | Height of the ship's own waves |
| `wave_source_smoothing` | 0.3 | Higher softens short ship waves |
| `far_waves` | true | Waves that travel far from the ship |
| `smoke` | 1.0 | Amount of smoke for the engines' power. 0 is none, 3 an old, badly run engine. |
| `smoke_width` | From the engines' power | Width of each exhaust pipe, m |
| `spray`, `spray_threshold`, `spray_rate`, `spray_plunge` | true, 1.2 m/s, 120, 1.0 | Lower the threshold for light, fast boats |

## Preparing the model

Set these up by naming objects in Blender. Names ignore upper and lower case.

| Object name | Kind | What it does |
| --- | --- | --- |
| `physics_hull`, or a name ending in `_physics`, `-col`, `-colonly` or `-convcolonly`, or starting with `COL_` | Mesh | The hull used for floating. Never drawn. |
| `camera_bridge` | Empty | The helmsman's eye for the bridge view. On-foot view starts below it. |
| `spawn_crew` | Empty | Start of the on-foot view, if not the bridge. Put it at eye height. |
| `smoke1`, `smoke2` and so on, as many as you like | Empty | Where [smoke](#smoke) comes out: a funnel or an exhaust pipe |
| `walk_collision` (any ending) | Mesh | What people walk on and bump into. Never drawn. |

For an empty, use *Add > Empty > Plain Axes*. Its local **+Y** axis must point where the person
looks, which is usually the bow. Without `camera_bridge` the bridge is guessed at three quarters of
the model's height, a quarter length aft.

### The hull

- **Do nothing** and MariSim wraps a closed hull around the model, from the outermost points at 24
  stations and 10 heights. Open decks, loose parts and interiors are fine.
- **Add a rough `physics_hull`** if superstructure or cargo spoils that shape. If the mesh isn't
  closed, only it is wrapped.
- **Add a closed `physics_hull`** for full control. 200 to 1000 triangles is plenty, 4000 the
  limit. It is used exactly as modelled. Catamarans need this: wrapping turns them into one wide
  hull.

### Walking aboard

People are 1.75 m tall and 0.6 m wide. Make doors at least 0.8 m wide and 1.9 m high, and steps no
higher than 0.45 m (0.15 to 0.25 m looks right). Anything higher is a wall. Without
`walk_collision` the drawn model is walked on. Add one if the model has gaps, glass, thin rails or
ladders.

### Smoke

Put an empty named `smoke1` at the mouth of the funnel, and `smoke2`, `smoke3` and so on at any others.
Smoke leaves from the empty's origin and blows the way its local **+Z** axis (blue) points. A new empty
blows straight up. Tilt it for an exhaust in the side or stern.

- The smoke follows the power the engines are making, thrusters included. A stopped engine makes none.
- All outlets share it equally. Two funnels don't make twice the smoke.
- The wind bends it and carries it off. A strong wind also thins it.
- Big engines smoke more than small ones, by themselves. `smoke` and `smoke_width` under
  [`[effects]`](#fine-tuning) change it for one ship.
- Without an engine there is no smoke, and without a `smoke1` there is none either.

### Drawing

Every surface is drawn from both sides, whatever the material's `doubleSided` setting says. Open hulls,
thin plating and faces that point the wrong way don't disappear from one side.

### Common problems

| What you see | Cause and fix |
| --- | --- |
| The ship sails backwards or sideways | Set `bow_axis`. |
| "hull length ... looks wrong" | The model isn't in metres. Set `scale`. |
| "this loading capsizes" | Lower `centre_of_gravity`, or remove it to have it estimated. |
| Rolls slowly and heavily | GM is small. Lower `centre_of_gravity`. |
| She only drifts | There is no `[propulsion.*]` section. |

## Not supported yet

Paint schemes, sounds, thumbnails, navigation lights, moving parts, mooring points and extra
cameras from the model, zipped ships, and reloading a changed ship without a restart.
[Features](trackers/features.md#user-vessels-and-environments) tracks these. Scripts in a ship
folder are never run.
