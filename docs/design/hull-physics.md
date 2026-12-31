# Hull physics

`native/src/physics/`, wrapped by `SimWorld`.

## Clock

The step is fixed, 1/120 s by default, and time is exactly the step count times the step.

`SimWorld.advance(delta)` runs whole steps from real time, with optional callbacks before and after
each one. Transforms are then interpolated between the last two steps, to `get_render_time()`. Inside
the callbacks, and after a bare `step()`, they are the current state, so the autopilot's decisions
don't depend on the frame rate.

### Time speed

`SimWorld.run_frame(delta)` is what the game calls. It scales real time by `speed` (0 is paused) and
calls `advance()`. Everything drawn follows the physics clock, so ships, sea, foam, spray and sky share
the one speed. At any speed the steps are the same ones, 1/120 s long: 10x just takes ten times as
many.

`physics/pacer.h` decides how fast to go. At real time and slower it changes nothing. In fast-forward
physics may take half of the real time, going by the measured cost of a step. When the speed asked for
needs more, it is lowered smoothly, instead of fitting in as many steps as possible per frame, which
would jerk. Simulated time is dropped then, never steps. Speed changes take about a second.
`get_speed_reached()` is the speed achieved.

At the 0.55 ms per step measured on a Radeon Renoir laptop, that allows about 7x with one ship.

## Floating

- **Buoyancy.** Every hull triangle is cut at the waterline, using the sea height at its corners.
  Pressure on the wet part is integrated exactly, so there is no need for finer triangles.
- **Waves at depth.** The waves' part of the pressure fades with depth below the surface, so a short
  wave barely lifts a deep hull.
- **Damping.** Pressure drag and suction in Kerner's style stand in for the waves a moving hull
  radiates. Vertical speed is measured against the rising and falling water, not against still water.
  Sideways, the water is taken as still. Skin friction follows ITTC-57. Slamming comes from how fast the submerged volume grows.
- **Rigid body.** Double precision, semi-implicit Euler, quaternion orientation. Mass, centre of
  gravity and radii of gyration describe the loading and are given separately from the hull shape.
- **Added mass** (ships with propulsion): the water that moves with the hull. Heave gets as much as
  the ship's own mass, pitch as much as her own inertia, roll 0.2 times it. These are typical
  merchant-ship values, not frequency-dependent ones.

Checked against theory in the unit tests:

| Quantity | Result |
| --- | --- |
| Buoyancy and its moment, heeled and trimmed box, against a voxel sum | Within 1e-5 |
| Heave period, 2π√(T/g) | 3.475 s, exact |
| Roll period, 2πk/√(g·GM) | 9.09 s, theory 9.10 s |
| Angle of loll with negative GM | 25.7°, exact |
| Lift on a box at the crest of a long wave, ρgLB(T + a·e^(−kd)) | Exact |
| Effect of added mass on heave and roll periods | × 1.414 and × 1.096, theory √2 and √1.2 |
| Same motion 100 km from the origin | Within 1e-9 m |
| Repeated runs | Bit-identical |

Cost: about 0.9 ms per step for a 610-triangle ship, including the sea.

### Waves carrying a ship along

Damping takes energy from the waves, and the hull is pushed along by that energy divided by the wave
speed. With the wind and the [waves she throws back](manoeuvring.md#wind-and-wave-push) left out, waves from ahead or astern carry the stopped
demo coaster at 0.9 kn when they are 1.5 m high, and at 1.4 to 2.7 kn at 3.3 m. No measurement of a
real ship this size was found to check that against.

Under full power she makes 12.2 kn in calm water. Mean speed over the ground, with wind and waves:

| Weather | Into it | Across | Before it |
| --- | --- | --- | --- |
| Moderate breeze, waves 1.5 m | 10.9 kn | | 12.4 kn |
| Near gale, 3.3 m | 6.7 kn | 11.0 kn | 12.5 kn |
| Gale, 4.2 m | 4.2 kn | 9.9 kn | 12.6 kn |

Each is 3 minutes on a held heading, after 3 minutes to settle.

## Large distances

Physics keeps absolute positions in double precision. The renderer draws relative to an origin that
can be moved, and the water shader shifts each wave layer to match, so waves stay in place in the
world. The smoke test floats a ship 7700 km from the origin.

## Hulls from models

`mesh_hull.cpp` makes a physics hull from any 3D model. It casts rays across the model at 24 stations
and 10 heights, keeps the outermost hits on each side, and joins them into a closed mesh. Game models
are rarely watertight, and this ignores interiors, loose parts and open decks. The same rays find the
length axis and the deck. The bow is at the model's +Z, which is Blender's Front view; only a model that
lies along X has its finer end taken as the bow. A closed hull mesh supplied with the model is used as it is.

The [Addon Maker's Guide](../VESSELS.md#the-hull) covers how to use it.
