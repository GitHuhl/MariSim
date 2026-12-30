class_name MovingParts extends RefCounted
## Turns the parts of a ship's model that move: her propellers (objects named prop1, prop2 and so
## on), each about its own shaft at its engine's speed, and her outboard motors (outboard1 ...),
## which swing with the helm, and her rudders (rudder1 ...). Only what is drawn: the forces come from the simulation.
##   var parts := MovingParts.new(pack, visual)   # visual: pack.instantiate_visual()
##   parts.update(sim, body)                      # every frame

const OUTBOARD_RPM := 400.0 ## an outboard's propeller at full thrust, slow enough to see turning

var _propellers := [] # { node, rest (Transform3D), axis (in its parent's frame), turn, shaft, thruster, angle }
var _outboards := [] # { node, rest, axis, thruster }
var _rudders := [] # { node, rest, axis }
var _time := -1.0

func _init(pack : VesselPack, visual : Node3D) -> void:
	# The outboards are the last of the thrusters.
	var first := pack.thruster_settings().size() - pack.model_outboards().size()
	for p in pack.model_propellers():
		if p.shaft < 0 and p.outboard < 0: continue
		var part := _part(visual, p)
		if part.is_empty(): continue
		part.merge({ "turn": p.turn, "shaft": p.shaft, "thruster": first + p.outboard if p.outboard >= 0 else -1, "angle": 0.0 })
		_propellers.append(part)
	for i in pack.model_outboards().size():
		var part := _part(visual, pack.model_outboards()[i])
		if part.is_empty(): continue
		part.thruster = first + i
		_outboards.append(part)
	for r in pack.model_rudders():
		var part := _part(visual, r)
		if not part.is_empty(): _rudders.append(part)

static func _part(visual : Node3D, p : Dictionary) -> Dictionary:
	var node := visual.find_child(p.node, true, false) as Node3D
	if node == null: return {}
	var parent := VesselPack.transform_within(node, visual) * node.transform.affine_inverse()
	return { "node": node, "rest": node.transform, "axis": (parent.basis.inverse() * p.axis).normalized() }

func update(sim : SimWorld, body : int) -> void:
	var now := sim.get_time()
	var dt := maxf(now - _time, 0.0) if _time >= 0.0 else 0.0
	_time = now
	if dt == 0.0 or (_propellers.is_empty() and _outboards.is_empty() and _rudders.is_empty()): return
	var state := sim.get_body_state(body)
	var rpm : PackedFloat64Array = state.get("shaft_rpm", PackedFloat64Array())
	for p in _outboards: # pushing to starboard is a turn clockwise seen from above
		_turn(p, -deg_to_rad(state.thrusters[p.thruster].angle_deg))
	for r in _rudders: # to starboard: the trailing edge goes to starboard
		_turn(r, deg_to_rad(state.get("rudder_deg", 0.0)))
	for p in _propellers:
		var speed : float = OUTBOARD_RPM * state.thrusters[p.thruster].level if p.thruster >= 0 else (rpm[p.shaft] if p.shaft < rpm.size() else 0.0)
		# Clockwise seen from astern is a right-handed turn about the axis pointing forward.
		p.angle = fposmod(p.angle + p.turn * speed / 60.0 * TAU * dt, TAU)
		_turn(p, p.angle)

static func _turn(p : Dictionary, angle : float) -> void:
	p.node.transform = Transform3D(Basis(p.axis, angle) * p.rest.basis, p.rest.origin)
