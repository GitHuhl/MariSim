# Vessel packs: modding design (proposal)

Goal: anyone who can edit a text file, export a glTF from Blender and make folders can add a
vessel. No compiling, no Godot editor, no project rebuild.

**Implemented:** pack loading from folders (or a bare `.glb`), `vessel.cfg` / `dynamics.cfg`
(`[vessel]`, `[model]`, `[hydrostatics]`, `[wake]`, `[effects]`), physics hull from a collision node or lofted
from the model, loading estimated from the hull, collision nodes hidden from rendering,
script detection (never run unless trusted), and the `marisim-vessel` tool (`list`, `check`,
`init`). **Not yet:** propulsion / rudders / MMG (step 9), named attachment nodes, liveries,
glTF extras, preview rendering in the checker, zips, content hashes.
Decided: `.cfg` (ConfigFile) format; scripts off by default.

## Quick start: I only have a .glb

```sh
nix-shell
marisim-vessel init ~/models/my_ship.glb     # -> ~/.local/share/marisim/vessels/my_ship/
```

That copies the model into a new pack folder and writes `vessel.cfg` and `dynamics.cfg` with
everything it worked out: which axis the bow points along, where the deck is, a closed physics
hull lofted from the model, a draft, the mass at that draft, and a centre of gravity giving a
safe GM. The report says what was estimated. Then edit the files (real draft, displacement,
centre of gravity if you know them; `bow_axis` if the bow guess was wrong) and run
`marisim-vessel check <folder>` again. A folder with nothing but the `.glb` in it also loads:
the cfg files are optional, `init` just writes the estimates out so you can see and change them.

For a better physics hull, add a mesh named `physics_hull` to the model (see below).

## Principles

1. **A vessel is a folder.** Drop it into a vessels directory, restart (or hot-reload), it
   appears in the vessel list. A `.zip` of that folder works the same.
2. **Data first, code optional.** A complete, good-looking, correctly-behaving ship needs only
   text files, glTF models and images. Scripts are an optional extra for unusual behaviour.
3. **Sensible defaults from main dimensions.** A modder who knows only length, beam, draft and
   displacement gets a ship that floats, rolls and manoeuvres plausibly. Every coefficient can
   be overridden by those who have real data.
4. **Immediate feedback.** A checker validates a pack and explains problems in plain language
   (unclosed hull, ship would capsize, mass inconsistent with draft, missing texture...).
5. **Our own ships use the same format.** Built-in vessels live in `vessels/` inside the game
   as ordinary packs, so the format is always exercised and every built-in ship is an example.
6. **Physics stays deterministic.** Pack data feeds the C++ physics; scripts can't touch
   physics state except through the same inputs a player has (throttle, rudder, lines...).

## Where packs live

Searched in this order (later entries override earlier ones with the same `id`):

1. `res://vessels/` built-in packs.
2. `$XDG_DATA_HOME/marisim/vessels/` (usually `~/.local/share/marisim/vessels/`).
3. Any directory passed with `--vessels <dir>` (handy while developing a pack).

## Pack layout

```
harbour_tug/
├── vessel.cfg            identity, files, loading            (required)
├── dynamics.cfg          everything the physics needs        (required, can be tiny)
├── model/
│   ├── tug.glb           visual model, glTF 2.0 (.glb, or .gltf + .bin + images)
│   └── tug_physics.glb   closed low-poly physics hull         (optional: "auto")
├── textures/             only if the glTF references external images
├── liveries/             optional colour schemes (texture overrides)
├── sounds/               engine.ogg, horn.ogg, ...            (optional)
├── scripts/              GDScript behaviours                  (optional, see Scripts)
├── thumbnail.png         shown in the vessel list
└── LICENSE               required for redistribution
```

### File format

Godot's `ConfigFile` (INI-like) for both `.cfg` files: read natively, `;` comments, sections,
typed values like `Vector3(0, 3.1, 0.5)`. Units are always SI (m, kg, s, N) and degrees for
angles. Positions are in the **vessel frame**: origin on the keel at mid-length and mid-beam,
+Y up, +X starboard, -Z toward the bow.

### `vessel.cfg`

```ini
; Identity and files.
[vessel]
format_version=1
id="jdoe.harbour_tug"          ; unique, reverse-DNS-ish; used in save games and multiplayer
name="Harbour Tug 'Stevedore'"
author="Jane Doe"
license="CC-BY-4.0"            ; required; shown in the vessel list
version="1.2.0"
category="tug"                  ; tug, ferry, cargo, tanker, yacht, workboat, ...

[model]
visual="model/tug.glb"
physics_hull="model/tug_physics.glb"   ; or "auto" (generated, see below)
scale=1.0                              ; if the model wasn't made in metres
bow_axis="+Z"                          ; glTF's convention: the asset faces +Z

[liveries]
default="liveries/red/"
```

### `dynamics.cfg`

Only `[hydrostatics]` is required. Everything else has defaults estimated from the hull.

