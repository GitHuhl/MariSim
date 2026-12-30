# Design notes

How each part works, why it was done that way, and what it was checked against. For what is still
missing see the [trackers](../trackers/README.md); for the overall structure see
[Architecture](../ARCHITECTURE.md).

| Note | Covers | Build steps |
| --- | --- | --- |
| [Ocean](ocean.md) | The rendered sea, the physics sea, the horizon, weather | 2 |
| [Hull physics](hull-physics.md) | Floating, motion in waves, the physics clock | 3 |
| [Wakes](wakes.md) | Foam path, ship waves, turbulence, spray, distant waves | 4, 5, 6, 8 |
| [Shores and obstacles](obstacles.md) | Quays, breakwaters, beaches, shallow water in the wave solver | 7 |
| [Ship handling](manoeuvring.md) | Steering, propulsion, shallow water, wind | 9 |
| [Harbour work](harbour-work.md) | Lines, tugs, contact, the autopilot | 9 |
| [Smoke](smoke.md) | Exhaust smoke: engine power, wind, drawing | |
| [Sky](sky.md) | Daylight, Moon, stars, exposure | |
| [Rendering](rendering.md) | Lighting presets, shadows, views, frame cost | |

The program was built in numbered steps, and comments in the code still refer to them ("step 7").
Step 1 was setting up the repository.

Numbers in these notes were measured when each part was built. The automated tests recheck most of
them, within limits set in the test code.
