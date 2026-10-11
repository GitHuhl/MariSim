extends Node3D
## Step 3 integration check: one triangle-buoyancy hull in the scene's waves.
##  - SimWorld (C++) owns the clock; the GPU waves follow it (water.set_wave_time).
##  - Everything sits ~7700 km from the world origin; render space is rebased by the floating
##    origin (water.set_origin_offset + SimWorld.set_origin), so this also checks that waves
##    stay put in world space.
##  - Red buoys at SimWorld.get_ocean_height() must sit on the rendered water, the ship must
##    float upright, and the run fails (exit code 1) on NaN, capsize or sinking.
## Run: godot4 --path . res://tests/hull_float.tscn  (marisim-smoke renders it to frames)

const ORIGIN := [1234567.25, 0.0, -7654321.5] # world coordinates of render-space zero
const FRAMES := 90 # frames to run before checking and quitting (0 = run forever)

const LENGTH := 60.0
const BEAM := 12.0
const DEPTH := 7.0
const DRAFT := 3.5
const KG := 4.5 # centre of gravity above keel: GM ~ 1 m, roll period ~ 9 s

@onready var main := $Main
@onready var water := $Main/Water

var sim := SimWorld.new()
var ship_id := -1
var ship: MeshInstance3D
var buoys: Array[MeshInstance3D] = []
var frame := 0
var max_heel := 0.0
var min_freeboard := INF
var ok := true

func _ready() -> void:
	main.should_render_imgui = false
	sim.set_origin(ORIGIN[0], ORIGIN[1], ORIGIN[2])
	water.set_origin_offset(ORIGIN[0], ORIGIN[2])
	for params in water.parameters:
		sim.add_ocean_cascade(params, water.map_size)

	var camera := get_viewport().get_camera_3d()
	var forward := -camera.global_basis.z
	forward.y = 0.0
	forward = forward.normalized()
	var ship_local := Vector3(camera.global_position.x, 0.0, camera.global_position.z) + forward * 45.0

	# Ship: beam-on to the camera, mass from the design draft.
	var hull := SimWorld.make_ship_hull(LENGTH, BEAM, DEPTH)
	var mass := 1025.0 * SimWorld.get_displaced_volume(hull.vertices, hull.indices, DRAFT)
	var yaw := atan2(forward.x, forward.z) + PI * 0.5
	var position := PackedFloat64Array([ORIGIN[0] + ship_local.x, -DRAFT, ORIGIN[2] + ship_local.z])
	ship_id = sim.add_hull_body(hull.vertices, hull.indices, mass, Vector3(0, KG, 1.0),
			Vector3(0.25 * LENGTH, 0.26 * LENGTH, 0.38 * BEAM), position, yaw)
	ship = MeshInstance3D.new()
	ship.mesh = _hull_mesh(hull.vertices, hull.indices)
	add_child(ship)

	var ball := SphereMesh.new()
	ball.radius = 0.5
	ball.height = 1.0
	var red := StandardMaterial3D.new()
	red.albedo_color = Color(0.9, 0.08, 0.05)
	red.emission_enabled = true
	red.emission = Color(0.5, 0.02, 0.0)
	ball.material = red
	var right := forward.cross(Vector3.UP)
	for i in 7:
		var b := MeshInstance3D.new()
		b.mesh = ball
		b.position = ship_local - forward * 14.0 + right * ((i - 3) * 9.0)
		add_child(b)
		buoys.append(b)

	camera.look_at_from_position(ship_local - forward * 38.0 + right * 18.0 + Vector3(0, 9, 0), ship_local + Vector3(0, 1, 0))

func _process(delta: float) -> void:
	sim.advance(delta)
	water.set_wave_time(sim.get_time())
	ship.transform = sim.get_body_transform(ship_id)
	var origin := sim.get_origin()
	for b in buoys:
		b.position.y = sim.get_ocean_height(origin[0] + b.position.x, origin[2] + b.position.z)

	var s := sim.get_body_state(ship_id)
	var com: PackedFloat64Array = s.centre_of_mass
	var surface := sim.get_ocean_height(com[0], com[2])
	max_heel = maxf(max_heel, absf(s.heel_deg))
	min_freeboard = minf(min_freeboard, com[1] - surface)
	if not (is_finite(com[1]) and is_finite(s.heel_deg)):
		ok = false
	frame += 1
	if frame % 30 == 0:
		print("hull_float t=%.2f s: heel %+.1f deg, trim %+.1f deg, CoG %.2f m above local surface, wetted %.0f m2" % [
			sim.get_time(), s.heel_deg, s.trim_deg, com[1] - surface, s.wetted_area])
	if FRAMES > 0 and frame >= FRAMES:
		_finish()

func _finish() -> void:
	# CoG is KG - DRAFT = 1 m above the water at rest; allow for heave in Hs ~6 m seas.
	if max_heel > 45.0 or min_freeboard < -3.0:
		ok = false
	print("hull_float: %d steps, max heel %.1f deg, lowest CoG above surface %.2f m -> %s" % [
		sim.get_step_count(), max_heel, min_freeboard, "OK" if ok else "FAIL"])
	if not ok:
		push_error("hull_float: ship did not float correctly")
	get_tree().quit(0 if ok else 1)

# Physics hulls wind counter-clockwise seen from outside; Godot's front faces are clockwise.
func _hull_mesh(vertices: PackedVector3Array, indices: PackedInt32Array) -> Mesh:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for t in range(0, indices.size(), 3):
		st.add_vertex(vertices[indices[t]])
		st.add_vertex(vertices[indices[t + 2]])
		st.add_vertex(vertices[indices[t + 1]])
	st.generate_normals()
	var paint := StandardMaterial3D.new()
	paint.albedo_color = Color(0.55, 0.12, 0.1)
	paint.roughness = 0.6
	st.set_material(paint)
	return st.commit()
