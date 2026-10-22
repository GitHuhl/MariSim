extends Node
## Physical sky (assets/sky/sky_system.gd: the Prague sky model, Sun, Moon, stars) in the
## open-ocean scene at 50 N 0 E: the dataset loads, the sky shader takes over the panorama; through
## a summer day (noon, afternoon, sunset, dusk, night) the sun light dims and reddens, then goes
## out, while the exposure adapts; on the full-moon night of 13 January 2025 the Moon lights the
## scene at its physical level (0.1-0.35 lux) in a warmer colour than the Sun, and the Moon light
## is off by day; on the new-moon night of 29 January 2025 there's no moonlight and the stars
## show. Saves a frame of each to $MARISIM_SKY_OUT (default res://smoke-out/sky).
## Exit code 1 on failure. Run: godot4 --path . res://tests/sky.tscn

const SCENE := preload("res://scenes/open_ocean.tscn")
# [name, year, day of year, local time (UTC at 0 E), camera yaw, camera pitch]
const STAGES := [
	["noon", 2026, 172, 12.0, 0.6, 0.12], ["afternoon", 2026, 172, 17.0, 0.6, 0.12], ["sunset", 2026, 172, 19.9, 0.6, 0.12],
	["dusk", 2026, 172, 20.6, 0.6, 0.12], ["night", 2026, 172, 23.5, 0.6, 0.12],
	["full_moon", 2025, 13, 23.0, PI, 0.12], ["new_moon", 2025, 29, 23.0, 0.0, 0.05],
]
const SETTLE := 25 # frames per stage (radiance cubemap, fog, water catch up)

var scene : ShipScene
var frame := 0
var failures := 0
var stage := -1
var readings := {}
var out_dir := ""

func _ready() -> void:
	scene = SCENE.instantiate()
	scene.vessel = ProjectSettings.globalize_path("res://vessels/marisim.demo_coaster")
	scene.ship_waves_enabled = false
	add_child(scene)
	out_dir = OS.get_environment("MARISIM_SKY_OUT")
	if out_dir.is_empty(): out_dir = ProjectSettings.globalize_path("res://smoke-out/sky")
	DirAccess.make_dir_recursive_absolute(out_dir)

func _process(_delta : float) -> void:
	frame += 1
	var sky : SkySystem = scene.sky
	if frame == 2:
		_check(sky.available, "sky dataset loaded (%s)" % sky.error)
		if not sky.available: return _finish()
		_check(scene._environment().sky.sky_material is ShaderMaterial, "sky shader replaces the panorama")
		sky.set_time_speed(0.0)
		sky.set_latitude(50.0)
		sky.set_longitude(0.0)
		scene.hud.visible = true
		scene.cams.orbit_distance = 160.0
	if frame >= 3 and (frame - 3) % SETTLE == 0:
		if stage >= 0: _record()
		stage += 1
		if stage >= STAGES.size(): return _evaluate()
		var s : Array = STAGES[stage]
		sky.set_datetime(s[1], s[2], s[3])
		scene.cams.orbit_yaw = s[4]
		scene.cams.orbit_pitch = s[5]
		sky.update(scene.sim.get_time())
		sky._apply(sky._bake(sky._conditions())) # synchronously, for the test
		if stage == STAGES.size() - 1: _point_at_sky()

# New moon: from the helm, look up into the sky, where the stars are.
func _point_at_sky() -> void:
	scene.cams.set_mode(ShipCameras.Mode.HELM)
	scene.cams.helm_pitch = 0.6

