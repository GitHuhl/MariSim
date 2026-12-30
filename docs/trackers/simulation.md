# Simulation completeness

MariSim is strong on one ship moving through water and thin on the world around her: tides, currents, other ships, navigation marks and radar do not exist yet.

## How the statuses are set

- **Solid:** modelled, and checked against theory, published data or an automated test. Remaining gaps are small.
- **Partial:** modelled, with a gap you could notice.
- **Basic:** a simple stand-in.
- **Missing:** not simulated.

## Biggest gaps

| Area | Biggest gap |
| --- | --- |
| Sea and waves | Tides and currents |
| Ship motion and propulsion | Damage and flooding |
| Harbour work | Lines and tugs you can work yourself |
| World and other ships | Other ships |
| Weather and sky | Weather that changes by itself |
| Bridge, sound and life aboard | Radar and charts |
| Simulation core | Save and load |

## What to fill first

This order is a recommendation, not a decision, and starts after the architecture review.

1. **Tides and currents.** The ship physics assumes still water. Every feature built on that assumption makes this harder to add later.
2. **Lines and tugs you can work yourself.** The physics exists and only the controls are missing, so this is probably the cheapest gain.
3. **Other ships, with collisions.** Traffic, radar and the collision rules all depend on it.
4. **A real port with buoys and lights.** Navigation needs a place to navigate.

## Sea and waves

| Aspect | Status | What the simulation does today | What is missing |
| --- | --- | --- | --- |
| Wind waves | Partial | One sea drives both the picture and the ship. The two match to 0.04 %, and are drawn at the same moment. | The longest wave is 88 m, so a gale is short and steep. Height comes from a preset scale more than from the wind. |
| Long ocean swell | Basic | A swell setting stretches the crests of the existing waves. | Swell from distant storms, with its own height, length and direction |
| Waves near land | Basic | The sea flattens in water shallower than 6 m, in the picture and for the ship. | Breakwaters shelter nothing from the sea, and waves do not bend or steepen near shore. |
| Tides | Missing | Mean water level is fixed. | Rise and fall, and depths that follow it |
| Currents and tidal streams | Missing | The water stands still apart from a ship's own wash. | Set and drift on the ship, and a difference between speed through the water and over the ground |
| Ship wake | Solid | Bow and stern waves, foam, slick and propeller wash, with wave angle and length checked against theory | Wave height is tuned by eye. Ships do not feel each other's wake. |
| Spray and breaking waves | Partial | Spray comes off the bow, hull and wave crests, blows downwind and thins out as it rises. Foam marks where waves would break. | Spray passes through decks, and the hull doesn't shelter it from the wind. Breaking is drawn as foam only. |

## Ship motion and propulsion

| Aspect | Status | What the simulation does today | What is missing |
| --- | --- | --- | --- |
| Floating and stability | Solid | Buoyancy is computed on the real hull shape. Draft, roll period and capsizing angle match theory. | Nothing major |
| Motion in waves | Partial | The ship heaves, pitches, rolls and slams in the same sea you see. Wave pressure and motion fade with depth as theory says. | Damping is a stand-in, and the water's sideways motion inside a wave does not push the hull. |
| Steering and turning | Partial | A published ship-handling model, scaled to each hull's dimensions | The reference tanker turns tighter than published (2.86 against 3.3 ship lengths), and the cause is unknown. |
| Shallow water and banks | Partial | Wider turns, extra drag, squat, and suction toward quays and banks | Bank strength is a rough estimate. Propeller and rudder ignore the depth. |
| Propellers and thrusters | Partial | Any number of propellers, outboards, bow and stern thrusters, and steerable pods | Sideways kick when going astern, and thrust loss when the propeller lifts out |
| Engine | Basic | Shaft speed follows the order at a fixed rate. | Power and load limits, fuel, starting and stopping, failures |
| Exhaust smoke | Basic | Smoke from the funnel follows engine power, rises while hot and drifts with the wind. | Cold starts and sudden load making it blacker, downdraught behind the superstructure |
| Wind on the ship | Partial | Wind and its gusts push, heel and turn the ship, using the model's own side area. | Shelter behind land or other ships |
| Waves pushing the ship | Basic | Waves slow her from ahead and carry her along when stopped, through the pressure on the hull. Waves her sides throw back push and turn her, by wave length, draft and hull shape. | A check against measured drift and speed loss of real ships. The push is steady, without the slow surges of real wave groups. |
| Loading and ballast | Basic | Weight and balance are fixed when the ship is loaded. | Cargo, ballast and fuel that change draft and stability during play |
| Damage and flooding | Missing | Hitting something stops the ship without harm. | Hull damage, flooding, sinking |
| Sails and other craft | Missing | Engine-driven ships only | Sails, planing speedboats, hovercraft, submarines |

