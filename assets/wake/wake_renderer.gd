class_name WakeRenderer extends Node3D
## Draws the far-wake ribbons of SimWorld bodies top-down into a mask texture centred on the
## camera; water.gdshader reads it (R = foam density, G = slick, B = bubbles).
##
##   var wake := WakeRenderer.new(); add_child(wake)
##   wake.track(sim, ship_id)
##   # every frame, after sim.advance():
##   wake.update()

const WATER_MAT := preload('res://assets/water/mat_water.tres')
const RIBBON_SHADER := preload('res://assets/wake/wake_ribbon.gdshader')
## Render layer used only by the mask camera (hidden from the main camera).
const LAYER := 20

@export var mask_size := 2048.0 ## m covered by the mask
@export var mask_resolution := 2048 ## px
@export var noise_period := 24.0 ## m, tiling period of the foam lace noise

## Redraw the map on every n-th update() (phase: which one); its place on the water is kept in between.
var redraw_every := 1
var redraw_phase := 0
var _updates := 0

var sim : SimWorld
var viewport : SubViewport
var mask_camera : Camera3D
var ribbons := {} # body id -> MeshInstance3D
var ribbon_material := ShaderMaterial.new()
var noise_texture := NoiseTexture2D.new()

func _ready() -> void:
	viewport = SubViewport.new()
	viewport.size = Vector2i(mask_resolution, mask_resolution)
	viewport.use_hdr_2d = true # linear float target: mask values are data, not colours
	viewport.render_target_update_mode = SubViewport.UPDATE_DISABLED # update() asks for each redraw
	viewport.msaa_3d = Viewport.MSAA_DISABLED
	viewport.positional_shadow_atlas_size = 0
	add_child(viewport)

	mask_camera = Camera3D.new()
	mask_camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	mask_camera.size = mask_size
	mask_camera.near = 1.0
	mask_camera.far = 2000.0
	mask_camera.cull_mask = 1 << (LAYER - 1)
	mask_camera.rotation = Vector3(-PI * 0.5, 0.0, 0.0) # look down; image top = -Z
	# Own environment, so the scene's fog, glow and tonemapping don't alter the mask.
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	mask_camera.environment = env
	viewport.add_child(mask_camera)
	mask_camera.current = true

	ribbon_material.shader = RIBBON_SHADER

	var noise := FastNoiseLite.new()
	noise.seed = 7
	noise.frequency = 0.06
	noise.fractal_octaves = 3
	noise_texture.noise = noise
	noise_texture.seamless = true
	noise_texture.width = 256
	noise_texture.height = 256
	noise_texture.generate_mipmaps = true

	WATER_MAT.set_shader_parameter(&'wake_mask', viewport.get_texture())
	WATER_MAT.set_shader_parameter(&'wake_noise', noise_texture)

func track(world : SimWorld, body_id : int) -> void:
	sim = world
	if ribbons.has(body_id): return
	var mi := MeshInstance3D.new()
	mi.layers = 1 << (LAYER - 1)
	mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	mi.mesh = ArrayMesh.new()
	add_child(mi)
	ribbons[body_id] = mi

func update() -> void:
	if sim == null: return
	_updates += 1
	if _updates > 1 and _updates % redraw_every != redraw_phase: return
	viewport.render_target_update_mode = SubViewport.UPDATE_ONCE
	var camera := get_viewport().get_camera_3d()
	if camera:
		camera.set_cull_mask_value(LAYER, false)
		# Snap to whole texels so the mask doesn't shimmer as the camera moves.
		var texel := mask_size / mask_resolution
		var c := (Vector2(camera.global_position.x, camera.global_position.z) / texel).round() * texel
		mask_camera.global_position = Vector3(c.x, 1000.0, c.y)
		WATER_MAT.set_shader_parameter(&'wake_rect', Vector4(c.x, c.y, mask_size, mask_size))

	for id in ribbons:
		var mesh : ArrayMesh = ribbons[id].mesh
		mesh.clear_surfaces()
		var arrays := sim.get_body_wake_arrays(id)
		if arrays.is_empty(): continue
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		mesh.surface_set_material(0, ribbon_material)

	# Lace noise anchored to world space across floating-origin moves (wrapped in double).
	var origin := sim.get_origin()
	WATER_MAT.set_shader_parameter(&'wake_noise_offset', Vector3(
			fposmod(origin[0], noise_period) / noise_period, fposmod(origin[2], noise_period) / noise_period, 1.0 / noise_period))

## World (x, z) of a mask pixel and back, for tests/debugging (render space).
func mask_pixel(render_xz : Vector2) -> Vector2i:
	var c := Vector2(mask_camera.global_position.x, mask_camera.global_position.z)
	var uv := (render_xz - c) / mask_size + Vector2(0.5, 0.5)
	return Vector2i(int(uv.x * mask_resolution), int(uv.y * mask_resolution))
