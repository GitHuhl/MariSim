extends SceneTree
## Restarting the open-ocean scene (F5, or picking another ship) gives the same sea and fog each
## time, whatever weather was set before: the scene's shared resources are handed back when it
## ends. Exit code 1 on failure.
##   godot4 --path . -s res://tests/restart.gd   (needs a RenderingDevice, so not --headless)

const SCENE := "res://scenes/open_ocean.tscn"
const LOADS := 4
const TOLERANCE := 0.1 # the seas are measured at slightly different times

var loads := 0
var frames := 0
var first := {}
var failures := 0

func _initialize() -> void:
	node_added.connect(func(node : Node) -> void:
		if node is ShipScene: node.ship_waves_enabled = false) # not needed here, and slow on lavapipe
	change_scene_to_file(SCENE)

func _process(_delta : float) -> bool:
	var scene := current_scene as ShipScene
	if scene == null or scene.ship_id < 0:
		frames += 1
		if frames > 100:
			_check(false, "the scene starts")
			return _finish()
		return false
	frames = 0
	var now := _measure(scene)
	print("restart: load %d: %s" % [loads, now])
	if loads == 0:
		first = now
		_check(now.hs > 1.0 and now.hs < 3.5, "moderate breeze at first: Hs %.2f m (1-3.5)" % now.hs)
	else:
		_check(absf(now.hs - first.hs) < TOLERANCE * first.hs, "restart %d: same wave height, %.2f m" % [loads, now.hs])
		for key in ["cascades", "fog_begin", "fog_end"]:
			_check(now[key] == first[key], "restart %d: same %s" % [loads, key])
	loads += 1
	if loads == LOADS: return _finish()
	# Leave with other weather, so anything that isn't handed back shows.
	scene.weather.set_preset(5) # gale
	scene.weather.wind_from += 40.0
	scene.weather.visibility = 3000.0
	scene.apply_weather()
	reload_current_scene()
	return false

func _measure(scene : ShipScene) -> Dictionary:
	var origin := scene.sim.get_origin()
	var cascades := []
	for p : WaveCascadeParameters in scene.water.parameters:
		cascades.append([p.wind_speed, p.wind_direction, p.displacement_scale, p.normal_scale, p.swell, p.whitecap])
	var env := scene._environment()
	return { "hs": Weather.measure_hs(scene.sim, origin[0], origin[2]), "cascades": cascades,
			"fog_begin": env.fog_depth_begin, "fog_end": env.fog_depth_end }

func _check(ok : bool, what : String) -> void:
	print("restart: %s %s" % ["ok  " if ok else "FAIL", what])
	if not ok: failures += 1

func _finish() -> bool:
	if failures > 0: push_error("restart: %d check(s) failed" % failures)
	print("restart: %s" % ("OK" if failures == 0 else "FAIL"))
	quit(0 if failures == 0 else 1)
	return true
