extends SceneTree
## Ship views (assets/player/ship_cameras.gd, ship_walker.gd) on the demo coaster: the helm
## viewpoint comes from the model's camera_bridge node and sits in the wheelhouse; on foot you
## stand on the deck, walls (mast, bridge front) stop you, you slide along them, a jump lands
## back on the deck, and walking overboard puts you back aboard. Exit code 1 on failure.
## Run: godot4 --headless --path . -s res://tests/ship_cameras.gd

const PACK := "res://vessels/marisim.demo_coaster"
const DT := 1.0 / 60.0
const DECK := 6.8 # top of the demo model's deck plate (tools/make_test_models.gd)

var failures := 0
var frames := 0
var pack : VesselPack
var walker := ShipWalker.new()

func _initialize() -> void:
	pack = VesselPack.open(ProjectSettings.globalize_path(PACK))
	if not pack.load_pack():
		_check(false, "pack loads: %s" % pack.report())
		return
	var view := pack.viewpoint("camera_bridge")
	var eye : Vector3 = view.transform.origin
	_check(view.found, "camera_bridge node found")
	_check(absf(eye.x) < 0.1 and eye.y > 10.0 and eye.y < 13.0 and eye.z > 18.0 and eye.z < 26.0,
			"helm eye inside the wheelhouse (%v)" % eye)
	_check(Vector3.FORWARD.dot(view.transform.basis * Vector3.FORWARD) > 0.99, "helm looks at the bow")
	_check(walker.setup(pack.visual_triangles()), "walker set up")

func _process(_delta : float) -> bool:
	frames += 1
	if frames < 3: return false # let the private physics space settle its broadphase
	if pack == null or failures > 0: return _finish()
	_check(absf(walker.feet.y - DECK) < 0.05 and walker.on_ground, "spawned on the deck (y %.2f)" % walker.feet.y)

	# Forward along the centreline into the mast (0.4 m square at z = -20): stopped in front.
	_walk(Vector2(0, 1), 20.0, true)
	_check(walker.feet.z > -19.9 and walker.feet.z < -19.2 and absf(walker.feet.y - DECK) < 0.05,
			"stopped by the mast (z %.2f, y %.2f)" % [walker.feet.z, walker.feet.y])
	# Aft into the bridge front (z = 18): stopped, and sliding sideways along it works.
	_walk(Vector2(0, -1), 30.0, true)
	_check(walker.feet.z > 17.3 and walker.feet.z < 18.0, "stopped by the bridge front (z %.2f)" % walker.feet.z)
	var x0 := walker.feet.x
	_walk(Vector2(1, -1), 1.0, false)
	_check(walker.feet.x - x0 > 0.8 and walker.feet.z < 18.0, "slides along the bridge front (dx %.2f)" % (walker.feet.x - x0))
	# Jump: up, then back on the deck.
	walker.move(DT, Vector2.ZERO, false, true)
	var top := walker.feet.y
	for i in 30:
		walker.move(DT, Vector2.ZERO)
		top = maxf(top, walker.feet.y)
	_walk(Vector2.ZERO, 1.0, false)
	_check(top > DECK + 0.4 and absf(walker.feet.y - DECK) < 0.05 and walker.on_ground,
			"jump peaks at +%.2f m and lands on the deck" % (top - DECK))
	# Over the side (the bulwark is lower than a step): back aboard at the spawn point.
	walker.yaw = -PI * 0.5 # facing starboard
	var lowest := walker.feet.y
	for i in int(15.0 / DT):
		walker.move(DT, Vector2(0, 1), true)
		lowest = minf(lowest, walker.feet.y)
		if lowest < 0.0 and walker.feet.y > 0.0: break # respawned
	_check(lowest < 0.0 and absf(walker.feet.y - DECK) < 0.05 and absf(walker.feet.z - walker.spawn_point.z) < 0.1,
			"overboard (fell to y %.1f) puts you back on deck (%v)" % [lowest, walker.feet])
	return _finish()

func _walk(input : Vector2, seconds : float, running : bool) -> void:
	for i in int(seconds / DT):
		walker.move(DT, input, running)

func _check(ok : bool, what : String) -> void:
	print("ship_cameras: %s %s" % ["ok  " if ok else "FAIL", what])
	if not ok: failures += 1

func _finish() -> bool:
	walker.free_resources()
	if failures > 0: push_error("ship_cameras: %d check(s) failed" % failures)
	print("ship_cameras: %s" % ("OK" if failures == 0 else "FAIL"))
	quit(0 if failures == 0 else 1)
	return true
