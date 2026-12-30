extends SceneTree
## Outboard motors from the model (docs/VESSELS.md): outboard1, outboard2 and so on steer by turning
## about their origins, with no rudder, and their propellers are parented to them.
## tests/data/blender_outboards.py made the model.
## Exit code 1 on failure. Run: godot4 --headless --path . -s res://tests/vessel_outboards.gd

const MODEL := "res://tests/data/blender_outboards.glb"

var ok := true

func _initialize() -> void:
	var dir := OS.get_user_data_dir().path_join("test_packs/blender_outboards")
	DirAccess.make_dir_recursive_absolute(dir)
	for f in ["vessel.cfg", "dynamics.cfg"]: DirAccess.remove_absolute(dir.path_join(f))
	DirAccess.copy_absolute(ProjectSettings.globalize_path(MODEL), dir.path_join("boat.glb"))
	var pack := _load(dir)
	print(pack.report())
	_expect(pack.model_outboards().map(func(o): return o.node) == ["outboard1", "outboard2"], "two outboards, port to starboard")
	_expect(pack.shafts().is_empty() and pack.model_propellers().map(func(p): return p.outboard) == [0, 1], "their propellers aren't engines of their own")
	_expect(absf(pack.hull.length - 6.0) < 0.05, "the motors aren't part of the hull")
	_expect(absf(pack.model_outboards()[0].position.y - 0.05) < 0.02, "they push at their propellers' height")

	var sim := SimWorld.new()
	var boat := pack.spawn(sim, PackedFloat64Array([0.0, 0.0, 0.0]), 0.0)
	var units := sim.get_body_units(boat)
	_expect(units.size() == 2 and units.all(func(u): return u.outboard and absf(u.helm_deg - 30.0) < 0.01) and units[0].side == -1, "two levers, 30 degrees at full helm")
	var visual := pack.instantiate_visual()
	var parts := MovingParts.new(pack, visual)
	parts.update(sim, boat)
	var pivot := _at(visual, "outboard1")
	var prop := _at(visual, "prop1")
	sim.set_body_controls(boat, 1.0, 0.0)
	for i in 120 * 80: sim.step()
	parts.update(sim, boat)
	var state := sim.get_body_state(boat)
	print("vessel_outboards: full ahead for 80 s: %.2f m/s, heading %.1f, trim %.1f, heel %.1f" % [state.surge, state.heading_deg, state.trim_deg, state.heel_deg])
	_expect(absf(state.surge / (0.4 * sqrt(9.81 * 6.0)) - 1.0) < 0.1 and absf(state.trim_deg) < 8.0, "estimated thrust gives hull speed")
	_expect(absf(wrapf(state.heading_deg, -180.0, 180.0)) < 3.0, "she keeps straight")
	_expect(_at(visual, "prop1").is_equal_approx(prop), "helm midships: the motors point ahead")
	var before : float = state.heading_deg # positive to port
	sim.set_body_helm(boat, 1.0)
	for i in 120 * 3: sim.step()
	parts.update(sim, boat)
	state = sim.get_body_state(boat)
	_expect(wrapf(before - state.heading_deg, -180.0, 180.0) > 5.0, "starboard helm turns her to starboard")
	_expect(_at(visual, "outboard1").is_equal_approx(pivot), "the motor swings about its origin")
	_expect(_at(visual, "prop1").x > prop.x + 0.1, "her propellers swing to starboard, pushing the stern to port")
	_expect(absf(state.rudder_deg - 30.0) < 0.1, "the motors' legs are her rudder")
	visual.free()

	_write(dir, "[propulsion.motors]\ntype=\"outboard\"\nmax_thrust=1.5\nmax_angle=40\n[rudder.main]\nmax_angle=20\n")
	var own := _load(dir)
	var t : Array = own.thruster_settings()
	_expect(t.size() == 2 and t.all(func(o): return o.max_thrust == 1500.0 and o.helm_angle_deg == 40.0), "dynamics.cfg sets their thrust and angle")
	_expect(own.propulsion_settings().max_rudder_deg == 20.0, "a rudder of her own is kept")

	# No such objects in the model: from the file alone, with positions.
	_write(dir, "[propulsion.motor]\ntype=\"outboard\"\nposition=Vector3(0, 0.3, 3)\n")
	DirAccess.copy_absolute(ProjectSettings.globalize_path("res://tests/data/blender_ship.glb"), dir.path_join("boat.glb"))
	var file := _load(dir)
	_expect(file.thruster_settings().size() == 1 and file.thruster_settings()[0].position.z == 3.0 and file.model_outboards().is_empty(), "outboards without objects in the model")

	print("vessel_outboards: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("vessel_outboards: outboards from the model are wrong")
	quit(0 if ok else 1)

func _load(path : String) -> VesselPack:
	var pack := VesselPack.open(path)
	_expect(pack.load_pack(), "%s loads" % path.get_file())
	return pack

func _at(visual : Node3D, node : String) -> Vector3:
	return VesselPack.transform_within(visual.find_child(node, true, false), visual).origin

func _write(dir : String, text : String) -> void:
	var f := FileAccess.open(dir.path_join("dynamics.cfg"), FileAccess.WRITE)
	f.store_string(text)

func _expect(condition : bool, label : String) -> void:
	print("vessel_outboards check %-62s %s" % [label, "ok" if condition else "FAIL"])
	if not condition: ok = false
