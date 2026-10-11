# Vessel packs: modding design (proposal)

Goal: anyone who can edit a text file, export a glTF from Blender and make folders can add a
vessel. No compiling, no Godot editor, no project rebuild. Status: **design only**; nothing
below is implemented yet. Decisions marked *(decide)* are open.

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

### File format *(decide)*

Proposal: Godot's `ConfigFile` (INI-like) for both `.cfg` files. It is read natively (no
parser to maintain), allows `;` comments, sections, and typed values like `Vector3(0, 3.1, 0.5)`.
Alternatives: TOML (nicer to write, needs a bundled parser) or JSON (no comments; hostile to
hand editing). Units are always SI (m, kg, s, N) and degrees for angles.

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

[propulsion.main]                      ; arrives with step 9 (MMG): propellers, rudders,
type="propeller"                       ; azimuth thrusters, bow thrusters, engine curves
position=Vector3(0, 1.2, 14.5)
diameter=2.4
max_rpm=900
max_power=2400000

[rudder.main]
position=Vector3(0, 1.0, 15.6)
area=4.2
max_angle=35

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
| `physics_hull` | Mesh used as the physics hull if `physics_hull` points at the visual file |
| `prop_<name>`, `rudder_<name>`, `thruster_<name>` | Position/orientation of propulsion units (match `dynamics.cfg` sections) |
| `bitt_*`, `fairlead_*` | Mooring points |
| `light_<type>_*` | Navigation lights (`masthead`, `side_port`, `side_starboard`, `stern`, `anchor`, ...) |
| `camera_bridge`, `camera_*` | Viewpoints |
| `exhaust_*` | Funnel smoke emitters |
| `spray_*` | Extra bow spray emitters (otherwise derived from the waterline) |
| `radar_*` | Rotating parts (spin rate from `vessel.cfg`) |

Animations inside the glTF (cranes, ramps, radar) are played through the same names. LODs:
`<mesh>_LOD1`, `_LOD2` siblings.

## Physics hull

The physics model is a closed, outward-facing triangle mesh with 200–1000 triangles. Three ways
to get one, from least to most effort for the modder:

1. **Parametric:** `physics_hull="auto"` plus main dimensions in `dynamics.cfg`
   (length, beam, depth, block coefficient): generated like `SimWorld.make_ship_hull`.
2. **Generated from the visual model:** the checker voxelises the visual mesh (any
   non-watertight game model), remeshes and decimates it to a closed hull, and writes
   `model/<name>_physics.glb` for the modder to keep or tweak.
3. **Hand-made:** modelled in Blender for best fidelity (bulb, skeg, keel).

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

## Scripts *(decide)*

GDScript can't be sandboxed: a script can read files, open sockets and run programs. Proposal:

- Scripts live in `scripts/` and are **off by default**. Enabling a pack with scripts asks the
  user once ("this pack contains code: only enable packs you trust").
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
