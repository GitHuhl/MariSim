extends Node
## The on-screen controls and the ship's one set of orders, on the playable scenes with real
## mouse and key events. One engine, two engines and two pods each get the controls they
## have; dragging the wheel and levers, and the keys, all change the orders in the simulation;
## Tab hides everything; on foot the controls go away. Then the harbour: giving an order by
## hand takes over from the autopilot, which stops the tugs and keeps the ship's other
## orders, and L lets go the lines. Exit code 1 on failure.
## Run: godot4 --path . res://tests/hud.tscn  (MARISIM_HUD_OUT=<dir> saves a frame of each)

const OCEAN := preload("res://scenes/open_ocean.tscn")
const HARBOUR := preload("res://scenes/harbour_slice.tscn")
const DEMO := "res://vessels/marisim.demo_coaster"
const TWIN := """
[propulsion.port]
type="propeller"
position=Vector3(-2.5, 1.2, 25.0)
diameter=2.0
max_rpm=280
[propulsion.starboard]
type="propeller"
position=Vector3(2.5, 1.2, 25.0)
diameter=2.0
max_rpm=280
[rudder.main]
area=6.0
[propulsion.bow]
type="tunnel"
position=Vector3(0.0, 1.5, -26.0)
max_thrust=30
[propulsion.stern]
type="tunnel"
position=Vector3(0.0, 1.5, 22.0)
max_thrust=30
"""
const PODS := """
[propulsion.port]
type="azimuth"
position=Vector3(-2.5, 1.0, 25.0)
max_thrust=80
[propulsion.starboard]
type="azimuth"
position=Vector3(2.5, 1.0, 25.0)
max_thrust=80
"""

var scene : ShipScene
var failures := 0

func _ready() -> void:
	await _one_engine()
	await _two_engines()
	await _pods()
	await _harbour()
	if failures > 0: push_error("hud: %d check(s) failed" % failures)
	print("hud: %s" % ("OK" if failures == 0 else "FAIL"))
	get_tree().quit(0 if failures == 0 else 1)

func _one_engine() -> void:
	await _open(OCEAN, ProjectSettings.globalize_path(DEMO))
	_check(scene.hud.levers.size() == 2 and scene.hud.wheel != null, "one engine: a wheel, a lever and a bow thruster")
	var wheel := scene.hud.wheel
	await _drag(wheel, _on_wheel(0.0), _on_wheel(PI * 0.25), _on_wheel(PI * 0.5))
	_check(absf(_helm() - 0.5) < 0.05, "a quarter turn of the wheel is half helm (%.2f)" % _helm())
	await _drag(scene.hud.levers[0], _on_lever(0.0), _on_lever(0.4), _on_lever(0.6))
	_check(is_equal_approx(_order(0), 0.6), "engine lever dragged to 60%% ahead (%.2f)" % _order(0))
	var bow : HudLever = scene.hud.levers[1]
	await _click(bow, Vector2(bow.size.x - HudLever.END * ShipHud.UNIT, 0.5 * bow.size.y))
	_check(is_equal_approx(_order(1), 1.0), "bow thruster full to starboard (%.2f)" % _order(1))
	await _key(KEY_S)
	await _key(KEY_A)
	await _key(KEY_Z)
	_check(is_equal_approx(_order(0), 0.5) and _helm() < 0.35 and is_equal_approx(_order(1), 0.75), "the keys go on from there")
	scene.cams.set_mode(ShipCameras.Mode.HELM)
	await _frames(20)
	_check(scene.sim.get_body_units(scene.ship_id)[0].rpm > 0.0 and scene.sim.get_body_state(scene.ship_id).rudder_deg > 0.0, "engine and rudder follow")
	await _save("one_engine")
	await _key(KEY_TAB)
	_check(not scene.hud.visible, "Tab hides the HUD")
	await _key(KEY_TAB)
	_check(scene.hud.visible, "Tab shows it again")
	scene.cams.set_mode(ShipCameras.Mode.WALK)
	await _frames(2)
	_check(not wheel.is_visible_in_tree(), "no controls on foot")
	scene.cams.set_mode(ShipCameras.Mode.ORBIT)
	await _key(KEY_SPACE)
	_check(_helm() == 0.0 and _order(0) == 0.0 and _order(1) == 0.0, "Space stops everything")
	await _close()

func _two_engines() -> void:
	await _open(OCEAN, _variant("twin", TWIN))
	_check(scene.hud.levers.size() == 4, "two engines, bow and stern thruster: four levers")
	await _click(scene.hud.levers[0], _on_lever(0.5))
	_check(_order(0) == 0.5 and _order(1) == 0.5, "linked levers move together")
	await _key(KEY_W, true)
	_check(is_equal_approx(_order(0), 0.6) and _order(1) == 0.5 and not scene.hud.linked, "Shift+W: port engine alone, levers separate")
	await _click(scene.hud.levers[1], _on_lever(-0.5))
	_check(is_equal_approx(_order(0), 0.6) and _order(1) == -0.5, "separate levers move alone")
	await _key(KEY_C)
	_check(_order(2) == 0.25 and _order(3) == -0.25, "C: bow to starboard, so the stern to port")
	await _frames(20)
	await _save("two_engines")
	await _close()

