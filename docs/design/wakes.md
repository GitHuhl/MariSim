# Wakes

A wake is several different things, so each has its own model:

| What you see | Model | Reach |
| --- | --- | --- |
| Foam path and smooth slick astern | Recorded ribbon | 240 s of track, every ship |
| V of waves, bow and stern waves | Wave solver on a grid (eWave) | 256 m around the followed ship |
| White and turquoise churned water | Turbulence on the same grid | As above |
| Spray | Particles from the waterline | Every ship |
| Waves far from the ship | Wave particles | 2 km map, every ship |

## Foam path and slick

`physics/wake.*`, `assets/wake/wake_renderer.gd`

Each ship records her stern's position every 2 m or half second, with time and strength. The ribbon
starts at 0.7 beams wide and grows with the square root of age. Because physics records it, distant
ships keep wakes for free.

The ribbons are drawn from above into a 2 km mask that the water shader reads: foam (fades over
40 s), slick (150 s) and bubbles (18 s). Foam is compared with noise fixed to the world, so it breaks
into lace as it ages. The slick damps short waves and whitecaps and makes the water glossier. The
smoke test compares the mask with the recorded ribbon.

## Ship waves

`ocean/wake_sim.*` (CPU reference), `assets/wake/wake_waves.gd` (GPU)

- **Solver.** Tessendorf's eWave on a 512 × 512 grid of 0.5 m cells (256 × 256 of 1 m on
  Low) that follows the ship. Each wave
  component is advanced exactly, so waves of every length travel at the right speed and any time step
  is stable. A border absorbs waves that leave.
- **Source.** The hull's depth in the water, laid on the grid as pressure. Depth is measured from a
  plane fitted to the sea around the hull, so passing swell isn't radiated again.
- **Smoothing and height.** A hull is a submerged body, not pressure on the surface, which made short
  waves too high. The source is smoothed over 0.3 × the hull's deepest immersion, and wave height is
  scaled by 0.4. That scale is an order-of-magnitude choice that needs tuning against footage.

The V shape isn't drawn by hand. It comes out of the solver, and is checked in calm water:

| Case | Half-angle (theory 19.47°) | Wavelength astern |
| --- | --- | --- |
| Wigley test hull, CPU | 19.18° | 5.763 m, theory 5.764 m |
| Same, GPU | 19.59° | 5.746 m |
| Demo coaster at 4.78 m/s | 20.17° | 14.60 m, theory 14.61 m |

The GPU matches the CPU within 0.003 % after 875 steps.

Lessons worth keeping:

- The angle matches theory only at low speed for the hull's length. Faster, the bright crests close
  in, which is a real effect (Rabaud and Moisy).
- Sharp hull ends matter: a smooth round source makes almost no waves at low speed.
- The wave solver must see the hull move at every wave step. To fast-forward, alternate physics and
  wave steps (`ShipWaves.keep_up()` after each physics step does). Steps of 1/15 s are still short enough at 4.5 m/s: the angle and wavelength hold.
- The angle is measured by fitting a line through the crest ridge. The fit drops points far off the
  line, because rings left from starting up used to pull it away.

Ships don't feel these waves. A ship must not feel her own, since her resistance already includes
them. Letting others feel them would need a CPU copy, because reading the GPU would make physics
depend on the graphics card.

## Turbulence

`ocean/turbulence.*`, `physics/turbulence_source.*`

Four values per grid cell: foam (fades over 10 s), bubbles (30 s) and a surface current in two
directions (8 s). They drift with the current, spread out and decay. Sources:

- foam where the waterline pushes into the water at the bow, pulls away at the stern, or shears along
  the sides;
- water under the hull, dragged along at a quarter of her speed;
- propeller wash, from actuator-disc theory and the propeller's thrust.

The GPU matches the CPU within 0.0004 %, and the propeller jet matches theory within 1.3 %. Drift
with the ship waves' own surface motion is off, because the source's near field blew the foam into a
50 m fan.

## Spray

`physics/spray.*`, `assets/sim/spray_renderer.gd`

Drops leave the waterline where the hull drives into the water, or the water climbs the hull, faster
than 1.2 m/s. More speed throws more of them. Each drop's flight is a formula from launch to landing,
so drops cost nothing per step. Random numbers are seeded and runs are identical.

The wind that pushes the ships also carries the drops. Air drag brings a drop up to the wind's speed,
which is lower near the sea than at 10 m (logarithmic profile, 82 % for a drop that rises 2.3 m). In a
12 m/s wind a drop that flies for 1.5 s lands about 6 m further downwind. The hull gives no shelter.

Drops thin out as they rise: 1.2 m above the launch point about a third of the opacity is left, and it
doesn't come back on the way down. That height was chosen by eye.

Spray off the wave crests (`sea_spray_particle.gdshader`) drifts by the same drag law and thins out
where the water has dropped away beneath it.

## Waves far from the ship

`ocean/wave_particles.*`, `assets/wake/far_wave_renderer.gd`

After Yuksel et al. (2007), adapted to deep water. Every half second each ship sends out packets of
waves along both arms of the V. They travel at the right group speed, spread, split when they get
wide, and reflect off shores as strongly as the shore's material allows. They are drawn into a 2 km
map used outside the ship's own grid.

Packets follow the 19.47° line within 0.001°. Their height was fitted to the grid solver and stays
within 1 to 21 % of it at two speeds and three hull sizes. The drawn map matches the CPU's sum
(correlation 0.99). They carry only the outer V, not the waves inside it, and don't bend in shallow
water.
