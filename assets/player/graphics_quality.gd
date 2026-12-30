class_name GraphicsQuality extends RefCounted
## Lighting presets for the scene's Environment and viewport (render-side only).
##   LOW     no screen-space or global illumination, 2x MSAA, a coarser sea mesh, and the 3D view
##           drawn at 67% size and scaled up (integrated GPUs, software rendering)
##   MEDIUM  a step up from LOW, not a jump: SSAO (contact shadows), the sky mirrored in the
##           water, longer shadows, and the 3D view at 75%; SMAA instead of MSAA (in Godot 4.6
##           Forward+ the screen-space effects and SDFGI don't show at all with MSAA on:
##           measured, zero pixel difference)
##   HIGH    full size, the fine sea mesh, SSIL (screen-space bounce light) and SDFGI: real-time global illumination from the static scene (harbour,
##           quays) with sky light, at half resolution (project.godot); a few ms more on an
##           RTX 3060-class GPU at 1440p
## Godot 4.6 has no hardware ray-traced lighting; SDFGI is its real-time GI for large,
## open scenes. Moving things (ships, tugs) receive GI but don't bounce it; the water mesh
## follows the camera, so it's kept out of the GI scene.
##
##   GraphicsQuality.apply(env, get_viewport(), GraphicsQuality.auto_level())
##   GraphicsQuality.exclude_from_gi(water_node)   # moving/camera-following geometry
##   GraphicsQuality.dynamic_gi(ship_node)         # moving, receives GI

enum Level { LOW, MEDIUM, HIGH }

## Anti-aliasing, independent of the lighting level. AUTO: 2x MSAA on LOW, SMAA otherwise.
## MSAA hides SSAO/SSIL/SDFGI in Godot 4.6 (see above), so it's only a good pick on LOW. TAA is
## the smoothest (and steadies SDFGI noise) but can smear fast-moving wave detail.
enum AA { AUTO, OFF, FXAA, SMAA, TAA, TAA_SMAA, MSAA_2X, MSAA_4X, MSAA_8X }
const AA_NAMES := ["Auto", "Off", "FXAA", "SMAA", "TAA", "TAA + SMAA", "MSAA 2x", "MSAA 4x", "MSAA 8x"]

## Size the 3D view is drawn at, per axis, before scaling up to the window (FSR 1). The interface
## stays sharp. 0 = AUTO: 67% on LOW, 75% on MEDIUM, full size on HIGH.
const SCALES : Array[float] = [0.0, 1.0, 0.75, 0.67, 0.5]
const SCALE_NAMES := ["Auto", "100%", "75%", "67%", "50%"]

const WATER_MAT := preload('res://assets/water/mat_water.tres')
const WATER_RENDER_MODE := "render_mode world_vertex_coords;"

static var _water_shader : Shader # as shipped (engine ambient: LOW)
static var _water_own_sky : Shader # OWN_SKY_REFLECTION variant (MEDIUM, HIGH)

## Discrete GPU: HIGH. Integrated or software (lavapipe): LOW.
static func auto_level() -> Level:
	return Level.HIGH if RenderingServer.get_video_adapter_type() == RenderingDevice.DEVICE_TYPE_DISCRETE_GPU else Level.LOW

static func apply(env : Environment, viewport : Viewport, level : Level, aa := AA.AUTO) -> void:
	apply_aa(viewport, level, aa)
	env.ssao_enabled = level >= Level.MEDIUM
	env.ssao_radius = 1.5
	env.ssao_intensity = 1.5
	env.ssil_enabled = level >= Level.HIGH
	env.ssil_radius = 6.0
	env.ssil_intensity = 0.8
	env.sdfgi_enabled = level >= Level.HIGH
	env.sdfgi_use_occlusion = true # fewer light leaks through the hull and quays
	env.sdfgi_read_sky_light = true
	env.sdfgi_cascades = 5
	env.sdfgi_min_cell_size = 0.5 # m: finest cascade 32 m around the camera, GI out to ~1 km
	env.sdfgi_y_scale = Environment.SDFGI_Y_SCALE_50_PERCENT # flat world: spend cells horizontally
	env.sdfgi_bounce_feedback = 0.5
	env.sdfgi_energy = 1.0
	_water_sky(env, level >= Level.MEDIUM)

# The water lights itself from the sky panorama under the GI presets (see water.gdshader,
# OWN_SKY_REFLECTION): SSAO/SSIL and SDFGI would otherwise grey it out.
static func _water_sky(env : Environment, own : bool) -> void:
	var mat : ShaderMaterial = WATER_MAT
	if _water_shader == null: _water_shader = mat.shader
	var panorama : Texture2D = null
	var energy := env.background_energy_multiplier
	if env.sky != null and env.sky.sky_material is PanoramaSkyMaterial:
		panorama = (env.sky.sky_material as PanoramaSkyMaterial).panorama
	elif env.sky != null and env.sky.sky_material is ShaderMaterial:
		# The physical sky (SkySystem): its baked map, at its exposure.
		var sky_mat := env.sky.sky_material as ShaderMaterial
		panorama = sky_mat.get_shader_parameter(&'sky_map') as Texture2D
		energy *= float(sky_mat.get_shader_parameter(&'exposure'))
	if not own or panorama == null:
		mat.shader = _water_shader
		return
	if _water_own_sky == null:
		var code := _water_shader.code
		if not code.contains(WATER_RENDER_MODE):
			push_error("GraphicsQuality: water.gdshader's render_mode changed; update WATER_RENDER_MODE")
			return
		_water_own_sky = Shader.new()
		_water_own_sky.code = code.replace(WATER_RENDER_MODE,
				WATER_RENDER_MODE.trim_suffix(";") + ", ambient_light_disabled;\n#define OWN_SKY_REFLECTION")
	mat.shader = _water_own_sky
	mat.set_shader_parameter(&'sky_panorama', panorama)
	mat.set_shader_parameter(&'sky_mip_count', floorf(log(float(panorama.get_width())) / log(2.0)) + 1.0)
	mat.set_shader_parameter(&'sky_energy', energy)

