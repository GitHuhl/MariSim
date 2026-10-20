extends Node
## Physical sky (assets/sky/sky_system.gd, the Prague sky model) in the open-ocean scene: the
## dataset loads (MARISIM_SKY_DATASET, set by nix-shell / marisim-smoke), the sky shader takes
## over the panorama, and through a day (noon, afternoon, sunset, dusk, night) the sun light
## dims and reddens, then goes out, while the exposure adapts. Saves a frame of each to
## $MARISIM_SKY_OUT (default res://smoke-out/sky). Exit code 1 on failure.
## Run: godot4 --path . res://tests/sky.tscn

const SCENE := preload("res://scenes/open_ocean.tscn")
const TIMES := [12.0, 17.0, 19.9, 20.6, 23.5] # local solar time at 50 N on 21 June
const SETTLE := 25 # frames per time (radiance cubemap, fog, water catch up)

var scene : ShipScene
var frame := 0
var failures := 0
var stage := -1
var readings := []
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
		scene.hud.visible = true
		scene.cams.orbit_yaw = 0.6 # look west-north-west, toward the evening sun
		scene.cams.orbit_pitch = 0.12
		scene.cams.orbit_distance = 160.0
	if frame >= 3 and (frame - 3) % SETTLE == 0:
		if stage >= 0: _record()
		stage += 1
		if stage >= TIMES.size(): return _evaluate()
		sky.set_time_of_day(TIMES[stage])
		sky._apply(sky._bake(sky._conditions())) # synchronously, for the test

func _record() -> void:
	var sky : SkySystem = scene.sky
	var sun : DirectionalLight3D = scene.main.get_node("Sun")
	var img := get_viewport().get_texture().get_image()
	img.save_png(out_dir.path_join("sky_%02d%02d.png" % [int(TIMES[stage]), int(fmod(TIMES[stage], 1.0) * 60.0)]))
	var c := sun.light_color.srgb_to_linear()
	readings.append({ "time": TIMES[stage], "elevation": sky.sun_elevation, "visible": sun.visible,
			"energy": sun.light_energy if sun.visible else 0.0, "red_blue": c.r / maxf(c.b, 1e-4), "exposure": sky.exposure })
	print("sky: %05.2f h  sun %+5.1f deg  light %s energy %.2f  r/b %.1f  exposure %.4f" % [TIMES[stage], sky.sun_elevation,
			"on " if sun.visible else "off", readings[-1].energy, readings[-1].red_blue, sky.exposure])

func _evaluate() -> void:
	var noon : Dictionary = readings[0]
	var afternoon : Dictionary = readings[1]
	var sunset : Dictionary = readings[2]
	var night : Dictionary = readings[4]
	_check(noon.elevation > 60.0 and noon.elevation < 66.0, "noon sun ~63 deg up (%.1f)" % noon.elevation)
	_check(noon.energy > 1.0 and noon.energy < 6.0, "noon sun light energy 1-6 (%.2f)" % noon.energy)
	_check(afternoon.red_blue > noon.red_blue and sunset.red_blue > afternoon.red_blue, "the sun reddens toward sunset")
	_check(sunset.energy < 0.5 * noon.energy, "low sun dimmer (%.2f vs %.2f)" % [sunset.energy, noon.energy])
	_check(not night.visible, "no sun light at night")
	_check(night.exposure > noon.exposure, "exposure adapts to the dark")
	_check(afternoon.energy < noon.energy * 1.05, "afternoon sun no brighter than noon (%.2f vs %.2f)" % [afternoon.energy, noon.energy])
	_finish()

func _check(ok : bool, what : String) -> void:
	print("sky: %s %s" % ["ok  " if ok else "FAIL", what])
	if not ok: failures += 1

func _finish() -> void:
	if failures > 0: push_error("sky: %d check(s) failed" % failures)
	print("sky: %s" % ("OK" if failures == 0 else "FAIL"))
	get_tree().quit(0 if failures == 0 else 1)
