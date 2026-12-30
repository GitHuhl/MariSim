extends SceneTree
## Generates the glTF models used by the vessel-pack tests and the built-in demo pack. They are
## shaped like typical game models: an open hull shell, a separate deck plate, a bridge house,
## funnel and mast as separate meshes. Re-run after changing: from nix-shell,
##   godot4 --headless --path . -s res://tools/make_test_models.gd
## Outputs (committed):
##   vessels/marisim.demo_coaster/model/demo_coaster.glb  bow +Z (glTF convention), with a
##       closed `physics_hull` mesh (must never be rendered)
##   tests/data/bare_coaster.glb  bow +X, no physics hull, origin off-centre: a "just a glb"

const LENGTH := 60.0
const BEAM := 12.0
const DEPTH := 7.0
const MAIN_DECK := DEPTH - 0.2 # top of the deck plate
const BRIDGE_DECK := MAIN_DECK + 3.0 # top of the accommodation block, wheelhouse floor

func _initialize() -> void:
	var hull := SimWorld.make_ship_hull(LENGTH, BEAM, DEPTH)
	_save(_model(hull, PI, Vector3.ZERO, true), "res://vessels/marisim.demo_coaster/model/demo_coaster.glb")
	_save(_model(hull, -PI * 0.5, Vector3(4.0, 1.5, -2.0), false), "res://tests/data/bare_coaster.glb")
	quit()

# yaw: rotation of the whole model about +Y (the generated hull has its bow at -Z).
func _model(hull : Dictionary, yaw : float, shift : Vector3, with_physics_hull : bool) -> Node3D:
	var root := Node3D.new()
	root.name = "Coaster"
	var frame := Node3D.new()
	frame.name = "Ship"
	frame.transform = Transform3D(Basis(Vector3.UP, yaw), shift)
	root.add_child(frame)

	var v : PackedVector3Array = hull.vertices
	var idx : PackedInt32Array = hull.indices
	# Hull shell without the deck triangles (open top, like most game hulls).
	var shell := PackedInt32Array()
	for t in range(0, idx.size(), 3):
		if v[idx[t]].y > DEPTH - 1e-4 and v[idx[t + 1]].y > DEPTH - 1e-4 and v[idx[t + 2]].y > DEPTH - 1e-4: continue
		shell.append_array([idx[t], idx[t + 1], idx[t + 2]])
	_add(frame, "Hull", v, shell, Color(0.6, 0.1, 0.08), Transform3D.IDENTITY)
	_add_box(frame, "Deck", Vector3(BEAM * 0.8, 0.2, LENGTH * 0.85), Vector3(0, DEPTH - 0.3, 0), Color(0.25, 0.4, 0.25))
	_superstructure(frame)
	# Helm viewpoint: inside the wheelhouse, just aft of its front windows, looking at the bow.
	# People on foot start here too (dropped to the wheelhouse floor). The bare test model has
	# no extras, so its bridge is guessed.
	if with_physics_hull:
		var eye := Node3D.new()
		eye.name = "camera_bridge"
		eye.position = Vector3(0, BRIDGE_DECK + 1.6, 18.6)
		frame.add_child(eye)
		var smoke := Node3D.new() # where the exhaust comes out: the top of the funnel
		smoke.name = "smoke1"
		smoke.position = Vector3(0, BRIDGE_DECK + 7.2, 24.5)
		frame.add_child(smoke)
	_add_box(frame, "Mast", Vector3(0.4, 12.0, 0.4), Vector3(0, DEPTH + 6.0, -20.0), Color(0.8, 0.8, 0.8))
	if with_physics_hull:
		_add(frame, "physics_hull", v, idx, Color(1, 0, 1), Transform3D.IDENTITY)
	return root

