# Shores and obstacles

`ocean/obstacles.*`, wrapped by `WakeObstacles`; terrain by `assets/sim/harbour_view.gd`

## The map

A grid of cells holds water depth, distance to the nearest shore, and material. Distances are exact
(Felzenszwalb and Huttenlocher). Each water cell takes the material of the nearest solid, so the
shore decides what happens to an arriving wave.

| Material | Absorbs (per s, at the shore) | Over a band of | Result |
| --- | --- | --- | --- |
| Quay | 0 | | Reflects |
| Rubble | 0.25 | 10 m | Reflects about 13 % of the energy |
| Beach | 2.5 | 30 m | Absorbs everything |
| Rock | 0.08 | 6 m | Reflects partly |

[Harbours](../HARBOURS.md) describes the file it is built from.

## What it does to ship waves

- **Solid cells** hold the water still, which reflects waves.
- **Absorbing shores** damp waves over their band.
- **Depth** changes wave speed. The solver can only use one depth at a time, so it runs at up to four
  (0.5, 2, 8 m and the open depth) and blends the nearest two for each cell. That is exact at those
  depths and approximate between them. Each extra depth costs another GPU pass.
- **Breaking** is drawn as foam where a wave is higher than about 0.8 of the depth, and where a shore
  absorbs it.

Wind waves aren't part of this solver. The water shader flattens them in water shallower than 6 m and
draws surf on absorbing shores, but the ship doesn't feel the flattening: see
[Known problems](../trackers/known-problems.md#ship-and-water-disagree-in-shallow-water).

## Checks

- An 8 m wave returns 86 % of its energy from a quay, 11 % from rubble, and almost none from a beach.
- A standing wave in 2 m of water has the frequency of theory (within 6.5e-5).
- Distances are exact, and solid cells stay at rest.
- GPU against CPU: 0.0013 % for heights and 0.0010 % for foam.

Ships use the same map for [shallow water and banks](manoeuvring.md#shallow-water-and-banks) and for
[contact](harbour-work.md#contact).
