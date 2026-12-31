# Third-party code and data

MariSim itself is [AGPL-3.0-or-later](../LICENSE). The parts below came from elsewhere and keep their own
licences. Their notices must stay in the repository and in every copy of the game.

| Component | Where | Licence | Notes |
| --- | --- | --- | --- |
| [GodotOceanWaves](https://github.com/2Retr0/GodotOceanWaves), Ethan Truong | `main.*`, `assets/water/`, `assets/shaders/` | MIT ([notice](../licenses/GodotOceanWaves.txt)) | Ocean renderer. Changed, see below. [Original README](upstream/GodotOceanWaves-README.md). |
| OTFFT DIT Stockham algorithm, Takuya Okahisa | FFT compute shaders | MIT | Came with GodotOceanWaves. [Notice missing](trackers/known-problems.md#licences-to-settle-before-a-release). |
| *Evening Road 01 (Pure Sky)*, Jarod Guest, Poly Haven | `assets/skybox.png` | CC0 | Came with GodotOceanWaves |
| [Free-look camera](https://github.com/MarcPhi/godot-free-look-camera), Marc Nahr | `assets/player/camera.gd` | MIT ([notice](../licenses/godot-free-look-camera.txt)) | Came with GodotOceanWaves |
| [imgui-godot](https://github.com/pkdawson/imgui-godot), Patrick Dawson | `addons/imgui-godot/` | MIT ([notice](../licenses/imgui-godot.txt)) | Came with GodotOceanWaves. Its libraries contain [Dear ImGui](https://github.com/ocornut/imgui), Omar Cornut, MIT ([notice](../licenses/dear-imgui.txt)). |
| [Prague sky model](https://github.com/PetrVevoda/pragueskymodel), Charles University | `native/thirdparty/pragueskymodel/` | Apache-2.0 | Unmodified. [Details](../native/thirdparty/pragueskymodel/README.MariSim.md). A binary that contains it must carry the licence text. |
| Prague sky dataset | Downloaded by Nix, not in git | From the authors | Check the terms before shipping it with a release |
| Yale Bright Star Catalogue, 5th edition | `assets/sky/bsc5.txt` | Public domain | Converted from [YaleBrightStarCatalog](https://github.com/brettonw/YaleBrightStarCatalog) (MIT, Bretton Wade) |
| [Barlow](https://github.com/jpt/barlow), The Barlow Project Authors | `assets/fonts/` | OFL-1.1 ([licence](../assets/fonts/Barlow-OFL.txt)) | On-screen controls. Unmodified. |
| [godot-cpp](https://github.com/godotengine/godot-cpp) | Downloaded by Nix | MIT | |

Before adding a ship model or other art, check that its licence allows sharing it, and add it here.

## Following GodotOceanWaves

It was imported with its full history. To look at newer upstream changes:

```sh
git remote add upstream https://github.com/2Retr0/GodotOceanWaves
git fetch upstream
```

## Changes to GodotOceanWaves

Anything not listed is as imported. Record new changes here.

**Fixes for newer Godot versions and other drivers**

- `wave_generator.gd`: `spectrum_modulate` has its own uniform set. Sharing the one made for
  `spectrum_compute` is refused by Godot 4.4 and later.
- `fft_compute.glsl`: threads beyond the map size no longer return before a barrier. With maps under
  1024 this gave all zeros on lavapipe.
- `clipmap_high.obj.import`: automatic mesh simplification is off. It would flatten distant waves.
- `project.godot`, `.import` and `.uid` files: Godot's own 4.3 to 4.6 migration, and the new name. The window's
  canvas expands with its shape instead of stretching, so round controls stay round.

**Following the physics**

- `wave_cascade_parameters.gd` gains `time_offset`. `water.gd` gains `set_wave_time()` and
  `set_origin_offset()`. `water.gdshader` and `sea_spray_particle.gdshader` add `map_offsets` to their
  texture coordinates.
- `water.gd` and `wave_generator.gd` (`update_now()`): with a physics clock, every layer that moves the
  surface is updated every frame, together. Without one, updates are spread over frames as before.
- `water.gd`, `sea_spray.gdshader`, `sea_spray_particle.gdshader`: foam and the whitecap spray run on the
  waves' clock (`sea_time`) instead of real time, so they pause and speed up with the sea.
- `spectrum_compute.glsl`: the random numbers belong to the wave instead of the texel, so all map sizes
  show the same waves. The 1024 map's waves are the same as before, moved by half a texel (4 cm).
- `spectrum_modulate.glsl`: waves run toward `wind_direction`. Before, they ran the opposite way.
- `water.gd`: the low mesh quality is generated, and `clipmap_low.obj` is gone. Its 4 to 8 m spacing
  drew the sea up to 0.2 m away from where ships float.
- `wave_generator.gd`: the displacement texture can be read back, for the tests.
- `sea_spray_particle.gdshader`, `sea_spray.gdshader`: spray blows downwind and thins out where the water
  drops away beneath it. `water.gd` hands them the first layer's wind.

**Additions to `water.gdshader`.** Each leaves the picture as it was while its input isn't set.

- Wake mask: foam, slick, bubbles, and roughness that varies by place.
- Ship waves and turbulence from the grid, and distant ship waves from their map.
- Shore map: waves flatten in shallow water, with surf on absorbing shores.
- `OWN_SKY_REFLECTION`: a variant built at run time for the Medium and High presets.

**Changes to how things look**

- `water.gdshader`: reflections take the light's colour and strength. Before, every light glinted like a
  white sun. The water now receives shadows.
- `water.gdshader`: waves keep their full height to 800 m from the camera (`displacement_fade`) instead
  of fading from 150 m.
- `water.gd`: a mesh out to the horizon (`horizon_mesh.gd`, `horizon_extent`).
- `main.tscn`: fog from 1.5 to 12 km, and a camera that sees 20 km.

The original README moved to `docs/upstream/`.
