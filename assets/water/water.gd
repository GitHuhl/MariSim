@tool
extends MeshInstance3D
## Handles updating the displacement/normal maps for the water material as well as
## managing wave generation pipelines.

const WATER_MAT := preload('res://assets/water/mat_water.tres')
const SPRAY_MAT := preload('res://assets/water/mat_spray.tres')
const WATER_MESH_HIGH := preload('res://assets/water/clipmap_high.obj')
const WATER_MESH_LOW := preload('res://assets/water/clipmap_low.obj')

enum MeshQuality { LOW, HIGH }

@export_group('Wave Parameters')
@export_color_no_alpha var water_color : Color = Color(0.1, 0.15, 0.18) :
	set(value): water_color = value; RenderingServer.global_shader_parameter_set(&'water_color', water_color.srgb_to_linear())

@export_color_no_alpha var foam_color : Color = Color(0.73, 0.67, 0.62) :
	set(value): foam_color = value; RenderingServer.global_shader_parameter_set(&'foam_color', foam_color.srgb_to_linear())

## The parameters for wave cascades. Each parameter set represents one cascade.
## Recreates all compute piplines whenever a cascade is added or removed!
@export var parameters : Array[WaveCascadeParameters] :
	set(value):
		var new_size := len(value)
		# All below logic is basically just required for using in the editor!
		for i in range(new_size):
			# Ensure all values in the array have an associated cascade
			if not value[i]: value[i] = WaveCascadeParameters.new()
			if not value[i].is_connected(&'scale_changed', _update_scales_uniform):
				value[i].scale_changed.connect(_update_scales_uniform)
			value[i].spectrum_seed = Vector2i(rng.randi_range(-10000, 10000), rng.randi_range(-10000, 10000))
			value[i].time_offset = 120.0 + PI*i # We make sure to choose a time offset such that cascades don't interfere!
			value[i].time = value[i].time_offset
		parameters = value
		_setup_wave_generator()
		_update_scales_uniform()

@export_group('Performance Parameters')
@export_enum('128x128:128', '256x256:256', '512x512:512', '1024x1024:1024') var map_size := 1024 :
	set(value):
		map_size = value
		_setup_wave_generator()

@export var mesh_quality := MeshQuality.HIGH :
	set(value):
		mesh_quality = value
		mesh = WATER_MESH_HIGH if mesh_quality == MeshQuality.HIGH else WATER_MESH_LOW
		_build_horizon()

## Water beyond the 512 m clipmap, out to this half-size (m). 0 disables it.
@export var horizon_extent := 15000.0 :
	set(value):
		horizon_extent = value
		_build_horizon()

## How many times the wave simulation should update per second.
## Note: This doesn't reduce the frame stutter caused by FFT calculation, only
##       minimizes GPU time taken by it!
@export_range(0, 60) var updates_per_second := 50.0 :
	set(value):
		next_update_time = next_update_time - (1.0/(updates_per_second + 1e-10) - 1.0/(value + 1e-10))
		updates_per_second = value

var wave_generator : WaveGenerator :
	set(value):
		if wave_generator: wave_generator.queue_free()
		wave_generator = value
		add_child(wave_generator)
var rng = RandomNumberGenerator.new()
## Physics-driven wave time (seconds); negative = waves advance with frame time (upstream behaviour).
var wave_time := -1.0
## Floating origin: world (x, z) of render-space zero, as doubles.
var origin_offset := [0.0, 0.0]
var time := 0.0
var next_update_time := 0.0

var displacement_maps := Texture2DArrayRD.new()
var normal_maps := Texture2DArrayRD.new()

func _init() -> void:
	rng.set_seed(1234) # This seed gives big waves!

func _ready() -> void:
	RenderingServer.global_shader_parameter_set(&'water_color', water_color.srgb_to_linear())
	RenderingServer.global_shader_parameter_set(&'foam_color', foam_color.srgb_to_linear())
	_build_horizon()

var _horizon : MeshInstance3D