func _record() -> void:
	var sky : SkySystem = scene.sky
	var name : String = STAGES[stage][0]
	var sun : DirectionalLight3D = scene.main.get_node("Sun")
	var img := get_viewport().get_texture().get_image()
	img.save_png(out_dir.path_join("sky_%d_%s.png" % [stage, name]))
	var c := sun.light_color.srgb_to_linear()
	var mc := sky.moon_light.light_color.srgb_to_linear()
	var mi : Color = sky._baked.moon_irradiance
	readings[name] = { "sun_elevation": sky.state.sun_elevation, "moon_elevation": sky.state.moon_elevation, "sun_on": sun.visible,
			"energy": sun.light_energy if sun.visible else 0.0, "red_blue": c.r / maxf(c.b, 1e-4), "exposure": sky.exposure,
			"moon_on": sky.moon_light.visible, "moon_red_blue": mc.r / maxf(mc.b, 1e-4), "moon_lux": 683.0 * (0.2126 * mi.r + 0.7152 * mi.g + 0.0722 * mi.b),
			"lit": sky.state.moon_illuminated, "bright_pixels": _bright_pixels(img) }
	var r : Dictionary = readings[name]
	print("sky: %-9s %s  sun %+5.1f  moon %+5.1f (%3d %% lit, %.3f lux, light %s)  sun light %s %.2f  exposure %.4f  bright px %d" % [name,
			sky.clock_text(), r.sun_elevation, r.moon_elevation, roundi(100.0 * r.lit), r.moon_lux, "on " if r.moon_on else "off",
			"on " if r.sun_on else "off", r.energy, r.exposure, r.bright_pixels])

# Small bright points in the upper half (stars), against a dark sky.
func _bright_pixels(img : Image) -> int:
	var n := 0
	for y in range(60, img.get_height() / 2, 2):
		for x in range(0, img.get_width(), 2):
			var p := img.get_pixel(x, y)
			# A point well above the dark sky a few pixels away.
			if p.v > 0.08 and p.v > 4.0 * img.get_pixel(mini(x + 4, img.get_width() - 1), y).v: n += 1
	return n

func _evaluate() -> void:
	var noon : Dictionary = readings.noon
	var afternoon : Dictionary = readings.afternoon
	var sunset : Dictionary = readings.sunset
	var night : Dictionary = readings.night
	var full : Dictionary = readings.full_moon
	var new : Dictionary = readings.new_moon
	_check(noon.sun_elevation > 62.5 and noon.sun_elevation < 64.0, "noon sun ~63.4 deg up (%.1f)" % noon.sun_elevation)
	_check(noon.energy > 1.0 and noon.energy < 6.0, "noon sun light energy 1-6 (%.2f)" % noon.energy)
	_check(afternoon.red_blue > noon.red_blue and sunset.red_blue > afternoon.red_blue, "the sun reddens toward sunset")
	_check(sunset.energy < 0.5 * noon.energy, "low sun dimmer (%.2f vs %.2f)" % [sunset.energy, noon.energy])
	_check(afternoon.energy < noon.energy * 1.05, "afternoon sun no brighter than noon (%.2f vs %.2f)" % [afternoon.energy, noon.energy])
	_check(not night.sun_on, "no sun light at night")
	_check(night.exposure > noon.exposure, "exposure adapts to the dark")
	_check(not noon.moon_on, "no moonlight by day")
	_check(full.lit > 0.97 and full.moon_elevation > 40.0, "13 Jan 2025 23:00: full moon high (%.0f %% lit, %.1f deg)" % [100.0 * full.lit, full.moon_elevation])
	_check(full.moon_on and full.moon_lux > 0.1 and full.moon_lux < 0.35, "full moon lights the scene at 0.1-0.35 lux (%.3f)" % full.moon_lux)
	_check(full.moon_red_blue > noon.red_blue, "moonlight warmer than noon sunlight (r/b %.2f vs %.2f)" % [full.moon_red_blue, noon.red_blue])
	_check(full.exposure > 100.0 * noon.exposure, "eyes adapt to moonlight (exposure x%.0f)" % (full.exposure / noon.exposure))
	_check(not new.moon_on and new.lit < 0.02, "29 Jan 2025: new moon, no moonlight")
	_check(new.bright_pixels > 40 and new.bright_pixels > 2 * full.bright_pixels, "stars on a moonless night, fewer under the full moon (%d vs %d)" % [new.bright_pixels, full.bright_pixels])
	_finish()

func _check(ok : bool, what : String) -> void:
	print("sky: %s %s" % ["ok  " if ok else "FAIL", what])
	if not ok: failures += 1

func _finish() -> void:
	if failures > 0: push_error("sky: %d check(s) failed" % failures)
	print("sky: %s" % ("OK" if failures == 0 else "FAIL"))
	get_tree().quit(0 if failures == 0 else 1)
