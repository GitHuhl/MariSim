# Playing

There is no start screen yet, so you choose the scene when you start the game.

| Scene | Command | What it is |
| --- | --- | --- |
| Harbour | `nix run github:GitHuhl/MariSim` | The demo coaster, moored in a fictional harbour with two tugs. The autopilot takes her to sea and back to her berth, or you do. |
| Open ocean | `nix run github:GitHuhl/MariSim -- ocean` | One ship at sea, any ship you have installed. For trying handling, seakeeping and weather. |
| Ocean viewer | `godot4 --path .`, in a [built clone](BUILDING.md) | Only the water, with a free camera and its tuning panel. No ship. |

Add `--vessels <folder>` (after `--`) to look for ships in another folder too. Without flakes, run
`nix-build -A game` in a clone and start `./result/bin/marisim`, with the same options. From inside
`nix-shell`, start a scene with `godot4 --path . res://scenes/harbour_slice.tscn` or
`res://scenes/open_ocean.tscn`.

## Controls

### Ship

These work in the outside and bridge views. They pause while you walk.

| Key | Action |
| --- | --- |
| W / S | Engine ahead / astern, 10 % per press |
| A / D | Helm to port / starboard |
| Space | Stop the engines and thrusters, helm midships |
| Z / C | Bow thruster to port / starboard, 25 % per press |
| X | Thrusters stop |
| Shift + W/S | Port engine only (twin-screw ships) |
| Ctrl + W/S | Starboard engine only (twin-screw ships) |
| P | Autopilot on / off (harbour scene, on at the start) |
| F5 | Restart (open-ocean scene) |

On ships with steerable pods the helm turns the pods and the throttle drives them. Only the
autopilot can handle mooring lines and tugs for now.

### Views

| Key | View | Mouse and other keys |
| --- | --- | --- |
| 1 | Outside | Hold the right button to orbit. Wheel or R/F: distance. Q/E: turn. |
| 2 | Bridge | Hold the right button to look around. |
| 3 | On foot | Mouse looks. WASD walks, Shift runs, Space jumps, Esc frees the mouse, a click takes it back. Falling overboard puts you back at the start. |

| Key | Action |
| --- | --- |
| Tab | Show or hide the status bar |
| G | Next lighting preset |
| F1 | Settings |

The ocean viewer has its own: hold the right button to look, WASD and Q/E to fly, Shift for
faster, wheel for speed, H for the tuning panel, F for full screen.

## The status bar

From the left: who is steering, engine order and shaft speed, rudder order and actual angle,
speed through the water, compass heading, extras, the time, the view, and the graphics settings.
The extras appear when they matter: split engines, running thrusters, and `UKC` (water under the
keel) where it is shallower than 50 m.

## Settings (F1)

**Graphics** (remembered between runs)

| Lighting | Adds | Default on |
| --- | --- | --- |
| Low | Nothing: no ambient occlusion or bounced light; a coarser sea mesh | Integrated and software GPUs |
| Medium | Ambient occlusion and screen-space bounced light | |
| High | Medium plus global illumination (SDFGI) | Discrete GPUs |

Anti-aliasing can be Auto, Off, FXAA, SMAA, TAA, TAA + SMAA, or MSAA 2x/4x/8x. Auto uses MSAA 2x
with Low and SMAA otherwise. MSAA hides the Medium and High lighting effects in this Godot
version, and the panel warns when you combine them.

3D resolution draws the view smaller and scales it up (FSR), which makes a slow graphics card faster
and the picture a little softer. Auto is 67% with Low and full size otherwise.

**Weather:** seven sea states from calm to storm, or your own wind speed and direction, wave
height, swell and visibility. The ship feels the new sea too.

**Sky:** local time, time speed, date, year, latitude, longitude, air clarity, sea albedo and
exposure. "Now" takes your computer's clock. The Sun, Moon and stars are where they really are for
that time and place. You can switch back to a fixed panorama.

**Vessel** (open-ocean scene): choose an installed ship and sail it. The choice is remembered.

## If something goes wrong

- **The sky is a fixed panorama.** The sky data couldn't be downloaded. The game tries again at
  every start. You can also put `PragueSkyModelGround.dat` in `~/.local/share/marisim/sky/` yourself.
- **It says no graphics card was found.** The game uses your system's Vulkan driver, or its own copy
  of Mesa when the system's doesn't load (AMD, Intel and Nouveau). If neither finds a card, it draws
  on the processor and is very slow. To choose a driver yourself, set `VK_DRIVER_FILES`.
- **It's slow.** Use the Low lighting preset, then a lower 3D resolution. For where the time goes, see [Frame cost](design/rendering.md#frame-cost).
- **Anything else** may already be in [Known problems](trackers/known-problems.md).
