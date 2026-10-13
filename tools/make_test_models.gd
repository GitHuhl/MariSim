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
	_add_box(frame, "BridgeHouse", Vector3(9.0, 6.0, 8.0), Vector3(0, DEPTH + 3.0, 22.0), Color(0.92, 0.92, 0.9))
	_add_box(frame, "Funnel", Vector3(2.5, 4.0, 2.5), Vector3(0, DEPTH + 8.0, 25.0), Color(0.1, 0.1, 0.12))
	# Helm viewpoint: inside the wheelhouse, just aft of its front windows, looking at the bow.
	var eye := Node3D.new()
	eye.name = "camera_bridge"
	eye.position = Vector3(0, DEPTH + 4.4, 18.6)
	frame.add_child(eye)
	_add_box(frame, "Mast", Vector3(0.4, 12.0, 0.4), Vector3(0, DEPTH + 6.0, -20.0), Color(0.8, 0.8, 0.8))
	if with_physics_hull:
		_add(frame, "physics_hull", v, idx, Color(1, 0, 1), Transform3D.IDENTITY)
	return root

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
