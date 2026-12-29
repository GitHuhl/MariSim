extends Node3D
## Step 7 in the game: the demo ship sails up a harbour channel between a quay wall (+x) and a
## sloping beach (-x), past a rubble breakwater, far from the origin. Its ship waves reflect
## off the quay, are absorbed by the beach (breaking into surf foam) and never enter solids;
## swell flattens in the shallows and surf foams along the beach. Exit code 1 on failure.
## Run: godot4 --path . res://tests/harbour.tscn  (marisim-smoke renders it to frames)

const ORIGIN := [-2345678.5, 0.0, 3456789.25]
const QUAY_X := 32.0 # m, relative to ORIGIN
const BEACH_X := -45.0
const TURBO_FRAMES := 20 # 2 s each
const VIEW_FRAMES := 30
const RUN_UP := 60.0 # s

@onready var main := $Main
@onready var water := $Main/Water

var sim := SimWorld.new()
var obstacles := WakeObstacles.new()
var harbour := HarbourView.new()
var ship_waves := ShipWaves.new()
var spray := SprayRenderer.new()
var wake := WakeRenderer.new()
var ship_id := -1
var ship : Node3D
var frame := 0
var ok := true

func _ready() -> void:
	main.should_render_imgui = false
	# A sheltered harbour: low swell, light wind.
	for params in water.parameters:
		params.displacement_scale *= 0.25
		params.normal_scale *= 0.6
		params.wind_speed = maxf(2.0, params.wind_speed * 0.4)
	sim.set_origin(ORIGIN[0], ORIGIN[1], ORIGIN[2])
	water.set_origin_offset(ORIGIN[0], ORIGIN[2])

	# 400 m x 700 m at 1 m: quay, beach, a rubble breakwater off the quay, 14 m deep channel.
	var ox : float = ORIGIN[0]
	var oz : float = ORIGIN[2]
	obstacles.setup(ox - 200.0, oz - 400.0, 1.0, 400, 700, 14.0) # covers everywhere the wave grid goes
	obstacles.add_polygon(PackedFloat64Array([ox + QUAY_X, oz - 500, ox + 400, oz - 500, ox + 400, oz + 200, ox + QUAY_X, oz + 200]), WakeObstacles.QUAY, 2.5)
	obstacles.add_polygon(PackedFloat64Array([ox - 400, oz - 500, ox + BEACH_X, oz - 500, ox + BEACH_X, oz + 200, ox - 400, oz + 200]), WakeObstacles.BEACH, 1.5)
	obstacles.add_polygon(PackedFloat64Array([ox + 12, oz - 230, ox + QUAY_X, oz - 230, ox + QUAY_X, oz - 215, ox + 12, oz - 215]), WakeObstacles.RUBBLE, 2.0)
	obstacles.finalize()
	obstacles.slope_shore(WakeObstacles.BEACH, 25.0, 5.0)
	add_child(harbour)
	harbour.build(obstacles)

	var pack := VesselPack.open(ProjectSettings.globalize_path("res://vessels/marisim.demo_coaster"))
	if not pack.load_pack():
		push_error(pack.report())
		get_tree().quit(1)
		return
	ship_id = pack.spawn(sim, PackedFloat64Array([ox - 5.0, 0.0, oz + 120.0]), 0.0)
	ship = pack.instantiate_visual()
	add_child(ship)
	add_child(spray)
	add_child(wake)
	wake.track(sim, ship_id)
	# Bring her in with way on: from rest, the swell sets her down the channel before she
	# steers. She gathers way on flat water; the swell starts when she's up to harbour speed.
	sim.set_body_controls(ship_id, 0.6, 0.0) # harbour speed: the pack's propeller and rudder (MMG)
	for i in int(RUN_UP / sim.get_fixed_dt()):
		_helmsman()
		sim.step()
	for params in water.parameters:
		sim.add_ocean_cascade(params, water.map_size)

	add_child(ship_waves)
	ship_waves.ramp_seconds = 6.0
	if not ship_waves.setup(sim):
		get_tree().quit(1)
		return
	ship_waves.set_obstacles(obstacles)
	ship_waves.track(ship_id, true)
	_sync()