## The sky changed (SkySystem bakes): update the water's own sky reflection if it's in use.
static func refresh_water_sky(env : Environment) -> void:
	var mat : ShaderMaterial = WATER_MAT
	if _water_own_sky != null and mat.shader == _water_own_sky:
		_water_sky(env, true)

## Sun shadows. main.tscn's light had them off (and set up soft: blur 5, normal bias 6.5, which
## lifts shadows off thin decks). Crisp, attached shadows out to a distance that covers the ship
## from the orbit camera; LOW uses two cascades over a shorter range.
## The normal bias counts in shadow map texels. Below about 3, decks and quays shadow themselves in
## stripes when the sun is low (docs/design/rendering.md).
static func apply_shadows(sun : DirectionalLight3D, level : Level) -> void:
	sun.shadow_enabled = true
	sun.shadow_opacity = 1.0
	sun.shadow_blur = 0.5
	sun.shadow_bias = 0.03
	sun.shadow_normal_bias = 3.0
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_2_SPLITS if level == Level.LOW else DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS
	sun.directional_shadow_max_distance = 200.0 if level == Level.LOW else 400.0
	sun.directional_shadow_blend_splits = level != Level.LOW
	sun.directional_shadow_fade_start = 0.85

## Texels across each wave map. The sea is the same at every size, and so is the ship's motion:
## a smaller map only leaves out the finest ripples and flecks of foam. At 512 a wave layer has a
## quarter of the texels to compute, every frame.
static func wave_map_size(level : Level) -> int:
	return 1024 if level == Level.HIGH else 512

static func apply_aa(viewport : Viewport, level : Level, aa : AA) -> void:
	if aa == AA.AUTO: aa = AA.MSAA_2X if level == Level.LOW else AA.SMAA
	viewport.msaa_3d = {AA.MSAA_2X: Viewport.MSAA_2X, AA.MSAA_4X: Viewport.MSAA_4X, AA.MSAA_8X: Viewport.MSAA_8X}.get(aa, Viewport.MSAA_DISABLED)
	viewport.screen_space_aa = {AA.FXAA: Viewport.SCREEN_SPACE_AA_FXAA, AA.SMAA: Viewport.SCREEN_SPACE_AA_SMAA,
			AA.TAA_SMAA: Viewport.SCREEN_SPACE_AA_SMAA}.get(aa, Viewport.SCREEN_SPACE_AA_DISABLED)
	viewport.use_taa = aa == AA.TAA or aa == AA.TAA_SMAA

static func apply_scale(viewport : Viewport, level : Level, scale := 0.0) -> void:
	if scale <= 0.0: scale = [0.67, 0.75, 1.0][level]
	viewport.scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR if scale < 1.0 else Viewport.SCALING_3D_MODE_BILINEAR
	viewport.scaling_3d_scale = scale

## The sea's mesh: 0.25 m vertex spacing near the camera (394 000 vertices with the horizon), or 1 m
## (86 000) below HIGH. The waves that move the surface are metres long, and the ripples come from the normal
## maps, so the difference hardly shows; drawing the fine one is most of an integrated GPU's frame.
static func apply_water(water : Node, level : Level) -> void:
	var quality : int = water.MeshQuality.LOW if level < Level.HIGH else water.MeshQuality.HIGH
	if water.mesh_quality != quality: water.mesh_quality = quality # rebuilds the mesh
	var size := wave_map_size(level)
	if water.map_size != size: water.map_size = size # rebuilds the maps

## The followed ship's own waves: 256 m around her in 0.5 m cells, or 1 m on LOW, a quarter of the
## work. Her waves are metres long either way.
static func apply_ship_waves(waves : ShipWaves, level : Level) -> void:
	if level == Level.LOW: waves.set_grid(256, 1.0)
	else: waves.set_grid(512, 0.5)

## True when this combination loses the lighting effects (MSAA with MEDIUM/HIGH).
static func aa_hides_lighting(level : Level, aa : AA) -> bool:
	return level > Level.LOW and aa in [AA.MSAA_2X, AA.MSAA_4X, AA.MSAA_8X]

static func name_of(level : Level) -> String:
	return Level.keys()[level]

## Camera-following or shader-displaced geometry (the water): not voxelized into SDFGI.
static func exclude_from_gi(root : Node) -> void:
	_set_gi_mode(root, GeometryInstance3D.GI_MODE_DISABLED)

## Moving geometry: receives GI, doesn't bake into the static SDF.
static func dynamic_gi(root : Node) -> void:
	_set_gi_mode(root, GeometryInstance3D.GI_MODE_DYNAMIC)

static func _set_gi_mode(root : Node, mode : GeometryInstance3D.GIMode) -> void:
	if root is GeometryInstance3D: (root as GeometryInstance3D).gi_mode = mode
	for g in root.find_children("*", "GeometryInstance3D", true, false):
		(g as GeometryInstance3D).gi_mode = mode
