extends Node
## The vertical slice rendered (plan step 9): scenes/harbour_slice.tscn with the pilot at 300x
## speed (10 s of simulation per frame; no eWave grid, which can't keep up at that rate;
## ribbon wake, far-field waves, spray, tugs and lines are drawn). Same checks as
## slice_headless.gd, on the real scene with its ocean. Exit code 1 on failure.
## Run: godot4 --path . res://tests/slice.tscn  (marisim-smoke renders it to frames)

const SLICE := preload("res://scenes/harbour_slice.tscn")
const MAX_FRAMES := 240

var slice : Node3D
var frame := 0
var done_at := -1

func _ready() -> void:
	slice = SLICE.instantiate()
	slice.autopilot = true
	slice.ship_waves_enabled = false
	slice.time_scale = 300.0
	add_child(slice)

func _process(_delta : float) -> void:
	frame += 1
	# Cycle the lighting presets once (MEDIUM/HIGH compile the water's own-sky variant and run
	# SSAO/SSIL/SDFGI), then back to LOW for the rest of the run.
	if frame in [3, 6, 9]:
		slice.graphics = {3: GraphicsQuality.Level.MEDIUM, 6: GraphicsQuality.Level.HIGH, 9: GraphicsQuality.Level.LOW}[frame]
		GraphicsQuality.apply(slice._environment(), slice.get_viewport(), slice.graphics)
	var pilot : HarbourPilot = slice.pilot
	if pilot == null: return
	if pilot.phase == HarbourPilot.Phase.DONE and done_at < 0:
		done_at = frame
	if (done_at > 0 and frame >= done_at + 6) or frame >= MAX_FRAMES:
		_check(pilot)

func _check(pilot : HarbourPilot) -> void:
	var sim : SimWorld = slice.sim
	for e in pilot.events: print("slice: ", e)
	var mid : Vector2 = 0.5 * (pilot.berth.a + pilot.berth.b)
	var along := (pilot.position() - mid).dot(pilot.berth_axis())
	var yaw := rad_to_deg(wrapf(pilot.arrive_heading - pilot.heading(), -PI, PI))
	var fast := 0
	var parted := 0
	for l in sim.get_mooring_lines():
		if l.parted: parted += 1
		elif not l.released: fast += 1
	print("slice: %s at %.0f s: gap %.2f m, %.1f m along the berth, heading off %.1f deg, speed %.2f m/s, deepest contact %.2f m, %d lines fast, %d parted" % [
			HarbourPilot.Phase.keys()[pilot.phase], sim.get_time(), pilot.gap(), along, yaw, pilot.velocity().length(), pilot.max_contact, fast, parted])
	var ok : bool = pilot.phase == HarbourPilot.Phase.DONE and pilot.gap() < 2.0 and pilot.gap() > -0.5 and absf(along) < 10.0 \
			and absf(yaw) < 6.0 and pilot.velocity().length() < 0.3 and fast == 4 and parted == 0 and pilot.max_contact < 0.6
	print("slice: %s" % ("OK" if ok else "FAIL"))
	if not ok: push_error("slice: the pilot didn't bring her back alongside cleanly")
	get_tree().quit(0 if ok else 1)