func _sync() -> void:
	water.set_wave_time(sim.get_render_time())
	ship.transform = sim.get_body_transform(ship_id)
	ship_waves.update()
	spray.update(sim)
	wake.update()
	harbour.update(sim.get_origin())

func _process(delta : float) -> void:
	frame += 1
	if frame <= TURBO_FRAMES:
		var physics_per_wave := roundi(ship_waves.step_dt / sim.get_fixed_dt())
		for k in int(2.0 / ship_waves.step_dt):
			_helmsman()
			for i in physics_per_wave:
				sim.step()
			ship_waves.update()
	else:
		_helmsman()
		sim.advance(delta)
	_sync()
	if frame == TURBO_FRAMES:
		_check()
		_place_camera()
	if frame == TURBO_FRAMES + VIEW_FRAMES:
		get_tree().quit(0 if ok else 1)

# Someone at the wheel: keep her on the track up the channel (x = -5 m, heading -Z) against
# the swell, steering back toward the line when she's set off it.
func _helmsman() -> void:
	var fwd := -sim.get_body_transform(ship_id).basis.z
	var com : PackedFloat64Array = sim.get_body_state(ship_id).centre_of_mass
	var off := com[0] - ORIGIN[0] + 5.0
	var want := -PI * 0.5 - atan(0.05 * off)
	var err := wrapf(want - atan2(fwd.z, fwd.x), -PI, PI)
	var r : float = sim.get_body_state(ship_id).get("yaw_rate_deg", 0.0) * PI / 180.0
	sim.set_body_controls(ship_id, 0.6, clampf(2.5 * err - 12.0 * r, -1.0, 1.0))

func _place_camera() -> void:
	var t := ship.transform
	# High astern quarter: the channel, the wake spreading to the quay and the beach.
	get_viewport().get_camera_3d().look_at_from_position(t.origin + Vector3(-30, 38, 95), t.origin + Vector3(0, 0, 10))

func _check() -> void:
	var w := ship_waves.waves
	var hh := w.get_heights()
	var tq := w.get_turbulence()
	var com : PackedFloat64Array = sim.get_body_state(ship_id).centre_of_mass
	var quay_e := 0.0
	var beach_e := 0.0
	var beach_foam := 0.0
	var solid_max := 0.0
	for j in w.size:
		for i in w.size:
			var wx := (w.origin_x + i + 0.5) * w.cell - ORIGIN[0]
			var wz := (w.origin_z + j + 0.5) * w.cell
			if wz < com[2] + 10.0 or wz > com[2] + 100.0: continue
			var k := j * w.size + i
			if wx > QUAY_X - 8.0 and wx < QUAY_X: quay_e += hh[k] * hh[k]
			if wx > -5.0 - QUAY_X - 5.0 and wx < -5.0 - QUAY_X + 3.0: beach_e += hh[k] * hh[k] # mirror of the quay band about the track (x = -5)
			if wx < BEACH_X + 25.0 and wx > BEACH_X: beach_foam = maxf(beach_foam, tq[4 * k])
			if wx > QUAY_X + 1.0 or wx < BEACH_X - 1.0: solid_max = maxf(solid_max, absf(hh[k]))
	var s := sim.get_body_state(ship_id)
	var v : Vector3 = s.velocity
	print("harbour: ship at %.2f m/s, %.1f m off the track; wave energy off the quay %s vs beach slope %s; beach foam %.3f; max |h| in solids %s" % [
			v.length(), com[0] - ORIGIN[0] + 5.0, str(quay_e), str(beach_e), beach_foam, str(solid_max)])
	ok = quay_e > 2.0 * beach_e and beach_foam > 0.02 and solid_max == 0.0 and absf(com[0] - ORIGIN[0] + 5.0) < 15.0
	print("harbour: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("harbour: ship waves don't interact with the harbour as they should")
