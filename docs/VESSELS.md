# Addon Maker's Guide

Everything for adding your own ship to MariSim, on one page. You need [Nix](../README.md#try-it) and a 3D
model of the ship. You don't need a copy of the source code, a compiler or the Godot editor.

- [Quick start](#quick-start): from a `.glb` file to a ship at sea
- [Preparing the model](#preparing-the-model): direction, [object names](#object-names), hull, walking aboard
- [The ship's folder](#the-ships-folder)
- [`vessel.cfg`](#vesselcfg): name, author, model and scale
- [`dynamics.cfg`](#dynamicscfg): draft, [engines](#engines-propulsionname), rudder, wind, foam
- [When something looks wrong](#when-something-looks-wrong)
- [Not supported yet](#not-supported-yet)

Harbours have [their own file format](HARBOURS.md), but the game can't choose a harbour yet.

This page describes what works today. Doing the same in an editor instead of text files is
[planned](trackers/features.md#user-vessels-and-environments), and the file format is expected to
change with it.

> [!WARNING]
> Only install ship folders from people you trust. A ship's `.cfg` file
> [can run hidden code](trackers/known-problems.md#ship-files-can-run-code) when MariSim reads it.

## Quick start

**1. Export the ship from Blender.** Model her in metres with the [Front view showing her
bow](#which-way-she-faces). Then *File > Export > glTF 2.0*, format *glTF Binary (.glb)*, default settings.

**2. Set her up:**

```sh
nix run github:GitHuhl/MariSim#vessel -- init ~/my_ship.glb
```

This copies the model into a new folder, `~/.local/share/marisim/vessels/my_ship/`, and writes two
text files next to it. The report tells you what it measured and what it guessed:

```
My Ship (local.my_ship)
  model:         my_ship.glb
  physics hull:  lofted from the visual model (add a 'physics_hull' mesh to control it); 960 triangles, closed: yes
  dimensions:    L 40.0 m, B 8.0 m, D 4.0 m (keel to deck), model height 8.0 m
  bow:           model +z axis
  loading:       draft 2.20 m, displacement 526 t, KG 1.35 m, GM 0.64 m, roll period 7.6 s
  estimated:     draft, centre_of_gravity, gyration (write dynamics.cfg to set them)
  propulsion:    single screw
  ...
  wrote:         vessel.cfg, dynamics.cfg
  result:        OK
```

**3. Sail her:**

```sh
nix run github:GitHuhl/MariSim -- ocean
```

Press **F1**, choose her under **Vessel** and press **Sail this ship**. The game remembers the choice.
W and S are the engine, A and D the rudder ([all controls](PLAYING.md#controls)).

**4. Improve her.** Edit `dynamics.cfg` in her folder. The real draft, engine and rudder make the biggest
difference.

### Changing her while the game runs

In the open ocean, **F5** restarts at sea with the ship read from disk again:

1. Leave the game open.
2. Export from Blender over the `.glb` in her folder, or edit `vessel.cfg` or `dynamics.cfg`.
3. Press F5 in the game.

To change ships, use **F1 > Vessel**. A new ship folder shows up there after F5. If the built-in ship
appears instead of yours, a file has a mistake: the terminal says which. Fix it and press F5 again.
The harbour always uses the built-in ship.

### Setting her up by hand

`init` is a convenience. You can also keep your ships in a folder of your own. Give each ship her own
folder inside it, such as `~/my_ships/my_ship/`, and put `my_ship.glb` there with these two files:

`vessel.cfg`

```ini
[vessel]
id="yourname.my_ship"
name="My Ship"

[model]
visual="my_ship.glb"
```

`dynamics.cfg`

```ini
[propulsion.main]
type="propeller"
```

Everything you leave out is estimated. Then tell the game where your ships are:

```sh
nix run github:GitHuhl/MariSim -- ocean --vessels ~/my_ships
```

### All the commands

| Command | What it does |
| --- | --- |
| `nix run github:GitHuhl/MariSim -- ocean` | The open sea, with the ships in `~/.local/share/marisim/vessels/` |
| `nix run github:GitHuhl/MariSim -- ocean --vessels ~/my_ships` | The same, with the ships in `~/my_ships` too |
| `nix run --refresh github:GitHuhl/MariSim -- ocean` | The same, with the newest MariSim. Without `--refresh`, Nix can keep using a version up to an hour old. |
| `nix run github:GitHuhl/MariSim#vessel -- init ~/my_ship.glb` | Sets up a ship |
| `nix run github:GitHuhl/MariSim#vessel -- check ~/my_ships/my_ship` | The same report for a ship you already have. A `.glb` file works too. |
| `nix run github:GitHuhl/MariSim#vessel -- list` | Every ship in the usual places. Add `--vessels ~/my_ships` for yours. |
| `nix run github:GitHuhl/MariSim#vessel -- init ~/my_ship.glb ~/my_ships/my_ship` | Sets her up in a folder of your choice |

`init` never overwrites `vessel.cfg` or `dynamics.cfg`, but it does replace the model. The values it
writes are estimates, so delete any line you'd rather have MariSim keep estimating.

## Preparing the model

### Which way she faces

In Blender, model the ship so that the **Front view (numpad 1) shows her bow** and the Back view her
stern. She then lies along the green Y axis, bow toward −Y. Export with the default settings and she
sails the right way round, with nothing to set.

In Front view you look at her from ahead, so her port side is on your right (+X).

Other programs: glTF calls this direction +Z. A model that lies along X has no agreed front, so MariSim
takes the finer end as the bow. If that's wrong, set [`bow_axis`](#vesselcfg).

### Object names

Set these up by naming objects in Blender. Names ignore upper and lower case.

| Object name | Kind | What it does |
| --- | --- | --- |
| `physics_hull`, or a name ending in `_physics`, `-col`, `-colonly` or `-convcolonly`, or starting with `COL_` | Mesh | The hull used for floating. Never drawn. |
| `camera_bridge` | Empty | The helmsman's eye for the bridge view. On-foot view starts below it. |
| `spawn_crew` | Empty | Start of the on-foot view, if not the bridge. Put it at eye height. |
| `smoke1`, `smoke2` and so on, as many as you like | Empty | Where [smoke](#smoke) comes out: a funnel or an exhaust pipe |
| `walk_collision` (any ending) | Mesh | What people walk on and bump into. Never drawn. |
| `prop1`, `prop2`, `prop3` and so on | Mesh | A [propeller](#propellers) with its own engine. As many as you like. |
| `outboard1`, `outboard2` and so on | Mesh | An [outboard motor](#outboards) that steers by turning. |
| `rudder1`, `rudder2` and so on | Mesh | A [rudder](#rudders). Works with or without an engine. |

For an empty, use *Add > Empty > Plain Axes*. For the two viewpoints, its local **+Y** axis must point where the person
looks. A new empty looks toward the stern, so to look ahead turn it half round: *R*, *Z*, *180*.
Without `camera_bridge` the bridge is guessed at three quarters of the model's height, a quarter length
aft.

### The hull

- **Do nothing** and MariSim wraps a closed hull around the model, from the outermost points at 24
  stations and 10 heights. Open decks, loose parts and interiors are fine.
  Sides that differ by less than a twentieth of the beam are made equal, so she floats upright.
- **Add a rough `physics_hull`** if superstructure or cargo spoils that shape. If the mesh isn't
  closed, only it is wrapped.
- **Add a closed `physics_hull`** for full control. 200 to 1000 triangles is plenty, 4000 the
  limit. It is used exactly as modelled. Catamarans need this: wrapping turns them into one wide
  hull.

### Propellers

Make each propeller an object of its own named `prop1`, `prop2` and so on, with its **origin on the shaft,
at the centre of the blades** (*Object > Set Origin*). Each one gets an engine, a lever on the screen, and
turns with that engine around its origin. You don't write positions anywhere.

- **Shaft line:** the object's own Y axis, so a propeller facing along the ship needs nothing. For a sloping
  shaft, rotate the object and don't apply the rotation. If you built it lying flat and stood it up by
  rotating the object, that works too: MariSim takes whichever of its axes points most nearly along the ship.
- **Direction:** read from the slant of the blades, so that they push her ahead. Without slanted blades,
  port propellers turn anticlockwise seen from astern and the others clockwise.
- **Size and speed:** the diameter is measured from the mesh. Full speed in rpm is chosen so that all of them
  together drive her as fast as one propeller typical for her length. A
  [`[propulsion]`](#engines-propulsionname) section can set `diameter`, `max_rpm` and `rpm_rate` for all of them.
- **An empty** works in place of a mesh, for an engine without a visible propeller.
- Anything parented to the object turns with it.

`check` lists every propeller it found, with its position, size and direction.

### Outboards

Name each motor `outboard1`, `outboard2` and so on, with its **origin on the swivel** and one of its axes
upright. Parent its propeller to it, named `prop1` and so on: that propeller belongs to the motor, swings with
it and gets no engine of its own.

In Blender's outliner, a boat with two motors looks like this:

```
hull
clamp1               stays still: any name you like
outboard1            swings; origin on the swivel
└── prop1            spins; origin on its shaft, parented to outboard1
clamp2
outboard2
└── prop2
```

To parent one, select `prop1`, then Shift-select `outboard1`, press *Ctrl P* and choose *Object*. Everything that
should swing with the motor goes under `outboard1` or is part of its mesh.

- The wheel turns the motors, 30° at full helm. There is no separate rudder unless you add one: the
  motors' legs, measured from the mesh below the origin, steer a little even when they are stopped.
- Their thrust is estimated for the top speed of a boat that doesn't plane. Planing isn't simulated.
- Try a small boat in calm weather first (*F1*). Waves of 2 m still
  [carry her along](trackers/known-problems.md#waves-carry-small-boats-along).
- One [`[propulsion.<name>]`](#engines-propulsionname) section with `type="outboard"` can set `max_thrust`,
  `max_angle`, `rate` and `turn_rate` for all of them.

### Rudders

Name each one `rudder1`, `rudder2` and so on, with its **origin on the stock** and one of its axes upright. The
helm turns them, and their area is measured from the mesh. A [`[rudder]`](#steering-ruddername) section can set
`area` (of all together), `max_angle` and `rate`.

- A rudder straight behind a propeller feels its wash, so a short burst ahead against hard rudder swings
  the ship before she gathers way. A rudder between two propellers doesn't.
- A rudder needs no engine: it steers whenever the ship moves through the water, drifting before the wind
  for example.
- Without rudder objects, a ship with engines gets one estimated rudder behind each propeller.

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

## The ship's folder

MariSim looks for ships in these places. If two have the same `id`, the later one wins.

1. The built-in ship
2. `~/.local/share/marisim/vessels/` (or `$XDG_DATA_HOME/marisim/vessels/`): yours
3. A folder given with `--vessels`, for example
   `nix run github:GitHuhl/MariSim -- ocean --vessels ~/my_ships`

Each ship is a folder inside one of those. Name the folder that *holds* the ships, not the ship's own:

```
my_ships/
└── my_ship/
    ├── vessel.cfg        who made it, which model, which way it faces   (optional)
    ├── dynamics.cfg      how it floats, steers and is powered           (optional)
    └── model/my_ship.glb                                      (or beside the .cfg files)
```

Both text files are optional. A folder with nothing but the `.glb` also loads, on estimates alone, but
she has no engine. The built-in ship, [`vessels/marisim.demo_coaster/`](../vessels/marisim.demo_coaster/),
is a complete example.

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
bow_axis="+z"                 ; where the bow points: +z is Blender's Front view, or -z, +x, -x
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

A ship without any of these sections drifts, unless her model has [`prop1`](#propellers). `init` writes one
propeller for you, or a section for the outboards if the model has them. The name is yours; use one section per unit.

| `type` | Settings |
| --- | --- |
| `"propeller"` (default) | `diameter` (m), `max_rpm`, `rpm_rate` (rpm per second). Estimated from the ship's length if left out. |
| `"tunnel"`: bow or stern thruster | `position`, `max_thrust` (kN, default 30), `rate` (share of full thrust per second) |
| `"azimuth"`: steerable pod or Z-drive | As for tunnel, plus `turn_rate` (degrees per second) |
| `"outboard"` | As for azimuth, plus `max_angle` (default 30°). `max_thrust` is estimated if left out. `position` only without [`outboard1`](#outboards) in the model. |

- **Propellers in the model win.** If the model has `prop1` and so on, they decide how many there are and
  where. The first propeller section still sets their diameter and rpm.
- **Several propellers without them in the model:** one propeller section each, with positions, for example
  `position=Vector3(-2.5, 1.2, 14.5)` and `position=Vector3(2.5, 1.2, 14.5)`. All take their diameter and rpm
  from the first section.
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

## When something looks wrong

Run `check` on her folder first: it explains most problems in plain words. A ship with errors is left out
of the game's list, and the terminal you started it from says why.

| What you see | Cause and fix |
| --- | --- |
| She isn't under F1 > Vessel | Her folder must sit *inside* a folder MariSim looks in. Otherwise the terminal says what is wrong with her. |
| The ship sails backwards or sideways | Turn her in Blender so that [Front view shows the bow](#which-way-she-faces), or set `bow_axis`. If `vessel.cfg` has a `bow_axis` line you didn't choose, delete it. |
| "hull length ... looks wrong" | The model isn't in metres. Set `scale`. |
| "this loading capsizes" | Lower `centre_of_gravity`, or remove it to have it estimated. |
| Rolls slowly and heavily | GM is small. Lower `centre_of_gravity`. |
| No smoke | She needs an engine that is running and an object named exactly `smoke1`. `check` lists the smoke points it found. |
| She only drifts | There is no `[propulsion.*]` section, and no `prop1` in the model. |
| A propeller swings around in a circle | Its origin isn't on its shaft: *Object > Set Origin*. `check` warns about this. |

## Not supported yet

Paint schemes, sounds, thumbnails, navigation lights, moving parts other than propellers, outboards and rudders, mooring points and extra
cameras from the model, and zipped ships.
[Features](trackers/features.md#user-vessels-and-environments) tracks these. Scripts in a ship
folder are never run.
