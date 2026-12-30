class_name FarWaveRenderer extends Node3D
## Far-field ship waves (step 8): draws SimWorld's Kelvin wave particles top-down into a
## height/slope map centred on the camera; water.gdshader adds it to the sea outside the
## focus ship's eWave grid (which already holds that ship's near waves).
##
##   var far := FarWaveRenderer.new(); add_child(far)
##   # every frame, after sim.advance():
##   far.update(sim)

const WATER_MAT := preload('res://assets/water/mat_water.tres')
const SHADER := preload('res://assets/wake/far_wave.gdshader')
const LAYER := 19 ## render layer seen only by the map camera

@export var map_size := 2048.0 ## m covered
@export var map_resolution := 2048 ## px (1 m: cusp waves of ships above ~3 m/s are >= 4 m long)
@export var capacity := 30000 ## particles drawn at most

## Redraw the map on every n-th update() (phase: which one); its place on the water is kept in between.
var redraw_every := 1
var redraw_phase := 0
var _updates := 0

var viewport : SubViewport
var map_camera : Camera3D
var particles := MultiMeshInstance3D.new()

func _ready() -> void:
	viewport = SubViewport.new()
	viewport.size = Vector2i(map_resolution, map_resolution)
	viewport.use_hdr_2d = true # float target: signed heights and slopes are data
	viewport.render_target_update_mode = SubViewport.UPDATE_DISABLED # update() asks for each redraw
	viewport.msaa_3d = Viewport.MSAA_DISABLED
	viewport.positional_shadow_atlas_size = 0
	add_child(viewport)

	map_camera = Camera3D.new()
	map_camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	map_camera.size = map_size
	map_camera.near = 1.0
	map_camera.far = 2000.0
	map_camera.cull_mask = 1 << (LAYER - 1)
	map_camera.rotation = Vector3(-PI * 0.5, 0.0, 0.0) # look down; image top = -Z
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	map_camera.environment = env
	viewport.add_child(map_camera)
	map_camera.current = true

	var plane := PlaneMesh.new()
	plane.size = Vector2(1, 1)
	var mat := ShaderMaterial.new()
	mat.shader = SHADER
	plane.material = mat
	particles.multimesh = MultiMesh.new()
	particles.multimesh.transform_format = MultiMesh.TRANSFORM_3D
	particles.multimesh.use_custom_data = true
	particles.multimesh.mesh = plane
	particles.layers = 1 << (LAYER - 1)
	particles.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	particles.custom_aabb = AABB(Vector3(-1e5, -10, -1e5), Vector3(2e5, 20, 2e5))
	add_child(particles)

	WATER_MAT.set_shader_parameter(&'far_waves', viewport.get_texture())

func update(sim : SimWorld) -> void:
	_updates += 1
	if _updates > 1 and _updates % redraw_every != redraw_phase: return
	viewport.render_target_update_mode = SubViewport.UPDATE_ONCE
	var camera := get_viewport().get_camera_3d()
	if camera:
		camera.set_cull_mask_value(LAYER, false)
		var texel := map_size / map_resolution
		var c := (Vector2(camera.global_position.x, camera.global_position.z) / texel).round() * texel
		map_camera.global_position = Vector3(c.x, 1000.0, c.y)
		WATER_MAT.set_shader_parameter(&'far_waves_rect', Vector4(c.x, c.y, map_size, map_size))
	var mm := particles.multimesh
	if mm.instance_count != capacity:
		mm.instance_count = capacity
	var n := mini(sim.get_far_wave_count(), capacity)
	mm.visible_instance_count = n
	if n > 0:
		mm.buffer = sim.get_far_wave_buffer(capacity)

func _exit_tree() -> void:
	WATER_MAT.set_shader_parameter(&'far_waves_rect', Vector4.ZERO)
	WATER_MAT.set_shader_parameter(&'far_waves', null)

## Map texel of a render-space position (tests).
func map_pixel(render_xz : Vector2) -> Vector2i:
	var c := Vector2(map_camera.global_position.x, map_camera.global_position.z)
	var uv := (render_xz - c) / map_size + Vector2(0.5, 0.5)
	return Vector2i(int(uv.x * map_resolution), int(uv.y * map_resolution))
