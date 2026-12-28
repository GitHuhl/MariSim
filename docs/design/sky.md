# Sky

`native/src/sky/`, wrapped by `PragueSky`; `assets/sky/`

## Daylight

The sky is the [Prague sky model](https://cgg.mff.cuni.cz/publications/skymodel-2021/) (Wilkie et al.
2021), a fit to a physical simulation of the atmosphere. MariSim evaluates it in 40 nm bands, turns
that into colour with the CIE 1931 curves, and stores a 512 × 256 panorama in 0.1 to 0.2 s. A worker
thread makes a new one whenever the Sun has moved 0.2° or a setting changes.

The same result drives the Sun's light and colour, the fog colour and the water's reflections. The
Sun's disc is drawn separately with a darker rim. Below −4.2° the dataset ends and the sky fades to a
faint night glow.

At noon with the Sun 60° up: 86 klux direct, 15 klux from the sky, and a 4300 cd/m² blue zenith.

## Sun, Moon and stars

`astro.cpp` computes positions with Meeus' formulas, for any date, time and place. His worked examples
are unit tests, together with real full and new Moons of 2025; the Moon is within 0.005°.

- **Moonlight** is sunlight reflected with the Moon's colour, scaled by phase and distance, and sent
  through the same atmosphere. A full Moon 60° up gives 0.24 lux. The moonlit sky is the daylight model
  with the Moon as its source.
- **The Moon's disc** is shaded for its phase, with earthshine on the dark side. It has no surface
  markings.
- **Stars** are the 9096 of the Yale Bright Star Catalogue, with their real brightness and colour. They
  dim toward the horizon.

Local time is the nautical zone, UTC plus longitude ÷ 15.

### Accuracy

Compared with Astropy 7.2 at 420 random times and places (2026 to 2029, 65° S to 65° N), taking UT1
as UTC. This was a one-off comparison, not a test in the repository.

| Body | Median error | Largest error |
| --- | --- | --- |
| Sun, more than 5° up | 0.2′ | 0.7′ |
| Moon, more than 5° up | 0.4′ | 0.9′ |
| Seven bright stars, refraction left out | 0.3′ to 1.6′ | 2.0′ (Rigil Kentaurus) |

These are the calculated positions, not measurements of the picture. The star part leaves out proper
motion, nutation and aberration. It also leaves out refraction, which the Sun and Moon have: a real
star looks 1′ higher at 45°, 5′ at 10° and 10′ at 5°. The star map has 5.3′ per texel, so drawn stars
are blurred to about that size.

The latitude and longitude come from the scene or the settings, and don't change as the ship moves.

## Exposure

Exposure is fixed through the day and adapts below 25 klux, down to starlight. Colour fades in dim
light as it does for the eye: full at 30 lux, 15 % at 0.03 lux.

## Limits

The sky is always clear: the model has no clouds. There are no planets or Milky Way, and stars don't
twinkle.

[Third-party code](../THIRD_PARTY.md) covers the model's licence and its dataset.
