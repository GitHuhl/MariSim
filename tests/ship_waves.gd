extends Node3D
## Step 5 in the game: a real ship (the demo vessel pack) makes its own Kelvin wake on the GPU
## and it shows on the water. Calm water (no swell) so the ship sails steadily; far
## from the origin. Physics fast-forwards 150 s to reach steady speed, then waves develop for 60 s at
## turbo speed (2 s per frame). Checks the GPU wave field against theory at the ship's actual
## speed: Kelvin half-angle and transverse wavelength 2 pi U^2 / g. The turbulence channel must
## leave a foam/bubble path along the track behind the stern and nothing ahead or far abeam.
## With MARISIM_WAVES_LOW set: the same on the Low preset's grid, with one wave step per 1/15 s, as
## on a slow graphics card.
## Exit code 1 on failure.
## Run: godot4 --path . res://tests/ship_waves.tscn  (marisim-smoke renders it to frames)

const ORIGIN := [1234567.25, 0.0, -7654321.5]
const TURBO_FRAMES := 40 # 2 s each: 80 s for the wake to develop and start-up rings to leave
const VIEW_FRAMES := 4

@onready var main := $Main
@onready var water := $Main/Water

var sim := SimWorld.new()
var ship_waves := ShipWaves.new()
var spray := SprayRenderer.new()
var wake := WakeRenderer.new() # far ribbon + the lace noise the foam is drawn with
var ship_id := -1
var ticks := 1 # step_dts per wave step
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
	add_child(spray)
	add_child(wake)
	wake.track(sim, ship_id)
	# The pack's propeller and rudder (MMG); ~73 % rpm gives Fr ~0.2, the regime where the
	# measured cusp is Kelvin's (at higher Fr the bright cusps move, see docs/design/wakes.md).
	sim.set_body_controls(ship_id, 0.73, 0.0)
	for i in int(150.0 / sim.get_fixed_dt()): # reach steady speed: an accelerating source distorts the wake
		sim.step()

	if OS.has_environment("MARISIM_WAVES_LOW"):
		GraphicsQuality.apply_ship_waves(ship_waves, GraphicsQuality.Level.LOW)
		ticks = 4
	add_child(ship_waves)
	ship_waves.ramp_seconds = 20.0 # the ship is already under way: fade its source in gently (fewer start-up rings)
	if not ship_waves.setup(sim):
		get_tree().quit(1)
		return
	ship_waves.track(ship_id, true)
	_sync()

func _sync() -> void:
	water.set_wave_time(sim.get_render_time())
	ship.transform = sim.get_body_transform(ship_id)
	ship_waves.update()
	spray.update(sim)
	wake.update()

func _process(delta : float) -> void:
	frame += 1
	if frame <= TURBO_FRAMES:
		# Interleave physics and wave steps exactly as real time does (the waves must see the hull
		# move every step, not jump), just many of them per frame.
		var physics_per_wave := roundi(ticks * ship_waves.step_dt / sim.get_fixed_dt())
		for k in int(2.0 / (ticks * ship_waves.step_dt)):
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

	# Turbulent wake: sample along the track (from the mean velocity direction).
	var tq := w.get_turbulence()
	var dir := v2 / maxf(speed, 1e-6)
	var side := Vector2(-dir.y, dir.x)
	var at := func(along : float, across : float) -> Vector2:
		var p := Vector2(com[0], com[2]) + dir * along + side * across
		var i := floori(p.x / w.cell) - w.origin_x
		var j := floori(p.y / w.cell) - w.origin_z
		if i < 0 or j < 0 or i >= w.size or j >= w.size: return Vector2.ZERO
		var k := 4 * (j * w.size + i)
		return Vector2(tq[k], tq[k + 1])
	if OS.has_environment("MARISIM_DUMP_TURBULENCE"):
		# Debug view of the turbulence grid: R foam, G bubbles, B current speed (/ 5 m/s).
		var img := Image.create(w.size, w.size, false, Image.FORMAT_RGB8)
		for j in w.size:
			for i in w.size:
				var k := 4 * (j * w.size + i)
				img.set_pixel(i, j, Color(clampf(tq[k] / 3.0, 0, 1), clampf(tq[k + 1] / 3.0, 0, 1), clampf(Vector2(tq[k + 2], tq[k + 3]).length() / 5.0, 0, 1)))
		img.save_png(OS.get_environment("MARISIM_DUMP_TURBULENCE"))
	var astern := 0.0
	for d in range(40, 80, 2): astern = maxf(astern, at.call(-d, 0.0).y)
	var ahead := 0.0
	for d in range(40, 80, 2): ahead = maxf(ahead, at.call(d, 0.0).x)
	var abeam := 0.0
	for d in range(-30, 30, 2): abeam = maxf(abeam, at.call(d, 45.0).x)
	print("ship_waves: turbulence bubbles 40-80 m astern %.3f, foam ahead %.4f, foam 45 m abeam %.4f; spray particles %d" % [astern, ahead, abeam, sim.get_spray_count()])
	# Far-field wave particles (step 8) vs the grid on the cusp line, 1.5-2.5 ship lengths behind
	# the bow (clear of the hull's near field).
	var bow := Vector2(com[0], com[2]) + dir * 28.0
	var grid_cusp := 0.0
	var far_cusp := 0.0
	var kel := asin(1.0 / 3.0)
	for sgn in [-1.0, 1.0]:
		for r in range(336, 560, 2):
			for off in [-2.0, -1.0, 0.0, 1.0, 2.0]:
				var q : Vector2 = bow - dir * (r * 0.25) * cos(kel) + sgn * side * ((r * 0.25) * sin(kel) + off)
				var gi := floori(q.x / w.cell) - w.origin_x
				var gj := floori(q.y / w.cell) - w.origin_z
				if gi >= 0 and gj >= 0 and gi < w.size and gj < w.size:
					grid_cusp = maxf(grid_cusp, absf(hh[gj * w.size + gi]))
				far_cusp = maxf(far_cusp, absf(sim.get_far_wave_height(q.x, q.y)))
	print("ship_waves: cusp amplitude 84-140 m behind the bow: grid %.4f m, far-field particles %.4f m" % [grid_cusp, far_cusp])
	var wake_ok := astern > 0.1 and ahead < 1e-3 and abeam < 0.02 and far_cusp > 0.5 * grid_cusp and far_cusp < 2.0 * grid_cusp
	if not wake_ok: push_error("ship_waves: turbulent wake or far-field waves aren't right")
	ok = ok and wake_ok
	print("ship_waves: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("ship_waves: the ship's wake doesn't match Kelvin theory")
