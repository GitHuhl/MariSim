extends SceneTree
## The vertical slice's manoeuvre on physics alone (no rendering, flat water): the pilot takes
## the demo coaster from her berth out to sea and back alongside. Checks every phase is
## reached in order, she ends alongside her berth (gap, position, heading, at rest) on fast,
## unbroken lines, and never hits anything hard. Exit code 1 on failure.
##   godot4 --headless --path . -s res://tests/slice_headless.gd

const HARBOUR := "res://harbours/demo/harbour.geojson"
const PACK := "res://vessels/marisim.demo_coaster"
const MAX_TIME := 1800.0 # s of simulated time

func _initialize() -> void:
	var sim := SimWorld.new()
	var harbour := HarbourData.load_file(HARBOUR, 512345.0, -2345678.0)
	if not harbour.errors.is_empty():
		push_error(str(harbour.errors))
		quit(1)
		return
	sim.set_obstacles(harbour.obstacles)
	var pack := VesselPack.open(ProjectSettings.globalize_path(PACK))
	if not pack.load_pack():
		push_error(pack.report())
		quit(1)
		return
	var pilot := HarbourPilot.moor(sim, pack, harbour, "berth 1", "sea trial")
	var dt := sim.get_fixed_dt()
	var t0 := Time.get_ticks_msec()
	var last_phase := -1
	var max_speed := 0.0
	while sim.get_time() < MAX_TIME and pilot.phase != HarbourPilot.Phase.DONE:
		pilot.update(dt)
		sim.step()
		max_speed = maxf(max_speed, pilot.velocity().length())
		if pilot.phase != last_phase:
			last_phase = pilot.phase
		if OS.has_environment("MARISIM_DEBUG") and pilot.phase >= HarbourPilot.Phase.BERTH and int(sim.get_time() / dt) % int(2.0 / dt) == 0:
			print("  dbg t %.0f %s clearance %.2f contact %.2f lateral %.2f" % [sim.get_time(), HarbourPilot.Phase.keys()[pilot.phase], pilot.gap(), sim.get_contact_depth(), pilot.velocity().dot(pilot.berth_normal())])
		if int(sim.get_time() / dt) % int(30.0 / dt) == 0:
			var p := pilot.position()
			print("  t %4.0f s %-9s at (%6.1f, %6.1f) heading %5.1f speed %.2f gap %.1f contact %.2f" % [sim.get_time(),
					HarbourPilot.Phase.keys()[pilot.phase], p.x, p.y, rad_to_deg(pilot.heading()), pilot.velocity().length(), pilot.gap(), sim.get_contact_depth()])
	# Let her lie on her lines for a minute.
	for i in int(60.0 / dt):
		pilot.update(dt)
		sim.step()
	for e in pilot.events: print("slice: ", e)
	var mid : Vector2 = 0.5 * (pilot.berth.a + pilot.berth.b)
	var along := (pilot.position() - mid).dot(pilot.berth_axis())
	var yaw := rad_to_deg(wrapf(pilot.arrive_heading - pilot.heading(), -PI, PI))
	var lines := sim.get_mooring_lines()
	var fast := 0
	var parted := 0
	for l in lines:
		if l.parted: parted += 1
		elif not l.released: fast += 1
	var tensions := []
	for l in lines:
		if not l.released and not l.parted: tensions.append("%.0f" % (l.tension / 1000.0))
	print("slice: line tensions (kN): ", ", ".join(tensions))
	print("slice: %s after %.0f s (%.1f s wall): gap %.2f m, %.1f m along the berth, heading off %.1f deg, speed %.2f m/s, max speed %.1f m/s, deepest contact %.2f m, %d lines fast, %d parted" % [
			HarbourPilot.Phase.keys()[pilot.phase], sim.get_time(), (Time.get_ticks_msec() - t0) / 1000.0, pilot.gap(), along, yaw,
			pilot.velocity().length(), max_speed, pilot.max_contact, fast, parted])
	var ok : bool = pilot.phase == HarbourPilot.Phase.DONE and pilot.gap() < 2.0 and pilot.gap() > -0.5 and absf(along) < 10.0 \
			and absf(yaw) < 6.0 and pilot.velocity().length() < 0.2 and fast == 4 and parted == 0 and pilot.max_contact < 0.6 \
			and pilot.events.size() == HarbourPilot.Phase.size() - 1
	print("slice: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("slice: the pilot didn't bring her back alongside cleanly")
	quit(0 if ok else 1)