## Harbour work

| Aspect | Status | What the simulation does today | What is missing |
| --- | --- | --- | --- |
| Mooring lines | Partial | Lines stretch, are hove in by winch and break when overloaded. | Players can let them go, but only the autopilot can make them fast. Their positions come from ship length, not from the model. |
| Tugs | Basic | Two tugs push or pull with a limited force and turn rate. | Only the autopilot can order them. They have no hull physics or towlines of their own. |
| Quays, fenders and grounding | Partial | The hull rests on fenders, slides along quays and grounds on the seabed. | Consequences: no contact causes damage. |
| Anchoring | Missing | Nothing | Anchor, chain, holding ground, dragging |
| Towing | Missing | Nothing | Taking another vessel in tow, or being towed at sea |

## World and other ships

| Aspect | Status | What the simulation does today | What is missing |
| --- | --- | --- | --- |
| Real places | Basic | One fictional harbour. The loader accepts OpenStreetMap exports. | Any real port, and a way to choose a harbour in the game |
| Water depth | Basic | One depth outside the harbour, with dredged basins and sloping beaches. The open-ocean scene has no seabed. | Charted depths, channels and shoals |
| Buoys, lights and marks | Missing | Nothing | Channel buoys, lighthouses, leading lights |
| Other ships | Missing | The physics can hold several ships, but each scene has one. | Traffic that sails routes and follows the collision rules |
| Ships affecting each other | Missing | Ships pass through one another. | Collision, and suction between passing ships |
| Choice of ships | Basic | One built-in coaster. User vessels can be added into the game. | More hull types to exercise the physics |

## Weather and sky

| Aspect | Status | What the simulation does today | What is missing |
| --- | --- | --- | --- |
| Sun, moon and stars | Solid | Real positions for the date, time and place, with physically based daylight and moonlight; [accuracy](../design/sky.md#accuracy) | For celestial navigation: a sky that follows the ship's position, refraction for stars, planets and a sextant. Also the Milky Way |
| Wind | Partial | Average speed and direction set by hand. Gusts and shifts as measured at sea travel downwind. | Squalls, wind that differs with land and height, and weather that changes over hours. The waves don't follow the gusts. |
| Changing weather | Missing | Seven presets and sliders that apply at once | Weather that builds, passes and moves the sea with it |
| Clouds, rain and storms | Missing | The sky is always clear. | Clouds, rain, squalls, lightning |
| Fog and visibility | Basic | One visibility distance, set by hand | Fog banks, and a link to the sky's separate air-clarity setting |

## Bridge, sound and life aboard

| Aspect | Status | What the simulation does today | What is missing |
| --- | --- | --- | --- |
| Instruments | Basic | A bar shows engine, rudder, speed, heading and water under the keel. | Working instruments on the bridge, wind readout, GPS position |
| Radar, AIS and charts | Missing | Nothing | Radar picture, other ships' data, an electronic chart |
| Ship's lights and signals | Missing | Nothing | Navigation lights, deck lights, horn, flags |
| Sound | Basic | One ocean loop and one wind loop. The wind loop fades out as the wind rises. | Engine, horn, rain, creaking, and sound that depends on where you stand |
| Walking aboard | Partial | You can walk the bridge, stairs and deck while the ship rolls. | Crew, and controls you can operate by hand |
| Autopilot | Basic | A scripted pilot sails one harbour trip out and back. | Holding a heading you choose, and following a route you set |
| Joysticks and other controllers | Missing | Keyboard and mouse only | Joystick, wheel and throttle hardware |

## Simulation core

| Aspect | Status | What the simulation does today | What is missing |
| --- | --- | --- | --- |
| Repeatable physics | Solid | Fixed time step. The same run gives identical results on the same machine. | A check across different machines |
| Large distances | Solid | Ships behave the same thousands of kilometres from the starting point. | Day-long sessions: short waves start to jitter after about a day. |
| Saving, replay and multiplayer | Missing | Nothing | Save and load, replay. Multiplayer is [planned but not being worked on](features.md#playing). |
| Passing time faster | Basic | The simulation can run faster, but only the tests use it. | A control in the game for long sea passages |

## Where the ratings come from

The ratings come from reading the code on 28 December 2026 and from the results in the
[design notes](../design/README.md). The ocean, ship physics and wake unit tests passed again that
day. The sky tests and the rendered scenes were not rerun then.
