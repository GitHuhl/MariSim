extends Node3D
## Step 8 in the game: a ship with no wave grid (how every distant ship is drawn) sails past a
## quay 80 m off its track, far from the origin. Its Kelvin wake exists only as wave
## particles: they must reach the quay, reflect, and the GPU far-wave map must match the CPU
## sum of the particles. Exit code 1 on failure.
## Run: godot4 --path . res://tests/far_waves.tscn  (marisim-smoke renders it to frames)

const ORIGIN := [3456789.5, 0.0, -1234567.75]
const QUAY_X := 80.0
const FREEZE_FRAMES := 3 # sim held still while the map is read back
const VIEW_FRAMES := 40

@onready var main := $Main
@onready var water := $Main/Water

var sim := SimWorld.new()
var obstacles := WakeObstacles.new()
var harbour := HarbourView.new()
var far := FarWaveRenderer.new()
var wake := WakeRenderer.new()
var ship_id := -1
var ship : Node3D
var frame := 0
var ok := true
var probes := [] # [render xz, cpu height]

func _ready() -> void:
	main.should_render_imgui = false
	for params in water.parameters:
		params.displacement_scale *= 0.2
		params.normal_scale *= 0.5
		params.wind_speed = maxf(2.0, params.wind_speed * 0.3)
	sim.set_origin(ORIGIN[0], ORIGIN[1], ORIGIN[2])
	water.set_origin_offset(ORIGIN[0], ORIGIN[2])
	for params in water.parameters:
		sim.add_ocean_cascade(params, water.map_size)

	var ox : float = ORIGIN[0]
	var oz : float = ORIGIN[2]
	obstacles.setup(ox - 100.0, oz - 1500.0, 2.0, 200, 900, 30.0)
	obstacles.add_polygon(PackedFloat64Array([ox + QUAY_X, oz - 1600, ox + 500, oz - 1600, ox + 500, oz + 400, ox + QUAY_X, oz + 400]), WakeObstacles.QUAY, 3.0)
	obstacles.finalize()
	sim.set_obstacles(obstacles)
	add_child(harbour)
	harbour.build(obstacles)

	var pack := VesselPack.open(ProjectSettings.globalize_path("res://vessels/marisim.demo_coaster"))
	if not pack.load_pack():
		push_error(pack.report())
		get_tree().quit(1)
		return
	ship_id = pack.spawn(sim, PackedFloat64Array([ox, 0.0, oz + 250.0]), 0.0)
	ship = pack.instantiate_visual()
	add_child(ship)
	add_child(far)
	add_child(wake)
	wake.track(sim, ship_id)
	sim.set_body_controls(ship_id, 1.0, 0.0) # full ahead: the pack's propeller and rudder (MMG)
	for i in int(200.0 / sim.get_fixed_dt()): # MMG: about a minute to work up to speed
		sim.step()
	_sync()
	var t := ship.transform
	get_viewport().get_camera_3d().look_at_from_position(t.origin + Vector3(-60, 90, 160), t.origin + Vector3(60, 0, 120))

func _sync() -> void:
	water.set_wave_time(sim.get_render_time())
	ship.transform = sim.get_body_transform(ship_id)
	far.update(sim)
	wake.update()
	harbour.update(sim.get_origin())

func _process(delta : float) -> void:
	frame += 1
	if frame == 1:
		_probe()
	elif frame == 1 + FREEZE_FRAMES:
		_check()
	if frame > 1 + FREEZE_FRAMES:
		sim.advance(delta)
	_sync()
	if frame >= 1 + FREEZE_FRAMES + VIEW_FRAMES:
		get_tree().quit(0 if ok else 1)

# CPU heights at points along a line from the ship's quarter to the quay, behind it.
func _probe() -> void:
	var com : PackedFloat64Array = sim.get_body_state(ship_id).centre_of_mass
	for i in 600:
		var x := 10.0 + (QUAY_X - 12.0) * i / 600.0
		var z := com[2] + 60.0 + 200.0 * fposmod(i * 0.618, 1.0)
		var h := sim.get_far_wave_height(ORIGIN[0] + x, z)
		probes.append([Vector2(x, z - ORIGIN[2]), h])

func _check() -> void:
	var img := far.viewport.get_texture().get_image()
	var dot := 0.0
	var cc := 0.0
	var gg := 0.0
	for p in probes:
		var px : Vector2i = far.map_pixel(p[0])
		var g := img.get_pixelv(px).r
		dot += g * p[1]
		cc += p[1] * p[1]
		gg += g * g
	var corr := dot / sqrt(maxf(cc * gg, 1e-30))
	var gain := dot / maxf(cc, 1e-30)
	var stats := sim.get_far_wave_stats()
	var com : PackedFloat64Array = sim.get_body_state(ship_id).centre_of_mass
	print("far_waves: %d particles, %d reflected, generation <= %d; ship %.0f m up the track; GPU map vs CPU: correlation %.3f, gain %.3f, CPU RMS %.4f m" % [
			stats.count, stats.reflected, stats.max_generation, ORIGIN[2] + 250.0 - com[2], corr, gain, sqrt(cc / probes.size())])
	ok = stats.reflected > 0 and corr > 0.95 and absf(gain - 1.0) < 0.1 and sqrt(cc / probes.size()) > 0.003
	print("far_waves: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("far_waves: far-field wave particles wrong")
