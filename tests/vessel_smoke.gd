extends SceneTree
## Exhaust smoke from a ship's model (VesselPack.smoke_points(), physics/smoke.h): the names it
## goes by, the built-in ship's funnel, none with the engine stopped, more with more power, blown
## downwind. Exit code 1 on failure.
##   godot4 --headless --path . -s res://tests/vessel_smoke.gd

const PACK := "res://vessels/marisim.demo_coaster"

var failed := false

func _check(ok : bool, what : String) -> void:
	print("vessel_smoke: %s %s" % ["PASS" if ok else "FAIL", what])
	failed = failed or not ok

func _initialize() -> void:
	for name in { "smoke1": 1, "Smoke12": 12, "smoke": 0, "smoke0": 0, "smokestack": 0, "smoke_1": 0, "funnel1": 0 }.keys():
		var want : int = { "smoke1": 1, "Smoke12": 12 }.get(name, 0)
		_check(VesselPack.smoke_number(name) == want, "\"%s\" is smoke point %d" % [name, want])
	var pack := VesselPack.open(ProjectSettings.globalize_path(PACK))
	if not pack.load_pack():
		push_error(pack.report())
		quit(1)
		return
	var points := pack.smoke_points()
	_check(points.size() == 1 and points[0].position.distance_to(Vector3(0, 17.0, 24.5)) < 0.01, "the built-in ship's is on top of her funnel: %s" % [points])
	_check(points.size() == 1 and points[0].direction.is_equal_approx(Vector3.UP), "and blows upward")

	var sim := SimWorld.new()
	sim.set_wind(8.0, 270.0) # from the west: blows toward +x
	var ship := pack.spawn(sim, PackedFloat64Array([0.0, 0.0, 0.0]), 0.0)
	_run(sim, 5.0)
	_check(sim.get_smoke_count() == 0, "no smoke with the engine stopped")
	sim.set_body_controls(ship, 0.5, 0.0)
	_run(sim, 40.0)
	var half := _smoke(sim)
	var half_power : float = sim.get_body_state(ship).engine_power
	sim.set_body_controls(ship, 1.0, 0.0)
	_run(sim, 40.0)
	var full := _smoke(sim)
	var full_power : float = sim.get_body_state(ship).engine_power
	print("vessel_smoke: %.0f kW at half revolutions, %.0f kW at full; %d puffs" % [half_power / 1000.0, full_power / 1000.0, sim.get_smoke_count()])
	_check(half.thickest > 0.0 and full.thickest > 2.0 * half.thickest, "thicker with more power")
	_check(full.east > 20.0, "blown downwind (%.0f m)" % full.east)
	sim.set_body_controls(ship, 0.0, 0.0)
	_run(sim, 40.0)
	_check(sim.get_smoke_count() == 0, "gone after the engine stops")
	quit(1 if failed else 0)

func _run(sim : SimWorld, seconds : float) -> void:
	for i in int(seconds / sim.get_fixed_dt()): sim.step()

## The thickest puff, and how far downwind of the ship the farthest is.
func _smoke(sim : SimWorld) -> Dictionary:
	var b := sim.get_smoke_buffer(512)
	var out := { "thickest": 0.0, "east": 0.0 }
	var x := sim.get_body_transform(0).origin.x
	for i in sim.get_smoke_count():
		out.thickest = maxf(out.thickest, b[16 * i + 12])
		if b[16 * i + 12] > 0.0: out.east = maxf(out.east, b[16 * i + 3] - x)
	return out
