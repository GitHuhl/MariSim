extends Node
## The one speed control (F1 > Time > Speed) on the open-ocean scene. At real time, 10x and
## paused: the ship, the sea and the sky's clock all move by the same time; at 10x the ship's own
## waves miss none of it and she's soon under way; paused, nothing moves; the top bar
## says so. With the limit on, a speed this computer can't manage is lowered for all of them.
## Exit code 1 on failure. Run: godot4 --path . --fixed-fps 30 res://tests/time_speed.tscn
## (MARISIM_TIME_OUT=<dir> saves a frame)

const SCENE := preload("res://scenes/open_ocean.tscn")
const FRAMES := 30 # one second at 30 fps

var scene : ShipScene
var failures := 0

func _ready() -> void:
	scene = SCENE.instantiate()
	scene.vessel = ProjectSettings.globalize_path("res://vessels/marisim.demo_coaster")
	scene.limit_speed = false # exact, however slow this machine is
	add_child(scene)
	_run()

func _run() -> void:
	GraphicsQuality.apply_ship_waves(scene.ship_waves, GraphicsQuality.Level.LOW)
	scene.water.map_size = 256
	scene.sim.set_body_controls(scene.ship_id, 1.0, 0.0)
	await _frames(3)
	await _second("real time", 1.0)
	_check(_shown() == "", "no speed on the top bar at real time")
	scene.settings.speed_changed.emit(10.0)
	await _second("10x", 10.0)
	await _frames(3 * FRAMES)
	var surge : float = scene.sim.get_body_state(scene.ship_id).surge
	_check(surge > 1.5, "from rest to %.1f kn in 4 s at 10x" % (surge * 3600.0 / 1852.0))
	await _save("10x")
	_check(_shown() == "10x", "the top bar says 10x (%s)" % _shown())
	scene.settings.speed_changed.emit(0.0)
	await _frames(2)
	var at := scene.ship.transform
	await _second("paused", 0.0)
	_check(scene.ship.transform == at, "paused: the ship stands still")
	_check(_shown() == "Paused", "the top bar says paused (%s)" % _shown())

	# More than any machine can do, with the limit on: slower, and still together.
	scene.limit_speed = true
	scene.settings.speed_changed.emit(2000.0)
	await _frames(FRAMES)
	var limited : Dictionary = await _second("limited", -1.0)
	_check(limited.time > 0.5 and limited.time < 1000.0, "2000x is held to what this machine manages (%.1fx)" % limited.time)
	_check(_shown().ends_with("(of 2000x)"), "the top bar shows both (%s)" % _shown())
	if failures > 0: push_error("time_speed: %d check(s) failed" % failures)
	print("time_speed: %s" % ("OK" if failures == 0 else "FAIL"))
	get_tree().quit(0 if failures == 0 else 1)

## A second of frames at the present speed; `speed` < 0: whatever it is.
func _second(what : String, speed : float) -> Dictionary:
	var a := _now()
	await _frames(FRAMES)
	var b := _now()
	var time : float = b.sim - a.sim
	if speed >= 0.0: _check(absf(time - speed) < 1e-6, "%s: %.3f s simulated in one second" % [what, time])
	_check(absf(b.sea - a.sea - time) < 1e-9, "%s: the sea moved as long" % what)
	_check(absf(b.sky - a.sky - time) < 1e-3, "%s: the sky's clock too (%.4f s)" % [what, b.sky - a.sky])
	_check(absf(b.waves - a.waves - time) < 0.03, "%s: and the ship's own waves (%.3f s)" % [what, b.waves - a.waves])
	return { "time": time }

func _now() -> Dictionary:
	return { "sim": scene.sim.get_render_time(), "sea": scene.water.wave_time, "sky": scene.sky._sim_time - scene.sky._clock_base,
			"waves": scene.ship_waves.time_run }

func _shown() -> String:
	return scene.hud._labels["Time speed"].text

func _save(shot : String) -> void:
	var dir := OS.get_environment("MARISIM_TIME_OUT")
	if dir.is_empty(): return
	await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(dir.path_join("time_%s.png" % shot))

func _frames(n : int) -> void:
	for i in n: await get_tree().process_frame

func _check(ok : bool, what : String) -> void:
	print("time_speed: %s %s" % ["ok  " if ok else "FAIL", what])
	if not ok: failures += 1
