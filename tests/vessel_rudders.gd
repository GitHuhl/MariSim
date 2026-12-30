extends SceneTree
## Rudders from the model (docs/VESSELS.md): rudder1, rudder2 and so on turn with the helm about
## their origins, their area measured from the mesh, and steer a vessel that has no engine whenever
## she moves through the water. The open ocean gives her a wheel and no levers.
## tests/data/blender_rudders.py made the model.
## Exit code 1 on failure.
##   godot4 --path . -s res://tests/vessel_rudders.gd   (needs a RenderingDevice, so not --headless)

const MODEL := "res://tests/data/blender_rudders.glb"

var dir := OS.get_user_data_dir().path_join("test_packs/blender_rudders")
var ok := true
var frames := 0
var chosen := false

func _initialize() -> void:
	node_added.connect(func(node : Node) -> void:
		if node is ShipScene: node.ship_waves_enabled = false) # not needed here, and slow on lavapipe
	DirAccess.make_dir_recursive_absolute(dir)
	DirAccess.copy_absolute(ProjectSettings.globalize_path(MODEL), dir.path_join("barge.glb"))
	var pack := VesselPack.open(dir)
	_expect(pack.load_pack(), "loads")
	print(pack.report())
	var rudders := pack.model_rudders()
	_expect(rudders.size() == 2 and absf(rudders[0].position.x + 0.6) < 0.01, "two rudders, where their origins are")
	_expect(absf(rudders[0].area - 0.4) < 0.01, "0.5 x 0.8 m blades: area measured (%.2f m2)" % rudders[0].area)
	_expect(pack.has_rudder() and not pack.has_propulsion(), "a rudder and no engine")

	var sim := SimWorld.new()
	var barge := pack.spawn(sim, PackedFloat64Array([0.0, 0.0, 0.0]), 0.0)
	_expect(sim.get_body_units(barge).is_empty(), "no levers")
	var visual := pack.instantiate_visual()
	var parts := MovingParts.new(pack, visual)
	parts.update(sim, barge)
	var rest := _trailing(visual)
	sim.set_wind(12.0, 180.0) # from astern
	for i in 120 * 60: sim.step()
	var state := sim.get_body_state(barge)
	var before : float = state.heading_deg # positive to port
	print("vessel_rudders: before the wind for 60 s: %.2f m/s, heading %.1f" % [state.surge, before])
	_expect(state.surge > 0.2, "the wind drives her along")
	sim.set_body_helm(barge, 1.0)
	for i in 120 * 20: sim.step()
	parts.update(sim, barge)
	state = sim.get_body_state(barge)
	_expect(wrapf(before - state.heading_deg, -180.0, 180.0) > 3.0, "starboard helm turns her to starboard (%.1f degrees)" % wrapf(before - state.heading_deg, -180.0, 180.0))
	_expect(_trailing(visual).x > rest.x + 0.1, "the blades swing to starboard")
	visual.free()
	change_scene_to_file("res://scenes/open_ocean.tscn")

func _process(_delta : float) -> bool:
	var scene := current_scene as ShipScene
	if scene == null or scene.ship_id < 0:
		frames += 1
		if frames > 100:
			_expect(false, "the scene starts")
			return _finish()
		return false
	if not chosen:
		chosen = true
		frames = 0
		scene.settings.vessel_chosen.emit(dir)
		return false
	_expect(scene.hud.wheel != null and scene.hud.levers.is_empty(), "a wheel on the screen, and no levers")
	return _finish()

# The aft edge of rudder1.
func _trailing(visual : Node3D) -> Vector3:
	return VesselPack.transform_within(visual.find_child("rudder1", true, false), visual) * Vector3(0.0, -0.4, -0.4)

func _expect(condition : bool, label : String) -> void:
	print("vessel_rudders check %-62s %s" % [label, "ok" if condition else "FAIL"])
	if not condition: ok = false

func _finish() -> bool:
	print("vessel_rudders: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("vessel_rudders: rudders from the model are wrong")
	quit(0 if ok else 1)
	return true
