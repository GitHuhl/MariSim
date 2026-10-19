class_name ShipWalker extends RefCounted
## On foot aboard a ship: a capsule walking on the ship's own geometry (decks, ladders' worth of
## steps, walls), in the vessel frame. The ship's pose is applied afterwards, so a rolling,
## pitching deck carries you with it. Render-side only: people don't weigh on the physics.
##
## Collision runs in a private physics space holding the ship's triangles at rest in its own
## frame, so queries never see a stale world transform of a ship that moves every frame.
##
##   var walker := ShipWalker.new()
##   var spawn := pack.crew_spawn()
##   walker.setup(pack.walk_triangles(), spawn.position, spawn.yaw)
##   # every frame:
##   walker.move(delta, Vector2(strafe, forward), running, jump)
##   camera.global_transform = ship.global_transform * walker.eye_transform()

const HEIGHT := 1.75 ## m
const RADIUS := 0.3
const EYE := 1.62 ## m above the feet
const STEP := 0.45 ## m: higher edges are walls, lower ones are stepped onto
const WALK := 1.5 ## m/s
const RUN := 4.0
const JUMP := 3.2 ## m/s take-off
const GRAVITY := 9.81
const SKIN := 0.02 ## m kept clear of walls: pressing on one never creeps into (and through) it

var feet := Vector3.ZERO ## vessel frame
var yaw := 0.0 ## rad about the vessel's up axis (0: facing the bow, -Z)
var pitch := 0.0
var vertical_speed := 0.0
var on_ground := false
var spawn_point := Vector3.ZERO
var spawn_yaw := 0.0

var _space := RID()
var _body := RID()
var _mesh := RID()
var _capsule := RID()

## triangles: vessel-frame triangle list (VesselPack.walk_triangles()). The walker starts on
## the first floor below `spawn` (vessel frame; VesselPack.crew_spawn(), the bridge by
## default), facing `yaw`; with nothing below it, on the highest surface there, else near
## midships.
func setup(triangles : PackedVector3Array, spawn := Vector3(0.0, 200.0, 0.0), yaw := 0.0) -> bool:
	free_resources()
	if triangles.is_empty(): return false
	var ps := PhysicsServer3D
	_space = ps.space_create()
	ps.space_set_active(_space, true)
	_mesh = ps.concave_polygon_shape_create()
	ps.shape_set_data(_mesh, { "faces": triangles, "backface_collision": true })
	_body = ps.body_create()
	ps.body_set_mode(_body, PhysicsServer3D.BODY_MODE_STATIC)
	ps.body_add_shape(_body, _mesh)
	ps.body_set_space(_body, _space)
	_capsule = ps.capsule_shape_create()
	ps.shape_set_data(_capsule, { "radius": RADIUS, "height": HEIGHT - STEP })
	spawn_yaw = yaw
	var hit := _ray(spawn + Vector3(0.0, 0.3, 0.0), spawn - Vector3(0.0, 60.0, 0.0))
	for dz in [0.0, -3.0, 3.0, -6.0, 6.0]:
		if not hit.is_empty(): break
		hit = _ray(Vector3(spawn.x, 200.0, spawn.z + dz), Vector3(spawn.x, -50.0, spawn.z + dz))
	spawn_point = hit.position if not hit.is_empty() else spawn
	respawn()
	return true

func respawn() -> void:
	feet = spawn_point
	yaw = spawn_yaw
	pitch = 0.0
	vertical_speed = 0.0
	on_ground = true

## input: x to starboard of where you face, y ahead (each -1..1).
func move(dt : float, input : Vector2, running := false, jump := false) -> void:
	if not _space.is_valid() or dt <= 0.0: return
	var forward := Vector3(-sin(yaw), 0.0, -cos(yaw))
	var right := Vector3(cos(yaw), 0.0, -sin(yaw))
	var step := (right * input.x + forward * input.y).limit_length(1.0) * (RUN if running else WALK) * dt
	# Along each axis separately, so walking into a wall at an angle slides along it.
	for axis in [Vector3(step.x, 0.0, 0.0), Vector3(0.0, 0.0, step.z)]:
		if axis.length_squared() > 1e-12:
			feet += axis * _free_fraction(axis)

	if jump and on_ground:
		vertical_speed = JUMP
		on_ground = false
	vertical_speed -= GRAVITY * dt
	var fall := vertical_speed * dt
	# Ground: from step height above the feet down to where this frame's fall ends (or a step
	# below, when walking down one).
	var below := minf(fall, 0.0) - (STEP if on_ground else 0.0) - 0.02
	var hit := _ray(feet + Vector3(0.0, STEP, 0.0), feet + Vector3(0.0, below, 0.0)) if vertical_speed <= 0.0 else {}
	if not hit.is_empty() and hit.normal.y > 0.6:
		feet.y = hit.position.y
		vertical_speed = 0.0
		on_ground = true
	else:
		feet.y += fall
		on_ground = false
	if feet.y < -2.0: respawn() # overboard (the keel is at 0): back on deck

func look(dx : float, dy : float) -> void:
	yaw = wrapf(yaw - dx, -PI, PI)
	pitch = clampf(pitch - dy, -1.5, 1.5)

## Camera in the vessel frame.
func eye_transform() -> Transform3D:
	return Transform3D(Basis(Vector3.UP, yaw) * Basis(Vector3.RIGHT, pitch), feet + Vector3(0.0, EYE, 0.0))

# Fraction of `motion` the capsule (lifted by STEP, so low edges don't stop it) can travel.
func _free_fraction(motion : Vector3) -> float:
	var q := PhysicsShapeQueryParameters3D.new()
	q.shape_rid = _capsule
	q.transform = Transform3D(Basis.IDENTITY, feet + Vector3(0.0, STEP + 0.5 * (HEIGHT - STEP), 0.0))
	q.motion = motion
	var state := PhysicsServer3D.space_get_direct_state(_space)
	var r := state.cast_motion(q)
	if r.is_empty() or r[0] >= 1.0: return 1.0
	# Already touching something (spawned against a wall): let it move away, not along/into it.
	if r[0] <= 0.0:
		var probe := q.transform
		probe.origin += motion.normalized() * 0.05
		q.transform = probe
		q.motion = Vector3.ZERO
		return 1.0 if state.intersect_shape(q, 1).is_empty() else 0.0
	return maxf(0.0, r[0] - SKIN / motion.length())

func _ray(from : Vector3, to : Vector3) -> Dictionary:
	var state := PhysicsServer3D.space_get_direct_state(_space)
	return state.intersect_ray(PhysicsRayQueryParameters3D.create(from, to))

func free_resources() -> void:
	for rid in [_body, _mesh, _capsule, _space]:
		if rid.is_valid(): PhysicsServer3D.free_rid(rid)
	_body = RID()
	_mesh = RID()
	_capsule = RID()
	_space = RID()

func _notification(what : int) -> void:
	if what == NOTIFICATION_PREDELETE:
		for rid in [_body, _mesh, _capsule, _space]:
			if rid.is_valid(): PhysicsServer3D.free_rid(rid)