func _pods() -> void:
	await _open(OCEAN, _variant("pods", PODS))
	_check(scene.hud.levers.size() == 2 and scene.hud.wheel != null, "two pods: two levers and a wheel")
	await _click(scene.hud.levers[1], _on_lever(0.7))
	await _drag(scene.hud.wheel, _on_wheel(0.0), _on_wheel(PI * 0.25), _on_wheel(PI * 0.5))
	await _frames(20)
	var u : Dictionary = scene.sim.get_body_units(scene.ship_id)[0]
	_check(is_equal_approx(u.order, 0.7) and u.turned > 0.0, "pods get both orders (turned %.2f)" % u.turned)
	await _save("two_pods")
	await _close()

func _harbour() -> void:
	await _open(HARBOUR)
	var pilot : HarbourPilot = scene.pilot
	_check(scene.autopilot and pilot.is_fast(), "harbour: moored, the autopilot drives")
	await _key(KEY_P)
	_check(not scene.autopilot and pilot.is_fast(), "P takes over; the lines stay fast")
	await _key(KEY_L)
	_check(not pilot.is_fast(), "L lets go the lines")
	await _key(KEY_P)
	_check(scene.autopilot, "P hands her back")
	scene.time_scale = 60.0
	for i in 400:
		await _frames(1)
		if _tug_force() > 3e4: break
	var pulling := _tug_force()
	_check(pulling > 3e4, "tugs at work (%.0f kN)" % (pulling / 1000.0))
	# Orders the pilot might have in force when somebody takes the wheel.
	scene.sim.set_body_unit(scene.ship_id, 0, 0.3)
	scene.time_scale = 0.0
	await _key(KEY_D)
	_check(not scene.autopilot, "an order by hand takes over from the autopilot")
	_check(is_equal_approx(_helm(), 0.2) and is_equal_approx(_order(0), 0.3), "the ship's other orders carry on")
	await _save("harbour")
	scene.time_scale = 60.0
	var from := scene.sim.get_time()
	while scene.sim.get_time() < from + 20.0: await _frames(1)
	_check(_tug_force() < 1.0, "the tugs let go (%.1f kN after 20 s)" % (_tug_force() / 1000.0))
	await _close()

# --- doing things ----------------------------------------------------------------------------
func _open(what : PackedScene, vessel := "") -> void:
	scene = what.instantiate()
	if not vessel.is_empty(): scene.vessel = vessel
	scene.ship_waves_enabled = false
	scene.limit_speed = false
	add_child(scene)
	await _frames(3)

func _close() -> void:
	scene.queue_free()
	await _frames(2)

func _frames(n : int) -> void:
	for i in n: await get_tree().process_frame

func _helm() -> float:
	return scene.sim.get_body_helm(scene.ship_id)

func _order(unit : int) -> float:
	return scene.sim.get_body_units(scene.ship_id)[unit].order

func _tug_force() -> float:
	return scene.sim.get_tugs().reduce(func(m, t): return maxf(m, t.force), 0.0)

func _on_wheel(angle : float) -> Vector2: # clockwise from the top of the rim
	return (HudWheel.HUB + Vector2(0, -80).rotated(angle)) * ShipHud.UNIT

func _on_lever(order : float) -> Vector2:
	return Vector2(80, 108 - order * HudLever.TRAVEL) * ShipHud.UNIT

func _click(on : Control, at : Vector2) -> void:
	await _drag(on, at)

func _drag(on : Control, from : Vector2, by := Vector2.INF, to := Vector2.INF) -> void:
	var t := on.get_global_transform_with_canvas()
	_button(t * from, true)
	for p in [by, to]:
		if p == Vector2.INF: continue
		var m := InputEventMouseMotion.new()
		m.position = t * p
		m.global_position = m.position
		m.button_mask = MOUSE_BUTTON_MASK_LEFT
		get_viewport().push_input(m, true)
	_button(t * (from if to == Vector2.INF else to), false)
	await _frames(2)

func _button(at : Vector2, pressed : bool) -> void:
	var b := InputEventMouseButton.new()
	b.button_index = MOUSE_BUTTON_LEFT
	b.pressed = pressed
	b.position = at
	b.global_position = at
	get_viewport().push_input(b, true)

func _key(code : Key, shift := false) -> void:
	var k := InputEventKey.new()
	k.physical_keycode = code
	k.keycode = code
	k.shift_pressed = shift
	k.pressed = true
	get_viewport().push_input(k, true)
	await _frames(1)

# The demo coaster with other propulsion, in the user folder.
func _variant(id : String, propulsion : String) -> String:
	var demo := ProjectSettings.globalize_path(DEMO)
	var dir := OS.get_user_data_dir().path_join("hud_test").path_join(id)
	DirAccess.make_dir_recursive_absolute(dir.path_join("model"))
	for f in ["vessel.cfg", "model/demo_coaster.glb"]:
		DirAccess.copy_absolute(demo.path_join(f), dir.path_join(f))
	var text := FileAccess.get_file_as_string(demo.path_join("dynamics.cfg"))
	var out := FileAccess.open(dir.path_join("dynamics.cfg"), FileAccess.WRITE)
	out.store_string(text.left(text.find("[propulsion.main]")) + propulsion)
	out.close()
	return dir

func _save(shot : String) -> void:
	var dir := OS.get_environment("MARISIM_HUD_OUT")
	if dir.is_empty(): return
	await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(dir.path_join("hud_%s.png" % shot))

func _check(ok : bool, what : String) -> void:
	print("hud: %s %s" % ["ok  " if ok else "FAIL", what])
	if not ok: failures += 1
