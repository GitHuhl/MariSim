extends Node
## Open-ocean scene (scenes/open_ocean.tscn) rendered: the demo coaster at full ahead at 20x
## reaches a sensible speed and stays afloat; the settings panel builds; every anti-aliasing
## mode applies; weather presets give their wave heights on the physics sea, and back.
## Exit code 1 on failure. Run: godot4 --path . res://tests/open_ocean.tscn

const SCENE := preload("res://scenes/open_ocean.tscn")
const FRAMES := 300

var scene : ShipScene
var frame := 0
var failures := 0

func _ready() -> void:
	scene = SCENE.instantiate()
	scene.vessel = ProjectSettings.globalize_path("res://vessels/marisim.demo_coaster")
	scene.ship_waves_enabled = false # the eWave grid can't keep up at 20x on lavapipe
	scene.time_scale = 20.0
	scene.limit_speed = false
	add_child(scene)
	scene.sim.set_body_controls(scene.ship_id, 1.0, 0.0)

func _process(_delta : float) -> void:
	frame += 1
	if scene.ship_id < 0:
		_check(false, "ship spawned")
		return _finish()
	if frame <= GraphicsQuality.AA.size():
		GraphicsQuality.apply_aa(get_viewport(), scene.graphics, frame - 1) # every mode once
	if frame == 60:
		_check(scene.settings.weather != null, "settings panel built")
		scene.settings.visible = true # rendered in the next frames
	if frame == 90:
		scene.settings.visible = false
	if frame == FRAMES - 10:
		# Weather (all at one physics time, so the seas compare exactly).
		# (A rebuild evaluates the sea at the current time; a step evaluates it at the start of
		# the step: compare rebuilt with rebuilt.)
		var com0 : PackedFloat64Array = scene.sim.get_body_state(scene.ship_id).centre_of_mass
		scene.apply_weather()
		var moderate := Weather.measure_hs(scene.sim, com0[0], com0[2])
		scene.weather.set_preset(5) # gale
		scene.apply_weather()
		var gale := Weather.measure_hs(scene.sim, com0[0], com0[2])
		_check(moderate > 1.0 and moderate < 3.5, "moderate breeze: Hs %.1f m (1-3.5)" % moderate)
		_check(gale > 4.0 and gale < 8.0, "gale rebuilds the physics sea: Hs %.1f m (4-8)" % gale)
		# The spray off the wave crests and the ships feel one wind, also after it turns.
		var from : float = scene.weather.wind_from
		for turn in [0.0, 130.0]:
			scene.weather.wind_from = from + turn
			scene.apply_weather()
			var ships : Vector3 = scene.sim.get_wind()
			var crests : Vector2 = scene.water.SPRAY_MAT.get_shader_parameter(&"wind")
			_check(ships.length() > 15.0 and crests.distance_to(Vector2(ships.x, ships.z)) < 0.01, "crest spray and ships feel the same wind, turned %.0f deg: %s" % [turn, crests])
		scene.weather.wind_from = from
		scene.weather.set_preset(Weather.MODERATE)
		scene.apply_weather()
		_check(Weather.measure_hs(scene.sim, com0[0], com0[2]) == moderate, "moderate preset restores the same sea")
	if frame == FRAMES:
		var st : Dictionary = scene.sim.get_body_state(scene.ship_id)
		var kn : float = st.surge * 3600.0 / 1852.0
		var com : PackedFloat64Array = st.centre_of_mass
		var surface : float = scene.sim.get_ocean_height(com[0], com[2])
		print("open_ocean: %.0f s, %.1f kn, heading %.1f deg, CoG %.2f m above the local surface" % [scene.sim.get_time(), kn, st.heading_deg, com[1] - surface])
		var mean : Vector3 = scene.sim.get_wind()
		var gust : Vector3 = scene.sim.get_wind_at_body(scene.ship_id)
		var spray : Vector2 = scene.water.SPRAY_MAT.get_shader_parameter(&"wind")
		_check(mean.distance_to(gust) > 0.001 and mean.distance_to(gust) < 0.6 * mean.length(), "the wind varies about its mean: %.1f, mean %.1f m/s" % [gust.length(), mean.length()])
		_check(spray.distance_to(Vector2(gust.x, gust.z)) < 0.01, "crest spray feels the gusts")
		_check(kn > 9.0 and kn < 14.0, "full ahead: 9-14 kn (%.1f)" % kn)
		_check(com[1] - surface > -1.0 and com[1] - surface < 3.0, "afloat")
		_finish()

func _check(ok : bool, what : String) -> void:
	print("open_ocean: %s %s" % ["ok  " if ok else "FAIL", what])
	if not ok: failures += 1

func _finish() -> void:
	if failures > 0: push_error("open_ocean: %d check(s) failed" % failures)
	print("open_ocean: %s" % ("OK" if failures == 0 else "FAIL"))
	get_tree().quit(0 if failures == 0 else 1)
