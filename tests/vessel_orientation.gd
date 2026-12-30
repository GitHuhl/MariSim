extends SceneTree
## A ship exported from Blender with the default settings, bow in the Front view (-Y), loads the
## right way round with nothing to set (docs/VESSELS.md): bow forward, port to port, helmsman
## looking ahead. Her stern is finer than her bow, which older versions took for the bow and
## saved in vessel.cfg: those files load right too, and a chosen bow_axis is kept.
## tests/data/blender_ship.py made the model.
## Exit code 1 on failure. Run: godot4 --headless --path . -s res://tests/vessel_orientation.gd

const MODEL := "res://tests/data/blender_ship.glb"
const OLD_COMMENT := "; model axis pointing to the bow: +x, -x, +z, -z (detected)"

var ok := true

func _initialize() -> void:
	var dir := OS.get_user_data_dir().path_join("test_packs/blender_ship")
	DirAccess.make_dir_recursive_absolute(dir)
	for f in ["vessel.cfg", "dynamics.cfg"]: DirAccess.remove_absolute(dir.path_join(f))
	DirAccess.copy_absolute(ProjectSettings.globalize_path(MODEL), dir.path_join("blender_ship.glb"))

	var bare := _load(dir)
	_expect_front_view(bare, "model only")
	_expect(not "bow" in "\n".join(bare.warnings), "model only: nothing to set")
	var look : Vector3 = -bare.viewpoint().transform.basis.z
	_expect(look.z < -0.99, "camera_bridge turned half round looks ahead")
	var cog : Vector3 = bare.loading.centre_of_gravity

	bare.write_missing_cfg()
	_expect_front_view(_load(dir), "with the files init writes")

	# What an older version left behind: the finer end as the bow, and everything measured from it.
	_write(dir, "vessel.cfg", "[model]\nbow_axis=\"-z\"         %s\n" % OLD_COMMENT)
	_write(dir, "dynamics.cfg", "[hydrostatics]\ndraft=%f\ncentre_of_gravity=Vector3(%f, %f, %f)\n" % [bare.loading.draft, -cog.x, cog.y, -cog.z])
	var old := _load(dir)
	_expect_front_view(old, "wrong guess saved by an older version")
	_expect(old.loading.centre_of_gravity.distance_to(cog) < 0.01, "its saved centre of gravity is turned too")
	DirAccess.remove_absolute(dir.path_join("dynamics.cfg"))

	_write(dir, "vessel.cfg", "[model]\nbow_axis=\"-z\"\n")
	var chosen := _load(dir)
	_expect(chosen.hull.bow == "-z" and _mark(chosen, "bow_mark").z > 10.0, "a chosen bow_axis is kept")

	var demo := _load(ProjectSettings.globalize_path("res://vessels/marisim.demo_coaster"))
	_expect(demo.hull.bow == "+z", "the built-in ship is unchanged")

	print("vessel_orientation: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("vessel_orientation: a ship loads the wrong way round")
	quit(0 if ok else 1)

func _load(path : String) -> VesselPack:
	var pack := VesselPack.open(path)
	_expect(pack.load_pack(), "%s loads" % path.get_file())
	return pack

# Vessel frame: -Z bow, +X starboard.
func _expect_front_view(pack : VesselPack, label : String) -> void:
	_expect(pack.hull.bow == "+z", "%s: bow at the model's +Z" % label)
	_expect(_mark(pack, "bow_mark").z < -10.0, "%s: Front view is the bow" % label)
	_expect(_mark(pack, "port_mark").x < -1.0 and _mark(pack, "starboard_mark").x > 1.0, "%s: port and starboard" % label)

# Where one of the model's marks ends up in the vessel frame.
func _mark(pack : VesselPack, mark : String) -> Vector3:
	var visual := pack.instantiate_visual()
	var node : Node = visual.find_child(mark, true, false)
	var xf := Transform3D.IDENTITY
	while node is Node3D and node != visual:
		xf = (node as Node3D).transform * xf
		node = node.get_parent()
	visual.free()
	return xf.origin

func _write(dir : String, file : String, text : String) -> void:
	var f := FileAccess.open(dir.path_join(file), FileAccess.WRITE)
	f.store_string(text)

func _expect(condition : bool, label : String) -> void:
	print("vessel_orientation check %-60s %s" % [label, "ok" if condition else "FAIL"])
	if not condition: ok = false