```ini
[hydrostatics]
draft=3.2                              ; m at design load -> mass from displaced volume
; mass=410000                          ; kg, alternative to draft (one of the two)
centre_of_gravity=Vector3(0, 3.1, 0.5) ; m, model frame; defaults to a typical loaded KG
; gyration=Vector3(7.0, 7.3, 4.2)      ; m about pitch, yaw, roll axes; estimated if omitted

[seakeeping]                           ; Kerner-style coefficients; defaults suit most hulls
; pressure_drag_linear=1800
; slamming=true

[wake]
; start_width=6.0
; spread=2.4

[effects]                              ; near wake (turbulence channel) and waterline spray
; prop_diameter=2.4                    ; m; default 0.35 x hull depth (until [propulsion])
; wake_fraction=0.25                   ; water under the hull dragged at this x hull speed
; bow_foam=2.0                         ; foam/s at 5 m/s into the water (also stern_foam,
; side_foam=0.06                       ;   side_foam, prop_foam)
; wave_source_smoothing=0.3            ; ship-wave source low-pass, x deepest immersion
; wave_amplitude=0.4                   ; ship-wave height scale (grid and far field)
; far_waves=true                       ; emit far-field wave particles
; spray=true
; spray_threshold=1.2                  ; m/s driving speed; lower for light, fast boats
; spray_rate=120                       ; particles per metre of waterline per s
; spray_plunge=1.0                     ; weight of water climbing the hull

[propulsion.main]                      ; arrives with step 9 (MMG): propellers, rudders,
type="propeller"                       ; azimuth thrusters, bow thrusters, engine curves
position=Vector3(0, 1.2, 14.5)
diameter=2.4
max_rpm=900
max_power=2400000

; Twin screws: two propeller sections off the centreline (each its own engine in the game):
; [propulsion.port]      type="propeller"  position=Vector3(-2.5, 1.2, 14.5) ...
; [propulsion.starboard] type="propeller"  position=Vector3( 2.5, 1.2, 14.5) ...

[propulsion.bow]                       ; bow (or stern) tunnel thruster
type="tunnel"
position=Vector3(0, 1.5, -12.0)        ; m, vessel frame
max_thrust=30                          ; kN; loses effect with way on (1/2 at 1 m/s)
; rate=0.25                            ; fraction of full thrust per s

; [propulsion.pod]                     ; azimuth drive (pod, Z-drive); with no propeller
; type="azimuth"                       ; section the helm turns the pods, the throttle drives them
; position=Vector3(0, 1.0, 15.0)
; max_thrust=150                       ; kN
; turn_rate=10                         ; deg/s

[rudder.main]
position=Vector3(0, 1.0, 15.6)
area=4.2
max_angle=35

[wind]                                 ; windage; measured from the model above the waterline
; lateral_area=271                     ; m^2 side-on
; frontal_area=95                      ; m^2 head-on
; centre=Vector3(0, 6.3, 4.7)          ; centre of the side area, vessel frame

[manoeuvring]                          ; MMG hull coefficients; estimated from L, B, T, Cb
; Xvv=-0.04 ...                        ; when absent (Kijima / Clarke regressions)

[mooring]                              ; bitts / fairleads also come from glTF node names
```

### glTF conventions

The visual and physics models are exported from the same Blender scene, so they share one
coordinate frame. Named nodes (empties) mark the points the simulation needs, so modders place
them visually instead of typing coordinates:

| Node name pattern | Meaning |
| --- | --- |
| `physics_hull*`, `*_physics`, `COL_*`, `*-col`, `*-colonly`, `*-convcolonly` | Physics hull (case-insensitive). Never rendered: the loader removes it from the visual scene. |
| `prop_<name>`, `rudder_<name>`, `thruster_<name>` | Position/orientation of propulsion units (match `dynamics.cfg` sections) |
| `bitt_*`, `fairlead_*` | Mooring points |
| `light_<type>_*` | Navigation lights (`masthead`, `side_port`, `side_starboard`, `stern`, `anchor`, ...) |
| `camera_bridge` | **Helm view** (key 2): an empty at eye height where the helmsman stands, looking along its glTF -Z axis (in Blender: point the empty's local **+Y** axis where the helmsman looks, usually the bow; the exporter turns Blender +Y into glTF -Z). On foot (key 3) starts here too, dropped to the floor below it. **Implemented.** |
| `spawn_crew` | Optional: where on foot (key 3) starts instead of the bridge; place it at about eye height above a floor, facing where the player should look. **Implemented.** |
| `walk_collision*` | Optional mesh(es) people on board walk on and bump into: floors, decks, stairs (risers ≤ 0.45 m, or a ramp), walls, railings. Never rendered. Without one the rendered model is used, which is fine for simple models; use it when the visual model has gaps, glass, thin rails, ladders or detail you want smoothed. **Implemented.** |
| `camera_*` | Other viewpoints (planned) |
| `exhaust_*` | Funnel smoke emitters |
| `spray_*` | Extra bow spray emitters (otherwise derived from the waterline) |
| `radar_*` | Rotating parts (spin rate from `vessel.cfg`) |

Animations inside the glTF (cranes, ramps, radar) are played through the same names. LODs:
`<mesh>_LOD1`, `_LOD2` siblings.

Every surface is drawn from both sides, whatever the glTF material's `doubleSided` says, so open
hulls, thin plating and faces wound the wrong way don't disappear from one side.

Names are matched case-insensitively. Hidden objects (`physics_hull*` and the other collision
patterns, `walk_collision*`) are removed from the rendered scene when the pack loads; they can
use any material. Empties (`camera_bridge`, `spawn_crew`) carry only a position and
orientation: in Blender, *Add > Empty > Plain Axes*, name it, and export with the model (glTF
keeps empties as nodes).

Without Blender, the same points can go in `vessel.cfg` (vessel frame, facing the bow):

```ini
[views]
camera_bridge=Vector3(0, 11.4, 18.6)   ; helm eye; on foot starts below it
spawn_crew=Vector3(0, 8.4, 12.0)       ; optional
```

A node in the model wins over the cfg entry. With neither, the bridge is guessed (centreline,
three quarters of the model's height, a quarter length aft) and the checker says so.

**Walkable spaces.** People are a 1.75 m tall, 0.6 m wide capsule: doors at least 0.8 m wide
and 1.9 m high, steps up to 0.45 m (stairs: 0.15-0.25 m risers), anything above that is a wall.
Walking overboard puts you back at the start point. The demo coaster
(`tools/make_test_models.gd`) is a worked example: wheelhouse with windows and a starboard door
to the bridge wing, stairs down to the main deck.

## Physics hull

The physics model is a closed, outward-facing triangle mesh with 200–1000 triangles. Three ways
to get one, from least to most effort for the modder:

1. **Nothing:** the hull is *lofted* from the visual model. At 24 stations along the length and
   10 heights from keel to deck, a horizontal ray is cast across the model and the outermost
   port and starboard hits are kept; those rings form a closed hull of ≤ 1000 triangles. This
   works for non-watertight game models (open decks, separate parts, intersecting meshes) and
   ignores interiors. It can't represent multihulls (a catamaran becomes one wide hull) or
   tunnels, so those need option 3.
2. **A rough `physics_hull` shell:** if the named mesh isn't closed, only it is lofted, so the
   superstructure, masts and cargo can't influence the hull.
3. **A closed `physics_hull` mesh** (≤ 4000 triangles; 200–1000 is plenty): used exactly as
   modelled, in the same Blender scene as the visual model so they line up. Winding is fixed
   automatically.

## The checker

`marisim-vessel check <pack>` (Godot headless script, run from `nix-shell`; also a button in
game) reports, in plain language:

- manifest errors, missing files, unknown keys (typos), unit sanity (a 200 m ship of 50 t);
- physics hull closed and outward (`closure_error`, volume > 0), triangle count;
- floating condition: resulting draft and trim, freeboard, **GM** (warns if < 0.15 m, errors if
  negative: the ship would capsize), roll period;
- glTF: required nodes present for declared propulsion, texture sizes, missing images;
- license present.

It also writes a preview: the ship floating in calm water and in a seaway, as PNG frames
(same lavapipe path as the smoke test, so it works without a GPU).

## Scripts

GDScript can't be sandboxed: a script can read files, open sockets and run programs. Decided:

- Scripts live in `scripts/` and are **off by default**: a pack's scripts only run once its id
  is listed as trusted in `user://trusted_vessel_packs.cfg` (`[trusted]` section,
  `pack.id=true`); the game will ask once ("this pack contains code: only enable packs you
  trust"). Until the script API exists, scripts are detected and reported but never run.
- Scripts get a small documented API: read vessel state, set *visual* things (lights,
  animations, sounds, custom instrument displays), and send the same control inputs a player
  can. They can't write physics state, which keeps simulation deterministic for multiplayer.
- Most of what people want (lights, rotating radar, engine sound pitch, animated cranes) is
  covered by data in `vessel.cfg` and glTF animations, so few packs need scripts at all.

A sandboxed scripting language (e.g. Lua through a GDExtension) is possible later if untrusted
script mods become a real need.

## Multiplayer and saves

Every loaded pack gets a content hash (manifest + physics data + physics hull). Saves and
multiplayer sessions record `id` + `version` + hash; peers must have the identical physics
data, while visual-only differences (liveries, textures) are allowed.

## Implementation steps (when we get there)

1. `VesselPack` loader: find packs, parse `vessel.cfg`/`dynamics.cfg`, load glTF at runtime
   (`GLTFDocument.append_from_file` + `generate_scene`; no editor import needed), read named
   nodes, build the `SimWorld` body.
2. Move the current test ship into `vessels/marisim.demo_coaster/` as the first pack.
3. `marisim-vessel check` with the stability report and preview frames.
4. Default estimation of gyration and MMG coefficients from main dimensions (step 9).
5. Auto physics hull from the visual mesh.
6. Liveries, hot reload, zipped packs, content hashes.