## Rings from the clipmap's edge (512 m square; 128 edge segments high, 64 low) to the horizon.
func _build_horizon() -> void:
	if not is_inside_tree(): return
	if _horizon == null:
		_horizon = MeshInstance3D.new()
		_horizon.name = 'Horizon'
		_horizon.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		_horizon.material_override = WATER_MAT
		add_child(_horizon)
	_horizon.visible = horizon_extent > 256.0
	if _horizon.visible:
		_horizon.mesh = HorizonMesh.build(256.0, 128 if mesh_quality == MeshQuality.HIGH else 64, horizon_extent)

func _process(delta : float) -> void:
	# Update waves once every 1.0/updates_per_second.
	if updates_per_second == 0 or time >= next_update_time:
		var target_update_delta := 1.0 / (updates_per_second + 1e-10)
		var update_delta := delta if updates_per_second == 0 else target_update_delta + (time - next_update_time)
		next_update_time = time + target_update_delta
		_update_water(update_delta)
	time += delta

func _setup_wave_generator() -> void:
	if parameters.size() <= 0: return
	for param in parameters:
		param.should_generate_spectrum = true

	wave_generator = WaveGenerator.new()
	wave_generator.map_size = map_size
	wave_generator.init_gpu(maxi(2, parameters.size())) # FIXME: This is needed because my RenderContext API sucks...

	displacement_maps.texture_rd_rid = RID()
	normal_maps.texture_rd_rid = RID()
	displacement_maps.texture_rd_rid = wave_generator.descriptors[&'displacement_map'].rid
	normal_maps.texture_rd_rid = wave_generator.descriptors[&'normal_map'].rid

	RenderingServer.global_shader_parameter_set(&'num_cascades', parameters.size())
	RenderingServer.global_shader_parameter_set(&'displacements', displacement_maps)
	RenderingServer.global_shader_parameter_set(&'normals', normal_maps)

## Drive the waves from the physics clock: cascade time = time_offset + t (same as the CPU ocean).
func set_wave_time(t : float) -> void:
	wave_time = t

## Floating origin: the world (x, z) that render-space zero corresponds to. Waves stay fixed
## in world space when the origin moves.
func set_origin_offset(x : float, z : float) -> void:
	origin_offset = [x, z]
	_update_scales_uniform()

func _update_scales_uniform() -> void:
	var map_scales : PackedVector4Array; map_scales.resize(len(parameters))
	for i in len(parameters):
		var params := parameters[i]
		var uv_scale := Vector2.ONE / params.tile_length
		map_scales[i] = Vector4(uv_scale.x, uv_scale.y, params.displacement_scale, params.normal_scale)
	# Per-cascade UV offset of the floating origin, wrapped to the tile in double precision so
	# the float uniform stays small however far the origin is.
	var map_offsets : PackedVector4Array; map_offsets.resize(len(parameters))
	for i in len(parameters):
		var tile := parameters[i].tile_length
		map_offsets[i] = Vector4(fposmod(origin_offset[0], tile.x) / tile.x, fposmod(origin_offset[1], tile.y) / tile.y, 0.0, 0.0)
	# No global shader parameter for arrays :(
	WATER_MAT.set_shader_parameter(&'map_scales', map_scales)
	SPRAY_MAT.set_shader_parameter(&'map_scales', map_scales)
	WATER_MAT.set_shader_parameter(&'map_offsets', map_offsets)
	SPRAY_MAT.set_shader_parameter(&'map_offsets', map_offsets)

func _update_water(delta : float) -> void:
	if wave_generator == null: _setup_wave_generator()
	if wave_time >= 0.0:
		for params in parameters:
			params.time = params.time_offset + wave_time
		wave_generator.update(delta, parameters, false)
	else:
		wave_generator.update(delta, parameters)

func _notification(what: int) -> void:
	if what == NOTIFICATION_PREDELETE:
		displacement_maps.texture_rd_rid = RID()
		normal_maps.texture_rd_rid = RID()
