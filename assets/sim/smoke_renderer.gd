class_name SmokeRenderer extends MultiMeshInstance3D
## Draws SimWorld's exhaust smoke (physics/smoke.h) as soft camera-facing puffs, at the
## interpolated render time.
##
##   var smoke := SmokeRenderer.new(); add_child(smoke)
##   # every frame, after sim.advance():
##   smoke.update(sim)

const CAPACITY := 512 ## SmokeField::MAX_PUFFS

func _init() -> void:
	var quad := QuadMesh.new()
	quad.size = Vector2(2, 2) # an instance's X axis is its radius long
	var mat := ShaderMaterial.new()
	mat.shader = preload('res://assets/sim/smoke.gdshader')
	quad.material = mat
	multimesh = MultiMesh.new()
	multimesh.transform_format = MultiMesh.TRANSFORM_3D
	multimesh.use_colors = true
	multimesh.mesh = quad
	cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	# Instances move every frame anywhere around the ship: don't cull by stale bounds.
	custom_aabb = AABB(Vector3(-1e5, -1e3, -1e5), Vector3(2e5, 2e3, 2e5))
	visible = false

func update(sim : SimWorld) -> void:
	var count := mini(sim.get_smoke_count(), CAPACITY)
	visible = count > 0
	if count == 0: return
	if multimesh.instance_count != CAPACITY: multimesh.instance_count = CAPACITY
	multimesh.visible_instance_count = count
	multimesh.buffer = sim.get_smoke_buffer(CAPACITY)
