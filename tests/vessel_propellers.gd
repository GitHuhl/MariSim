extends SceneTree
## Propellers from the model (docs/VESSELS.md): prop1, prop2 and so on, as many as there are,
## become engines where their origins are and turn about their own shafts, the way their blades
## need to push the ship ahead. dynamics.cfg can still set their size and speed.
## tests/data/blender_props.py made the model.
## Exit code 1 on failure. Run: godot4 --headless --path . -s res://tests/vessel_propellers.gd

const MODEL := "res://tests/data/blender_props.glb"

var ok := true

func _initialize() -> void:
	var dir := OS.get_user_data_dir().path_join("test_packs/blender_props")
	DirAccess.make_dir_recursive_absolute(dir)
	for f in ["vessel.cfg", "dynamics.cfg"]: DirAccess.remove_absolute(dir.path_join(f))
	DirAccess.copy_absolute(ProjectSettings.globalize_path(MODEL), dir.path_join("blender_props.glb"))

	var pack := _load(dir)
	print(pack.report())
	var props := pack.model_propellers()
	_expect(props.map(func(p): return String(p.node).to_lower()) == ["prop1", "prop2", "prop3", "prop4"], "four propellers found, by number")
	_expect(props.map(func(p): return p.shaft) == [1, 2, 0, 3], "engines run from port to starboard")
	_expect(props.map(func(p): return p.turn) == [-1, 1, -1, 1], "each turns the way its blades push ahead")
	_expect(absf(props[0].position.x + 1.0) < 0.01 and absf(props[1].position.x - 1.0) < 0.01 and props[0].position.z > 15.0, "they are where their origins are")
	_expect(absf(props[0].diameter - 1.4) < 0.01 and absf(props[1].diameter - 1.4) < 0.01 and absf(props[3].diameter - 1.0) < 0.01, "diameters measured, tilted and turned ones too")
	_expect(absf(props[1].axis.y - sin(deg_to_rad(8.0))) < 0.001 and props[3].axis.z < -0.999, "shaft lines: tilted, and the object's own Z")
	_expect(pack.warnings.is_empty() or not "prop" in "\n".join(pack.warnings), "nothing to warn about")
	_expect(pack.hull.depth < 4.1 and absf(pack.hull.length - 40.0) < 0.2, "propellers aren't part of the hull")

	var sim := SimWorld.new()
	var ship := pack.spawn(sim, PackedFloat64Array([0.0, 0.0, 0.0]), 0.0)
	_expect(sim.get_body_units(ship).map(func(u): return u.side) == [-1, -1, 1, 1], "two engines to port, two to starboard")
	var visual := pack.instantiate_visual()
	var parts := MovingParts.new(pack, visual)
	parts.update(sim, ship)
	var before := _tips(visual)
	sim.set_body_unit(ship, 1, 1.0)
	sim.set_body_unit(ship, 2, 1.0)
	for i in 12: # 0.1 s: a small turn
		sim.step()
		parts.update(sim, ship)
	var after := _tips(visual)
	_expect(after.prop1.tip.x < before.prop1.tip.x - 0.001, "prop1 turns anticlockwise seen from astern")
	_expect(after.prop2.tip.x > before.prop2.tip.x + 0.001, "prop2 turns clockwise")
	_expect(after.prop4 == before.prop4 and after.prop3 == before.prop3, "the outer pair, stopped, stands still")
	for i in 600:
		sim.step()
		parts.update(sim, ship)
	after = _tips(visual)
	_expect(after.prop2.origin.is_equal_approx(before.prop2.origin), "the origin stays put")
	var axis : Vector3 = props[1].axis
	_expect(absf((after.prop2.tip - after.prop2.origin).dot(axis) - (before.prop2.tip - before.prop2.origin).dot(axis)) < 0.001, "the tilted one turns about its own shaft")
	for i in 3600: sim.step()
	var state := sim.get_body_state(ship)
	print("vessel_propellers: 35 s with two of four engines ahead: %.2f m/s at %.0f rpm" % [state.surge, state.shaft_rpm[1]])
	_expect(state.surge > 0.5, "she goes ahead with nothing else set")
	visual.free()

	_write(dir, "[propulsion.main]\ndiameter=1.2\nmax_rpm=300\n")
	var set_by_file := _load(dir)
	var s := set_by_file.propulsion_settings()
	_expect(s.max_rpm == 300.0 and s.prop_diameter == 1.2 and s.shafts.size() == 4 and not s.shafts[0].has("diameter"), "dynamics.cfg sets their size and speed")
	_write(dir, "[propulsion.pod]\ntype=\"azimuth\"\nposition=Vector3(0, 1, 18)\n")
	var pods := _load(dir)
	_expect(pods.shafts().is_empty() and pods.propulsion_settings().has("no_main_screw"), "a ship driven by pods gets no engines from them")
	DirAccess.remove_absolute(dir.path_join("dynamics.cfg"))

	var demo := _load(ProjectSettings.globalize_path("res://vessels/marisim.demo_coaster"))
	_expect(demo.shafts().is_empty() and demo.propulsion_settings().prop_diameter == 2.4, "the built-in ship is unchanged")

	print("vessel_propellers: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("vessel_propellers: propellers from the model are wrong")
	quit(0 if ok else 1)

func _load(path : String) -> VesselPack:
	var pack := VesselPack.open(path)
	_expect(pack.load_pack(), "%s loads" % path.get_file())
	return pack

# Each propeller's origin and its topmost blade tip at the start, vessel frame.
var _top := {}
func _tips(visual : Node3D) -> Dictionary:
	var out := {}
	for i in range(1, 5):
		var node : MeshInstance3D = null
		for n in visual.find_children("*", "MeshInstance3D", true, false):
			if String(n.name).to_lower() == "prop%d" % i: node = n
		var xf := VesselPack.transform_within(node, visual)
		var verts : PackedVector3Array = node.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
		if not _top.has(i):
			_top[i] = 0
			for k in verts.size():
				if (xf * verts[k]).y > (xf * verts[_top[i]]).y: _top[i] = k
		out["prop%d" % i] = { "origin": xf.origin, "tip": xf * verts[_top[i]] }
	return out

func _write(dir : String, text : String) -> void:
	var f := FileAccess.open(dir.path_join("dynamics.cfg"), FileAccess.WRITE)
	f.store_string(text)

func _expect(condition : bool, label : String) -> void:
	print("vessel_propellers check %-62s %s" % [label, "ok" if condition else "FAIL"])
	if not condition: ok = false
