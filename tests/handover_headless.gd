extends SceneTree
## Taking the ship over from the autopilot, on physics alone (no rendering), with the wind setting
## her onto the quay in gusts, so that the tugs work on the way in too. In each phase where they do, somebody
## else takes her while they push or pull: both tugs must stop, and stay stopped. Then the pilot
## gets her back, and must still bring her alongside. Exit code 1 on failure.
##   godot4 --headless --path . -s res://tests/handover_headless.gd

const HARBOUR := "res://harbours/demo/harbour.geojson"
const PACK := "res://vessels/marisim.demo_coaster"
const MAX_TIME := 2400.0 # s of simulated time
const WIND := 8.0 # m/s, from the water onto the quay
const WORKING := 3e4 # N, a tug that's pushing or pulling
const PHASES := [HarbourPilot.Phase.LET_GO, HarbourPilot.Phase.APPROACH, HarbourPilot.Phase.BERTH]

var sim := SimWorld.new()

func _initialize() -> void:
	var harbour := HarbourData.load_file(HARBOUR, 512345.0, -2345678.0)
	sim.set_obstacles(harbour.obstacles)
	var pack := VesselPack.open(ProjectSettings.globalize_path(PACK))
	if not harbour.errors.is_empty() or not pack.load_pack():
		push_error("%s %s" % [harbour.errors, pack.report()])
		quit(1)
		return
	var pilot := HarbourPilot.moor(sim, pack, harbour, "berth 1", "sea trial")
	var from := pilot.berth_normal() # x east, y south
	sim.set_wind(WIND, rad_to_deg(atan2(from.x, -from.y)))
	sim.set_gusts(1.0)
	var dt := sim.get_fixed_dt()
	var taken := []
	var ok := true
	while sim.get_time() < MAX_TIME and pilot.phase != HarbourPilot.Phase.DONE:
		pilot.update(dt)
		sim.step()
		if pilot.phase not in PHASES or pilot.phase in taken or _least_force() < WORKING: continue
		taken.append(pilot.phase)
		var before := _greatest_force()
		pilot.stand_down()
		for i in int(10.0 / dt): sim.step()
		var after := _greatest_force()
		var stopped := after < 1.0
		ok = ok and stopped
		print("handover: %s: tugs at %.0f kN, %.1f kN 10 s after taking over: %s" % [
				HarbourPilot.Phase.keys()[pilot.phase], before / 1000.0, after / 1000.0, "ok" if stopped else "FAIL"])
	if taken != PHASES:
		ok = false
		print("handover: the tugs didn't work in every phase")
	var back := pilot.phase == HarbourPilot.Phase.DONE and pilot.gap() < 2.0 and pilot.is_fast()
	print("handover: %s after %.0f s, gap %.2f m, deepest contact %.2f m" % [
			HarbourPilot.Phase.keys()[pilot.phase], sim.get_time(), pilot.gap(), pilot.max_contact])
	ok = ok and back
	print("handover: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("handover: taking over from the autopilot doesn't work as it should")
	quit(0 if ok else 1)

func _forces() -> Array:
	return sim.get_tugs().map(func(t): return t.force)

func _least_force() -> float:
	return _forces().min()

func _greatest_force() -> float:
	return _forces().max()
