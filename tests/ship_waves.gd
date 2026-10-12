extends Node3D
## Step 5 in the game: a real ship (the demo vessel pack) makes its own Kelvin wake on the GPU
## and it shows on the water. Calm water (no swell) so the ship sails steadily; far
## from the origin. Physics fast-forwards 150 s to reach steady speed, then waves develop for 60 s at
## turbo speed (2 s per frame). Checks the GPU wave field against theory at the ship's actual
## speed: Kelvin half-angle and transverse wavelength 2 pi U^2 / g. Exit code 1 on failure.
## Run: godot4 --path . res://tests/ship_waves.tscn  (marisim-smoke renders it to frames)

const ORIGIN := [1234567.25, 0.0, -7654321.5]
const THRUST := 1.2e6 # N; Kelvin wake needs speed, not realism, until MMG (step 9)
const TURBO_FRAMES := 30 # 2 s each: 60 s for the wake to develop and start-up rings to leave
const VIEW_FRAMES := 4

@onready var main := $Main
@onready var water := $Main/Water

var sim := SimWorld.new()
var ship_waves := ShipWaves.new()
var ship_id := -1
var ship : Node3D
var frame := 0
var ok := true
var mean_velocity := Vector2.ZERO # over the second half of the development, which made the measured wake
var mean_samples := 0

func _ready() -> void:
	main.should_render_imgui = false
	# Calm water: no swell (displacement 0, so physics sees flat water too and the ship sails
	# steadily, which is what Kelvin theory describes), light wind and weaker normals so it
	# reads as rippled calm water. Ships in a seaway surge, pitch and yaw, and their wakes are
	# legitimately unsteady; the solver itself is validated in the unit and GPU tests.
	for params in water.parameters:
		params.displacement_scale = 0.0
		params.normal_scale *= 0.5
		params.wind_speed = maxf(1.5, params.wind_speed * 0.25)
	sim.set_origin(ORIGIN[0], ORIGIN[1], ORIGIN[2])
	water.set_origin_offset(ORIGIN[0], ORIGIN[2])
	for params in water.parameters:
		sim.add_ocean_cascade(params, water.map_size)

	var pack := VesselPack.open(ProjectSettings.globalize_path("res://vessels/marisim.demo_coaster"))
	if not pack.load_pack():
		push_error(pack.report())
		get_tree().quit(1)
		return
	ship_id = pack.spawn(sim, PackedFloat64Array([ORIGIN[0], 0.0, ORIGIN[2]]), 0.0)
	ship = pack.instantiate_visual()
	add_child(ship)
	sim.set_body_external_force(ship_id, Vector3(0, 0, -THRUST), Vector3(0, 2.0, 28.0))
	for i in int(150.0 / sim.get_fixed_dt()): # reach steady speed: an accelerating source distorts the wake
		sim.step()

	add_child(ship_waves)
	ship_waves.ramp_seconds = 10.0 # the ship is already under way: fade its source in gently
	if not ship_waves.setup(sim):
		get_tree().quit(1)
		return
	ship_waves.track(ship_id, true)
	_sync()

func _sync() -> void:
	water.set_wave_time(sim.get_time())
	ship.transform = sim.get_body_transform(ship_id)
	ship_waves.update()

func _process(delta : float) -> void:
	frame += 1
	if frame <= TURBO_FRAMES:
		# Interleave physics and wave steps exactly as real time does (the waves must see the hull
		# move every step, not jump), just many of them per frame.
		var physics_per_wave := roundi(ship_waves.step_dt / sim.get_fixed_dt())
		for k in int(2.0 / ship_waves.step_dt):
			for i in physics_per_wave:
				sim.step()
			ship_waves.update()
			if frame > TURBO_FRAMES / 2:
				var v : Vector3 = sim.get_body_state(ship_id).velocity
				mean_velocity += Vector2(v.x, v.z)
				mean_samples += 1
	else:
		sim.advance(delta)
	_sync()
	if frame == TURBO_FRAMES:
		_place_camera()
	if frame == TURBO_FRAMES + VIEW_FRAMES:
		_check()
		get_tree().quit(0 if ok else 1)

func _place_camera() -> void:
	var t := ship.transform
	var fwd := -t.basis.z
	fwd.y = 0.0
	fwd = fwd.normalized()
	var right := fwd.cross(Vector3.UP)
	# Low and astern, looking up the wake: Kelvin waves read best at grazing angles.
	get_viewport().get_camera_3d().look_at_from_position(t.origin - fwd * 130.0 + right * 35.0 + Vector3(0, 16, 0), t.origin - fwd * 30.0)

func _check() -> void:
	var s := sim.get_body_state(ship_id)
	var com : PackedFloat64Array = s.centre_of_mass
	var v2 := mean_velocity / maxi(1, mean_samples)
	var speed := v2.length()
	var w := ship_waves.waves
	var hh := w.get_heights()
	if OS.has_environment("MARISIM_DUMP"):
		var f := FileAccess.open(OS.get_environment("MARISIM_DUMP"), FileAccess.WRITE)
		f.store_buffer(hh.to_byte_array())
		print("ship_waves: dumped grid origin (%d, %d), ship at cell (%.1f, %.1f)" % [w.origin_x, w.origin_z, com[0] / w.cell - w.origin_x, com[2] / w.cell - w.origin_z])
	var m := WakeWaveSim.measure_kelvin(hh, w.size, w.cell, w.origin_x, w.origin_z, com[0], com[2], v2, speed)
	var lambda := 2.0 * PI * speed * speed / 9.81
	var kelvin := rad_to_deg(asin(1.0 / 3.0))
	var froude := speed / sqrt(9.81 * 60.0)
	print("ship_waves: mean %.2f m/s (Fr %.2f), half-angle %.2f deg (Kelvin %.2f), transverse wavelength %.2f m (theory %.2f)" % [
			speed, froude, m.half_angle_deg, kelvin, m.transverse_wavelength, lambda])
	ok = absf(m.half_angle_deg - kelvin) < 2.0 and absf(m.transverse_wavelength - lambda) < 0.04 * lambda
	print("ship_waves: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("ship_waves: the ship's wake doesn't match Kelvin theory")