# Accommodation block aft (z 18..26) with the wheelhouse on it (z 18..22, narrower, so bridge
# wings run along both sides): windows all round the front half, a door to the starboard wing,
# stairs from the main deck up to the starboard wing, the funnel on the open deck behind.
func _superstructure(frame : Node3D) -> void:
	var white := Color(0.92, 0.92, 0.9)
	var top := BRIDGE_DECK + 3.2 # wheelhouse roof underside
	_add_box(frame, "Accommodation", Vector3(9.0, BRIDGE_DECK - MAIN_DECK, 8.0), Vector3(0, 0.5 * (MAIN_DECK + BRIDGE_DECK), 22.0), white)
	var sill := 1.1 # window sill height above the floor
	var lintel := 2.6 # window top
	var wh := Node3D.new()
	wh.name = "Wheelhouse"
	frame.add_child(wh)
	# Front wall (z 18..18.2): sill, lintel, posts.
	_add_box(wh, "FrontSill", Vector3(6.4, sill, 0.2), Vector3(0, BRIDGE_DECK + 0.5 * sill, 18.1), white)
	_add_box(wh, "FrontLintel", Vector3(6.4, 3.2 - lintel, 0.2), Vector3(0, BRIDGE_DECK + 0.5 * (lintel + 3.2), 18.1), white)
	for x in [-3.1, -1.6, 1.6, 3.1]:
		_add_box(wh, "FrontPost", Vector3(0.2, 3.2, 0.2), Vector3(x, BRIDGE_DECK + 1.6, 18.1), white)
	# Side walls (x +-3.0..3.2): windows forward (z 18..20.2); starboard door z 20.2..21.4.
	for side in [-1.0, 1.0]:
		var x : float = side * 3.1
		_add_box(wh, "SideSill", Vector3(0.2, sill, 2.2), Vector3(x, BRIDGE_DECK + 0.5 * sill, 19.1), white)
		_add_box(wh, "SideLintel", Vector3(0.2, 3.2 - lintel, 2.2), Vector3(x, BRIDGE_DECK + 0.5 * (lintel + 3.2), 19.1), white)
		if side > 0.0:
			_add_box(wh, "DoorHead", Vector3(0.2, 1.2, 1.2), Vector3(x, BRIDGE_DECK + 2.6, 20.8), white)
		else:
			_add_box(wh, "SideWall", Vector3(0.2, 3.2, 1.2), Vector3(x, BRIDGE_DECK + 1.6, 20.8), white)
		_add_box(wh, "SideWallAft", Vector3(0.2, 3.2, 0.6), Vector3(x, BRIDGE_DECK + 1.6, 21.7), white)
	_add_box(wh, "BackWall", Vector3(6.4, 3.2, 0.2), Vector3(0, BRIDGE_DECK + 1.6, 21.9), white)
	_add_box(wh, "Roof", Vector3(6.8, 0.2, 4.4), Vector3(0, top + 0.1, 20.0), white)
	# Stairs (x 3.5..4.5, 12 x 0.25 m risers) from the main deck up to the starboard wing.
	var steps := 12
	var rise := (BRIDGE_DECK - MAIN_DECK) / steps
	for k in range(1, steps + 1):
		var h := rise * k
		var z1 := 18.0 - 0.75 * (steps - k)
		_add_box(frame, "Stair%02d" % k, Vector3(1.0, h, 0.75), Vector3(4.0, MAIN_DECK + 0.5 * h, z1 - 0.375), Color(0.55, 0.55, 0.55))
	_add_box(frame, "Funnel", Vector3(2.2, 7.2, 2.0), Vector3(0, BRIDGE_DECK + 3.6, 24.5), Color(0.1, 0.1, 0.12))

func _add(parent : Node3D, name : String, v : PackedVector3Array, idx : PackedInt32Array, color : Color, xf : Transform3D) -> void:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for t in range(0, idx.size(), 3): # physics winding is CCW from outside; Godot front faces are CW
		st.add_vertex(v[idx[t]])
		st.add_vertex(v[idx[t + 2]])
		st.add_vertex(v[idx[t + 1]])
	st.generate_normals()
	var m := StandardMaterial3D.new()
	m.albedo_color = color
	st.set_material(m)
	var mi := MeshInstance3D.new()
	mi.name = name
	mi.mesh = st.commit()
	mi.transform = xf
	parent.add_child(mi)

func _add_box(parent : Node3D, name : String, size : Vector3, centre : Vector3, color : Color) -> void:
	var box := BoxMesh.new()
	box.size = size
	var m := StandardMaterial3D.new()
	m.albedo_color = color
	box.material = m
	var mi := MeshInstance3D.new()
	mi.name = name
	# Bake to an ArrayMesh so the exporter writes plain triangles.
	var am := ArrayMesh.new()
	am.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, box.get_mesh_arrays())
	am.surface_set_material(0, m)
	mi.mesh = am
	mi.position = centre
	parent.add_child(mi)

func _save(root : Node3D, res_path : String) -> void:
	var file := ProjectSettings.globalize_path(res_path)
	DirAccess.make_dir_recursive_absolute(file.get_base_dir())
	var doc := GLTFDocument.new()
	var state := GLTFState.new()
	var err := doc.append_from_scene(root, state)
	if err == OK: err = doc.write_to_filesystem(state, file)
	print("%s: %s" % [res_path, "written" if err == OK else "ERROR %d" % err])
	root.free()
