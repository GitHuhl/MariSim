class_name SprayRenderer extends MultiMeshInstance3D
## Draws SimWorld's waterline spray (physics/spray.h) as camera-facing droplets: one MultiMesh
## instance per particle, positions computed by physics at the interpolated render time.
##
##   var spray := SprayRenderer.new(); add_child(spray)
##   # every frame, after sim.advance():
##   spray.update(sim)

@export var capacity := 4096 ## instances; particles beyond this aren't drawn

var visible_count := 0

func _init() -> void:
	var quad := QuadMesh.new()
	quad.size = Vector2(1, 1)
	var mat := ShaderMaterial.new()
	mat.shader = preload('res://assets/sim/spray.gdshader')
	quad.material = mat
	multimesh = MultiMesh.new()
	multimesh.transform_format = MultiMesh.TRANSFORM_3D
	multimesh.use_colors = true
	multimesh.mesh = quad
	cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	# Instances move every frame anywhere around the ship: don't cull by stale bounds.
	custom_aabb = AABB(Vector3(-1e5, -1e3, -1e5), Vector3(2e5, 2e3, 2e5))

func update(sim : SimWorld) -> void:
	if multimesh.instance_count != capacity:
		multimesh.instance_count = capacity
	visible_count = mini(sim.get_spray_count(), capacity)
	multimesh.visible_instance_count = visible_count
	if visible_count > 0:
		multimesh.buffer = sim.get_spray_buffer(capacity)
