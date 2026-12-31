# Playing

There is no start screen yet, so you choose the scene when you start the game.

| Scene | Command | What it is |
| --- | --- | --- |
| Harbour | `nix run github:GitHuhl/MariSim` | The demo coaster, moored in a fictional harbour with two tugs. The autopilot takes her to sea and back to her berth, or you do. |
| Open ocean | `nix run github:GitHuhl/MariSim -- ocean` | One ship at sea, any ship you have installed. For trying handling, seakeeping and weather. |
| Ocean viewer | `godot4 --path .`, in a [built clone](BUILDING.md) | Only the water, with a free camera and its tuning panel. No ship. |

To look for ships in another folder too, such as `~/my_ships`:

```sh
nix run github:GitHuhl/MariSim -- ocean --vessels ~/my_ships
```

Nix can keep using a version up to an hour old. To get the newest one, add `--refresh`:

```sh
nix run --refresh github:GitHuhl/MariSim -- ocean
```

The [Addon Maker's Guide](VESSELS.md) shows how to add your own ship. Without flakes, run
`nix-build -A game` in a clone and start `./result/bin/marisim`, with the same options. From inside
`nix-shell`, start a scene with `godot4 --path . res://scenes/harbour_slice.tscn` or
`res://scenes/open_ocean.tscn`.

## Controls

### Ship

Drag the wheel and the levers on the screen, or use the keys. Both work in the outside and bridge
views, and move the same controls. While you walk, the keys pause and the controls are hidden.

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
| L | Let go the mooring lines (harbour scene) |
| F5 | Restart, reading the ship's files again (open-ocean scene) |

On ships with steerable pods the helm turns the pods and the levers drive them. If there is a stern
thruster, Z and C swing the bow, so the stern thruster pushes the other way.

Giving any order yourself takes over from the autopilot. The ship carries on with the orders she had,
and the tugs stop. Making the lines fast and ordering the tugs are still the autopilot's alone.

### Views

| Key | View | Mouse and other keys |
| --- | --- | --- |
| 1 | Outside | Hold the right button to orbit. Wheel or R/F: distance. Q/E: turn. |
| 2 | Bridge | Hold the right button to look around. |
| 3 | On foot | Mouse looks. WASD walks, Shift runs, Space jumps, Esc frees the mouse, a click takes it back. Falling overboard puts you back at the start. |

| Key | Action |
| --- | --- |
| Tab | Show or hide the controls and the bar along the top |
| G | Next lighting preset |
| F1 | Settings |

The ocean viewer has its own: hold the right button to look, WASD and Q/E to fly, Shift for
faster, wheel for speed, H for the tuning panel, F for full screen.

## On the screen

**The wheel**, bottom left, gives the helm order. On the scale above it, the white mark is your order
and the blue one is where the rudder (or the pods) is now.

**The levers**, bottom right, are one for each engine or pod. The white handle is your order and the
blue bar is what the engine is doing. Linked levers move together; press "Levers linked" to separate
them. Each tunnel thruster has a slider below, pushing its own end of the ship.

**The bar along the top** shows who is steering, speed through the water, compass heading, the time
and the view, plus the wind of the moment: where it blows from and how hard. In shallow water it adds
the depth under the keel, and it shows the time speed when that isn't real time.

## Settings (F1)

**Graphics** (remembered between runs)

| Lighting | Adds | Default on |
| --- | --- | --- |
| Low | Nothing: no ambient occlusion or bounced light; a coarser sea mesh | Integrated and software GPUs |
| Medium | Ambient occlusion, longer shadows and a slightly sharper picture | |
| High | Medium plus bounced light, global illumination (SDFGI), a fine sea mesh, finer ripples and foam, and full resolution | Discrete GPUs |

Anti-aliasing can be Auto, Off, FXAA, SMAA, TAA, TAA + SMAA, or MSAA 2x/4x/8x. Auto uses MSAA 2x
with Low and SMAA otherwise. MSAA hides the Medium and High lighting effects in this Godot
version, and the panel warns when you combine them.

3D resolution draws the view smaller and scales it up (FSR), which makes a slow graphics card faster
and the picture a little softer. Auto is 67% with Low, 75% with Medium
and full size with High.

**Weather:** seven sea states from calm to storm, or your own wind speed and direction, gusts, wave
height, swell and visibility. The ship feels the new sea too.

**Time:** paused, real time, 2x, 5x or 10x, to get a big ship up to speed or pass a quiet stretch. It
is one speed for everything: ships, sea, wakes and sky. If your computer can't manage the speed
smoothly, all of them run slower together, and the top bar shows both, such as "6.5x (of 10x)".
The ship answers that much faster too, so go back to real time before anything that needs care.

**Sky:** local time, date, year, latitude, longitude, air clarity, sea albedo and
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
