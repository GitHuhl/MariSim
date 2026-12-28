extends Node3D
## Step 4 check: far-wake ribbon + slick, rendered on the GPU water, far from the origin.
## A test thruster drives the ship straight, through a turn, and straight again (150 s,
## fast-forwarded in physics), then a few frames are rendered looking back over the wake.
## The wake mask is read back and checked against the ribbon model: centreline foam / slick /
## bubbles at two ages on the straight legs, and nothing in open water. Exit code 1 on failure.
## Run: godot4 --path . res://tests/wake.tscn  (marisim-smoke renders it to frames)

const ORIGIN := [1234567.25, 0.0, -7654321.5]
const FRAMES := 24
const THRUST := 1.2e6 # N; Kerner drag over-resists surge until MMG (step 9)
const TURN_FORCE := 2.0e5 # N, sideways at the stern during the turn
const LEGS := [[40.0, 0.0], [40.0, 1.0], [70.0, 0.0]] # [seconds, turn on/off]

@onready var main := $Main
@onready var water := $Main/Water

var sim := SimWorld.new()
var wake := WakeRenderer.new()
var ship_id := -1
var ship : MeshInstance3D
var frame := 0
var ok := true

func _ready() -> void:
	main.should_render_imgui = false
	sim.set_origin(ORIGIN[0], ORIGIN[1], ORIGIN[2])
	water.set_origin_offset(ORIGIN[0], ORIGIN[2])
	for params in water.parameters:
		sim.add_ocean_cascade(params, water.map_size)

	var hull := SimWorld.make_ship_hull(60.0, 12.0, 7.0)
	var mass := 1025.0 * SimWorld.get_displaced_volume(hull.vertices, hull.indices, 3.5)
	ship_id = sim.add_hull_body(hull.vertices, hull.indices, mass, Vector3(0, 4.5, 1.0), Vector3(15, 15.6, 4.56),
			PackedFloat64Array([ORIGIN[0], -3.5, ORIGIN[2]]), 0.4)
	ship = MeshInstance3D.new()
	ship.mesh = HullVisual.build(hull.vertices, hull.indices)
	add_child(ship)
	add_child(wake)
	wake.track(sim, ship_id)

	# Fast-forward the voyage in physics (the wake is recorded as it goes).
	var stern := Vector3(0, 2.0, 28.0)
	for leg in LEGS:
		sim.set_body_external_force(ship_id, Vector3(TURN_FORCE * leg[1], 0, -THRUST), stern)
		for i in int(leg[0] / sim.get_fixed_dt()):
			sim.step()
	var s := sim.get_body_state(ship_id)
	print("wake: after %.0f s the ship makes %.2f m/s, heading %.0f deg" % [sim.get_time(), s.velocity.length(), s.heading_deg])

	_sync()
	var t := ship.transform
	var fwd := -t.basis.z
	fwd.y = 0.0
	fwd = fwd.normalized()
	var right := fwd.cross(Vector3.UP)
	var camera := get_viewport().get_camera_3d()
	camera.look_at_from_position(t.origin + fwd * 25.0 + right * 55.0 + Vector3(0, 28, 0), t.origin - fwd * 170.0)

func _sync() -> void:
	water.set_wave_time(sim.get_render_time())
	ship.transform = sim.get_body_transform(ship_id)
	wake.update()

func _process(delta: float) -> void:
	sim.advance(delta)
	_sync()
	frame += 1
	if frame == FRAMES:
		_check_mask()
		print("wake: %s" % ("OK" if ok else "FAIL"))
		if not ok:
			push_error("wake: mask does not match the ribbon model")
		get_tree().quit(0 if ok else 1)

func _expect(label : String, measured : float, expected : float, tolerance : float) -> void:
	var good := absf(measured - expected) <= tolerance
	print("wake check %-34s measured %.3f expected %.3f (+-%.3f) %s" % [label, measured, expected, tolerance, "ok" if good else "FAIL"])
	ok = ok and good

func _check_mask() -> void:
	var image := wake.viewport.get_texture().get_image()
	var arrays := sim.get_body_wake_arrays(ship_id)
	var verts : PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var uv : PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
	var shader := wake.ribbon_material
	for target_age in [20.0, 130.0]: # recent straight leg, first straight leg
		var best := 0
		for i in range(0, verts.size(), 2):
			if absf(uv[i].x - target_age) < absf(uv[best].x - target_age): best = i
		var age := uv[best].x
		var intensity := uv[best].y
		var centre := (verts[best] + verts[best + 1]) * 0.5
		var c := image.get_pixelv(wake.mask_pixel(Vector2(centre.x, centre.z)))
		_expect("foam at age %.0f s" % age, c.r, intensity * exp(-age / 40.0), 0.05)
		_expect("slick at age %.0f s" % age, c.g, lerpf(0.4, 1.0, intensity) * exp(-age / 150.0), 0.05)
		_expect("bubbles at age %.0f s" % age, c.b, intensity * exp(-age / 18.0), 0.05)

	# Open water: a point at least 150 m from every ribbon vertex.
	var probe := Vector2(verts[verts.size() - 1].x, verts[verts.size() - 1].z)
	for attempt in 64:
		var p := probe + Vector2.from_angle(attempt * 0.7) * (200.0 + attempt * 10.0)
		var clear := true
		for v in verts:
			if Vector2(v.x, v.z).distance_to(p) < 150.0: clear = false; break
		if clear:
			var c := image.get_pixelv(wake.mask_pixel(p))
			_expect("open water (foam+slick+bubbles)", c.r + c.g + c.b, 0.0, 0.01)
			return
	ok = false
	print("wake check: no open-water probe point found")
