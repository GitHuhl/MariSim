# Harbour work

`physics/harbour.*`, `assets/sim/harbour_pilot.gd`, `scenes/harbour_slice.gd`

## Lines and tugs

- **Mooring lines** stretch, damp, are hove in by a winch, and part above their breaking load. They
  hold a 50 kN push within 0.1 %.
- **Tugs** are forces with limited strength, build-up rate and turning rate. The hull drawn beside the
  ship is only for show. A tug takes position for its new direction before it pushes.

## Contact

Hull corners are pushed out of anything solid along the shore's normal, with damping and friction.
Quays have rubber fenders of 1.2 MN/m at each contact point. A ship with 3.5 m draft in 2.5 m of
water rests 0.15 m into a soft bottom.

Two details took work:

- On a 2 m map, interpolated depth puts a quay face up to 0.6 m out. Contact uses the exact shore
  distance instead.
- Damping is sized for the ship's mass shared among the corners that touch. Sized per hull corner it
  was about 1 % of what was needed, and ships bounced on their fenders for minutes.

## The autopilot

`HarbourPilot` uses only what a crew has: engine, helm, tugs and lines.

1. Let go, while two tugs pull her off at about 0.5 m/s and hold her heading.
2. Follow the route out through the entrance. She changes to the next leg one turning radius early, so
   she never circles a waypoint she can't reach.
3. Turn at sea and come back, slowing to 1.2 m/s from the leg to the entrance onward.
4. Run in on a line 35 m off the berth, never faster than √(2 · 0.012 · distance) m/s.
5. Tugs push her in at 0.3 m/s or less, easing to 0.1. Lines go to the nearest bollards and are hove
   in.

When someone else gives an order the autopilot stands down: the tugs stop, and the ship's other
[orders](manoeuvring.md#orders) and any fast lines stay as they are. Switched on again, it goes on
from the same stage.

## Checks

`tests/slice_headless.gd` runs the whole trip without graphics, about 30 simulated minutes in 30 s. It
requires every stage in order, the ship at rest within 2 m of the quay, 10 m along it and 6° of
heading, with four lines fast and none parted. When first built she lay 0.05 m into the fenders, 5 m along,
0.1° off. The test
[doesn't pass at the moment](../trackers/known-problems.md#the-autopilot-berths-crooked). `tests/slice.tscn` does the same with the scene drawn, at 300 times speed.

The harbour is fictional because OpenStreetMap couldn't be reached when it was made. The
[loader](../HARBOURS.md) reads OpenStreetMap exports.
