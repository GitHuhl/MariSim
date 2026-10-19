class_name ShipCameras extends Node
## Views of a ship (render-side only):
##   1  orbit: around the ship; hold the right mouse button and move to orbit, wheel or R/F
##      for distance, Q/E to turn
##   2  helm: from the bridge (the pack's `camera_bridge` node); hold the right mouse button
##      and move to look around
##   3  on foot: walk the ship, first person, starting on the bridge (or the pack's spawn_crew
##      point). WASD, Shift runs, Space jumps, the mouse looks (captured; Esc frees it, a
##      click takes it back)
##
##   var cams := ShipCameras.new(); add_child(cams)
##   cams.setup(camera, ship_node, pack)
##   # every frame, after the ship node is placed:
##   cams.update(delta)
## `mode == Mode.WALK` means WASD/Space belong to the walker, not the ship's controls.

enum Mode { ORBIT, HELM, WALK }

@export var sensitivity := 0.004 ## rad per pixel of mouse movement

var mode := Mode.ORBIT
var camera : Camera3D
var ship : Node3D
var walker := ShipWalker.new()
var helm_eye := Transform3D.IDENTITY ## vessel frame
var orbit_yaw := 2.4
var orbit_pitch := 0.42
var orbit_distance := 140.0
var helm_yaw := 0.0
var helm_pitch := 0.0
var _dragging := false

func setup(cam : Camera3D, ship_node : Node3D, pack : VesselPack) -> void:
	camera = cam
	ship = ship_node
	helm_eye = pack.viewpoint(VesselPack.BRIDGE_NODE).transform
	var spawn := pack.crew_spawn() # the bridge unless the pack has a spawn_crew point
	walker.setup(pack.walk_triangles(), spawn.position, spawn.yaw)

func set_mode(m : Mode) -> void:
	if m == mode: return
	mode = m
	_dragging = false
	if mode == Mode.WALK:
		walker.respawn()
	_set_captured(mode == Mode.WALK)

func update(delta : float) -> void:
	if camera == null or ship == null: return
	var t := ship.global_transform
	match mode:
		Mode.ORBIT:
			var target := t.origin + Vector3(0, 4, 0)
			var offset := Vector3(sin(orbit_yaw) * cos(orbit_pitch), sin(orbit_pitch), cos(orbit_yaw) * cos(orbit_pitch)) * orbit_distance
			camera.look_at_from_position(target + offset, target)
		Mode.HELM:
			camera.global_transform = t * helm_eye * Transform3D(Basis(Vector3.UP, helm_yaw) * Basis(Vector3.RIGHT, helm_pitch))
		Mode.WALK:
			var input := Vector2(
					float(Input.is_physical_key_pressed(KEY_D)) - float(Input.is_physical_key_pressed(KEY_A)),
					float(Input.is_physical_key_pressed(KEY_W)) - float(Input.is_physical_key_pressed(KEY_S)))
			walker.move(minf(delta, 0.1), input, Input.is_physical_key_pressed(KEY_SHIFT), Input.is_physical_key_pressed(KEY_SPACE))
			camera.global_transform = t * walker.eye_transform()

## Returns true when the event was used.
func handle_input(event : InputEvent) -> bool:
	if event is InputEventKey and event.pressed and not event.echo:
		match event.physical_keycode:
			KEY_1: set_mode(Mode.ORBIT); return true
			KEY_2: set_mode(Mode.HELM); return true
			KEY_3: set_mode(Mode.WALK); return true
			KEY_ESCAPE:
				if mode == Mode.WALK: _set_captured(false); return true
		if mode == Mode.ORBIT:
			match event.physical_keycode:
				KEY_Q: orbit_yaw -= 0.2; return true
				KEY_E: orbit_yaw += 0.2; return true
				KEY_R: orbit_distance = maxf(15.0, orbit_distance * 0.85); return true
				KEY_F: orbit_distance = minf(800.0, orbit_distance * 1.15); return true
		return false
	if event is InputEventMouseButton:
		if mode == Mode.WALK:
			if event.pressed and Input.mouse_mode != Input.MOUSE_MODE_CAPTURED:
				_set_captured(true)
				return true
			return false
		match event.button_index:
			MOUSE_BUTTON_RIGHT:
				_dragging = event.pressed
				_set_captured(event.pressed)
				return true
			MOUSE_BUTTON_WHEEL_UP:
				if mode == Mode.ORBIT and event.pressed: orbit_distance = maxf(15.0, orbit_distance * 0.9)
				return true
			MOUSE_BUTTON_WHEEL_DOWN:
				if mode == Mode.ORBIT and event.pressed: orbit_distance = minf(800.0, orbit_distance / 0.9)
				return true
		return false
	if event is InputEventMouseMotion:
		var d : Vector2 = event.relative * sensitivity
		if mode == Mode.WALK:
			if Input.mouse_mode == Input.MOUSE_MODE_CAPTURED:
				walker.look(d.x, d.y)
				return true
		elif _dragging:
			if mode == Mode.ORBIT:
				orbit_yaw -= d.x
				orbit_pitch = clampf(orbit_pitch + d.y, 0.03, 1.5)
			else:
				helm_yaw = wrapf(helm_yaw - d.x, -PI, PI)
				helm_pitch = clampf(helm_pitch - d.y, -1.2, 1.2)
			return true
	return false

func _set_captured(on : bool) -> void:
	if DisplayServer.get_name() == "headless": return
	Input.mouse_mode = Input.MOUSE_MODE_CAPTURED if on else Input.MOUSE_MODE_VISIBLE

func _exit_tree() -> void:
	_set_captured(false)
	walker.free_resources()
