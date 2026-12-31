# Ship handling

`native/src/physics/` files `orders`, `mmg`, `thrusters`, `shallow` and `world`.

## Orders

Each ship has one set of orders: a helm, and one order for each engine, pod and tunnel thruster. The
keyboard, the controls on the screen and the autopilot all write there, and the controls show what is
there beside what the ship is doing. So any of them can take over where another left off. Every
physics step starts by passing the orders on to the machinery.

- Turning the bow with the keys runs a stern thruster the opposite way from a bow thruster.
- Pods turn 45° at full helm. A pod at the bow turns the other way from one at the stern.

The unit tests cover both, and `tests/hud.tscn` drives the controls with real mouse and key events.

## The steering model

Surge, sway and yaw follow the MMG standard method (Yasukawa and Yoshimura 2015): hull forces as
polynomials of drift and turn rate, propeller thrust, and rudder force in the propeller's
slipstream. Heave, pitch and roll stay with the [hull physics](hull-physics.md).

- **Joining the two.** MMG forces act amidships at half draft, so ships heel outward in a turn. The
  hull's pressure drag leaves out forward, sideways and turning motion, so resistance isn't counted
  twice.
- **Coefficients.** Each ship's are estimated from her length, beam, draft and fullness (Clarke,
  Gedling and Hine 1983), with nonlinear terms from the KVLCC2 reference tanker. `[manoeuvring]` in a
  ship's file replaces any of them.
- **Moving sideways.** The polynomials are fitted for drift up to about 30° and give nonsense beyond:
  a sideways push once drove the ship ahead with the engine stopped. Between 20° and 40° they blend
  into crossflow drag.
- **Response.** The shaft and the rudder follow their orders at a limited rate, 2.32° per second for
  the rudder.

### Checks

KVLCC2 at full scale with her published coefficients:

| Quantity | MariSim | Published |
| --- | --- | --- |
| Speed at 1.78 rev/s | 8.10 m/s | 7.97 m/s |
| Advance in a 35° turn | 2.83 L | about 3.1 L |
| Tactical diameter | 2.86 L | about 3.3 L |
| First overshoot, 10/10 zig-zag | 4.4° | about 8° |

She turns tighter and is steadier than published. The equations and coefficients were checked and
[the cause is unknown](../trackers/known-problems.md#the-reference-tanker-turns-too-tightly).

Estimated coefficients for KVLCC2's dimensions, against her measured ones: Nv −0.134 (−0.137), Nr
−0.053 (−0.049), Yv −0.39 (−0.315), added sway mass 0.244 (0.223).

The demo coaster makes 12.7 knots at full ahead and has a tactical diameter of 2.0 to 2.4 lengths.

## Propellers and thrusters

- **Tunnel thrusters** push sideways where they are mounted, and fade with speed: thrust ÷ (1 + u²),
  so half at 1 m/s and a fifth at 2 m/s.
- **Azimuth drives** turn at a limited rate and lose a little thrust to inflow.
- **Several propellers**, any number, each have their own shaft speed and push at their own distance from
  the centreline, so splitting them turns the ship. The hull sees the average slipstream. Shaft
  slope doesn't change the push.
- **Propellers from the model** (`propeller_shape`): diameter from the vertex farthest from the shaft, and
  direction from the slant of the surface (area-weighted product of the normal's parts along the shaft and
  along the turn). Full rpm is solved so that together they match one estimated propeller's thrust at the
  speed she reaches with it: four small ones gave 3.93 m/s against 3.92.
- **Rudders** share the area between them. Each one feels the wash of the propeller ahead of it if it stands
  within half a diameter of its line, and none otherwise. Without placed rudders there is one behind each
  propeller. Kicking a stopped 60 m hull ahead for 15 s against hard rudder swings her 26° in 30 s, with the
  rudder force at 72 kN; coasting at 1 m/s with the engine stopped, she turns 4°.
- **Going astern**, a rudder pushes the other way for the same helm, and amidships it still resists sideways
  motion.
- **Outboards** are azimuth drives that full helm turns 30°. Their legs count as a rudder turned with them:
  without it, the hull alone doesn't hold a course. A boat with outboards also gets a small skeg, a guess.
- **Ships with only pods** use the same hull forces, without a main propeller.

Tests turn the coaster from rest with a bow thruster, spin a twin-screw ship nearly on the spot, and
steer with a stern pod. `tests/vessel_propellers.gd` loads a Blender export with four propellers.

## Shallow water and banks

Depth and shore distance come from the [obstacle map](obstacles.md) under the ship.

- **Turning and resistance** change by Kijima-type factors. With 1.3 times her draft under the
  surface, the coaster's turn widens from 2.03 to 2.97 lengths.
- **Squat** follows the ICORELS formula: 0.15 m sinkage simulated, 0.16 m by formula, at 2.75 m/s in
  5 m of water. Slender hulls trim by the stern.
- **Banks** pull the stern in and push the bow off, from the shore distance at three stations. The
  strength is an order-of-magnitude figure after Vantorre.

Propeller and rudder don't change in shallow water, and ships don't affect each other.

## Wind and wave push

- **Wind** acts on the area above the waterline, measured from the ship's own model, relative to her
  motion, with drag factors of 0.7 head-on and 0.9 abeam. She heels to leeward and swings into the
  wind. The coaster at rest in 15 m/s from the side drifts 57 m in two minutes with her bow 44° into
  the wind.
- **Gusts and shifts** (`physics/wind.*`) follow the spectrum measured at Frøya off Norway (NORSOK N-003,
  ISO 19901-1), from half an hour down to 8 s; shorter gusts average out over a ship. Across the wind
  they have 0.77 of the strength along it, as measured at the FINO 1 platform. In 15 m/s the speed
  varies by 1.47 m/s and the direction by 4.4° (standard deviations; ISO gives 1.48 m/s), and the
  highest speed in 20 hours is 21.4 m/s. Gusts travel downwind. They are a sum of 32 waves with
  seeded phases, so the wind depends only on place and time and runs are identical.
- **Waves** push through the [pressure on the hull](hull-physics.md#waves-carrying-a-ship-along).
  On top comes the push of the waves her sides throw back, which that pressure leaves out
  (`wave_drift.cpp`). It follows the ITTC's method for short waves: deep hulls throw back more, long
  waves less, and each stretch of waterline facing the waves is pushed square to itself, so she can
  be turned too. Waves much longer than twice the hull, measured along them, lift her and give no
  such push. A 6 m boat with her engine off drifts at about 0.5 m/s in the default sea.
