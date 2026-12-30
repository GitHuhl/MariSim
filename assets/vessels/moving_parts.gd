class_name MovingParts extends RefCounted
## Turns the parts of a ship's model that move: today her propellers (objects named prop1, prop2
## and so on), each about its own shaft at its engine's speed. Only what is drawn: the forces
## come from the simulation.
##   var parts := MovingParts.new(pack, visual)   # visual: pack.instantiate_visual()
##   parts.update(sim, body)                      # every frame

var _propellers := [] # { node, rest (Transform3D), axis (in its parent's frame), turn, shaft, angle }
var _time := -1.0

func _init(pack : VesselPack, visual : Node3D) -> void:
	for p in pack.model_propellers():
		if p.shaft < 0: continue
		var node := visual.find_child(p.node, true, false) as Node3D
		if node == null: continue
		var parent := VesselPack.transform_within(node, visual) * node.transform.affine_inverse()
		_propellers.append({ "node": node, "rest": node.transform, "turn": p.turn, "shaft": p.shaft, "angle": 0.0,
				"axis": (parent.basis.inverse() * p.axis).normalized() })

func update(sim : SimWorld, body : int) -> void:
	var now := sim.get_time()
	var dt := maxf(now - _time, 0.0) if _time >= 0.0 else 0.0
	_time = now
	if _propellers.is_empty() or dt == 0.0: return
	var rpm : PackedFloat64Array = sim.get_body_state(body).get("shaft_rpm", PackedFloat64Array())
	for p in _propellers:
		if p.shaft >= rpm.size(): continue
		p.angle = fposmod(p.angle + p.turn * rpm[p.shaft] / 60.0 * TAU * dt, TAU)
		# Clockwise seen from astern is a right-handed turn about the axis pointing forward.
		p.node.transform = Transform3D(Basis(p.axis, p.angle) * p.rest.basis, p.rest.origin)
