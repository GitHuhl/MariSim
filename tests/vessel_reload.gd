extends SceneTree
## Working on a ship with the game running (docs/VESSELS.md): choosing her in F1 > Vessel starts the
## open ocean with her, and F5 reads her model, vessel.cfg and dynamics.cfg from disk again. A
## mistake in a file brings up the built-in ship, and F5 after fixing it brings her back.
## Exit code 1 on failure.
##   godot4 --path . -s res://tests/vessel_reload.gd   (needs a RenderingDevice, so not --headless)

const SCENE := "res://scenes/open_ocean.tscn"

var dir := OS.get_user_data_dir().path_join("vessels_on_test/my_ship")
var step := 0
var frames := 0
var failures := 0

func _initialize() -> void:
	node_added.connect(func(node : Node) -> void:
		if node is ShipScene: node.ship_waves_enabled = false) # not needed here, and slow on lavapipe
	DirAccess.make_dir_recursive_absolute(dir)
	_model("res://tests/data/blender_ship.glb")
	_write("vessel.cfg", "[vessel]\nid=\"test.my_ship\"\nname=\"First\"\n")
	_write("dynamics.cfg", "[hydrostatics]\ndraft=2.0\n")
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
	var pack := scene.pack
	match step:
		0:
			_check(pack.id == "marisim.demo_coaster", "starts with the built-in ship")
			scene.settings.vessel_chosen.emit(dir) # the button in F1 > Vessel
		1:
			_check(pack.display_name == "First" and absf(pack.loading.draft - 2.0) < 0.01, "F1 > Vessel sails the chosen ship")
			_check(scene.sim.get_body_units(scene.ship_id).is_empty(), "she has no engine yet")
			_write("vessel.cfg", "[vessel]\nid=\"test.my_ship\"\nname=\"Second\"\n")
			_write("dynamics.cfg", "[hydrostatics]\ndraft=1.5\n[propulsion.main]\ntype=\"propeller\"\n")
			_f5()
		2:
			_check(pack.display_name == "Second", "F5 reads vessel.cfg again")
			_check(absf(pack.loading.draft - 1.5) < 0.01 and scene.sim.get_body_units(scene.ship_id).size() == 1, "F5 reads dynamics.cfg again")
			_check(absf(pack.hull.length - 40.0) < 0.5 and scene.ship.find_child("bow_mark", true, false) != null, "same model so far")
			_model("res://tests/data/bare_coaster.glb")
			_f5()
		3:
			_check(pack.hull.length > 50.0 and scene.ship.find_child("bow_mark", true, false) == null, "F5 reads an exported model again (%.0f m long)" % pack.hull.length)
			_write("vessel.cfg", "[model]\nvisual=\"missing.glb\"\n")
			print("vessel_reload: a message about missing.glb is expected here")
			_f5()
		4:
			_check(pack.id == "marisim.demo_coaster", "a mistake brings up the built-in ship")
			_write("vessel.cfg", "[vessel]\nname=\"Third\"\n")
			_f5()
		5:
			_check(pack.display_name == "Third", "fixed, F5 brings her back")
			return _finish()
	step += 1
	return false

func _f5() -> void:
	var event := InputEventKey.new()
	event.physical_keycode = KEY_F5
	event.pressed = true
	Input.parse_input_event(event)

func _model(from : String) -> void:
	DirAccess.copy_absolute(ProjectSettings.globalize_path(from), dir.path_join("ship.glb"))

func _write(file : String, text : String) -> void:
	var f := FileAccess.open(dir.path_join(file), FileAccess.WRITE)
	f.store_string(text)

func _check(ok : bool, what : String) -> void:
	print("vessel_reload: %s %s" % ["ok  " if ok else "FAIL", what])
	if not ok: failures += 1

func _finish() -> bool:
	if failures > 0: push_error("vessel_reload: %d check(s) failed" % failures)
	print("vessel_reload: %s" % ("OK" if failures == 0 else "FAIL"))
	quit(0 if failures == 0 else 1)
	return true
